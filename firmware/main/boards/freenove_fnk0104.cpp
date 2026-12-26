/*
 * Freenove FNK0104A / B / S / N: board code common to the four boards
 * (hooks of board.h).
 */
#include <esp_log.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "lvgl_port.h"
#include "sd_card.h"
#include "touchscreen.h"

static const char *TAG = "Draftling";

static void pre_sleep_freenove_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Freenove FNK0104 peripheral teardown");

    pre_sleep_autosave();
    /* FT6336U (FNK0104B/S) to hibernate; no-op without a touch
     * controller (FNK0104A) or one with no sleep command (the
     * ST77922's, FNK0104N). */
    touchscreen_sleep();
    /* Every chip on these boards stays powered in deep sleep, the SD
     * card included: release it so it drops to its idle state. */
    (void)sd_card_deinit();

    /* Backlight off and the LCD controller in SLPIN. Take the LVGL
     * lock so no flush is in progress. (standby calls this again
     * afterwards; that second call is harmless.) */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();
}

extern const board_ops_t board_ops = {
    .pre_sleep = pre_sleep_freenove_deinit,
};
