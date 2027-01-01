#include "sdkconfig.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <strings.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <esp_log.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <soc/soc_caps.h>
#include <esp_vfs_fat.h>
#include <diskio_sdmmc.h>
#include <sdmmc_cmd.h>
#if SOC_SDMMC_HOST_SUPPORTED
#include <driver/sdmmc_host.h>
#endif
#include <driver/sdspi_host.h>
#include <driver/spi_common.h>
#include <driver/spi_master.h>
#include <driver/gpio.h>
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
#include <esp_partition.h>
#include <wear_levelling.h>
#endif

#include "sd_card.h"
#if CONFIG_DRAFTLING_SD_READ_AHEAD > 0
#include "sd_read_ahead.h"
#endif

static const char *TAG = "SDCard";
static sdmmc_card_t *s_card = NULL;
static char s_mount[32] = "";
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
/* Internal-flash storage (CONFIG_DRAFTLING_STORAGE_FLASH): a FAT file
 * system on wear levelling in a data/fat partition, mounted at the
 * same path as a card would be. s_card stays NULL then. */
static wl_handle_t s_wl = WL_INVALID_HANDLE;
static char s_flash_label[17] = "";
static size_t s_flash_size = 0;
static bool flash_mounted(void) { return s_wl != WL_INVALID_HANDLE; }
#else
static bool flash_mounted(void) { return false; }
#endif

/* A file system is mounted at s_mount: a card or the flash partition. */
static bool mounted(void) { return s_card != NULL || flash_mounted(); }
static void read_ahead(void)
{
#if CONFIG_DRAFTLING_SD_READ_AHEAD > 0
    sd_read_ahead_install(s_card);
#endif
}

/* See sd_card_names_generation(). */
static volatile uint32_t s_names_gen = 0;
static void name_changed(const char *path)
{
    const char *slash = strrchr(path, '/');
    if ((slash ? slash[1] : path[0]) != '.') s_names_gen = s_names_gen + 1;
}
extern "C" uint32_t sd_card_names_generation(void) { return s_names_gen; }

static int  s_spi_host  = -1;     /* set when mounted via SPI, otherwise -1 */
/* One sector of DMA memory, kept for good: a card on SPI reads and writes
 * PSRAM buffers through it. Without it the driver allocates a sector for
 * each transfer, which fails when WiFi and TLS have used up the internal
 * RAM. FatFs locks the volume, so there is one transfer at a time. */
static void *s_spi_sector = NULL;
static bool s_spi_bus_owned = false;
#if defined(CONFIG_DRAFTLING_DISPLAY_EPDIY)
/* Permanent no-CS "keepalive" device kept on the shared SPI bus for the
 * lifetime of the bus on epdiy boards. See sd_card_init_spi() for the
 * rationale: it prevents the SPI master driver's shared interrupt from
 * being torn down by esp_vfs_fat_sdspi_mount()'s internal device
 * add/remove churn, which would otherwise disturb epdiy's shared LCD
 * frame interrupt. */
static spi_device_handle_t s_keepalive_dev = NULL;
#endif

/* Atomic writes (sd_card_write_file_parts(), sd_card_replace_with())
 * go through "<dir>/.<name>.dtmp" (being written) and
 * "<dir>/.<name>.dnew" (complete, about to replace <name>). After a
 * power loss a .dnew is the newest complete version of <name> and
 * replaces it -- when the old file was already removed it is the only
 * copy left. A .dtmp may be incomplete and is dropped. Looks at the
 * root, the project folders and their Git repositories (refs and HEAD
 * are written the same way), skipping .git/objects and .git/tmp. */
static void recover_dir(const char *dir, int depth, bool in_git)
{
    DIR *d = opendir(dir);
    if (!d) return;
    char *path = (char *)malloc(3 * 512);
    if (!path) { closedir(d); return; }
    char *tmp = path + 512, *sub = path + 1024;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        const char *n = ent->d_name;
        size_t len = strlen(n);
        if (ent->d_type == DT_DIR) {
            bool into_git = depth == 1 && strcmp(n, ".git") == 0;
            bool go = (depth == 0 && n[0] != '.') || into_git ||
                      (in_git && depth < 8 && strcmp(n, ".") != 0 &&
                       strcmp(n, "..") != 0 &&
                       !(depth == 2 && (strcmp(n, "objects") == 0 ||
                                        strcmp(n, "tmp") == 0)));
            if (go) {
                snprintf(sub, 512, "%s/%s", dir, n);
                recover_dir(sub, depth + 1, in_git || into_git);
            }
            continue;
        }
        if (len < 7 || n[0] != '.') continue;
        bool is_tmp = strcmp(n + len - 5, ".dtmp") == 0;
        bool is_new = strcmp(n + len - 5, ".dnew") == 0;
        if (!is_tmp && !is_new) continue;
        snprintf(tmp, 512, "%s/%s", dir, n);
        if (is_tmp) {
            ESP_LOGW(TAG, "Dropping interrupted write %s", tmp);
            remove(tmp);
            continue;
        }
        snprintf(path, 512, "%s/%.*s", dir, (int)(len - 6), n + 1);
        remove(path);
        if (rename(tmp, path) == 0)
            ESP_LOGW(TAG, "Recovered %s from an interrupted save", path);
        else
            ESP_LOGE(TAG, "Cannot recover %s", path);
    }
    free(path);
    closedir(d);
}

#if defined(CONFIG_DRAFTLING_SD_SAVE_JOURNAL)
/* ---- Save journal ----
 * FatFs looks up a name by reading the folder from its start, and
 * replacing a file through a temporary one next to it does that a dozen
 * times: seconds in a folder of thousands of files. So a document is
 * overwritten in place, which takes one search. The whole new text is
 * first written to a file in the root of the card; if the overwriting is
 * interrupted, the next mount does it again from there.
 * Journal: journal_hdr_t, the path below the mount point, the text. It
 * gets its name once it is complete (the .dtmp one is dropped by
 * recover_dir()). */
