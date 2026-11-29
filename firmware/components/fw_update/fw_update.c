/*
 * Firmware update from a file on the SD card -- see fw_update.h.
 */
#include "fw_update.h"

#include <dirent.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "nvs.h"
#include "sdkconfig.h"

static const char *TAG = "fw_update";

#ifndef DRAFTLING_BOARD_ID
#define DRAFTLING_BOARD_ID "unknown"
#endif

/* ---- Draftling app description ----
 *
 * Placed right after ESP-IDF's esp_app_desc_t at the start of the
 * first image segment, so it sits at a fixed offset in every image
 * file: header, first segment header, esp_app_desc_t. Only add fields
 * at the end; raise format when an old updater must refuse a new
 * image. */
#define DRAFTLING_DESC_MAGIC  0x54465244u   /* "DRFT" */
#define DRAFTLING_DESC_FORMAT 1u

typedef struct {
    uint32_t magic;
    uint32_t format;
    char     board[32];     /* DRAFTLING_BOARD_ID */
    char     pack[16];      /* CONFIG_DRAFTLING_LANG_PACK_NAME */
    uint32_t reserved[8];
} draftling_desc_t;

const __attribute__((section(".rodata_custom_desc"))) draftling_desc_t draftling_custom_desc = {
    .magic  = DRAFTLING_DESC_MAGIC,
    .format = DRAFTLING_DESC_FORMAT,
    .board  = DRAFTLING_BOARD_ID,
    .pack   = CONFIG_DRAFTLING_LANG_PACK_NAME,
};

#define DESC_OFFSET (sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t))

/* NVS: the version an update replaced and the one it installed, read
 * once on the next boot. */
#define NVS_NS   "fwupdate"
#define NVS_PREV "prev"
#define NVS_NEW  "new"

const char *fw_update_board_id(void) { return draftling_custom_desc.board; }
const char *fw_update_lang_pack(void) { return draftling_custom_desc.pack; }

bool fw_update_supported(void)
{
    return esp_ota_get_next_update_partition(NULL) != NULL;
}

/* Check one file; NULL when it is an image for this board, else why
 * not. Fills *img on success. */
static const char *check_file(const char *path, fw_update_image_t *img)
{
    FILE *f = fopen(path, "rb");
    if (!f) return "cannot read the file";
    struct {
        esp_image_header_t         hdr;
        esp_image_segment_header_t seg;
        esp_app_desc_t             app;
        draftling_desc_t           drf;
    } __attribute__((packed)) head;
    _Static_assert(offsetof(__typeof__(head), app) == DESC_OFFSET, "layout");
    size_t n = fread(&head, 1, sizeof(head), f);
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);

    if (n < offsetof(__typeof__(head), drf) ||
        head.hdr.magic != ESP_IMAGE_HEADER_MAGIC ||
        head.app.magic_word != ESP_APP_DESC_MAGIC_WORD)
        return "not a firmware image";
    if (head.hdr.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID)
        return "the image is for another chip";
    const esp_app_desc_t *own = esp_app_get_description();
    if (strncmp(head.app.project_name, own->project_name, sizeof(own->project_name)) != 0)
        return "not a Draftling image";
    if (n < sizeof(head) || head.drf.magic != DRAFTLING_DESC_MAGIC)
        return "the image is too old to install from the SD card";
    if (head.drf.format > DRAFTLING_DESC_FORMAT)
        return "the image needs a newer updater: install it over USB";
    if (strncmp(head.drf.board, draftling_custom_desc.board, sizeof(head.drf.board)) != 0)
        return "the image is for another board";

    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) return "no spare firmware slot";
    if (size <= 0 || (size_t)size > part->size) return "the image is too large";

    snprintf(img->path, sizeof(img->path), "%s", path);
    img->size = (size_t)size;
    snprintf(img->version, sizeof(img->version), "%.*s",
             (int)sizeof(head.app.version), head.app.version);
    snprintf(img->pack, sizeof(img->pack), "%.*s",
             (int)sizeof(head.drf.pack), head.drf.pack);
    return NULL;
}

static bool is_candidate(const char *name)
{
    size_t len = strlen(name);
    return len > 13 && strncasecmp(name, "draftling", 9) == 0 &&
           strcasecmp(name + len - 4, ".bin") == 0;
}

esp_err_t fw_update_find(const char *dir, fw_update_image_t *img, const char **why)
{
    *why = "no firmware file found";
    if (!fw_update_supported()) {
        *why = "this device's partition table has no spare firmware slot";
        return ESP_ERR_NOT_SUPPORTED;
    }
    DIR *d = opendir(dir);
    if (!d) return ESP_ERR_NOT_FOUND;
    esp_err_t ret = ESP_ERR_NOT_FOUND;
    struct dirent *e;
    char path[FW_UPDATE_PATH_MAX];
    while ((e = readdir(d)) != NULL) {
        if (!is_candidate(e->d_name)) continue;
        if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path))
            continue;
        const char *bad = check_file(path, img);
        if (!bad) { ret = ESP_OK; break; }
        ESP_LOGI(TAG, "%s: %s", e->d_name, bad);
        /* Report the problem of a file that looked like an image (the
         * flasher's bootloader and partition-table files do not). */
        if (strcmp(bad, "not a firmware image") != 0) *why = bad;
    }
    closedir(d);
    return ret;
}

