/*
 * Seeed Studio reTerminal E1001: board code (hooks of board.h).
 */
#include <esp_log.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

static void pre_sleep_seeed_reterminal_e1001_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Seeed reTerminal E1001 peripheral teardown");

    pre_sleep_autosave();
    (void)sd_card_deinit();
    display_deep_sleep_prepare();
}

extern const board_ops_t board_ops = {
    .pre_sleep = pre_sleep_seeed_reterminal_e1001_deinit,
};
