/*
 * VIEWE UEDX80480043E-WB-A / -WB-B: board code (hooks of board.h).
 */
#include <esp_log.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "lvgl_port.h"
#include "sd_card.h"
#include "touchscreen.h"

static const char *TAG = "Draftling";

static void pre_sleep_viewe_uedx80480043_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: VIEWE UEDX80480043E peripheral teardown");

    pre_sleep_autosave();
    /* GT911 to sleep; the RST pulse in touchscreen_init() wakes it on
     * the next boot. */
    touchscreen_sleep();
    (void)sd_card_deinit();

    /* Backlight off and the RGB panel stopped. Take the LVGL lock so no
     * flush is in progress. */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();
}

extern const board_ops_t board_ops = {
    .pre_sleep = pre_sleep_viewe_uedx80480043_deinit,
};