#define JOURNAL_TMP   "/.draftling-save.dtmp"
#define JOURNAL_NAME  "/.draftling-save.journal"
#define JOURNAL_MAGIC 0x314A5244u   /* "DRJ1" */
#define JOURNAL_MAX   (128 * 1024)  /* larger texts are not written twice */

typedef struct { uint32_t magic, path_len, len; } journal_hdr_t;

static SemaphoreHandle_t s_journal_mux = NULL;   /* made at mount */

static bool write_at(FILE *f, size_t off, const char *a, size_t alen,
                     const char *b, size_t blen, size_t end)
{
    if (fseek(f, (long)off, SEEK_SET) != 0) return false;
    if (off < alen) {
        size_t n = (end < alen ? end : alen) - off;
        if (fwrite(a + off, 1, n, f) != n) return false;
        off += n;
    }
    if (off < end) {
        size_t n = end - off;
        if (off - alen + n > blen || fwrite(b + (off - alen), 1, n, f) != n) return false;
    }
    return fflush(f) == 0;
}

/* Make path hold a + b. What goes beyond its old end is written first,
 * so a full card leaves the old contents (*untouched). */
static bool overwrite(const char *path, const char *a, size_t alen,
                      const char *b, size_t blen, bool *untouched)
{
    size_t len = alen + blen, old = 0;
    *untouched = true;
    FILE *f = fopen(path, "r+b");
    bool created = !f;
    if (created) {
        f = fopen(path, "wb");
        if (!f) return false;
        name_changed(path);
    } else {
        long sz = fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
        if (sz < 0) { fclose(f); return false; }
        old = (size_t)sz;
    }
    if (len > old && (!write_at(f, old, a, alen, b, blen, len) || fsync(fileno(f)) != 0)) {
        /* Closing may still write what the stream holds: cut after it. */
        int err = errno;
        fclose(f);
        *untouched = (created ? remove(path) : truncate(path, (off_t)old)) == 0;
        errno = err;
        return false;
    }
    *untouched = false;
    bool ok = write_at(f, 0, a, alen, b, blen, len < old ? len : old);
    if (ok && len < old && ftruncate(fileno(f), (off_t)len) != 0) ok = false;
    if (ok && fsync(fileno(f)) != 0) ok = false;
    if (fclose(f) != 0) ok = false;
    return ok;
}

/* Is path (a full one) a visible file below the mount point? */
static const char *journal_rel_path(const char *path)
{
    size_t m = strlen(s_mount);
    if (strncmp(path, s_mount, m) != 0 || path[m] != '/' || strstr(path + m, "/.")) return NULL;
    return path + m;
}

static esp_err_t journal_save(const char *path, const char *rel, const char *a, size_t alen,
                              const char *b, size_t blen)
{
    char tmp[64], journal[64];
    snprintf(tmp, sizeof(tmp), "%s" JOURNAL_TMP, s_mount);
    snprintf(journal, sizeof(journal), "%s" JOURNAL_NAME, s_mount);

    xSemaphoreTake(s_journal_mux, portMAX_DELAY);
    FILE *f = fopen(tmp, "wb");
    bool ok = f != NULL;
    if (f) {
        journal_hdr_t h = { JOURNAL_MAGIC, (uint32_t)strlen(rel), (uint32_t)(alen + blen) };
        ok = fwrite(&h, sizeof(h), 1, f) == 1 && fwrite(rel, 1, h.path_len, f) == h.path_len &&
             (!alen || fwrite(a, 1, alen, f) == alen) && (!blen || fwrite(b, 1, blen, f) == blen);
        if (fflush(f) != 0) ok = false;
        if (ok && fsync(fileno(f)) != 0) ok = false;
        if (fclose(f) != 0) ok = false;
    }
    if (ok) {
        remove(journal);
        ok = rename(tmp, journal) == 0;
    }
    if (!ok) {
        ESP_LOGE(TAG, "Save journal: %s", strerror(errno));
        remove(tmp);
    } else {
        bool untouched;
        ok = overwrite(path, a, alen, b, blen, &untouched);
        if (!ok) ESP_LOGE(TAG, "Write failed: %s: %s", path, strerror(errno));
        /* A half-written file is repaired from the journal. */
        if (ok || untouched) remove(journal);
    }
    xSemaphoreGive(s_journal_mux);
    return ok ? ESP_OK : ESP_FAIL;
}

static void journal_recover(void)
{
    if (!s_journal_mux) s_journal_mux = xSemaphoreCreateMutex();
    char journal[64];
    snprintf(journal, sizeof(journal), "%s" JOURNAL_NAME, s_mount);
    if (!sd_card_file_exists(journal)) return;
    char *data = NULL;
    size_t n = 0;
    journal_hdr_t h = {};
    if (sd_card_read_file(journal, &data, &n) != ESP_OK) return;   /* try at the next mount */
    if (n >= sizeof(h)) memcpy(&h, data, sizeof(h));
    char path[512];
    if (h.magic == JOURNAL_MAGIC && h.path_len < sizeof(path) - sizeof(s_mount) &&
        n == sizeof(h) + h.path_len + h.len) {
        snprintf(path, sizeof(path), "%s%.*s", s_mount, (int)h.path_len, data + sizeof(h));
        bool untouched;
        if (!journal_rel_path(path)) {
            ESP_LOGE(TAG, "Save journal: bad path");
        } else if (overwrite(path, data + sizeof(h) + h.path_len, h.len, NULL, 0, &untouched)) {
            ESP_LOGW(TAG, "Recovered %s from an interrupted save", path);
        } else {
            ESP_LOGE(TAG, "Cannot recover %s", path);
            free(data);
            return;
        }
    }
    free(data);
    remove(journal);
}
#endif

static void recover_interrupted_writes(void)
{
#if defined(CONFIG_DRAFTLING_SD_SAVE_JOURNAL)
    journal_recover();
#endif
    recover_dir(s_mount, 0, false);
}

