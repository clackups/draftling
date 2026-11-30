/*
 * Online demo: firmware update from the SD card or over WiFi
 * (components/fw_update).
 * The simulated board has no spare firmware slot, so F1 -> System &
 * Storage offers no update (fw_update_supported() is false) and the
 * rest is never reached.
 */

#include "fw_update.h"

bool fw_update_supported(void) { return false; }
const char *fw_update_board_id(void) { return DEMO_BOARD; }
const char *fw_update_lang_pack(void) { return "default"; }

esp_err_t fw_update_find(const char *dir, fw_update_image_t *img, const char **why)
{
    (void)dir; (void)img;
    *why = "not in the online demo";
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t fw_update_install(const fw_update_image_t *img,
                            fw_update_progress_cb_t cb, void *ctx,
                            const char **why)
{
    (void)img; (void)cb; (void)ctx;
    *why = "not in the online demo";
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t fw_update_net_find(fw_update_image_t *img, const char **why)
{
    (void)img;
    *why = "not in the online demo";
    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t fw_update_net_install(const fw_update_image_t *img,
                                fw_update_progress_cb_t cb, void *ctx,
                                const char **why)
{
    (void)img; (void)cb; (void)ctx;
    *why = "not in the online demo";
    return ESP_ERR_NOT_SUPPORTED;
}

fw_update_boot_t fw_update_boot_done(char *ver, size_t ver_size)
{
    if (ver && ver_size) ver[0] = '\0';
    return FW_UPDATE_BOOT_NORMAL;
}
