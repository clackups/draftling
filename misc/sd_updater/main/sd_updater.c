/*
 * Draftling SD card updater -- see ../README.md.
 *
 * Runs from its own slot when Draftling has staged an update on the
 * SD card (components/fw_update in the Draftling firmware): the stage
 * file FW_UPDATE_STAGE_FILE holds one line, "<kind> <path>":
 *
 *   app   <path>  a Draftling image: written into ota_0, then started.
 *   stock <path>  the maker's firmware: written into the maker's app
 *                 slot, then the maker's partition table and otadata;
 *                 Draftling is gone afterwards.
 *
 * Every image is checked in full (header, chip, size, SHA-256) before
 * anything is erased. Until an install has finished, the bootloader
 * keeps starting this app (Draftling pointed otadata here), so a power
 * cut means the install starts again. Results for Draftling go into
 * NVS namespace "fwupdate": "fail" (why it did not install); Draftling
 * wrote "prev" / "new" itself. Without a stage file it starts ota_0.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "driver/sdspi_host.h"
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_flash.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_sleep.h"
#include "esp_system.h"
#include "esp_vfs_fat.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "psa/crypto.h"
#include "sdkconfig.h"
#include "sdmmc_cmd.h"

#if defined(CONFIG_SDUP_BOARD_ZEROWRITER_INK)
#include "boards/zerowriter_ink.h"
#else
#error "No board selected (sdkconfig.defaults.<board>)"
#endif

static const char *TAG = "sd_updater";

/* Keep in step with components/fw_update/include/fw_update.h. */
#define MOUNT_POINT "/sdcard"
#define STAGE_FILE  MOUNT_POINT "/.fwupdate/stage"
#define NVS_NS      "fwupdate"
#define NVS_FAIL    "fail"
#define NVS_PREV    "prev"
#define NVS_NEW     "new"
#define NVS_TRIES   "tries"
#define MAX_TRIES   3

#define CHUNK 4096
static uint8_t s_buf[CHUNK];

extern const uint8_t stock_partitions_bin_start[] asm("_binary_stock_partitions_bin_start");
extern const uint8_t stock_partitions_bin_end[]   asm("_binary_stock_partitions_bin_end");

/* ---- NVS ---- */

static void nvs_note_fail(const char *why)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, NVS_FAIL, why);
    nvs_erase_key(h, NVS_NEW);
    nvs_erase_key(h, NVS_PREV);
    nvs_erase_key(h, NVS_TRIES);
    nvs_commit(h);
    nvs_close(h);
}

/* Counts the attempts at one staged install; false past MAX_TRIES. */
static bool nvs_next_try(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return true;
    uint8_t n = 0;
    nvs_get_u8(h, NVS_TRIES, &n);
    bool ok = n < MAX_TRIES;
    nvs_set_u8(h, NVS_TRIES, (uint8_t)(n + 1));
    nvs_commit(h);
    nvs_close(h);
    return ok;
}

static void nvs_clear_tries(void)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_key(h, NVS_TRIES);
    nvs_commit(h);
    nvs_close(h);
}

/* ---- Leaving ---- */

/* Start Draftling (ota_0); when it cannot start there is nothing to
 * run, so sleep until the device is reset. */
static void start_draftling(void)
{
    const esp_partition_t *app =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    if (app && esp_ota_set_boot_partition(app) == ESP_OK) {
        ESP_LOGI(TAG, "Starting %s", app->label);
        esp_restart();
    }
    ESP_LOGE(TAG, "No firmware to start: flash Draftling again (flasher.draftling.art)");
    esp_deep_sleep_start();
}

/* ---- SD card ---- */

static bool mount_card(void)
{
    sdup_board_sd_power_on();
    spi_bus_config_t bus = {
        .mosi_io_num = SDUP_SD_MOSI,
        .miso_io_num = SDUP_SD_MISO,
        .sclk_io_num = SDUP_SD_SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = CHUNK,
    };
    if (spi_bus_initialize(SDUP_SD_HOST, &bus, SDSPI_DEFAULT_DMA) != ESP_OK) return false;
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SDUP_SD_HOST;
    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs = SDUP_SD_CS;
    slot.host_id = SDUP_SD_HOST;
    esp_vfs_fat_sdmmc_mount_config_t mc = {
        .format_if_mount_failed = false,
        .max_files = 4,
        .allocation_unit_size = 16 * 1024,
    };
    sdmmc_card_t *card = NULL;
    for (int i = 0; i < 3; i++) {
        if (esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot, &mc, &card) == ESP_OK)
            return true;
        vTaskDelay(pdMS_TO_TICKS(300));
    }
    return false;
}

