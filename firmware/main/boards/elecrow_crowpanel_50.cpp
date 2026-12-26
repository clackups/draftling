/*
 * Elecrow CrowPanel ESP32 HMI 5.0": board code (hooks of board.h).
 */
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <driver/i2c_master.h>

#include "app_config.h"
#include "board.h"
#include "display.h"
#include "io_expander_pca9557.h"
#include "lvgl_port.h"
#include "sd_card.h"

static const char *TAG = "Draftling";

static void crowpanel_50_i2c_ready(i2c_master_bus_handle_t bus)
{
    /* Elecrow CrowPanel 5.0" v3.0: the GT911's RST and INT lines sit on
     * a PCA9557 that shares the touch I2C bus. Elecrow's touch_reset():
     * hold both low, release RST after 20 ms, wait 100 ms, then turn
     * INT back into an input -- INT low at the RST edge selects
     * address 0x5D. Older board revisions have no PCA9557; there the
     * touchscreen component probes both GT911 addresses. */
    if (pca9557_init((void *)bus, 0x18) == ESP_OK &&
        pca9557_is_present()) {
        pca9557_set_pin(PCA9557_TOUCH_RST_PIN, false);
        pca9557_set_pin(PCA9557_TOUCH_INT_PIN, false);
        vTaskDelay(pdMS_TO_TICKS(20));
        pca9557_set_pin(PCA9557_TOUCH_RST_PIN, true);
        vTaskDelay(pdMS_TO_TICKS(100));
        pca9557_release_pin(PCA9557_TOUCH_INT_PIN);
        ESP_LOGI(TAG, "GT911 reset through the PCA9557");
    }
}

static void pre_sleep_crowpanel_50_deinit(void)
{
    ESP_LOGI(TAG, "Pre-sleep: Elecrow CrowPanel 5.0in peripheral teardown");

    pre_sleep_autosave();
    (void)sd_card_deinit();

    /* Backlight off and the RGB panel stopped. Take the LVGL lock so no
     * flush is in progress. */
    bool locked = draftling_lvgl_port_lock(5000);
    display_deep_sleep_prepare();
    if (locked) draftling_lvgl_port_unlock();
}

extern const board_ops_t board_ops = {
    .i2c_ready = crowpanel_50_i2c_ready,
    .pre_sleep = pre_sleep_crowpanel_50_deinit,
};
