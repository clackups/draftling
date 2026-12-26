/*
 * Guition JC4827W543C: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "lvgl_port.h"
#include "sd_card.h"
#include "touchscreen.h"

static const char *TAG = "Draftling";

/* The NS4168 speaker amplifier is unused and its enable is not wired
 * to a GPIO. Drive its I2S lines LOW so it sees no clock and no
 * floating inputs. Called at boot (which also releases the holds set
 * by the pre-sleep hook) and before deep sleep with hold = true. */
static void jc4827w543c_quiet_speaker(bool hold = false)
{
    const int pins[] = { SPK_I2S_LRCLK_PIN, SPK_I2S_BCLK_PIN, SPK_I2S_DIN_PIN };
    for (int pin : pins) {
        gpio_hold_dis((gpio_num_t)pin);
        gpio_reset_pin((gpio_num_t)pin);
        gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
        gpio_set_level((gpio_num_t)pin, 0);
        if (hold) gpio_hold_en((gpio_num_t)pin);
    }
}

static void pre_sleep_jc4827w543c_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Guition JC4827W543C peripheral teardown");

    pre_sleep_autosave();
    /* GT911 to sleep; the RST pulse in touchscreen_init() wakes it on
     * the next boot. */
    touchscreen_sleep();
    /* The SD card stays powered in deep sleep: release it so it drops
     * to its idle state. */
    (void)sd_card_deinit();
    jc4827w543c_quiet_speaker(true);

    /* Backlight off (held LOW) and the NV3041A in SLPIN. Take the
     * LVGL lock so no flush is in progress. */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();
}

static void jc4827w543c_before_display(void)
{
    jc4827w543c_quiet_speaker();
}

extern const board_ops_t board_ops = {
    .before_display = jc4827w543c_before_display,
    .pre_sleep = pre_sleep_jc4827w543c_deinit,
};