#if SOC_SDMMC_HOST_SUPPORTED
extern "C" esp_err_t sd_card_init(int clk_pin, int cmd_pin, int d0_pin, const char *mount_point)
{
    strncpy(s_mount, mount_point, sizeof(s_mount) - 1);

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {};
    mount_cfg.format_if_mount_failed = false;
    mount_cfg.max_files              = 10;
    mount_cfg.allocation_unit_size   = 16 * 1024;

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk   = (gpio_num_t)clk_pin;
    slot.cmd   = (gpio_num_t)cmd_pin;
    slot.d0    = (gpio_num_t)d0_pin;

    esp_err_t ret = esp_vfs_fat_sdmmc_mount(s_mount, &host, &slot, &mount_cfg, &s_card);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Mount failed: %s", esp_err_to_name(ret));
        s_card = NULL;
        return ret;
    }
    sdmmc_card_print_info(stdout, s_card);
    ESP_LOGI(TAG, "SD card mounted at %s", s_mount);
    read_ahead();
    recover_interrupted_writes();
    return ESP_OK;
}
#else
/* Chips without an SDMMC host (ESP32-C5) mount the card over SPI only
 * (sd_card_init_spi()); no board on them selects
 * CONFIG_DRAFTLING_SD_SDMMC, so this stub only keeps the API linkable. */
extern "C" esp_err_t sd_card_init(int clk_pin, int cmd_pin, int d0_pin, const char *mount_point)
{
    (void)clk_pin; (void)cmd_pin; (void)d0_pin; (void)mount_point;
    ESP_LOGE(TAG, "SDMMC host not available on this chip");
    return ESP_ERR_NOT_SUPPORTED;
}
#endif