esp_err_t fw_update_install(const fw_update_image_t *img,
                            fw_update_progress_cb_t cb, void *ctx,
                            const char **why)
{
    *why = NULL;
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) { *why = "no spare firmware slot"; return ESP_ERR_NOT_SUPPORTED; }

    FILE *f = fopen(img->path, "rb");
    if (!f) { *why = "cannot read the file"; return ESP_ERR_NOT_FOUND; }
    /* Internal RAM: the flash write runs with the cache off. */
    const size_t chunk = 4096;
    char *buf = (char *)heap_caps_malloc(chunk, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) { fclose(f); *why = "out of memory"; return ESP_ERR_NO_MEM; }

    esp_ota_handle_t h = 0;
    esp_err_t err = esp_ota_begin(part, OTA_WITH_SEQUENTIAL_WRITES, &h);
    if (err != ESP_OK) {
        *why = "cannot start the update";
        goto out;
    }
    ESP_LOGI(TAG, "Installing %s (%u bytes) into %s", img->path,
             (unsigned)img->size, part->label);
    size_t done = 0;
    int last = -1;
    while (done < img->size) {
        size_t want = img->size - done < chunk ? img->size - done : chunk;
        size_t got = fread(buf, 1, want, f);
        if (got != want) { err = ESP_FAIL; *why = "read error on the SD card"; break; }
        err = esp_ota_write(h, buf, got);
        if (err != ESP_OK) { *why = "cannot write to flash"; break; }
        done += got;
        int pct = (int)((uint64_t)done * 100 / img->size);
        if (cb && pct != last) { cb(pct, ctx); last = pct; }
    }
    if (err != ESP_OK) {
        esp_ota_abort(h);
        goto out;
    }
    err = esp_ota_end(h);   /* checks the image: checksum, SHA-256 */
    if (err != ESP_OK) {
        *why = (err == ESP_ERR_OTA_VALIDATE_FAILED) ? "the image is damaged"
                                                    : "cannot finish the update";
        goto out;
    }
    err = esp_ota_set_boot_partition(part);
    if (err != ESP_OK) {
        *why = "cannot switch to the new firmware";
        goto out;
    }

    /* Remember the version it replaces, for the next boot. */
    nvs_handle_t nh;
    if (nvs_open(NVS_NS, NVS_READWRITE, &nh) == ESP_OK) {
        nvs_set_str(nh, NVS_PREV, esp_app_get_description()->version);
        nvs_set_str(nh, NVS_NEW, img->version);
        nvs_commit(nh);
        nvs_close(nh);
    }

out:
    free(buf);
    fclose(f);
    if (err == ESP_OK) {
        /* Not installed again on the next look. */
        char done_path[FW_UPDATE_PATH_MAX + 8];
        snprintf(done_path, sizeof(done_path), "%s.done", img->path);
        remove(done_path);
        if (rename(img->path, done_path) != 0)
            ESP_LOGW(TAG, "Could not rename %s", img->path);
        ESP_LOGI(TAG, "Update installed; %s starts on the next boot", part->label);
    } else {
        ESP_LOGE(TAG, "Update failed: %s (%s)", *why, esp_err_to_name(err));
    }
    return err;
}

fw_update_boot_t fw_update_boot_done(char *ver, size_t ver_size)
{
    const esp_partition_t *run = esp_ota_get_running_partition();
    esp_ota_img_states_t st;
    if (run && esp_ota_get_state_partition(run, &st) == ESP_OK &&
        st == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "New firmware accepted (%s)", run->label);
    }

    if (ver && ver_size) ver[0] = '\0';
    fw_update_boot_t res = FW_UPDATE_BOOT_NORMAL;
    nvs_handle_t nh;
    if (nvs_open(NVS_NS, NVS_READWRITE, &nh) != ESP_OK) return res;
    char prev[32] = "", want[32] = "";
    size_t lp = sizeof(prev), lw = sizeof(want);
    if (nvs_get_str(nh, NVS_NEW, want, &lw) == ESP_OK) {
        nvs_get_str(nh, NVS_PREV, prev, &lp);
        const char *own = esp_app_get_description()->version;
        /* Running the version installed: updated. Anything else: the
         * bootloader went back to the old one (rollback). */
        if (strncmp(own, want, sizeof(want)) == 0) {
            res = FW_UPDATE_BOOT_UPDATED;
            if (ver) snprintf(ver, ver_size, "%s", prev);
        } else {
            res = FW_UPDATE_BOOT_ROLLED_BACK;
            if (ver) snprintf(ver, ver_size, "%s", want);
        }
        nvs_erase_key(nh, NVS_NEW);
        nvs_erase_key(nh, NVS_PREV);
        nvs_commit(nh);
    }
    nvs_close(nh);
    return res;
}
