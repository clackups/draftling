/*
 * LilyGO T5 4.7" E-Paper (ESP32-S3) and MicroJournal Rev.7: board code
 * (hooks of board.h).
 */
#include <esp_log.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

/* LilyGO T5 4.7" ESP32-S3: save, wipe the panel (pre_sleep_autosave),
 * then release the SD card and switch the panel supplies off through
 * the display's shift register before deep sleep. */
static void pre_sleep_t5_47_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: LilyGO T5 4.7\" peripheral teardown");
    pre_sleep_autosave();
    (void)sd_card_deinit();
    display_deep_sleep_prepare();
}

extern const board_ops_t board_ops = {
    .pre_sleep = pre_sleep_t5_47_deinit,
};