extern "C" esp_err_t sd_card_init_spi(int spi_host, int miso, int mosi, int sck,
                                      int cs, int enable_gpio,
                                      const char *mount_point)
{
    strncpy(s_mount, mount_point, sizeof(s_mount) - 1);
    s_spi_host = spi_host;

    /* Optional power-enable GPIO (active-high) for boards that gate
     * VBUS to the MicroSD slot through a transistor. None of the
     * currently supported boards use it (PaperS3 wires VBUS
     * directly), but the wiring is kept for forward compatibility. */
    if (enable_gpio >= 0) {
        gpio_config_t en_cfg = {};
        en_cfg.intr_type    = GPIO_INTR_DISABLE;
        en_cfg.mode         = GPIO_MODE_OUTPUT;
        en_cfg.pin_bit_mask = (1ULL << enable_gpio);
        en_cfg.pull_up_en   = GPIO_PULLUP_DISABLE;
        en_cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
        gpio_config(&en_cfg);
        gpio_set_level((gpio_num_t)enable_gpio, 1);
        /* Allow the card a moment to power up before initialization. */
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    /* Initialize the SPI bus only if the caller has not already done so
     * (e.g. the e-paper driver may share the bus). */
    if (sck >= 0 && mosi >= 0) {
        spi_bus_config_t bus_cfg = {};
        bus_cfg.mosi_io_num     = mosi;
        bus_cfg.miso_io_num     = miso;
        bus_cfg.sclk_io_num     = sck;
        bus_cfg.quadwp_io_num   = -1;
        bus_cfg.quadhd_io_num   = -1;
        bus_cfg.max_transfer_sz = 4096;
        esp_err_t ret = spi_bus_initialize((spi_host_device_t)spi_host,
                                           &bus_cfg, SPI_DMA_CH_AUTO);
        if (ret == ESP_OK) {
            s_spi_bus_owned = true;
        } else if (ret != ESP_ERR_INVALID_STATE) {
            ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(ret));
            return ret;
        }
    }

#if defined(CONFIG_DRAFTLING_DISPLAY_EPDIY)
    /* Hold a permanent no-CS keepalive device on the bus before the
     * mount loop runs.
     *
     * NOTE: this is a defensive measure, not the actual fix for the
     * no-card "epd_prep" watchdog wedge. An earlier theory blamed the
     * SPI master driver tearing its per-bus interrupt down and back up
     * as esp_vfs_fat_sdspi_mount() adds/removes its sdspi device on
     * each failed attempt, supposedly disturbing epdiy's
     * ESP_INTR_FLAG_SHARED LCD interrupt. That theory is wrong: the
     * ESP-IDF v5.5 SPI master allocates its host interrupt WITHOUT
     * ESP_INTR_FLAG_SHARED (a dedicated interrupt), so SPI device
     * add/remove cannot disturb epdiy's separately-allocated shared
     * LCD interrupt. The real cause is an EPD flush overlapping the
     * slow (down to 1 MHz) no-card mount probe; that is serialized in
     * app_main() by holding the LVGL port lock across SD init.
     *
     * The keepalive device is kept anyway because it is harmless:
     * keeping at least one device on the bus avoids needless
     * interrupt alloc/free churn during the retry ladder. It has no CS
     * line and is never used for transactions. */
    if (s_spi_bus_owned && !s_keepalive_dev) {
        spi_device_interface_config_t ka_cfg = {};
        ka_cfg.clock_speed_hz = 1 * 1000 * 1000;
        ka_cfg.mode           = 0;
        ka_cfg.spics_io_num   = -1;
        ka_cfg.queue_size     = 1;
        esp_err_t kerr = spi_bus_add_device((spi_host_device_t)spi_host,
                                            &ka_cfg, &s_keepalive_dev);
        if (kerr != ESP_OK) {
            ESP_LOGW(TAG, "SPI keepalive device add failed: %s",
                     esp_err_to_name(kerr));
            s_keepalive_dev = NULL;
        }
    }
#endif

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = spi_host;
    if (!s_spi_sector) s_spi_sector = heap_caps_malloc(512, MALLOC_CAP_DMA);
    host.dma_aligned_buffer = s_spi_sector;
    /* SPI data-phase clock retry ladder. We start at the SDSPI
     * spec-default 20 MHz (SDMMC_FREQ_DEFAULT) and step down on any
     * mount / post-mount probe failure.
     *
     * History: an earlier revision capped this at 4 MHz to work
     * around a 968 MB SanDisk SU01G SDSC card that mounted at 10 MHz
     * but then failed FatFs's first FAT/cluster-chain read with
     * 0x108 ESP_ERR_INVALID_RESPONSE on the LilyGO T5 E-Paper S3
     * Pro's shared SPI3 bus (the SX1262 LoRa radio sits on the same
     * bus). The 4 MHz cap fixed that card but broke every healthy
     * SDHC card -- a 16 GB SanDisk SD16G that ran fine at 20 MHz
     * started returning 0x107 ESP_ERR_TIMEOUT from
     * sdmmc_read_sectors_dma on the very first real read.
     *
     * The correct guard against the SU01G failure mode is the
     * post-mount data-phase probe below (broadened to touch the
     * FAT / cluster region a multi-GB FAT32 volume actually uses),
     * not a global clock cap. Starting at 20 MHz lets healthy SDHC
     * cards run at full speed, and the step-down ladder
     * (10 -> 4 -> 2 -> 1 MHz) catches the marginal SDSC cases. */
    static const int kRetryFreqKhz[] = {
        20000,
        10000,
        4000,
        2000,
        1000,
    };
    host.max_freq_khz = kRetryFreqKhz[0];

    sdspi_device_config_t slot = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot.gpio_cs   = (gpio_num_t)cs;
    slot.host_id   = (spi_host_device_t)spi_host;

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {};
    mount_cfg.format_if_mount_failed = false;
    mount_cfg.max_files              = 10;
    mount_cfg.allocation_unit_size   = 16 * 1024;

    /* Some SD cards (notably older SDSC ones, and the SanDisk Edge
     * series we ship with the LilyGO T5 E-Paper S3 Pro) need a
     * surprisingly long time after VBUS comes up before they will
     * respond cleanly to CMD8 (SEND_IF_COND). On the LilyGO board
     * VBUS is wired straight to the slot (no SD_EN gating), so the
     * card is only just powered when sd_card_init_spi() runs and we
     * routinely lose the first probe with
     *   sdmmc_sd: sdmmc_init_sd_if_cond: send_if_cond (1) returned 0x108
     *   vfs_fat_sdmmc: sdmmc_card_init failed (0x108)
     * (0x108 = ESP_ERR_INVALID_RESPONSE -- the card echoed the wrong
     * check pattern back in its R7 because it was still in its
     * power-on ramp). A 100 ms settle plus a couple of mount
     * retries -- each at a lower bus clock -- gets every card we
     * have tested through reliably without slowing the happy path
     * measurably. */
    vTaskDelay(pdMS_TO_TICKS(100));

    esp_err_t ret = ESP_FAIL;
    const int attempts = sizeof(kRetryFreqKhz) / sizeof(kRetryFreqKhz[0]);
    for (int attempt = 0; attempt < attempts; ++attempt) {
        host.max_freq_khz = kRetryFreqKhz[attempt];
        ret = esp_vfs_fat_sdspi_mount(s_mount, &host, &slot,
                                      &mount_cfg, &s_card);
        if (ret == ESP_OK) {
            /* Mount uses the 400 kHz probe rate; the data-phase
             * clock (host.max_freq_khz) is only exercised when real
             * sectors are read. Old SDSC cards on the LilyGO T5
             * shared SPI bus mount cleanly at 10 MHz but then return
             * ESP_ERR_INVALID_RESPONSE / data-CRC errors from
             * sdmmc_read_sectors_dma the moment FatFs touches the
             * FAT / root-directory sectors (observed pattern:
             * corrupted start-token "6d 5f ff ff ..." in
             * sdspi_host; sector 0 alone reads cleanly because it is
             * a small DMA that just happens to land in a good
             * window). Stress the bus by reading a spread of
             * sectors that overlaps the area FatFs will hit first
             * (sector 0 BPB + a chunk likely covering the FAT and
             * root dir on a sub-1 GB FAT16 volume). If any of them
             * fail, unmount and step down. */
            /* Single-sector probes spread across the volume. The
             * higher offsets (16k, 64k, 256k) cover where FatFs's
             * first FAT / root-dir / cluster-chain reads actually
             * land on multi-GB FAT32 SDHC cards -- the original
             * narrow probe (max sector 4096) only touched the
             * reserved region and missed the area that fails. */
            const uint32_t kProbeSectors[] = {
                0, 1, 16, 64, 256, 1024, 4096,
                16384, 65536, 262144,
            };
            /* Probe buffer sized for the 4-sector burst test below.
             * Allocated on the heap (PSRAM is fine -- sdmmc handles
             * the bounce buffer when DMA-incapable memory is passed)
             * because main_task's stack is too tight to hold 2 KiB
             * of scratch; an earlier revision that put `probe` on
             * the stack caused
             * "***ERROR*** A stack overflow in task main has been
             * detected." right after sdspi_transaction probed the
             * card. */
            const size_t kProbeBufSize = 4 * 512;
            uint8_t *probe = (uint8_t *)malloc(kProbeBufSize);
            if (!probe) {
                ESP_LOGW(TAG, "SD/SPI probe buffer alloc failed -- "
                              "skipping data-phase verify at %d kHz",
                         host.max_freq_khz);
                break;
            }
            esp_err_t rerr = ESP_OK;
            for (size_t i = 0;
                 i < sizeof(kProbeSectors) / sizeof(kProbeSectors[0]);
                 ++i) {
                uint32_t sect = kProbeSectors[i];
                if (sect >= s_card->csd.capacity) continue;
                rerr = sdmmc_read_sectors(s_card, probe, sect, 1);
                if (rerr != ESP_OK) {
                    ESP_LOGW(TAG, "SD/SPI probe read sector %u at %d kHz "
                                  "failed: %s",
                             (unsigned)sect, host.max_freq_khz,
                             esp_err_to_name(rerr));
                    break;
                }
            }
            /* Multi-sector burst probe. The SU01G symptom was a
             * corrupted start-token only on burst transfers; a
             * single-sector read at the same offset would succeed.
             * A 4-sector read near sector 0 (BPB + reserved area)
             * reliably reproduces that failure mode without
             * depending on a particular FAT layout. */
            if (rerr == ESP_OK && s_card->csd.capacity >= 4) {
                rerr = sdmmc_read_sectors(s_card, probe, 0, 4);
                if (rerr != ESP_OK) {
                    ESP_LOGW(TAG, "SD/SPI 4-sector burst probe at %d kHz "
                                  "failed: %s",
                             host.max_freq_khz, esp_err_to_name(rerr));
                }
            }
            free(probe);
            if (rerr == ESP_OK) {
                if (attempt > 0) {
                    ESP_LOGW(TAG, "SD/SPI mount succeeded on attempt %d "
                                  "at %d kHz", attempt + 1, host.max_freq_khz);
                }
                break;
            }
            ESP_LOGW(TAG, "SD/SPI data-phase verify at %d kHz failed: %s "
                          "-- unmounting and stepping down",
                     host.max_freq_khz, esp_err_to_name(rerr));
            esp_vfs_fat_sdcard_unmount(s_mount, s_card);
            s_card = NULL;
            ret = rerr;
        } else {
            ESP_LOGW(TAG, "SD/SPI mount attempt %d/%d at %d kHz failed: %s",
                     attempt + 1, attempts, host.max_freq_khz,
                     esp_err_to_name(ret));
            s_card = NULL;
        }
        if (attempt + 1 < attempts) {
            /* Back off progressively (200, 400 ms) -- enough for a
             * slow card to finish its power-on initialisation
             * sequence between tries. */
            vTaskDelay(pdMS_TO_TICKS(200 * (attempt + 1)));
        }
    }
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SD/SPI mount failed: %s", esp_err_to_name(ret));
#if defined(CONFIG_DRAFTLING_DISPLAY_EPDIY)
        /* On the epdiy e-paper boards (M5Stack PaperS3, LilyGO T5
         * E-Paper S3 Pro / Pro Lite) leave the SPI bus initialized
         * after a mount failure rather than freeing it.
         *
         * NOTE: an earlier theory blamed freeing the SPI controller's
         * interrupt for disturbing epdiy's ESP_INTR_FLAG_SHARED LCD
         * interrupt and wedging the "epd_prep" feeders. That theory is
         * wrong -- the ESP-IDF v5.5 SPI master uses a dedicated,
         * non-shared interrupt, so freeing the SPI bus cannot disturb
         * the LCD interrupt. The real no-card wedge is an EPD flush
         * overlapping the slow mount probe, which app_main() now
         * serializes with the LVGL port lock around SD init.
         *
         * We still leave the bus owned here because it is harmless:
         * nothing else needs the bus freed for this session
         * (sd_card_deinit() still frees it on a clean unmount), and it
         * avoids extra bus teardown/setup churn. */
        ESP_LOGW(TAG, "Leaving SPI%d bus initialized after mount failure "
                      "to avoid disturbing the shared e-paper LCD interrupt",
                 spi_host);
#else
        if (s_spi_bus_owned) {
            spi_bus_free((spi_host_device_t)spi_host);
            s_spi_bus_owned = false;
        }
#endif
        s_card = NULL;
        return ret;
    }
    sdmmc_card_print_info(stdout, s_card);
    ESP_LOGI(TAG, "SD card mounted at %s (SPI host %d, CS=%d)",
             s_mount, spi_host, cs);
    read_ahead();
    recover_interrupted_writes();
    return ESP_OK;
}

