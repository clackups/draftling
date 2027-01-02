/*
 * Draftek experiments #001 .. #006: board code (hooks of board.h).
 */
#include <esp_log.h>
#include <driver/gpio.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "lvgl_port.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

static void draftek_early_init(void)
{
    /* The pre-sleep hook armed the chip-wide digital-pad hold; on the
     * ESP32-S3 it survives the wake reset and would freeze the panel
     * pins. display_init() releases the hold of the pin it latched. */
    gpio_deep_sleep_hold_dis();
#if defined(CONFIG_DRAFTLING_MODEL_DRAFTEK_EXP004)
    /* The two panels' lines, latched by display_rlcd.cpp for deep
     * sleep. */
    {
        const int pins[] = { RLCD_CS_PIN, RLCD_CS2_PIN, RLCD_RST_PIN,
                             RLCD_DC_PIN, RLCD_SCK_PIN, RLCD_MOSI_PIN };
        for (int pin : pins) gpio_hold_dis((gpio_num_t)pin);
    }
#endif
}

static void pre_sleep_draftek_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Draftek experiment teardown");

    pre_sleep_autosave();
    (void)sd_card_deinit();
    /* Deep-sleep command, then the HAT's panel supply (experiment
     * #001: PWR, GPIO17) or the backlight (#003) off and held, or the
     * panel lines parked (#004, #006: display_deep_sleep_prepare()); the
     * chip-wide digital-pad hold keeps them and the RGB LED line low
     * through deep sleep. draftek_early_init() releases it. Under the
     * LVGL lock, so that no flush is on the SPI bus meanwhile. */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();
    gpio_deep_sleep_hold_en();
}

extern const board_ops_t board_ops = {
    .early_init = draftek_early_init,
    .pre_sleep = pre_sleep_draftek_deinit,
};
