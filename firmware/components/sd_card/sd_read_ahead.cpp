/* Read-ahead for the MicroSD card. FatFs reads a folder one 512-byte
 * sector per command, so that looking up a name in a folder of 3900
 * files took 0.8 s, and saving a file does that a dozen times. When
 * single sectors are read one after the other, the following ones are
 * fetched with them. FatFs locks the volume around each call, so there
 * is one transfer at a time. */
#include "sdkconfig.h"
#include "sd_read_ahead.h"

#include <cstring>
#include <diskio_impl.h>
#include <diskio_sdmmc.h>
#include <esp_heap_caps.h>
#include <esp_log.h>

#define SECTOR   512
#define SECTORS  CONFIG_DRAFTLING_SD_READ_AHEAD

static const char *TAG = "SDReadAhead";
static sdmmc_card_t *s_card = NULL;
static uint8_t *s_buf = NULL;       /* kept for good */
static uint32_t s_first = 0;        /* sectors [s_first, s_first + s_count) are in s_buf */
static uint32_t s_count = 0;
static uint32_t s_next = 0;         /* the sector after the last single one read */

static DSTATUS ra_init(unsigned char) { return sdmmc_get_status(s_card) == ESP_OK ? 0 : STA_NOINIT; }
static DSTATUS ra_status(unsigned char) { return 0; }

static DRESULT ra_read(unsigned char, unsigned char *buff, uint32_t sector, UINT count)
{
    if (count == 1) {
        bool sequential = sector == s_next;
        s_next = sector + 1;
        if (sector - s_first >= s_count && sequential) {   /* not in the buffer */
            uint32_t n = s_card->csd.capacity - sector;
            if (n > SECTORS) n = SECTORS;
            s_count = 0;
            if (n > 1 && sdmmc_read_sectors(s_card, s_buf, sector, n) == ESP_OK) {
                s_first = sector;
                s_count = n;
            }
        }
        if (sector - s_first < s_count) {
            memcpy(buff, s_buf + (sector - s_first) * SECTOR, SECTOR);
            return RES_OK;
        }
    }
    esp_err_t err = sdmmc_read_sectors(s_card, buff, sector, count);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Read of sector %u failed: %s", (unsigned)sector, esp_err_to_name(err));
        return RES_ERROR;
    }
    return RES_OK;
}

/* Forget the buffer when sectors [sector, sector + count) change. */
static void ra_changed(uint32_t sector, uint32_t count)
{
    if (sector < s_first + s_count && s_first < sector + count) s_count = 0;
}

static DRESULT ra_write(unsigned char, const unsigned char *buff, uint32_t sector, UINT count)
{
    ra_changed(sector, count);
    esp_err_t err = sdmmc_write_sectors(s_card, buff, sector, count);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Write of sector %u failed: %s", (unsigned)sector, esp_err_to_name(err));
        return RES_ERROR;
    }
    return RES_OK;
}

static DRESULT ra_ioctl(unsigned char, unsigned char cmd, void *buff)
{
    switch (cmd) {
    case CTRL_SYNC:
        return RES_OK;
    case GET_SECTOR_COUNT:
        *(DWORD *)buff = s_card->csd.capacity;
        return RES_OK;
    case GET_SECTOR_SIZE:
        *(WORD *)buff = s_card->csd.sector_size;
        return RES_OK;
#if FF_USE_TRIM
    case CTRL_TRIM: {
        if (sdmmc_can_trim(s_card) != ESP_OK) return RES_PARERR;
        const DWORD *r = (const DWORD *)buff;   /* first and last sector */
        ra_changed(r[0], r[1] - r[0] + 1);
        sdmmc_erase_arg_t arg = sdmmc_can_discard(s_card) == ESP_OK ? SDMMC_DISCARD_ARG
                                                                    : SDMMC_ERASE_ARG;
        return sdmmc_erase_sectors(s_card, r[0], r[1] - r[0] + 1, arg) == ESP_OK ? RES_OK
                                                                                 : RES_ERROR;
    }
#endif
    default:
        return RES_ERROR;
    }
}

void sd_read_ahead_install(sdmmc_card_t *card)
{
    s_count = 0;
    s_next = 0;
    if (!card || card->csd.sector_size != SECTOR) return;
    BYTE pdrv = ff_diskio_get_pdrv_card(card);
    if (pdrv == 0xFF) return;
    if (!s_buf) s_buf = (uint8_t *)heap_caps_aligned_alloc(64, SECTORS * SECTOR,
                                                           MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_buf) { ESP_LOGW(TAG, "No memory for the read-ahead"); return; }
    s_card = card;
    static const ff_diskio_impl_t impl = { ra_init, ra_status, ra_read, ra_write, ra_ioctl };
    ff_diskio_register(pdrv, &impl);
}
