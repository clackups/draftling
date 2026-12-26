/*
 * Xteink X4 Classic (X4 v2): board code (hooks of board.h).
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
#include "boards/xteink_x4_common.h"

static const char *TAG = "Draftling";

/* SD slot power-enable (GPIO6), active-low. It wants a power-cycle
 * before mounting: HIGH ~80 ms to drain the rail, then LOW and held
 * LOW while the card is mounted (FreeInk SDK SdmmcBlockDevice). */
static void xteink_x4_classic_sd_power_cycle(void)
{
    gpio_config_t sd_pwr = {};
    sd_pwr.intr_type    = GPIO_INTR_DISABLE;
    sd_pwr.mode         = GPIO_MODE_OUTPUT;
    sd_pwr.pin_bit_mask = (1ULL << SD_POWER_EN_PIN);
    gpio_config(&sd_pwr);
    gpio_set_level((gpio_num_t)SD_POWER_EN_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(80));
    gpio_set_level((gpio_num_t)SD_POWER_EN_PIN, 0);
}

static void pre_sleep_xteink_x4_classic_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Xteink X4 Classic peripheral teardown");

    /* Same as the X4 Pro teardown minus touchscreen_sleep() -- this
     * board has no touch controller. */
    pre_sleep_autosave();
    (void)sd_card_deinit();
    display_deep_sleep_prepare();
    gpio_deep_sleep_hold_en();
}

/* ---- Xteink X4 Classic buttons ----
 *
 * The X4 Classic has no touchscreen, so its eight buttons are the
 * only way to drive the editor until a BLE keyboard pairs -- the same
 * situation as the Elecrow CrowPanel 5.79", and handled the same way.
 *
 * Power (WAKEUP_GPIO_NUM, also the deep-sleep wake source) doubles as
 * F1 on a short press (open/close the Settings menu) and forgets every
 * stored BLE keyboard bond on a 2 s hold. The remaining six keys are
 * injected on release as Up / Down (side keys) and Left / Right /
 * Enter / Esc (bottom keys), giving full menu + editor navigation.
 *
 * Debounce: 5 consecutive BTN_POLL_PERIOD_MS samples, matching the
 * CrowPanel -- an e-paper partial refresh's boost-converter transient
 * can dip a weakly-pulled button line enough to read as a brief press,
 * and a refresh follows every keystroke. */
#define XTEINK_X4C_DEBOUNCE_SAMPLES 5
#define XTEINK_X4C_LONG_PRESS_TICKS BTN_LONG_PRESS_TICKS

static void xteink_x4_classic_power_key_poll_cb(void *arg)
{
    (void)arg;
    static btn_state_t st;
    bool raw_down = gpio_get_level((gpio_num_t)WAKEUP_GPIO_NUM) == 0;
    switch (btn_update(&st, raw_down, XTEINK_X4C_DEBOUNCE_SAMPLES,
                       XTEINK_X4C_LONG_PRESS_TICKS)) {
    case BTN_EV_LONG:
        ESP_LOGI(TAG, "X4 Classic Power button: 2 s long press -- "
                      "forgetting all keyboards (GPIO%d)", WAKEUP_GPIO_NUM);
        ble_keyboard_forget_all();
        break;
    case BTN_EV_SHORT:
        inject_key(KB_KEY_F1);
        break;
    default:
        break;
    }
}

static void xteink_x4_classic_nav_poll_cb(void *arg)
{
    (void)arg;
    static const btn_key_t kButtons[] = {
        { BTN_LEFT_PIN,         KB_KEY_UP },
        { BTN_RIGHT_PIN,        KB_KEY_DOWN },
        { BTN_BOTTOM_LEFT_PIN,  KB_KEY_LEFT },
        { BTN_BOTTOM_RIGHT_PIN, KB_KEY_RIGHT },
        { BTN_CONFIRM_PIN,      KB_KEY_ENTER },
        { BTN_BACK_PIN,         KB_KEY_ESCAPE },
    };
    static btn_state_t st[6];
    btn_keys_poll(kButtons, st, 6, XTEINK_X4C_DEBOUNCE_SAMPLES);
}

static void xteink_x4_classic_btn_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << WAKEUP_GPIO_NUM) |
                     (1ULL << BTN_LEFT_PIN) | (1ULL << BTN_RIGHT_PIN) |
                     (1ULL << BTN_BOTTOM_LEFT_PIN) | (1ULL << BTN_BOTTOM_RIGHT_PIN) |
                     (1ULL << BTN_CONFIRM_PIN) | (1ULL << BTN_BACK_PIN);
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t pargs = {};
    pargs.callback = xteink_x4_classic_power_key_poll_cb;
    pargs.name     = "x4c_power";
    esp_timer_handle_t pt = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&pargs, &pt));
    ESP_ERROR_CHECK(esp_timer_start_periodic(pt, (uint64_t)BTN_POLL_PERIOD_MS * 1000));

    esp_timer_create_args_t nargs = {};
    nargs.callback = xteink_x4_classic_nav_poll_cb;
    nargs.name     = "x4c_nav";
    esp_timer_handle_t nt = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&nargs, &nt));
    ESP_ERROR_CHECK(esp_timer_start_periodic(nt, (uint64_t)BTN_POLL_PERIOD_MS * 1000));

    ESP_LOGI(TAG, "Xteink X4 Classic button pollers started "
                  "(Power=GPIO%d; Up=GPIO%d Down=GPIO%d Left=GPIO%d "
                  "Right=GPIO%d Enter=GPIO%d Esc=GPIO%d)",
             WAKEUP_GPIO_NUM, BTN_LEFT_PIN, BTN_RIGHT_PIN,
             BTN_BOTTOM_LEFT_PIN, BTN_BOTTOM_RIGHT_PIN,
             BTN_CONFIRM_PIN, BTN_BACK_PIN);
}

extern const board_ops_t board_ops = {
    .power_on = xteink_x4_rail_on,
    .before_sd = xteink_x4_classic_sd_power_cycle,
    .pre_sleep = pre_sleep_xteink_x4_classic_deinit,
    .buttons_init = xteink_x4_classic_btn_init,
    .own_wakeup_button = true,
};