#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
/* Mount settings of the flash partition (mount and format). Clusters
 * of one flash sector (allocation_unit_size 0 = CONFIG_WL_SECTOR_SIZE,
 * 4 KB): a Git repository is mostly small files, and on a 1 MB volume
 * 16 KB clusters would leave room for only about 60 of them. */
static esp_vfs_fat_mount_config_t flash_mount_cfg(void)
{
    esp_vfs_fat_mount_config_t cfg = {};
    cfg.format_if_mount_failed = true;  /* first boot: blank partition */
    cfg.max_files              = 10;
    cfg.allocation_unit_size   = 0;
    return cfg;
}
#endif

extern "C" esp_err_t sd_card_init_flash(const char *partition_label,
                                        const char *mount_point)
{
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
    if (mounted()) return ESP_ERR_INVALID_STATE;
    strncpy(s_mount, mount_point, sizeof(s_mount) - 1);
    snprintf(s_flash_label, sizeof(s_flash_label), "%s", partition_label);

    const esp_partition_t *part = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, s_flash_label);
    if (!part) {
        ESP_LOGE(TAG, "No data/fat partition \"%s\" in the partition table",
                 s_flash_label);
        return ESP_ERR_NOT_FOUND;
    }
    s_flash_size = part->size;

    esp_vfs_fat_mount_config_t cfg = flash_mount_cfg();
    wl_handle_t wl = WL_INVALID_HANDLE;
    esp_err_t ret = esp_vfs_fat_spiflash_mount_rw_wl(s_mount, s_flash_label,
                                                     &cfg, &wl);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Flash storage mount failed: %s", esp_err_to_name(ret));
        return ret;
    }
    s_wl = wl;
    ESP_LOGI(TAG, "Flash storage \"%s\" (%u KB at 0x%lx) mounted at %s",
             s_flash_label, (unsigned)(part->size / 1024),
             (unsigned long)part->address, s_mount);
    recover_interrupted_writes();
    return ESP_OK;
#else
    (void)partition_label; (void)mount_point;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

extern "C" bool sd_card_is_mounted(void)
{
    return mounted();
}

extern "C" bool sd_card_is_internal_flash(void)
{
    return flash_mounted();
}

extern "C" size_t sd_card_flash_partition_size(void)
{
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
    return flash_mounted() ? s_flash_size : 0;
#else
    return 0;
#endif
}

extern "C" esp_err_t sd_card_deinit(void)
{
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
    if (flash_mounted()) {
        esp_err_t fret = esp_vfs_fat_spiflash_unmount_rw_wl(s_mount, s_wl);
        s_wl = WL_INVALID_HANDLE;
        return fret;
    }
#endif
    if (!s_card) return ESP_ERR_INVALID_STATE;
    esp_err_t ret;
    if (s_spi_host >= 0) {
        ret = esp_vfs_fat_sdcard_unmount(s_mount, s_card);
#if defined(CONFIG_DRAFTLING_DISPLAY_EPDIY)
        /* Release the keepalive device before freeing the bus so the
         * SPI driver can shut down cleanly. */
        if (s_keepalive_dev) {
            spi_bus_remove_device(s_keepalive_dev);
            s_keepalive_dev = NULL;
        }
#endif
        if (s_spi_bus_owned) {
            spi_bus_free((spi_host_device_t)s_spi_host);
            s_spi_bus_owned = false;
        }
        s_spi_host = -1;
    } else {
        ret = esp_vfs_fat_sdcard_unmount(s_mount, s_card);
    }
    s_card = NULL;
    return ret;
}

