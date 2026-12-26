/*
 * MicroJournal Rev.6: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <esp_sleep.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "lvgl_port.h"
#include "matrix_kbd.h"

static const char *TAG = "Draftling";

static void rev6_before_display(void)
{
    /* The pre-sleep hook's gpio_deep_sleep_hold_en()
     * (matrix_kbd_prepare_sleep()) holds every digital pad, and the
     * hold survives the wake reset: release it before display_init(),
     * or the panel and SD card lines stay frozen and the screen stays
     * dark after a wake (matrix_kbd_init() releases it too, but only
     * after the display is set up). */
    gpio_deep_sleep_hold_dis();
}

/* MicroJournal Rev.6: no wake button, so any key wakes the device. The
 * keyboard driver holds every column low through deep sleep, and a
 * pressed key pulls its row (GPIO15-18, RTC IOs) low: EXT1, any-low.
 * standby_enter_sleep() arms no GPIO wake of its own on this board
 * (DRAFTLING_WAKEUP_GPIO = -1), so this setting stays. */
static void pre_sleep_microjournal_rev6_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: MicroJournal Rev.6");
    pre_sleep_autosave();

    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();

    uint64_t rows = matrix_kbd_prepare_sleep();
    if (rows) {
        esp_err_t err = esp_sleep_enable_ext1_wakeup_io(rows, ESP_EXT1_WAKEUP_ANY_LOW);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Any key wakes the device (EXT1)");
        } else {
            ESP_LOGW(TAG, "EXT1 key wake: %s", esp_err_to_name(err));
        }
    }
}

extern const board_ops_t board_ops = {
    .before_display = rev6_before_display,
    .pre_sleep = pre_sleep_microjournal_rev6_deinit,
};
