/*
 * MicroJournal Rev.8: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <esp_sleep.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "lvgl_port.h"
#include "matrix_kbd.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

/* Panel lines display_deep_sleep_prepare() latches for deep sleep. The
 * latches survive the wake reset; the key-matrix columns are released
 * by matrix_kbd_init(). */
static const int s_rev8_held_pins[] = {
    RLCD_CS_PIN, RLCD_RST_PIN, RLCD_DC_PIN, RLCD_SCK_PIN, RLCD_MOSI_PIN,
};

static void rev8_release_held_pins(void)
{
    gpio_deep_sleep_hold_dis();
    for (int pin : s_rev8_held_pins) gpio_hold_dis((gpio_num_t)pin);
}

static void pre_sleep_rev8_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: MicroJournal Rev.8 teardown");

    pre_sleep_autosave();
    (void)sd_card_deinit();   /* unmounts the flash volume */

    /* Panel off and its control lines parked (display_rlcd.cpp). */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();

    /* Columns held low, EXT1 any-low wake on the rows (GPIO5-8,
     * 15-18, RTC IOs): any key wakes it. standby_enter_sleep() arms no
     * GPIO wake of its own here (DRAFTLING_WAKEUP_GPIO = -1). */
    uint64_t rows = matrix_kbd_prepare_sleep();
    gpio_deep_sleep_hold_en();   /* also the panel lines */
    if (rows) {
        esp_err_t err = esp_sleep_enable_ext1_wakeup_io(rows, ESP_EXT1_WAKEUP_ANY_LOW);
        if (err == ESP_OK) ESP_LOGI(TAG, "Any key wakes the device (EXT1)");
        else ESP_LOGW(TAG, "EXT1 key wake: %s", esp_err_to_name(err));
    }
}

extern const board_ops_t board_ops = {
    .before_display = rev8_release_held_pins,
    .pre_sleep = pre_sleep_rev8_deinit,
};