extern "C" esp_err_t sd_card_format(void)
{
#if defined(CONFIG_DRAFTLING_STORAGE_FLASH)
    if (flash_mounted()) {
        /* Formats the mounted volume in place; it stays mounted. */
        esp_vfs_fat_mount_config_t fcfg = flash_mount_cfg();
        ESP_LOGW(TAG, "Formatting flash storage \"%s\" at %s",
                 s_flash_label, s_mount);
        esp_err_t fret = esp_vfs_fat_spiflash_format_cfg_rw_wl(s_mount,
                                                               s_flash_label, &fcfg);
        if (fret != ESP_OK)
            ESP_LOGE(TAG, "Format failed: %s", esp_err_to_name(fret));
        return fret;
    }
#endif
    if (!s_card) return ESP_ERR_INVALID_STATE;
    /* Same settings as the mount. esp_vfs_fat_sdcard_format_cfg()
     * unmounts the FAT volume, re-creates it and mounts it again at
     * the same path; when that re-mount fails it releases the card,
     * so forget the handle then. */
    esp_vfs_fat_mount_config_t cfg = {};
    cfg.format_if_mount_failed = false;
    cfg.max_files              = 10;
    cfg.allocation_unit_size   = 16 * 1024;
    ESP_LOGW(TAG, "Formatting the SD card at %s", s_mount);
    esp_err_t ret = esp_vfs_fat_sdcard_format_cfg(s_mount, s_card, &cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Format failed: %s", esp_err_to_name(ret));
    }
    /* Pointer lookup only: s_card has been freed if this fails. */
    if (ff_diskio_get_pdrv_card(s_card) == 0xFF) {
        s_card = NULL;
        if (ret == ESP_OK) ret = ESP_FAIL;
    }
    if (s_card) read_ahead();
    s_names_gen = s_names_gen + 1;
    return ret;
}

extern "C" bool sd_card_is_ready(void)
{
    if (flash_mounted()) return true;
    return s_card != NULL && sdmmc_get_status(s_card) == ESP_OK;
}

extern "C" sdmmc_card_t *sd_card_get_handle(void)
{
    return s_card;
}

extern "C" esp_err_t sd_card_get_fs_space(uint64_t *total_bytes, uint64_t *free_bytes)
{
    if (!mounted()) return ESP_ERR_INVALID_STATE;
    return esp_vfs_fat_info(s_mount, total_bytes, free_bytes);
}

extern "C" const char *sd_card_get_mount_point(void)
{
    return s_mount;
}

extern "C" esp_err_t sd_card_read_file(const char *path, char **out_buf, size_t *out_len)
{
    if (!mounted()) return ESP_ERR_INVALID_STATE;
    FILE *f = fopen(path, "rb");
    if (!f) { ESP_LOGE(TAG, "Open failed: %s", path); return ESP_ERR_NOT_FOUND; }

    long sz = -1;
    if (fseek(f, 0, SEEK_END) == 0) sz = ftell(f);
    if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
        ESP_LOGE(TAG, "Seek failed: %s", path);
        fclose(f);
        return ESP_FAIL;
    }

    char *buf = (char *)malloc(sz + 1);
    if (!buf) {
        ESP_LOGE(TAG, "Read %s: no memory for %ld bytes", path, sz);
        fclose(f);
        return ESP_ERR_NO_MEM;
    }

    size_t rd = fread(buf, 1, sz, f);
    bool err = ferror(f);
    fclose(f);
    if (err || rd != (size_t)sz) {
        /* A partial read must not pass for the whole file (git.cfg,
         * wifi.cfg, metadata). */
        ESP_LOGE(TAG, "Read failed: %s (%zu/%ld bytes)", path, rd, sz);
        free(buf);
        return ESP_FAIL;
    }
    buf[rd] = '\0';

    *out_buf = buf;
    if (out_len) *out_len = rd;
    return ESP_OK;
}

extern "C" esp_err_t sd_card_write_file(const char *path, const char *data, size_t len)
{
    return sd_card_write_file_parts(path, data, len, NULL, 0);
}

extern "C" esp_err_t sd_card_write_file_parts(const char *path,
                                              const char *a, size_t alen,
                                              const char *b, size_t blen)
{
    if (!mounted()) return ESP_ERR_INVALID_STATE;
#if defined(CONFIG_DRAFTLING_SD_SAVE_JOURNAL)
    const char *rel = journal_rel_path(path);
    if (!flash_mounted() && s_journal_mux && rel && alen + blen <= JOURNAL_MAX)
        return journal_save(path, rel, a, alen, b, blen);
#endif

    /* Atomic write: stream the new contents into a hidden temporary
     * next to the target (".<basename>.dtmp", skipped by the file
     * browser; rename must stay within one filesystem), flush it all
     * the way down to the card, then sd_card_replace_with() swaps it in.
     * A power loss or card yank at any point leaves the old or the new
     * contents, never a truncated file (see recover_interrupted_writes()). */
    char tmp[512];
    const char *slash = strrchr(path, '/');
    int n;
    if (slash) {
        n = snprintf(tmp, sizeof(tmp), "%.*s/.%s.dtmp",
                     (int)(slash - path), path, slash + 1);
    } else {
        n = snprintf(tmp, sizeof(tmp), ".%s.dtmp", path);
    }
    if (n <= 0 || (size_t)n >= sizeof(tmp)) {
        ESP_LOGE(TAG, "Path too long for atomic write: %s", path);
        return ESP_FAIL;
    }

    FILE *f = fopen(tmp, "wb");
    if (!f) { ESP_LOGE(TAG, "Open for write failed: %s", tmp); return ESP_FAIL; }
    size_t len = alen + blen;
    size_t wr = alen ? fwrite(a, 1, alen, f) : 0;
    if (wr == alen && blen) wr += fwrite(b, 1, blen, f);
    bool ok = (wr == len);
    if (fflush(f) != 0) ok = false;
    if (ok && fsync(fileno(f)) != 0) ok = false;
    if (fclose(f) != 0) ok = false;
    if (!ok) {
        ESP_LOGE(TAG, "Write failed: %s (%zu/%zu bytes)", tmp, wr, len);
        remove(tmp);
        return ESP_FAIL;
    }

    return sd_card_replace_with(tmp, path);
}

