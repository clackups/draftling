/*
 * Elecrow CrowPanel ESP32-S3 5.79" E-Paper HMI: board code (hooks of
 * board.h).
 */
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "ble_keyboard.h"
#include "display.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

static void crowpanel_579_sd_power_on(void)
{
    /* SD slot power-enable, active HIGH (IO42_TF_3.3_CTL on the
     * vendor schematic). Drive it before mounting -- see the vendor's
     * 5.79_TF Arduino example (digitalWrite(42, HIGH)). Release any
     * hold left by pre_sleep_crowpanel_579_deinit() first -- on
     * ESP32-S3 a gpio_deep_sleep_hold_en() latch survives the wake
     * reset and keeps the pad clamped low until software releases it
     * (same pattern as the EPD panel power pin in
     * display_ssd1683.cpp's display_init()). */
    {
        gpio_hold_dis((gpio_num_t)SD_POWER_EN_PIN);
        gpio_config_t sd_pwr = {};
        sd_pwr.intr_type    = GPIO_INTR_DISABLE;
        sd_pwr.mode         = GPIO_MODE_OUTPUT;
        sd_pwr.pin_bit_mask = (1ULL << SD_POWER_EN_PIN);
        gpio_config(&sd_pwr);
        gpio_set_level((gpio_num_t)SD_POWER_EN_PIN, 1);
    }
}

static void pre_sleep_crowpanel_579_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Elecrow CrowPanel 5.79in peripheral teardown");

    pre_sleep_autosave();
    (void)sd_card_deinit();

    /* Cut the SD card's 3.3 V rail (IO42_TF_3.3_CTL) and latch it
     * through deep sleep. Unlike the EPD panel rail (see
     * display_deep_sleep_prepare() in display_ssd1683.cpp, which is
     * deliberately left alone), there is no bistable image to
     * preserve here -- the card was already cleanly unmounted above,
     * so cutting its rail is safe and saves power. */
    gpio_set_level((gpio_num_t)SD_POWER_EN_PIN, 0);
    gpio_hold_en((gpio_num_t)SD_POWER_EN_PIN);
    gpio_deep_sleep_hold_en();

    display_deep_sleep_prepare();
}

/* ---- CrowPanel 5.79in Menu button + Back button/dial switch ----
 *
 * This board has no touchscreen, so the four buttons below are the
 * only way to drive the editor without a keyboard connected.
 *
 * The Menu button (GPIO2, also the deep-sleep wake source) doubles
 * as an F1 key during normal operation, mirroring the LilyGO T5 Pro
 * H752 side-key convention: a short press injects F1 (open/
 * close the Settings menu), a 2 s hold clears every stored BLE
 * keyboard bond and starts a fresh scan. The synthetic event is
 * injected as press+release in one go so the key-repeat tracker
 * never fires a second toggle while the button is held.
 *
 * The Back button and the 3-way dial switch (Up/Down/OK -- a
 * rocker-style navigation switch on this board, not a rotary
 * encoder) round out full menu navigation once it is open: Back
 * injects Esc (closes the menu / settings / prompts, and in the
 * editor returns to the file browser), the dial's Up/Down positions
 * inject the arrow keys, and pressing the dial (OK) injects Enter.
 * All four are polled at 30 ms and injected on release.
 *
 * Debounce: field testing showed the H752-style two-sample (60 ms)
 * debounce used elsewhere in this file is too short here -- a
 * partial EPD refresh's current draw (the panel's high-voltage boost
 * converter switching) can dip the logic rail enough to read as a
 * brief button press on these lines, which only have the ESP32-S3's
 * weak internal pull-up (~45 kohm) holding them idle. Because a
 * refresh follows every keystroke, this shows up as spurious cursor
 * movement or, worse, an accidental trip into the Settings menu's
 * Keyboard Layout entry while typing. CROWPANEL_DEBOUNCE_SAMPLES
 * requires 5 consecutive 30 ms samples (150 ms) of the new level
 * before accepting it -- comfortably longer than the vendor's own
 * factory-firmware debounce (100 ms, see the 5.79_key Arduino
 * example) and any single boost-converter transient, while still
 * well under normal human button-press duration. */
#define CROWPANEL_DEBOUNCE_SAMPLES 5

/* Poll period BTN_POLL_PERIOD_MS ms; BTN_LONG_PRESS_TICKS ticks = 2 s hold. */
#define CROWPANEL_MENU_LONG_PRESS_TICKS BTN_LONG_PRESS_TICKS

static void crowpanel_menu_key_poll_cb(void *arg)
{
    (void)arg;
    static btn_state_t st;
    bool raw_down = gpio_get_level((gpio_num_t)WAKEUP_GPIO_NUM) == 0;
    switch (btn_update(&st, raw_down, CROWPANEL_DEBOUNCE_SAMPLES,
                       CROWPANEL_MENU_LONG_PRESS_TICKS)) {
    case BTN_EV_LONG:
        ESP_LOGI(TAG, "CrowPanel Menu button: 2 s long press -- "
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

static void crowpanel_menu_key_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = 1ULL << WAKEUP_GPIO_NUM;
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = crowpanel_menu_key_poll_cb;
    targs.name     = "crowpanel_menu";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "CrowPanel Menu button poller started (GPIO%d)", WAKEUP_GPIO_NUM);
}

static void crowpanel_nav_poll_cb(void *arg)
{
    (void)arg;
    static const btn_key_t kButtons[] = {
        { BTN_BACK_PIN,      KB_KEY_ESCAPE },
        { BTN_DIAL_UP_PIN,   KB_KEY_UP },
        { BTN_DIAL_DOWN_PIN, KB_KEY_DOWN },
        { BTN_DIAL_OK_PIN,   KB_KEY_ENTER },
    };
    static btn_state_t st[4];
    btn_keys_poll(kButtons, st, 4, CROWPANEL_DEBOUNCE_SAMPLES);
}

static void crowpanel_nav_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << BTN_BACK_PIN) | (1ULL << BTN_DIAL_UP_PIN) |
                      (1ULL << BTN_DIAL_DOWN_PIN) | (1ULL << BTN_DIAL_OK_PIN);
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = crowpanel_nav_poll_cb;
    targs.name     = "crowpanel_nav";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "CrowPanel Back/dial-switch poller started "
                  "(Back=GPIO%d, Up=GPIO%d, Down=GPIO%d, OK=GPIO%d)",
             BTN_BACK_PIN, BTN_DIAL_UP_PIN, BTN_DIAL_DOWN_PIN, BTN_DIAL_OK_PIN);
}

static void crowpanel_579_btn_init(void)
{
    crowpanel_menu_key_init();
    crowpanel_nav_init();
}

extern const board_ops_t board_ops = {
    .before_sd = crowpanel_579_sd_power_on,
    .pre_sleep = pre_sleep_crowpanel_579_deinit,
    .buttons_init = crowpanel_579_btn_init,
    .own_wakeup_button = true,
};