/* ---- Images ---- */

typedef struct {
    esp_image_header_t         hdr;
    esp_image_segment_header_t seg;
    esp_app_desc_t             app;
} __attribute__((packed)) image_head_t;

/* Check the image in f (size bytes): an application for this chip,
 * at most max bytes, with an intact SHA-256. NULL when good. */
static const char *check_image(FILE *f, size_t size, size_t max)
{
    image_head_t head;
    if (size < sizeof(head) + 32 || fread(&head, 1, sizeof(head), f) != sizeof(head))
        return "not a firmware image";
    if (head.hdr.magic != ESP_IMAGE_HEADER_MAGIC ||
        head.app.magic_word != ESP_APP_DESC_MAGIC_WORD)
        return "not a firmware image";
    if (head.hdr.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) return "the image is for another chip";
    if (size > max) return "the image is too large";
    if (head.hdr.hash_appended != 1) return "the image has no checksum";

    psa_hash_operation_t op = psa_hash_operation_init();
    if (psa_hash_setup(&op, PSA_ALG_SHA_256) != PSA_SUCCESS) return "no SHA-256";
    fseek(f, 0, SEEK_SET);
    size_t left = size - 32;
    while (left) {
        size_t n = left < CHUNK ? left : CHUNK;
        if (fread(s_buf, 1, n, f) != n) { psa_hash_abort(&op); return "read error on the SD card"; }
        psa_hash_update(&op, s_buf, n);
        left -= n;
    }
    uint8_t want[32], got[32];
    size_t gl = 0;
    if (fread(want, 1, 32, f) != 32) { psa_hash_abort(&op); return "read error on the SD card"; }
    if (psa_hash_finish(&op, got, sizeof(got), &gl) != PSA_SUCCESS || gl != 32 ||
        memcmp(want, got, 32) != 0)
        return "the image is damaged";
    fseek(f, 0, SEEK_SET);
    return NULL;
}

static size_t file_size(FILE *f)
{
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    return n > 0 ? (size_t)n : 0;
}

/* The staged file is done: one of Draftling's own scratch files is
 * deleted, a file the user copied is renamed <name>.done. */
static void retire(const char *path)
{
    if (strncmp(path, MOUNT_POINT "/.fwupdate/", strlen(MOUNT_POINT "/.fwupdate/")) == 0) {
        remove(path);
        return;
    }
    char done[300];
    snprintf(done, sizeof(done), "%s.done", path);
    remove(done);
    rename(path, done);
}

/* ---- Draftling ---- */

static void install_app(const char *path)
{
    const esp_partition_t *app =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    FILE *f = fopen(path, "rb");
    if (!app || !f) {
        if (f) fclose(f);
        remove(STAGE_FILE);
        nvs_note_fail(app ? "the update file is missing" : "no firmware slot");
        start_draftling();
    }
    size_t size = file_size(f);
    const char *bad = check_image(f, size, app->size);
    if (bad) {
        fclose(f);
        remove(STAGE_FILE);
        nvs_note_fail(bad);
        start_draftling();
    }

    ESP_LOGI(TAG, "Installing %s (%u bytes) into %s", path, (unsigned)size, app->label);
    esp_ota_handle_t h = 0;
    esp_err_t err = esp_ota_begin(app, OTA_WITH_SEQUENTIAL_WRITES, &h);
    size_t done = 0;
    while (err == ESP_OK && done < size) {
        size_t n = size - done < CHUNK ? size - done : CHUNK;
        if (fread(s_buf, 1, n, f) != n) { err = ESP_FAIL; break; }
        err = esp_ota_write(h, s_buf, n);
        done += n;
    }
    fclose(f);
    if (err == ESP_OK) err = esp_ota_end(h);
    else if (h) esp_ota_abort(h);
    if (err == ESP_OK) err = esp_ota_set_boot_partition(app);
    if (err != ESP_OK) {
        /* Draftling's slot is no longer whole: try again from the
         * start (a restart comes back here). */
        ESP_LOGE(TAG, "Install failed: %s", esp_err_to_name(err));
        esp_restart();
    }
    retire(path);
    remove(STAGE_FILE);
    nvs_clear_tries();
    ESP_LOGI(TAG, "Installed; starting Draftling");
    esp_restart();
}

/* ---- The maker's firmware ---- */

static esp_err_t flash_erase(uint32_t off, uint32_t size)
{
    size = (size + 0xfff) & ~0xfffu;
    return esp_flash_erase_region(NULL, off, size);
}