extern "C" esp_err_t sd_card_update_file(const char *path, const char *data, size_t len)
{
    if (!mounted()) return ESP_ERR_INVALID_STATE;
    /* Not "wb" on an existing file: that empties it first. */
    FILE *f = fopen(path, "r+b");
    if (!f) {
        f = fopen(path, "wb");
        name_changed(path);
    }
    if (!f) { ESP_LOGE(TAG, "Open for write failed: %s", path); return ESP_FAIL; }
    bool ok = fwrite(data, 1, len, f) == len;
    if (fflush(f) != 0) ok = false;
    if (ok && ftruncate(fileno(f), (off_t)len) != 0) ok = false;
    if (fclose(f) != 0) ok = false;
    if (!ok) { ESP_LOGE(TAG, "Write failed: %s", path); return ESP_FAIL; }
    return ESP_OK;
}

/* "<dir>/.<base><suffix>" for path "<dir>/<base>". */
static bool hidden_name(const char *path, const char *suffix, char *out, size_t osz)
{
    const char *slash = strrchr(path, '/');
    int n = slash ? snprintf(out, osz, "%.*s/.%s%s", (int)(slash - path), path,
                             slash + 1, suffix)
                  : snprintf(out, osz, ".%s%s", path, suffix);
    return n > 0 && (size_t)n < osz;
}

extern "C" esp_err_t sd_card_replace_with(const char *tmp, const char *path)
{
    /* FAT cannot rename over an existing file, so the old file has to
     * go first. The complete new contents are renamed to
     * ".<name>.dnew" before that: if power is lost between removing
     * the old file and the final rename, recover_interrupted_writes()
     * finds the .dnew at the next mount and finishes the job. (A
     * leftover .dtmp is always incomplete and is dropped.) */
    char done[512];
    if (!hidden_name(path, ".dnew", done, sizeof(done))) {
        ESP_LOGE(TAG, "Path too long for atomic write: %s", path);
        remove(tmp);
        return ESP_FAIL;
    }
    remove(done);
    if (!sd_card_file_exists(path) && rename(tmp, path) == 0) {
        name_changed(path);   /* nothing to replace */
        return ESP_OK;
    }
    if (rename(tmp, done) != 0) {
        ESP_LOGE(TAG, "Rename %s -> %s failed: %s", tmp, done, strerror(errno));
        remove(tmp);
        return ESP_FAIL;
    }
    if (remove(path) != 0) name_changed(path);   /* a new file */
    if (rename(done, path) != 0) {
        /* Leave .dnew in place: it is the only complete copy now, and
         * the next mount moves it back. */
        ESP_LOGE(TAG, "Rename %s -> %s failed: %s", done, path, strerror(errno));
        return ESP_FAIL;
    }
    return ESP_OK;
}

extern "C" bool sd_card_file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

extern "C" esp_err_t sd_card_delete_file(const char *path)
{
    if (remove(path) == 0) { name_changed(path); return ESP_OK; }
    /* A missing file is a normal outcome for callers that clean up
     * optional files (metadata sidecars); anything else is worth a
     * line in the log. */
    if (errno != ENOENT)
        ESP_LOGW(TAG, "Delete %s failed: %s", path, strerror(errno));
    return ESP_FAIL;
}

extern "C" esp_err_t sd_card_mkdir(const char *path)
{
    /* Create parent directories as needed. A path that does not fit is
     * refused: a truncated copy would create a different directory. */
    char tmp[256];
    if (snprintf(tmp, sizeof(tmp), "%s", path) >= (int)sizeof(tmp)) {
        ESP_LOGE(TAG, "mkdir: path too long: %s", path);
        return ESP_ERR_INVALID_SIZE;
    }
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            mkdir(tmp, 0755);
            *p = '/';
        }
    }
    s_names_gen = s_names_gen + 1;
    if (mkdir(tmp, 0755) == 0 || errno == EEXIST) return ESP_OK;
    ESP_LOGE(TAG, "mkdir %s failed: %s", tmp, strerror(errno));
    return ESP_FAIL;
}

/* qsort() comparator: directories first, then files; both groups
 * sorted by name case-insensitively so the file browser shows a
 * predictable, alphabetical listing regardless of FAT directory
 * order. */
static int sd_entry_cmp(const void *a, const void *b)
{
    const sd_card_file_entry_t *ea = (const sd_card_file_entry_t *)a;
    const sd_card_file_entry_t *eb = (const sd_card_file_entry_t *)b;
    if (ea->is_dir != eb->is_dir) return ea->is_dir ? -1 : 1;
    return strcasecmp(ea->name, eb->name);
}

/* realloc() in PSRAM, in internal RAM where there is none left. */
static void *list_realloc(void *p, size_t n)
{
    void *q = heap_caps_realloc(p, n, MALLOC_CAP_SPIRAM);
    return q ? q : heap_caps_realloc(p, n, MALLOC_CAP_DEFAULT);
}

/* The entries are small and their names packed into one block, so that a
 * folder of 10,000 files fits in memory. The block hangs on a hidden
 * entry before the first one, for sd_card_free_list(). */
