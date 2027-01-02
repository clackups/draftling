/* Read-ahead for the MicroSD card. FatFs reads a folder one 512-byte
 * sector per command, so that looking up a name in a folder of 3900
 * files took 0.8 s, and saving a file does that a dozen times. When
 * single sectors are read one after the other, the following ones are
 * fetched with them, and sectors read one at a time (folders, the FAT,
 * small files) stay in a cache in PSRAM: opening each file of a folder
 * reads the folder once per file. FatFs locks the volume around each call, so there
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
/* The cache: sector n in slot n % s_slots, s_tag holds n + 1. */
static uint8_t *s_cache = NULL;     /* kept for good */
static uint32_t *s_tag = NULL;
static uint32_t s_slots = 0;
static uint32_t s_next = 0;         /* the sector after the last single one read */

static void cache_put(uint32_t sector, const uint8_t *data)
{
    if (!s_slots) return;
    const uint32_t i = sector % s_slots;
    memcpy(s_cache + i * SECTOR, data, SECTOR);
    s_tag[i] = sector + 1;
}

static bool cache_get(uint32_t sector, uint8_t *data)
{
    if (!s_slots || s_tag[sector % s_slots] != sector + 1) return false;
    memcpy(data, s_cache + (sector % s_slots) * SECTOR, SECTOR);
    return true;
}

static void cache_clear(void)
{
    if (s_slots) memset(s_tag, 0, s_slots * sizeof(*s_tag));
}

/* 512 KB where there is plenty of PSRAM, less on 2 MB boards. */
static void cache_alloc(void)
{
    const size_t free_bytes = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    const uint32_t slots = free_bytes > 2500 * 1024 ? 1024 : free_bytes > 1000 * 1024 ? 256 : 0;
    if (!slots) return;
    s_cache = (uint8_t *)heap_caps_malloc(slots * SECTOR, MALLOC_CAP_SPIRAM);
    s_tag = (uint32_t *)heap_caps_malloc(slots * sizeof(*s_tag), MALLOC_CAP_SPIRAM);
    if (!s_cache || !s_tag) {
        heap_caps_free(s_cache);
        heap_caps_free(s_tag);
        s_cache = NULL;
        s_tag = NULL;
        return;
    }
    s_slots = slots;
}

static DSTATUS ra_init(unsigned char) { return sdmmc_get_status(s_card) == ESP_OK ? 0 : STA_NOINIT; }
static DSTATUS ra_status(unsigned char) { return 0; }

static DRESULT ra_read(unsigned char, unsigned char *buff, uint32_t sector, UINT count)
{
    if (count == 1) {
        bool sequential = sector == s_next;
        s_next = sector + 1;
        if (cache_get(sector, buff)) return RES_OK;
        if (sector - s_first >= s_count && sequential) {   /* not in the buffer */
            uint32_t n = s_card->csd.capacity - sector;
            if (n > SECTORS) n = SECTORS;
            s_count = 0;
            if (n > 1 && sdmmc_read_sectors(s_card, s_buf, sector, n) == ESP_OK) {
                s_first = sector;
                s_count = n;
                for (uint32_t i = 0; i < n; i++) cache_put(sector + i, s_buf + i * SECTOR);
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
    if (count == 1) cache_put(sector, buff);
    return RES_OK;
}

/* Forget sectors [sector, sector + count), which change. */
static void ra_changed(uint32_t sector, uint32_t count)
{
    if (count >= s_slots) cache_clear();
    else for (uint32_t i = sector; i < sector + count; i++)
        if (s_tag[i % s_slots] == i + 1) s_tag[i % s_slots] = 0;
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
    if (count == 1) cache_put(sector, buff);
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
    cache_clear();
    if (!card || card->csd.sector_size != SECTOR) return;
    BYTE pdrv = ff_diskio_get_pdrv_card(card);
    if (pdrv == 0xFF) return;
    if (!s_buf) s_buf = (uint8_t *)heap_caps_aligned_alloc(64, SECTORS * SECTOR,
                                                           MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!s_buf) { ESP_LOGW(TAG, "No memory for the read-ahead"); return; }
    if (!s_slots) cache_alloc();
    s_card = card;
    static const ff_diskio_impl_t impl = { ra_init, ra_status, ra_read, ra_write, ra_ioctl };
    ff_diskio_register(pdrv, &impl);
}