static esp_err_t flash_write_file(FILE *f, size_t size, uint32_t off)
{
    esp_err_t err = flash_erase(off, (uint32_t)size);
    size_t done = 0;
    while (err == ESP_OK && done < size) {
        size_t n = size - done < CHUNK ? size - done : CHUNK;
        if (fread(s_buf, 1, n, f) != n) return ESP_FAIL;
        err = esp_flash_write(NULL, s_buf, off + done, n);
        done += n;
    }
    if (err != ESP_OK) return err;
    /* Read back and compare with the file. */
    fseek(f, 0, SEEK_SET);
    static uint8_t back[CHUNK];
    for (done = 0; done < size;) {
        size_t n = size - done < CHUNK ? size - done : CHUNK;
        if (fread(s_buf, 1, n, f) != n) return ESP_FAIL;
        err = esp_flash_read(NULL, back, off + done, n);
        if (err != ESP_OK) return err;
        if (memcmp(s_buf, back, n) != 0) return ESP_ERR_INVALID_CRC;
        done += n;
    }
    return ESP_OK;
}

static void install_stock(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        remove(STAGE_FILE);
        nvs_note_fail("the original firmware file is missing");
        start_draftling();
    }
    size_t size = file_size(f);
    const char *bad = check_image(f, size, SDUP_STOCK_APP_SIZE);
    if (bad) {
        fclose(f);
        remove(STAGE_FILE);
        nvs_note_fail(bad);
        start_draftling();
    }
    /* From here on Draftling is overwritten. Until the partition table
     * is replaced (the last step), the bootloader still finds this app
     * and starts it again after a power cut. */
    ESP_LOGI(TAG, "Installing the original firmware (%u bytes)", (unsigned)size);
    nvs_flash_deinit();
    esp_err_t err = flash_write_file(f, size, SDUP_STOCK_APP_OFFSET);
    fclose(f);
    for (size_t i = 0; err == ESP_OK && i < sizeof(SDUP_STOCK_ERASE) / sizeof(SDUP_STOCK_ERASE[0]); i++)
        err = flash_erase(SDUP_STOCK_ERASE[i].off, SDUP_STOCK_ERASE[i].size);
    if (err == ESP_OK) {
        esp_ota_select_entry_t e;
        memset(&e, 0xff, sizeof(e));
        e.ota_seq = SDUP_STOCK_OTA_SEQ;
        e.ota_state = ESP_OTA_IMG_UNDEFINED;
        e.crc = esp_rom_crc32_le(UINT32_MAX, (const uint8_t *)&e.ota_seq, 4);
        err = esp_flash_write(NULL, &e, SDUP_STOCK_OTADATA, sizeof(e));
    }
    if (err == ESP_OK) {
        size_t n = (size_t)(stock_partitions_bin_end - stock_partitions_bin_start);
        err = flash_erase(ESP_PARTITION_TABLE_OFFSET, 0x1000);
        if (err == ESP_OK)
            err = esp_flash_write(NULL, stock_partitions_bin_start,
                                  ESP_PARTITION_TABLE_OFFSET, n);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Install failed: %s; trying again", esp_err_to_name(err));
        esp_restart();
    }
    remove(path);
    remove(STAGE_FILE);
    ESP_LOGI(TAG, "The original firmware is installed; starting it");
    esp_restart();
}

void app_main(void)
{
    ESP_LOGI(TAG, "Draftling SD card updater %s (%s)",
             esp_app_get_description()->version, SDUP_BOARD_NAME);
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    psa_crypto_init();

    if (!mount_card()) {
        ESP_LOGW(TAG, "No SD card");
        start_draftling();
    }
    FILE *s = fopen(STAGE_FILE, "r");
    if (!s) start_draftling();
    char line[300] = "";
    if (!fgets(line, sizeof(line), s)) line[0] = '\0';
    fclose(s);
    line[strcspn(line, "\r\n")] = '\0';
    char *sp = strchr(line, ' ');
    if (!sp) {
        remove(STAGE_FILE);
        start_draftling();
    }
    *sp = '\0';
    const char *path = sp + 1;

    if (!nvs_next_try()) {
        remove(STAGE_FILE);
        nvs_note_fail("the update did not install after several attempts");
        start_draftling();
    }
    if (strcmp(line, "app") == 0) install_app(path);
    else if (strcmp(line, "stock") == 0) install_stock(path);
    remove(STAGE_FILE);
    nvs_note_fail("unknown kind of update");
    start_draftling();
}