extern "C" esp_err_t sd_card_list_dir(const char *path, sd_card_file_entry_t **out,
                                      int *count)
{
    *out = NULL;
    *count = 0;
    DIR *dir = opendir(path);
    if (!dir) {
        ESP_LOGE(TAG, "list_dir %s: %s", path, strerror(errno));
        return ESP_FAIL;
    }
    sd_card_file_entry_t *v = NULL;   /* v[0] is the hidden entry */
    char *names = NULL;
    int n = 0, cap = 0;
    size_t names_len = 0, names_cap = 0;
    esp_err_t ret = ESP_OK;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (n + 1 >= cap) {
            int nc = cap ? cap * 2 : 32;
            void *nv = list_realloc(v, (size_t)nc * sizeof(*v));
            if (!nv) { ret = ESP_ERR_NO_MEM; break; }
            v = (sd_card_file_entry_t *)nv;
            cap = nc;
        }
        size_t len = strlen(ent->d_name) + 1;
        if (names_len + len > names_cap) {
            size_t nc = names_cap ? names_cap * 2 : 1024;
            void *nn = list_realloc(names, nc);
            if (!nn) { ret = ESP_ERR_NO_MEM; break; }
            names = (char *)nn;
            names_cap = nc;
        }
        memcpy(names + names_len, ent->d_name, len);
        sd_card_file_entry_t *e = &v[++n];
        e->name = (const char *)(uintptr_t)names_len;   /* an offset until the block stays put */
        names_len += len;
        e->is_dir = (ent->d_type == DT_DIR);

        char full[512];
        snprintf(full, sizeof(full), "%s/%s", path, ent->d_name);
        struct stat st;
        e->size = (stat(full, &st) == 0) ? st.st_size : 0;
    }
    closedir(dir);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "list_dir %s: out of memory after %d entries", path, n);
        heap_caps_free(names);
        heap_caps_free(v);
        return ret;
    }
    if (n == 0) return ESP_OK;
    v[0].name = names;
    for (int i = 1; i <= n; i++) v[i].name = names + (uintptr_t)v[i].name;
    qsort(v + 1, (size_t)n, sizeof(v[0]), sd_entry_cmp);
    *out = v + 1;
    *count = n;
    return ESP_OK;
}

extern "C" void sd_card_free_list(sd_card_file_entry_t *list)
{
    if (!list) return;
    heap_caps_free((void *)list[-1].name);
    heap_caps_free(list - 1);
}

extern "C" esp_err_t sd_card_rename(const char *old_path, const char *new_path)
{
    if (rename(old_path, new_path) == 0) { name_changed(new_path); return ESP_OK; }
    ESP_LOGE(TAG, "Rename %s -> %s failed: %s", old_path, new_path, strerror(errno));
    return ESP_FAIL;
}

extern "C" bool sd_card_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

extern "C" esp_err_t sd_card_copy_file(const char *src, const char *dst)
{
    if (!mounted()) return ESP_ERR_INVALID_STATE;
    if (sd_card_file_exists(dst)) {
        ESP_LOGW(TAG, "Copy: %s already exists", dst);
        return ESP_ERR_INVALID_STATE;
    }
    FILE *in = fopen(src, "rb");
    if (!in) {
        ESP_LOGE(TAG, "Copy: cannot open %s: %s", src, strerror(errno));
        return ESP_FAIL;
    }
    FILE *out = fopen(dst, "wb");
    name_changed(dst);
    if (!out) {
        ESP_LOGE(TAG, "Copy: cannot create %s: %s", dst, strerror(errno));
        fclose(in);
        return ESP_FAIL;
    }
    const size_t CHUNK = 4096;
    char *buf = (char *)malloc(CHUNK);
    esp_err_t ret = buf ? ESP_OK : ESP_ERR_NO_MEM;
    while (ret == ESP_OK) {
        size_t n = fread(buf, 1, CHUNK, in);
        if (n == 0) { if (ferror(in)) ret = ESP_FAIL; break; }
        if (fwrite(buf, 1, n, out) != n) ret = ESP_FAIL;
    }
    free(buf);
    fclose(in);
    /* The last cluster reaches the card on fsync / fclose: a failure
     * there means the copy is incomplete. */
    if (ret == ESP_OK && fsync(fileno(out)) != 0) ret = ESP_FAIL;
    if (fclose(out) != 0 && ret == ESP_OK) ret = ESP_FAIL;
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Copy %s -> %s failed: %s", src, dst, esp_err_to_name(ret));
        remove(dst);
    }
    return ret;
}

/* Entries are unlinked while the directory is being read: FatFs only
 * marks a deleted entry free, so the read position stays valid. */
extern "C" esp_err_t sd_card_remove_tree(const char *path)
{
    return sd_card_remove_tree_cb(path, NULL);
}

extern "C" esp_err_t sd_card_remove_tree_cb(const char *path, void (*removed)(void))
{
    s_names_gen = s_names_gen + 1;
    DIR *dir = opendir(path);
    if (!dir) {
        ESP_LOGW(TAG, "remove_tree: cannot open %s: %s", path, strerror(errno));
        return ESP_FAIL;
    }
    esp_err_t ret = ESP_OK;
    char *full = (char *)malloc(512);
    if (!full) { closedir(dir); return ESP_ERR_NO_MEM; }
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (!strcmp(ent->d_name, ".") || !strcmp(ent->d_name, "..")) continue;
        /* A truncated path would name a different file: skip it (the
         * folder then stays, and the caller hears about it). */
        if (snprintf(full, 512, "%s/%s", path, ent->d_name) >= 512) {
            ESP_LOGW(TAG, "remove_tree: path too long under %s", path);
            ret = ESP_FAIL;
            continue;
        }
        bool is_dir = (ent->d_type == DT_DIR);
        if (is_dir) {
            if (sd_card_remove_tree_cb(full, removed) != ESP_OK) ret = ESP_FAIL;
        } else if (remove(full) != 0) {
            ESP_LOGW(TAG, "remove_tree: cannot delete %s", full);
            ret = ESP_FAIL;
        } else if (removed) {
            removed();
        }
    }
    closedir(dir);
    free(full);
    if (rmdir(path) != 0) {
        ESP_LOGW(TAG, "remove_tree: cannot remove %s", path);
        ret = ESP_FAIL;
    }
    return ret;
}
