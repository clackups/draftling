/*
 * Firmware update from a file on the SD card, or downloaded from the
 * web flasher over the network.
 *
 * Needs a partition table with two OTA app slots (otadata + ota_0 /
 * ota_1): the new image is written into the slot that is not running,
 * the bootloader is pointed at it, and the device restarts. With
 * CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE the new image boots on
 * probation: fw_update_boot_done() accepts it once the editor is up,
 * and if it resets before that the bootloader starts the old one.
 *
 * An image file is accepted only when it is a Draftling application
 * image for this chip whose Draftling app description (written into
 * every image, see CMakeLists.txt) names this board.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FW_UPDATE_PATH_MAX 300   /* a file path or a URL */

typedef struct {
    char   path[FW_UPDATE_PATH_MAX];   /* the image file, or its URL */
    size_t size;                       /* its size in bytes */
    char   version[32];                /* the image's PROJECT_VER */
    char   pack[16];                   /* its language pack */
} fw_update_image_t;

/* True when the partition table has a spare OTA app slot. */
bool fw_update_supported(void);

/* This build's board id (the preset name, e.g. "microjournal_rev7")
 * and language pack. */
const char *fw_update_board_id(void);
const char *fw_update_lang_pack(void);

/* Look for an image for this board among the "draftling*.bin" files in
 * dir (the root of the SD card). ESP_OK fills *img; otherwise *why says
 * what is wrong (no file, or the best candidate's problem). */
esp_err_t fw_update_find(const char *dir, fw_update_image_t *img, const char **why);

/* Look for the newest image of this board and language pack on the
 * update server: the first release of this board in the web flasher's
 * manifest (CONFIG_DRAFTLING_FW_UPDATE_MANIFEST_URL). Only the start of
 * the image is downloaded, to check it as fw_update_find() does. On
 * ESP_OK img->path is the image's URL. Needs the network up; blocks. */
esp_err_t fw_update_net_find(fw_update_image_t *img, const char **why);

/* Progress of fw_update_install(), 0..100. */
typedef void (*fw_update_progress_cb_t)(int percent, void *ctx);

/* Write the image into the spare slot, check it, make it the one the
 * bootloader starts and rename the file to "<name>.done", so it is not
 * installed again. Does not restart. Must run on a task whose stack is
 * in internal RAM (flash writes switch the PSRAM off). On failure *why
 * says what went wrong and the running firmware stays the boot one. */
esp_err_t fw_update_install(const fw_update_image_t *img,
                            fw_update_progress_cb_t cb, void *ctx,
                            const char **why);

/* fw_update_install() for an image found by fw_update_net_find():
 * downloads it straight into the spare slot. Same task requirements. */
esp_err_t fw_update_net_install(const fw_update_image_t *img,
                                fw_update_progress_cb_t cb, void *ctx,
                                const char **why);

typedef enum {
    FW_UPDATE_BOOT_NORMAL = 0,     /* no update since the last boot */
    FW_UPDATE_BOOT_UPDATED,        /* the update is running; ver = the old version */
    FW_UPDATE_BOOT_ROLLED_BACK,    /* it failed to start; ver = its version */
} fw_update_boot_t;

/* Call once the application is up: accepts an image that boots on
 * probation (rollback), and tells whether an update was installed
 * before this boot. */
fw_update_boot_t fw_update_boot_done(char *ver, size_t ver_size);

#ifdef __cplusplus
}
#endif
