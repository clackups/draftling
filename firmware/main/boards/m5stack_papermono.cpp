/*
 * M5Stack PaperMono / PaperMono-Lite: board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <driver/gpio.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"
#include "battery.h"
#include "ble_keyboard.h"
#include "display.h"
#include "io_expander_m5ioe1.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

static void papermono_i2c_ready(i2c_master_bus_handle_t bus)
{
    /* M5Stack PaperMono: the M5PM1 power-management chip must be
     * awake (I2C idle sleep and watchdog off, rails on) before
     * anything else, then the M5IOE1 expander powers the e-paper
     * panel, the touch controller and the MicroSD card and pulses the
     * panel and touch reset lines -- the same order and timing as
     * M5GFX's board_M5PaperMono bring-up. The display backend and the
     * touchscreen component have no reset GPIO of their own here. */
    if (battery_init_m5pm1((void *)bus) != 0) {
        ESP_LOGE(TAG, "M5PM1 init failed");
    }
    if (m5ioe1_init((void *)bus) == ESP_OK) {
        /* Status LED and microphone off: earlier firmware may have
         * left them on, and the expander keeps its state. */
        m5ioe1_pwm_off();
        m5ioe1_set_pin(LED_G_IOE_PIN, false);
        m5ioe1_set_pin(LED_B_IOE_PIN, false);
        m5ioe1_set_pin(MIC_EN_IOE_PIN, false);
        m5ioe1_set_pin(EPD_EN_IOE_PIN, true);
        m5ioe1_set_pin(TOUCH_EN_IOE_PIN, true);
        m5ioe1_set_pin(SD_EN_IOE_PIN, true);
        m5ioe1_set_pin(EPD_RST_IOE_PIN, false);
        m5ioe1_set_pin(TOUCH_RST_IOE_PIN, false);
        vTaskDelay(pdMS_TO_TICKS(10));
        m5ioe1_set_pin(EPD_RST_IOE_PIN, true);
        m5ioe1_set_pin(TOUCH_RST_IOE_PIN, true);
        /* FT6336 needs ~300 ms after reset before it answers on I2C
         * (M5PaperMono-PowerDemo); touchscreen_init() runs much later
         * in boot, so only the panel's short settle is waited here. */
        vTaskDelay(pdMS_TO_TICKS(10));
    } else {
        ESP_LOGE(TAG, "M5IOE1 init failed -- display, touch and SD card "
                      "stay unpowered");
    }
}

static void pre_sleep_papermono_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: M5Stack PaperMono peripheral teardown");

    pre_sleep_autosave();
    (void)sd_card_deinit();
    display_deep_sleep_prepare();
    display_set_backlight(0);
    /* Front-light, red LED leg and Grove 5 V boost on the M5PM1. */
    battery_m5pm1_prepare_sleep();

    /* The M5IOE1 keeps its outputs through the ESP32's deep sleep:
     * switch off the status LED, the microphone, the MicroSD, touch
     * and e-paper supplies (the panel keeps its image unpowered) and
     * hold both reset lines low. */
    m5ioe1_pwm_off();
    m5ioe1_set_pin(LED_G_IOE_PIN, false);
    m5ioe1_set_pin(LED_B_IOE_PIN, false);
    m5ioe1_set_pin(MIC_EN_IOE_PIN, false);
    m5ioe1_set_pin(SD_EN_IOE_PIN, false);
    m5ioe1_set_pin(TOUCH_EN_IOE_PIN, false);
    m5ioe1_set_pin(TOUCH_RST_IOE_PIN, false);
    m5ioe1_set_pin(EPD_RST_IOE_PIN, false);
    m5ioe1_set_pin(EPD_EN_IOE_PIN, false);
    gpio_deep_sleep_hold_en();
}

/* ---- M5Stack PaperMono Button A / Button B ----
 *
 * Short presses scroll the editor: A = Page Up, B = Page Down,
 * injected on release. A press held for the 2 s long-press time
 * injects nothing, since those holds already mean something else:
 * A (the wake button) forgets all BLE keyboards through the generic
 * wakeup_btn_poll_cb(), and B enters deep sleep through
 * sleep_button_poll_cb() (CONFIG_DRAFTLING_SLEEP_BUTTON_GPIO). */

static void papermono_btn_poll_cb(void *arg)
{
    (void)arg;
    /* Page Up / Down on a short press; a 2 s hold is the wake / sleep
     * pollers' business, so it injects nothing here. */
    static const int kPins[2] = { BTN_A_PIN, BTN_B_PIN };
    static const uint8_t kKeys[2] = { KB_KEY_PAGEUP, KB_KEY_PAGEDOWN };
    static btn_state_t st[2];
    for (int i = 0; i < 2; i++) {
        bool raw_down = gpio_get_level((gpio_num_t)kPins[i]) == 0;
        if (btn_update(&st[i], raw_down, 2, BTN_LONG_PRESS_TICKS) == BTN_EV_SHORT)
            inject_key(kKeys[i]);
    }
}

static void papermono_btn_init(void)
{
    gpio_config_t g = {};
    g.intr_type    = GPIO_INTR_DISABLE;
    g.mode         = GPIO_MODE_INPUT;
    g.pin_bit_mask = (1ULL << BTN_A_PIN) | (1ULL << BTN_B_PIN);
    g.pull_up_en   = GPIO_PULLUP_ENABLE;
    g.pull_down_en = GPIO_PULLDOWN_DISABLE;
    gpio_config(&g);

    esp_timer_create_args_t targs = {};
    targs.callback = papermono_btn_poll_cb;
    targs.name     = "papermono_btn";
    esp_timer_handle_t t = NULL;
    ESP_ERROR_CHECK(esp_timer_create(&targs, &t));
    ESP_ERROR_CHECK(esp_timer_start_periodic(t, (uint64_t)BTN_POLL_PERIOD_MS * 1000));
    ESP_LOGI(TAG, "PaperMono button poller started (A=GPIO%d PgUp, B=GPIO%d PgDn)",
             BTN_A_PIN, BTN_B_PIN);
}

extern const board_ops_t board_ops = {
    .i2c_ready = papermono_i2c_ready,
    .pre_sleep = pre_sleep_papermono_deinit,
    .buttons_init = papermono_btn_init,
};
