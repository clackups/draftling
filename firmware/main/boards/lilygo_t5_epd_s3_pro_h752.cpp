/*
 * LilyGO T5 E-Paper S3 Pro, original H752: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "battery.h"
#include "ble_keyboard.h"
#include "display.h"
#include "sd_card.h"
#include "touchscreen.h"
#include "boards/lilygo_t5_radios.h"

static const char *TAG = "Draftling";

static void pre_sleep_h752_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: LilyGO original H752 peripheral teardown");

    pre_sleep_autosave();

    /* H752 sleeps via esp_light_sleep_start() (GPIO48 is not an RTC
     * IO, see standby.cpp), which freezes the CPU while the BT
     * controller would otherwise keep scanning; stop BLE first so
     * the controller is quiescent when the clocks gate. */
    ble_keyboard_disable();
    touchscreen_sleep();

    t5_lora_sleep();
    t5_gps_sleep();

    battery_bq25896_prepare_sleep();
    (void)sd_card_deinit();

    display_deep_sleep_prepare();
    gpio_deep_sleep_hold_en();
}

/* ---- H752 hardware shortcut keys ----
 *
 * The side key (GPIO48, also the light-sleep wake source) doubles as
 * a Menu key during normal operation: a press injects F1 through the
 * same editor_ui_handle_key() path the BLE/USB keyboards use, so it
 * opens or closes the menu exactly like F1 on a keyboard. Polled at
 * 30 ms by an esp_timer with a two-sample debounce; the synthetic
 * event is injected as press+release in one go so the key-repeat
 * tracker never fires a second toggle while the button is held.
 *
 * A 2-second hold triggers "forget all keyboards" (clears every
 * stored BLE bond and starts a fresh scan). The short-press F1
 * action is only injected on release, after confirming the hold
 * was shorter than 2 s, so the two actions are mutually exclusive.
 *
 * The capacitive touch key below the panel (GT911 status bit 0x10,
 * surfaced by touchscreen_set_button_callback) acts as Back: it
 * injects Esc, which closes the menu / settings / prompts, and in
 * the editor returns to the file browser (auto-saving, see
 * editor_ui.cpp). */

static void h752_touch_button_cb(void)
{
    inject_key(KB_KEY_ESCAPE);
}

/* Poll period BTN_POLL_PERIOD_MS ms; BTN_LONG_PRESS_TICKS ticks = 2 s hold. */
#define H752_LONG_PRESS_TICKS BTN_LONG_PRESS_TICKS

static void h752_user_key_poll_cb(void *arg)
{
    (void)arg;
    static btn_state_t st;
    bool raw_down = gpio_get_level((gpio_num_t)WAKEUP_GPIO_NUM) == 0;
    switch (btn_update(&st, raw_down, 2, H752_LONG_PRESS_TICKS)) {
    case BTN_EV_LONG:
        ESP_LOGI(TAG, "H752 side key: 2 s long press -- "
                      "forgetting all keyboards (GPIO%d)", WAKEUP_GPIO_NUM);
        ble_keyboard_forget_all();
        break;
    case BTN_EV_SHORT:
        inject_key(KB_KEY_F1);     /* on release, short press only */
        break;
    default:
        break;
    }
}

static void h752_user_key_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = 1ULL << WAKEUP_GPIO_NUM;
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = h752_user_key_poll_cb;
    targs.name     = "h752_key";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "H752 side key poller started (GPIO%d, level now %d)",
             WAKEUP_GPIO_NUM, gpio_get_level((gpio_num_t)WAKEUP_GPIO_NUM));
}

#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
static void h752_touch_config(touchscreen_config_t *tcfg)
{
    (void)tcfg;
    /* Front touch key below the panel = Back (Esc). */
    touchscreen_set_button_callback(h752_touch_button_cb);
}
#endif

extern const board_ops_t board_ops = {
    .before_sd = t5_deselect_lora,
    .after_sd = t5_disable_radios_at_boot,
#if defined(CONFIG_DRAFTLING_TOUCHSCREEN)
    .touch_config = h752_touch_config,
#endif
    .pre_sleep = pre_sleep_h752_deinit,
    .buttons_init = h752_user_key_init,
    .own_wakeup_button = true,
};
