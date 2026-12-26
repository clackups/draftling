/*
 * Xteink X4 Pro: board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "ble_keyboard.h"
#include "display.h"
#include "sd_card.h"
#include "touchscreen.h"
#include "boards/xteink_x4_common.h"

static const char *TAG = "Draftling";

static void xteink_x4_pro_power_on(void)
{
    xteink_x4_rail_on();

    /* Full GT911 power-cycle + hardware reset with the datasheet
     * address-select timing. Done HERE, before the shared I2C bus is
     * created, and xteink_x4_pro_touch_config() sets `rst` to -1 so
     * touchscreen_init() does not re-pulse RST and undo the address
     * select.
     *
     * Why the full sequence and not just "enable the rail": on a cold
     * boot the GT911 has never run, so even a sloppy reset works. But
     * after a warm reboot -- esp_restart() from the Settings "restart to
     * apply" prompt (display orientation / margins), a panic, a
     * watchdog -- esp_restart() does not reset the GT911, and it comes
     * back either wedged or (observed) answering at its fallback address
     * 0x14 without ever scanning. The chip only latches a valid config
     * and starts scanning if INT is held at the address-select level
     * across the RST rising edge and for T3/T4 afterwards (GT911
     * datasheet section 5). VDD is dropped first so the reset starts
     * from a true power-off state regardless of what the chip was doing.
     *
     * TOUCH_POWER_EN_PIN is active-low (LOW = VDD on). INT held HIGH
     * across RST-high selects the primary I2C address 0x5D. */
    {
        gpio_config_t g = {};
        g.intr_type    = GPIO_INTR_DISABLE;
        g.mode         = GPIO_MODE_OUTPUT;
        g.pin_bit_mask = (1ULL << TOUCH_POWER_EN_PIN) |
                         (1ULL << TOUCH_RST_PIN) |
                         (1ULL << TOUCH_INT_PIN);
        gpio_config(&g);

        gpio_set_level((gpio_num_t)TOUCH_RST_PIN, 0);        /* assert reset */
        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 0);
        gpio_set_level((gpio_num_t)TOUCH_POWER_EN_PIN, 1);   /* VDD off */
        vTaskDelay(pdMS_TO_TICKS(100));                      /* drain rail fully */

        gpio_set_level((gpio_num_t)TOUCH_POWER_EN_PIN, 0);   /* VDD on */
        vTaskDelay(pdMS_TO_TICKS(12));                       /* T1: >=10 ms held in reset */

        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 1);        /* address select -> 0x5D */
        vTaskDelay(pdMS_TO_TICKS(1));                        /* T2: >100 us */

        gpio_set_level((gpio_num_t)TOUCH_RST_PIN, 1);        /* release reset */
        vTaskDelay(pdMS_TO_TICKS(8));                        /* T3: hold INT >=5 ms */
        gpio_set_level((gpio_num_t)TOUCH_INT_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(55));                       /* T4: >=50 ms before INT is an input */

        /* INT -> input + pull-up (its normal "data ready" role).
         * touchscreen_init() also does this; doing it now keeps the
         * line from floating during the shared-bus + display bring-up
         * that runs before touchscreen_init(). */
        gpio_config_t gi = {};
        gi.intr_type    = GPIO_INTR_DISABLE;
        gi.mode         = GPIO_MODE_INPUT;
        gi.pin_bit_mask = (1ULL << TOUCH_INT_PIN);
        gi.pull_up_en   = GPIO_PULLUP_ENABLE;
        gpio_config(&gi);

        ESP_LOGI(TAG, "GT911 power-cycled + reset (RST=%d INT=%d, selecting 0x5D)",
                 TOUCH_RST_PIN, TOUCH_INT_PIN);
    }
}

/* SD slot power-enable (GPIO5), active-low: drive it before mounting. */
static void xteink_x4_pro_sd_power_on(void)
{
    gpio_config_t sd_pwr = {};
    sd_pwr.intr_type    = GPIO_INTR_DISABLE;
    sd_pwr.mode         = GPIO_MODE_OUTPUT;
    sd_pwr.pin_bit_mask = (1ULL << SD_POWER_EN_PIN);
    gpio_config(&sd_pwr);
    gpio_set_level((gpio_num_t)SD_POWER_EN_PIN, 0);
}

#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
static void xteink_x4_pro_touch_config(touchscreen_config_t *tcfg)
{
    /* Reset already done in xteink_x4_pro_power_on(). */
    tcfg->rst = -1;
}
#endif

static void pre_sleep_xteink_x4_pro_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Xteink X4 Pro peripheral teardown");

    pre_sleep_autosave();
    touchscreen_sleep();
    (void)sd_card_deinit();
    display_deep_sleep_prepare();
    gpio_deep_sleep_hold_en();
}

/* ---- Xteink X4 Pro Left/Right buttons ----
 *
 * Left and Right (active-low, RTC-capable GPIOs) scroll the editor a
 * screen at a time by injecting Page Up / Page Down through the same
 * editor_ui_handle_key() path the BLE/USB keyboards use -- so a page
 * can be turned without a keyboard connected. Power (WAKEUP_GPIO_NUM)
 * keeps using the generic wakeup_btn_init() path in main.cpp unchanged
 * (deep-sleep wake source + 2 s hold to forget BLE keyboards). */

static void xteink_x4_pro_btn_poll_cb(void *arg)
{
    (void)arg;
    /* Inject on release, matching the H752 side-key convention. */
    static const btn_key_t kButtons[] = {
        { BTN_LEFT_PIN,  KB_KEY_PAGEUP },
        { BTN_RIGHT_PIN, KB_KEY_PAGEDOWN },
    };
    static btn_state_t st[2];
    btn_keys_poll(kButtons, st, 2, 2);
}

static void xteink_x4_pro_btn_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << BTN_LEFT_PIN) | (1ULL << BTN_RIGHT_PIN);
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = xteink_x4_pro_btn_poll_cb;
    targs.name     = "x4pro_btn";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "Xteink X4 Pro Left/Right button poller started "
                  "(GPIO%d/GPIO%d)", BTN_LEFT_PIN, BTN_RIGHT_PIN);
}

extern const board_ops_t board_ops = {
    .power_on = xteink_x4_pro_power_on,
    .before_sd = xteink_x4_pro_sd_power_on,
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    .touch_config = xteink_x4_pro_touch_config,
#endif
    .pre_sleep = pre_sleep_xteink_x4_pro_deinit,
    .buttons_init = xteink_x4_pro_btn_init,
    .wakeup_short_press = board_power_button_sleep,
};
