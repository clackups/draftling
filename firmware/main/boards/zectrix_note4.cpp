/*
 * ZECTRIX NOTE4 Developer Kit (monochrome): board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_timer.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "ble_keyboard.h"
#include "display.h"
#include "editor_ui.h"
#include "lvgl_port.h"
#include "sd_card.h"
#if defined(CONFIG_DRAFTLING_HAS_USB_HOST)
#include "usb_kbd.h"
#endif

static const int note4_panel_pins[] = {
    EPD_MOSI_PIN, EPD_SCK_PIN, EPD_CS_PIN, EPD_DC_PIN, EPD_RST_PIN, EPD_BUSY_PIN,
};

static void note4_hold_output(int pin, int level)
{
    gpio_num_t gpio = (gpio_num_t)pin;
    ESP_ERROR_CHECK(gpio_hold_dis(gpio));
    ESP_ERROR_CHECK(gpio_set_level(gpio, level));
    ESP_ERROR_CHECK(gpio_hold_en(gpio));
}

/* Preload the output before enabling it and releasing any pad hold left
 * by sleep. In particular, avoid pulsing the battery latch low during a
 * software restart. */
static void note4_init_output(int pin, int level)
{
    gpio_config_t g = {};
    g.mode = GPIO_MODE_OUTPUT;
    g.pin_bit_mask = 1ULL << pin;
    ESP_ERROR_CHECK(gpio_set_level((gpio_num_t)pin, level));
    ESP_ERROR_CHECK(gpio_config(&g));
    note4_hold_output(pin, level);
}

/* Before display_init(): panel supply on, then the pads that the
 * pre-sleep hook left held are released. */
static void note4_panel_power_on(void)
{
    note4_hold_output(EPD_POWER_EN_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    for (int pin : note4_panel_pins) {
        ESP_ERROR_CHECK(gpio_hold_dis((gpio_num_t)pin));
    }
}

static void pre_sleep_note4_deinit(void)
{
    /* Timer-driven sleep runs outside LVGL. Keep the recursive lock
     * until the white frame is on the glass, so another UI update
     * cannot replace it just before the power cut. */
    bool locked = draftling_lvgl_port_lock(5000);
    pre_sleep_autosave();
    (void)sd_card_deinit();
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();

    /* Disconnect SPI and the control lines before removing panel power.
     * gpio_reset_pin() alone leaves a pull-up feeding the panel. */
    for (int pin : note4_panel_pins) {
        gpio_num_t gpio = (gpio_num_t)pin;
        ESP_ERROR_CHECK(gpio_reset_pin(gpio));
        ESP_ERROR_CHECK(gpio_pullup_dis(gpio));
        ESP_ERROR_CHECK(gpio_hold_en(gpio));
    }
    note4_hold_output(EPD_POWER_EN_PIN, 0);
    /* Battery power ends here. On USB the ESP32 stays powered and
     * standby arms EXT0 on Down / Power before entering deep sleep. */
    gpio_deep_sleep_hold_en();
    note4_hold_output(PWR_HOLD_PIN, 0);
}

static void note4_early_init(void)
{
    /* Keep VBAT on as soon as the user releases Down / Power. */
    gpio_deep_sleep_hold_dis();
    note4_init_output(PWR_HOLD_PIN, 1);
    note4_init_output(POWER_LED_PIN, 1);
    note4_init_output(AUDIO_PA_PIN, 0);
    note4_init_output(AUDIO_EN_PIN, 0);
    note4_init_output(NFC_EN_PIN, 0);
    note4_init_output(EPD_POWER_EN_PIN, 0);
}

static void note4_btn_poll_cb(void *arg)
{
    (void)arg;
    /* Start in the already-handled state. A key held during startup
     * must first be released, especially Power and BOOT / Confirm. */
    static constexpr btn_state_t held = { true, 0, 0, true };
    static btn_state_t up = held, down = held, ok = held;
    const btn_event_t up_ev = btn_update(&up, gpio_get_level((gpio_num_t)BTN_UP_PIN) == 0,
                                         2, BTN_LONG_PRESS_TICKS);
    const btn_event_t down_ev = btn_update(&down, gpio_get_level((gpio_num_t)BTN_DOWN_PIN) == 0,
                                           2, 3000 / BTN_POLL_PERIOD_MS);
    const btn_event_t ok_ev = btn_update(&ok, gpio_get_level((gpio_num_t)BTN_OK_PIN) == 0,
                                         2, BTN_LONG_PRESS_TICKS);

    if (down_ev == BTN_EV_LONG) editor_ui_request_sleep();
    if (ok_ev == BTN_EV_LONG) ble_keyboard_forget_all();

    /* Do not navigate behind the keyboard pairing prompt. */
#if defined(CONFIG_DRAFTLING_HAS_USB_HOST)
    if (!usb_kbd_is_connected()) return;
#else
    if (!ble_keyboard_is_connected()) return;
#endif
    if (up_ev == BTN_EV_SHORT) inject_key(KB_KEY_UP);
    if (up_ev == BTN_EV_LONG) inject_key(KB_KEY_ESCAPE);
    if (down_ev == BTN_EV_SHORT) inject_key(KB_KEY_DOWN);
    if (ok_ev == BTN_EV_SHORT) inject_key(KB_KEY_ENTER);
}

static void note4_btn_init(void)
{
    gpio_config_t g = {};
    g.mode = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << BTN_UP_PIN) | (1ULL << BTN_DOWN_PIN) | (1ULL << BTN_OK_PIN);
    g.pull_up_en = GPIO_PULLUP_ENABLE;
    ESP_ERROR_CHECK(gpio_config(&g));

    esp_timer_create_args_t args = {};
    args.callback = note4_btn_poll_cb;
    args.name = "note4_btn";
    esp_timer_handle_t timer = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
}

extern const board_ops_t board_ops = {
    .early_init = note4_early_init,
    .before_display = note4_panel_power_on,
    .pre_sleep = pre_sleep_note4_deinit,
    .buttons_init = note4_btn_init,
    .own_wakeup_button = true,
};
