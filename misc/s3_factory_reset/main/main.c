/*
 * Draftling factory reset for ESP32-S3 boards.
 *
 * Every Draftling setting -- the editor's settings, keyboard layouts,
 * display options, WiFi networks saved on the device, Bluetooth
 * keyboard bonds, the web file server password -- lives in the NVS
 * partition at 0x9000. This image erases it (the whole 0x9000 .. 0xEFFF
 * range, see ../partitions.csv), reads it back to check that it is
 * blank, and then repeats the result on the serial console. Documents
 * on the MicroSD card or in a "storage" partition are not touched.
 *
 * Flash Draftling again afterwards: it starts as on a new device.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include <esp_log.h>
#include <esp_partition.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static const char *TAG = "factory_reset";

/* Erase the partition and check every byte reads back as 0xFF. */
static bool erase_and_verify(const esp_partition_t *p)
{
    esp_err_t err = esp_partition_erase_range(p, 0, p->size);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "erase failed: %s", esp_err_to_name(err));
        return false;
    }
    static uint8_t buf[4096];
    for (size_t off = 0; off < p->size; off += sizeof(buf)) {
        size_t n = p->size - off < sizeof(buf) ? p->size - off : sizeof(buf);
        err = esp_partition_read(p, off, buf, n);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "read back failed at 0x%x: %s",
                     (unsigned)(p->address + off), esp_err_to_name(err));
            return false;
        }
        for (size_t i = 0; i < n; i++) {
            if (buf[i] != 0xFF) {
                ESP_LOGE(TAG, "not blank at 0x%x", (unsigned)(p->address + off + i));
                return false;
            }
        }
    }
    return true;
}

void app_main(void)
{
    const esp_partition_t *nvs = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs");
    bool ok = false;
    if (!nvs) {
        ESP_LOGE(TAG, "no \"nvs\" partition in the partition table");
    } else {
        ESP_LOGI(TAG, "erasing the Draftling settings: 0x%x .. 0x%x",
                 (unsigned)nvs->address, (unsigned)(nvs->address + nvs->size - 1));
        ok = erase_and_verify(nvs);
    }

    /* Repeat the result, so a serial monitor opened later sees it too. */
    for (;;) {
        if (ok) {
            ESP_LOGI(TAG, "Done: all Draftling settings are erased. "
                          "Flash Draftling again.");
        } else {
            ESP_LOGE(TAG, "Failed: the settings may not be erased. "
                          "Erase the flash with esptool instead (see README.md).");
        }
        vTaskDelay(pdMS_TO_TICKS(5000));
    }
}
