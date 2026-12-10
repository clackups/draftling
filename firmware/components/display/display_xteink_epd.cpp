#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_XTEINK_EPD)

/*
 * Xteink X4 Pro / X4 Classic SPI e-paper backend.
 *
 * Both boards carry the same 4.26" 800x480 e-paper glass and the same
 * three-controller lottery; they differ only in wiring and trim:
 *   - X4 Pro:     DC=18, RST=14, BUSY=6, dual-channel front-light on
 *                 GPIO8/GPIO9.
 *   - X4 Classic: DC=14, RST=10, BUSY=18, NO front-light (GPIO8/GPIO9
 *                 are buttons). Its UC8279 init also omits the PLL
 *                 (0x30) command the X4 Pro programs.
 * SCLK=12, MOSI=11, CS=13 are common. The pin set and the front-light
 * code are selected at build time on CONFIG_DRAFTLING_MODEL_XTEINK_X4_CLASSIC
 * / CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT.
 *
 * Different manufacturing runs of this board ship one of three panel
 * controllers -- SSD1677, or one of two UltraChip parts (UC8179 /
 * UC8279) -- which cannot be told apart from the outside. At
 * display_init() time this backend bit-bangs a small identification
 * probe over the same SPI pins (reading the VER/FLG registers a
 * UC81xx part answers and an SSD1677 does not) and then drives
 * whichever controller is actually present. Only the black/white
 * differential-refresh path is implemented; grayscale / anti-aliasing
 * rendering is out of scope, matching every other e-paper backend in
 * this codebase.
 *
 * Pin assignments, register sequences and waveform timing are ported
 * from the FreeInk SDK (https://github.com/Free-Ink/freeink-sdk, MIT
 * licensed), which reverse-engineered the Xteink X4 Pro OEM firmware
 * down to exact register values (Ssd1677Driver.cpp, Uc8179Driver.cpp,
 * Uc8279X4Driver.cpp, EpdBus.cpp and XteinkDetect.cpp). The X4 Pro has
 * been tested on physical hardware; the X4 Classic has NOT -- see
 * HARDWARE.md.
 *
 * Panel: 800x480, no mirror. No MISO in normal operation (the
 * boot-time probe temporarily reconfigures MOSI as an input for its
 * half-duplex VER/FLG read).
 */

#include <algorithm>
#include <cstring>

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_log.h>
#include <esp_rom_sys.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "display.h"
#include "bl_ledc.h"
#include "epd_fb.h"
#include "display_margins.h"
#include "display_refresh_mode.h"
#include "epd_ssd1677_quick.h"

#include <lvgl.h>

static const char *TAG = "DisplayXteink";

/* ---- Panel geometry ---- */
#define PANEL_WIDTH         800
#define PANEL_HEIGHT        480
#define PANEL_WIDTH_BYTES   (PANEL_WIDTH / 8)
#define FRAMEBUFFER_BYTES   (PANEL_WIDTH_BYTES * PANEL_HEIGHT)

/* UC8179/UC8279 address the panel as 800x600 (480 visible rows,
 * padded); UC8279 additionally offsets the visible window by 120
 * gates. One scratch buffer sized for the addressed area covers both
 * controllers' RAM-plane writes. */
#define UC81XX_TRES_HEIGHT     600
#define UC8279_GATE_OFFSET     120
#define UC81XX_SCRATCH_BYTES   (PANEL_WIDTH_BYTES * UC81XX_TRES_HEIGHT)

/* ---- Pins. This backend is used by exactly the two Xteink X4
 * boards, so the pins are hard-coded here rather than threaded
 * through a board header -- matching display_ili9341.cpp /
 * display_h752.cpp -- and the small per-board delta is a build-time
 * switch on the model symbol. ---- */
#define EPD_SCLK_PIN         12
#define EPD_MOSI_PIN         11
#define EPD_CS_PIN           13
#if defined(CONFIG_DRAFTLING_MODEL_XTEINK_X4_CLASSIC)
#define EPD_DC_PIN           14
#define EPD_RST_PIN          10
#define EPD_BUSY_PIN         18
#else
#define EPD_DC_PIN           18
#define EPD_RST_PIN          14
#define EPD_BUSY_PIN         6
#define FRONTLIGHT_COOL_PIN  8
#define FRONTLIGHT_WARM_PIN  9
#endif

#define XTEINK_SPI_HOST      SPI2_HOST
/* The OEM firmware clocks this panel at 5 MHz. The SSD1677 is rated
 * for faster serial writes and the FreeInk SDK's own X4 Pro profile
 * runs it at 20 MHz for speed -- but flags that exact tradeoff as
 * "drop back to 5 MHz if artifacts appear". On real hardware, 20 MHz
 * produced a partial/faded differential update over roughly the
 * lower 60% of the panel (rows written later in the bulk RAM-plane
 * transfer, most likely corrupted by marginal SPI signal integrity
 * at that rate), needing several refreshes to converge to full
 * black. 5 MHz matches the OEM and clears it. */
#define XTEINK_SPI_CLOCK_HZ  (5 * 1000 * 1000)

/* On enclosures whose cover overlaps the panel (user-adjustable via
 * Settings -> Screen margins, zero by default -- see
 * display_margins.h), every incoming coordinate (from LVGL, already
 * rendering at the margin-shrunk DISPLAY_LOGICAL_WIDTH/HEIGHT -- see
 * app_config.h) is offset by the left/top margin before it is
 * written into the physical panel framebuffer, so on-screen content
 * never lands under the cover. */
#define EPD_MARGIN_LEFT      display_margin_left()
#define EPD_MARGIN_TOP       display_margin_top()

#ifdef CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#define XTEINK_FULL_REFRESH_INTERVAL CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#else
#define XTEINK_FULL_REFRESH_INTERVAL 30
#endif

/* Front-light LEDC (X4 Pro only -- the X4 Classic has none): two
 * channels driven identically (Draftling has no warm/cool
 * color-temperature UI), 10 kHz / 10-bit, active-HIGH. */
#if defined(CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT)
#define BL_LEDC_TIMER        LEDC_TIMER_0
#define BL_LEDC_CHANNEL_COOL LEDC_CHANNEL_0
#define BL_LEDC_CHANNEL_WARM LEDC_CHANNEL_1
#define BL_LEDC_DUTY_RES     LEDC_TIMER_10_BIT
#define BL_LEDC_DUTY_MAX     ((1 << 10) - 1)
#define BL_LEDC_FREQ_HZ      10000
#endif

enum xteink_ctrl_t {
    XTEINK_CTRL_SSD1677 = 0,
    XTEINK_CTRL_UC8179,
    XTEINK_CTRL_UC8279,
};

static esp_lcd_panel_io_handle_t s_io = NULL;
static epd_fb_t s_epdfb = EPD_FB_INIT(PANEL_WIDTH, PANEL_HEIGHT);
#define s_fb              (s_epdfb.buf)
#define s_width           (s_epdfb.width)
#define s_height          (s_epdfb.height)
#define s_dirty_x0        (s_epdfb.x0)
#define s_dirty_y0        (s_epdfb.y0)
#define s_dirty_x1        (s_epdfb.x1)
#define s_dirty_y1        (s_epdfb.y1)
#define s_dirty_area_sum  (s_epdfb.area)
static uint8_t  *s_scratch = NULL;   /* UC8179/UC8279 padded/reversed staging buffer */
static uint8_t  *s_white_scratch = NULL; /* constant all-white OLD-plane buffer, see uc8179/uc8279_display_full() */
static uint8_t  *s_fb_inv = NULL;    /* SSD1677 bitwise-complement scratch, see ssd1677_display_full() */
static bool      s_initialized = false;
#if defined(CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT)
static bool      s_bl_inited = false;
#endif
static bool      s_needs_initial_full = true;
static bool      s_force_full = true;
/* The fast refresh method (display_refresh_mode.h) runs this session
 * through epd_ssd1677_quick.h: SSD1677 units (UC8179: s_uc_quick). */
static bool      s_quick = false;
static int       s_partial_count = 0;
static xteink_ctrl_t s_ctrl = XTEINK_CTRL_SSD1677;
static bool       s_uc81xx_screen_on = false;

static int s_clip_x0 = -1, s_clip_y0 = -1, s_clip_x1 = -1, s_clip_y1 = -1;

/* ---- SPI command/data framing (esp_lcd_panel_io_spi) ----
 * epd_cmd()/epd_data1()/epd_data() map 1:1 onto the FreeInk SDK's
 * EpdBus::cmd()/data() calls. Bulk RAM-plane writes go through
 * esp_lcd_panel_io_tx_color() (same DMA fast path display_ili9341.cpp
 * uses for its RAMWR bursts) rather than tx_param, which is sized for
 * short parameter writes. */
static inline void epd_cmd(uint8_t c)
{
    esp_lcd_panel_io_tx_param(s_io, c, NULL, 0);
}

static inline void epd_data1(uint8_t d)
{
    esp_lcd_panel_io_tx_param(s_io, -1, &d, 1);
}

static inline void epd_data(const uint8_t *d, size_t n)
{
    esp_lcd_panel_io_tx_color(s_io, -1, d, n);
}

/* BUSY polarity differs by controller family (FreeInk SDK EpdBus.h):
 *   SSD1677:          busy while HIGH.
 *   UC8179 / UC8279:  BUSY_N, busy while LOW; production waits one
 *                      RTOS tick before polling, then waits for HIGH
 *                      (no fixed timeout -- issuing the next command
 *                      while still busy can make the UC controller
 *                      discard plane or LUT writes). */
static void epd_wait_busy_active_high(void)
{
    int64_t start = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == 1) {
        vTaskDelay(pdMS_TO_TICKS(1));
        if (esp_timer_get_time() - start > 30 * 1000 * 1000) break;
    }
}

static void epd_wait_busy_uc_idle_high(void)
{
    vTaskDelay(pdMS_TO_TICKS(1));
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == 0) {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

static void epd_reset_pulse(uint16_t extra_settle_ms)
{
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    if (extra_settle_ms) vTaskDelay(pdMS_TO_TICKS(extra_settle_ms));
}

/* ============================================================
 * Boot-time controller probe (ported, trimmed, from the FreeInk
 * SDK's XteinkDetect.cpp). Bit-banged half-duplex read over the same
 * SCLK/MOSI/CS/DC/RST pins the panel SPI bus will use, run BEFORE
 * spi_bus_initialize()/esp_lcd_new_panel_io_spi() claim them.
 *
 * An SSD1677 does not answer command 0x70 (VER) / 0x71 (FLG) at all,
 * so the half-duplex line floats to a uniform pattern through the
 * pull-up. A UC81xx part drives a real, non-uniform VER + a FLG byte
 * with BUSY_N (bit0) set (idle). VER byte 2 (LUT_VER) then tells
 * UC8179 (0x01 or unrecognized) from UC8279 (0x02/0x68/0x69) apart.
 * ============================================================ */

static void probe_write_byte(uint8_t b)
{
    for (int i = 0; i < 8; i++) {
        gpio_set_level((gpio_num_t)EPD_MOSI_PIN, (b & 0x80) ? 1 : 0);
        esp_rom_delay_us(1);
        gpio_set_level((gpio_num_t)EPD_SCLK_PIN, 1);
        esp_rom_delay_us(1);
        gpio_set_level((gpio_num_t)EPD_SCLK_PIN, 0);
        b <<= 1;
    }
}

static uint8_t probe_read_byte(void)
{
    uint8_t b = 0;
    for (int i = 0; i < 8; i++) {
        esp_rom_delay_us(1);
        b = (uint8_t)((b << 1) | (gpio_get_level((gpio_num_t)EPD_MOSI_PIN) ? 1 : 0));
        gpio_set_level((gpio_num_t)EPD_SCLK_PIN, 1);
        esp_rom_delay_us(1);
        gpio_set_level((gpio_num_t)EPD_SCLK_PIN, 0);
    }
    return b;
}

static void probe_cmd_read(uint8_t cmd, uint8_t *out, int len)
{
    gpio_set_direction((gpio_num_t)EPD_MOSI_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)EPD_DC_PIN, 0);
    gpio_set_level((gpio_num_t)EPD_CS_PIN, 0);
    esp_rom_delay_us(1);
    probe_write_byte(cmd);
    gpio_set_level((gpio_num_t)EPD_DC_PIN, 1);
    gpio_set_direction((gpio_num_t)EPD_MOSI_PIN, GPIO_MODE_INPUT);
    esp_rom_delay_us(1);
    for (int i = 0; i < len; i++) out[i] = probe_read_byte();
    gpio_set_level((gpio_num_t)EPD_CS_PIN, 1);
    gpio_set_direction((gpio_num_t)EPD_MOSI_PIN, GPIO_MODE_OUTPUT);
}

static bool probe_ver_is_floating(const uint8_t ver[5])
{
    for (int i = 1; i < 5; i++) if (ver[i] != ver[0]) return false;
    return true;
}

static bool probe_match_uc81xx(const uint8_t ver[5], uint8_t flg)
{
    if (flg == 0x00 || flg == 0xFF) return false;
    if ((flg & 0x01) != 0x01) return false;
    return !probe_ver_is_floating(ver);
}

static bool probe_run_pass(uint8_t ver[5], uint8_t *flg, uint8_t rst_low_ms)
{
    gpio_set_direction((gpio_num_t)EPD_CS_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)EPD_CS_PIN, 1);
    gpio_set_direction((gpio_num_t)EPD_SCLK_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)EPD_SCLK_PIN, 0);
    gpio_set_direction((gpio_num_t)EPD_DC_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)EPD_DC_PIN, 0);
    gpio_set_direction((gpio_num_t)EPD_MOSI_PIN, GPIO_MODE_OUTPUT);
    gpio_set_direction((gpio_num_t)EPD_BUSY_PIN, GPIO_MODE_INPUT);

    gpio_set_direction((gpio_num_t)EPD_RST_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(2));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(rst_low_ms));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(30));

    uint8_t flg_byte = 0;
    probe_cmd_read(0x71, &flg_byte, 1);
    probe_cmd_read(0x70, ver, 5);
    if (flg) *flg = flg_byte;
    return probe_match_uc81xx(ver, flg_byte);
}

static xteink_ctrl_t probe_controller(void)
{
    uint8_t ver1[5] = {0}, ver2[5] = {0}, flg1 = 0;
    bool pass1 = probe_run_pass(ver1, &flg1, 1);
    vTaskDelay(pdMS_TO_TICKS(2));
    bool pass2 = probe_run_pass(ver2, NULL, pass1 ? 50 : 1);
    bool ver_agree = memcmp(ver1, ver2, sizeof(ver1)) == 0;
    bool confirmed = pass1 && pass2 && ver_agree;

    /* Release every probe pin to plain input so the SPI peripheral
     * (and the RST/BUSY gpio_config calls in display_init()) can
     * claim them cleanly afterward. */
    gpio_set_direction((gpio_num_t)EPD_SCLK_PIN, GPIO_MODE_INPUT);
    gpio_set_direction((gpio_num_t)EPD_MOSI_PIN, GPIO_MODE_INPUT);
    gpio_set_direction((gpio_num_t)EPD_CS_PIN,   GPIO_MODE_INPUT);
    gpio_set_direction((gpio_num_t)EPD_DC_PIN,   GPIO_MODE_INPUT);
    gpio_set_direction((gpio_num_t)EPD_RST_PIN,  GPIO_MODE_INPUT);

    if (!confirmed) {
        ESP_LOGI(TAG, "Display controller probe: SSD1677 (default)");
        return XTEINK_CTRL_SSD1677;
    }

    uint8_t lut_ver = ver2[2];
    if (lut_ver == 0x02 || lut_ver == 0x68 || lut_ver == 0x69) {
        ESP_LOGI(TAG, "Display controller probe: UC8279 (LUT_VER=0x%02X)", lut_ver);
        return XTEINK_CTRL_UC8279;
    }
    ESP_LOGI(TAG, "Display controller probe: UC8179 (LUT_VER=0x%02X)", lut_ver);
    return XTEINK_CTRL_UC8179;
}

/* ============================================================
 * SSD1677 (ported from Ssd1677Driver.cpp, ssd1677DefaultConfig() --
 * the Xteink X4 / X4 Pro defaults). Dual-RAM (BW=0x24, RED=0x26)
 * differential refresh, no mirror. The SDK's one-shot "Half"
 * first-paint optimization is skipped for simplicity -- the very
 * first flush after boot just uses Full.
 *
 * Both ssd1677_display_full() and ssd1677_display_fast() drive the
 * panel with the same differential (0xFC) waveform rather than the
 * SDK's separate absolute/Full (0xF7) one -- see ssd1677_display_full()
 * below. This was found and verified on the Waveshare
 * ESP32-S3-ePaper-3.97 board's identical SSD1677 registers
 * (display_ws_epd397.cpp), where 0xF7 (and repeated 0xC7) consistently
 * left black text visibly faded on real hardware while 0xFC did not;
 * it has not been separately verified against a real Xteink X4 Pro
 * SSD1677 unit, so revisit this if that combination turns out to
 * behave differently. ============================================================ */

static void ssd1677_set_ram_area_full(void)
{
    /* Data-entry: X increment, Y decrement (no mirror). Gates are
     * physically reversed on this panel, so the Y window is computed
     * from the bottom. */
    int y = 0, h = PANEL_HEIGHT, w = PANEL_WIDTH;
    int y_win = PANEL_HEIGHT - y - h; /* = 0 for the full-frame window */

    epd_cmd(0x11); epd_data1(0x01); /* DATA_ENTRY_MODE */

    epd_cmd(0x44); /* SET_RAM_X_RANGE */
    epd_data1(0x00); epd_data1(0x00);
    epd_data1((uint8_t)(((w - 1)) & 0xFF)); epd_data1((uint8_t)(((w - 1) >> 8) & 0xFF));

    epd_cmd(0x45); /* SET_RAM_Y_RANGE */
    epd_data1((uint8_t)((y_win + h - 1) & 0xFF)); epd_data1((uint8_t)(((y_win + h - 1) >> 8) & 0xFF));
    epd_data1((uint8_t)(y_win & 0xFF)); epd_data1((uint8_t)((y_win >> 8) & 0xFF));

    epd_cmd(0x4E); epd_data1(0x00); epd_data1(0x00); /* SET_RAM_X_COUNTER */

    epd_cmd(0x4F); /* SET_RAM_Y_COUNTER */
    epd_data1((uint8_t)((y_win + h - 1) & 0xFF)); epd_data1((uint8_t)(((y_win + h - 1) >> 8) & 0xFF));
}

static void ssd1677_init(void)
{
    static const uint8_t booster[5] = { 0xAE, 0xC7, 0xC3, 0xC0, 0x80 };

    epd_cmd(0x12); /* SOFT_RESET */
    vTaskDelay(pdMS_TO_TICKS(10));
    epd_wait_busy_active_high();

    epd_cmd(0x18); epd_data1(0x80); /* TEMP_SENSOR_CONTROL: internal */

    epd_cmd(0x0C); /* BOOSTER_SOFT_START */
    for (uint8_t b : booster) epd_data1(b);

    epd_cmd(0x01); /* DRIVER_OUTPUT_CONTROL: height - 1, scan byte */
    epd_data1((uint8_t)((PANEL_HEIGHT - 1) & 0xFF));
    epd_data1((uint8_t)(((PANEL_HEIGHT - 1) >> 8) & 0xFF));
    epd_data1(0x02);

    epd_cmd(0x3C); epd_data1(0x80); /* BORDER_WAVEFORM init value */

    ssd1677_set_ram_area_full();

    epd_cmd(0x46); epd_data1(0xF7); epd_wait_busy_active_high(); /* AUTO_WRITE_BW_RAM */
    epd_cmd(0x47); epd_data1(0xF7); epd_wait_busy_active_high(); /* AUTO_WRITE_RED_RAM */
}

static void ssd1677_refresh(uint8_t ctrl1, uint8_t seq)
{
    epd_cmd(0x21); epd_data1(ctrl1);            /* DISPLAY_UPDATE_CTRL1 */
    epd_cmd(0x3C); epd_data1(0xC0);              /* BORDER_WAVEFORM, all modes */
    epd_cmd(0x22); epd_data1(seq);               /* DISPLAY_UPDATE_CTRL2 */
    epd_cmd(0x20);                               /* MASTER_ACTIVATION */
    epd_wait_busy_active_high();
}

static void ssd1677_display_full(const uint8_t *fb)
{
    /* Reuse ssd1677_display_fast()'s 0xFC differential waveform
     * instead of the absolute Full (0xF7) one -- see the section
     * comment above. The controller's differential engine only
     * re-drives a pixel whose RAM_BW (new) bit differs from its
     * RAM_RED (previous-frame) bit, which is normally exactly the
     * point, but a *full* refresh needs every pixel re-driven
     * regardless, since pixels that ghosted without changing value are
     * the entire reason periodic full refreshes exist. Loading RAM_RED
     * with the bitwise complement of the new frame instead of the real
     * previous frame makes every pixel read as "changed" (old
     * black/new white or old white/new black), so the whole panel
     * gets the same crisp transition a partial update gives a single
     * character. */
    for (size_t i = 0; i < FRAMEBUFFER_BYTES; ++i) {
        s_fb_inv[i] = (uint8_t)~fb[i];
    }

    ssd1677_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES);      /* WRITE_RAM_BW = new frame */
    epd_cmd(0x26); epd_data(s_fb_inv, FRAMEBUFFER_BYTES); /* WRITE_RAM_RED = forced-different baseline */

    ssd1677_refresh(0x00 /* CTRL1_NORMAL, same differential mode as fast */, 0xFC);

    /* Re-sync both planes to the just-shown frame so the next fast
     * refresh diffs against a clean baseline (same as
     * ssd1677_display_fast()'s post-sync below). */
    ssd1677_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES);
    epd_cmd(0x26); epd_data(fb, FRAMEBUFFER_BYTES);
}

static void ssd1677_display_fast(const uint8_t *fb)
{
    ssd1677_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES); /* WRITE_RAM_BW = new frame */
    /* Single-buffer mode: RED already holds the previous frame from
     * the last refresh's post-sync below, so no pre-write here. */
    ssd1677_refresh(0x00 /* CTRL1_NORMAL */, 0xFC);

    /* Re-sync both planes to the just-shown frame so the next fast
     * refresh diffs against a clean baseline (Ssd1677Driver's
     * prev==nullptr post-sync path). */
    ssd1677_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES);
    epd_cmd(0x26); epd_data(fb, FRAMEBUFFER_BYTES);
}

static void ssd1677_deep_sleep(void)
{
    /* powerOffController(): unconditional, harmless even if the panel
     * already self-powered-down after its last refresh. */
    epd_cmd(0x3C); epd_data1(0x80);
    epd_cmd(0x22); epd_data1(0x03);
    epd_cmd(0x20);
    vTaskDelay(pdMS_TO_TICKS(200));
    epd_wait_busy_active_high();

    epd_cmd(0x10); epd_data1(0x03); /* DEEP_SLEEP mode 2 */
}

/* ============================================================
 * UC8179 (ported from Uc8179Driver.cpp, uc8179DefaultConfig()).
 * KW-mode DTM1(0x10)=OLD / DTM2(0x13)=NEW differential refresh via
 * PARTIAL_IN(0x91)/PARTIAL_OUT(0x92), OTP waveforms (no custom LUT).
 * Addressed as 800x600 (480 visible rows, padded, row order
 * reversed). ============================================================ */

static void uc8179_stream_plane(uint8_t ram_cmd, const uint8_t *fb)
{
    uint8_t *dst = s_scratch;
    for (int y = PANEL_HEIGHT - 1; y >= 0; y--) {
        memcpy(dst, fb + (size_t)y * PANEL_WIDTH_BYTES, PANEL_WIDTH_BYTES);
        dst += PANEL_WIDTH_BYTES;
    }
    memset(dst, 0xFF, (size_t)(UC81XX_TRES_HEIGHT - PANEL_HEIGHT) * PANEL_WIDTH_BYTES);
    epd_cmd(ram_cmd);
    epd_data(s_scratch, UC81XX_SCRATCH_BYTES);
}

static void uc8179_power_on_if_needed(void)
{
    if (s_uc81xx_screen_on) return;
    epd_cmd(0x04); /* POWER_ON */
    epd_wait_busy_uc_idle_high();
    s_uc81xx_screen_on = true;
}

static void uc8179_init(void)
{
    static const uint8_t btst[4] = { 0x25, 0x25, 0x3C, 0x25 };

    epd_cmd(0x00); epd_data1(0x3F); epd_data1(0x0A); /* PSR */

    epd_cmd(0x61); /* RESOLUTION: 800 x 600 (addressed) */
    epd_data1(0x03); epd_data1(0x20);
    epd_data1(0x02); epd_data1(0x58);

    epd_cmd(0x65); epd_data1(0); epd_data1(0); epd_data1(0); epd_data1(0); /* GATE_SOURCE_START */

    epd_cmd(0x03); epd_data1(0x20); /* PFS */
    epd_cmd(0x06); for (uint8_t b : btst) epd_data1(b); /* BOOSTER_SOFT_START */
    epd_cmd(0xE1); epd_data1(0x02); /* GATE_SCAN */
    epd_cmd(0xE3); epd_data1(0x22); /* POWER_SAVE */

    s_uc81xx_screen_on = false;
}

static void uc8179_display_full(const uint8_t *fb)
{
    uc8179_stream_plane(0x13, fb); /* NEW = fb */

    /* OLD = white (absolute GC waveform). Streamed from a SEPARATE
     * constant buffer, not by memset()-ing and reusing s_scratch: the
     * epd_data() call in uc8179_stream_plane() above queues its SPI/
     * DMA transfer asynchronously (esp_lcd_panel_io_tx_color(), with
     * trans_queue_depth > 1) and can return before the hardware has
     * actually finished reading s_scratch. Overwriting that same
     * buffer here, with no synchronization in between, raced the DMA
     * read of the just-queued NEW-plane transfer and corrupted it on
     * real hardware -- reproduced as roughly the lower 2/3 of the
     * panel (the majority of the 60000-byte transfer, streamed after
     * a fast CPU-side memset had already overwritten it to white)
     * never showing the actual document content. */
    epd_cmd(0x10); epd_data(s_white_scratch, UC81XX_SCRATCH_BYTES);

    epd_cmd(0x50); epd_data1(0x29); epd_data1(0x07); /* VCOM_DATA_INTERVAL, active */
    epd_cmd(0xE0); epd_data1(0x02);                  /* CCSET */
    epd_cmd(0xE5); epd_data1(0x1E);                  /* TSSET, full */
    epd_cmd(0x00); epd_data1(0x1F); epd_data1(0x0A); /* PSR: REG cleared -> OTP */

    uc8179_power_on_if_needed();
    epd_cmd(0x12); /* DISPLAY_REFRESH */
    epd_wait_busy_uc_idle_high();

    epd_cmd(0x50); epd_data1(0xA9); epd_data1(0x07); /* restore idle CDI */
    uc8179_stream_plane(0x10, fb); /* sync OLD <- just-shown frame */
}

static void uc8179_display_fast(const uint8_t *fb)
{
    uc8179_stream_plane(0x13, fb); /* NEW = fb; OLD already holds the previous frame */

    epd_cmd(0x50); epd_data1(0x29); epd_data1(0x07);
    epd_cmd(0xE0); epd_data1(0x02);
    epd_cmd(0xE5); epd_data1(0x5A); /* TSSET, fast -- the frame-rate lever */
    epd_cmd(0x00); epd_data1(0x1F); epd_data1(0x0A);
    epd_cmd(0x03); epd_data1(0x20); /* PFS re-assert, fast-only */
    epd_cmd(0xE1); epd_data1(0x02); /* gate-scan re-assert, fast-only */

    uc8179_power_on_if_needed();
    epd_cmd(0x91); /* PARTIAL_IN, whole-panel */
    epd_cmd(0x12); /* DISPLAY_REFRESH */
    epd_wait_busy_uc_idle_high();
    epd_cmd(0x92); /* PARTIAL_OUT */

    epd_cmd(0x50); epd_data1(0xA9); epd_data1(0x07);
    uc8179_stream_plane(0x10, fb); /* sync OLD <- just-shown frame */
}

static void uc8179_deep_sleep(void)
{
    if (s_uc81xx_screen_on) {
        epd_cmd(0x02); /* POWER_OFF */
        epd_wait_busy_uc_idle_high();
        s_uc81xx_screen_on = false;
    }
    epd_cmd(0x07); epd_data1(0xA5); /* DEEP_SLEEP */
}

/* ============================================================
 * UC8279 (ported from Uc8279X4Driver.cpp, uc8279X4DefaultConfig() --
 * the X4 Pro variant, NOT the X3's UC8279d). Same KW/DTM/PARTIAL_IN
 * paradigm as UC8179, but its own init (PSR 0x37/0x4D, PLL 0x0E,
 * 1-byte CDI) and a 120-gate scan offset on the 600-gate scan; rows
 * are streamed forward (not reversed) with padding before AND after
 * the visible window. Field-validated in the FreeInk SDK on real
 * hardware (2026-08-19, LUT_VER=0x02 unit).
 * ============================================================ */

static void uc8279_stream_plane(uint8_t ram_cmd, const uint8_t *fb)
{
    uint8_t *dst = s_scratch;
    memset(dst, 0xFF, (size_t)UC8279_GATE_OFFSET * PANEL_WIDTH_BYTES);
    dst += (size_t)UC8279_GATE_OFFSET * PANEL_WIDTH_BYTES;
    memcpy(dst, fb, FRAMEBUFFER_BYTES);
    dst += FRAMEBUFFER_BYTES;
    memset(dst, 0xFF, (size_t)(UC81XX_TRES_HEIGHT - UC8279_GATE_OFFSET - PANEL_HEIGHT) * PANEL_WIDTH_BYTES);
    epd_cmd(ram_cmd);
    epd_data(s_scratch, UC81XX_SCRATCH_BYTES);
}

static void uc8279_power_on_if_needed(void)
{
    if (s_uc81xx_screen_on) return;
    epd_cmd(0x04); /* POWER_ON */
    epd_wait_busy_uc_idle_high();
    s_uc81xx_screen_on = true;
}

static void uc8279_init(void)
{
    epd_cmd(0x00); epd_data1(0x37); epd_data1(0x4D); /* PSR */

    epd_cmd(0x61); /* RESOLUTION: 800 x 600 (addressed) */
    epd_data1(0x03); epd_data1(0x20);
    epd_data1(0x02); epd_data1(0x58);

    epd_cmd(0x65); epd_data1(0); epd_data1(0); epd_data1(0); epd_data1(0); /* GATE_SOURCE_START */

    epd_cmd(0x03); epd_data1(0x20); /* PFS */
#if !defined(CONFIG_DRAFTLING_MODEL_XTEINK_X4_CLASSIC)
    epd_cmd(0x30); epd_data1(0x0E); /* PLL -- X4 Pro only; the X4
                                    * Classic OEM init omits it
                                    * (FreeInk SDK xteink-x4c doc) */
#endif
    epd_cmd(0xE1); epd_data1(0x02); /* GATE_SCAN */

    s_uc81xx_screen_on = false;
}

static void uc8279_display_full(const uint8_t *fb)
{
    uc8279_stream_plane(0x13, fb); /* NEW = fb */

    /* OLD = white, from the separate constant buffer -- see the race
     * comment in uc8179_display_full(); the same hazard applies here. */
    epd_cmd(0x10); epd_data(s_white_scratch, UC81XX_SCRATCH_BYTES);

    epd_cmd(0x50); epd_data1(0x97);                  /* VCOM_DATA_INTERVAL, full (1 byte only) */
    epd_cmd(0xE0); epd_data1(0x02);                  /* CCSET */
    epd_cmd(0xE5); epd_data1(0x1E);                  /* TSSET, full */

    uc8279_power_on_if_needed();

    /* PSR must be rewritten AFTER POWER_ON to latch (POWER_ON reloads
     * MTP defaults) and right before the refresh command. */
    epd_cmd(0x00); epd_data1(0x17); epd_data1(0x4D); /* REG cleared -> OTP */
    epd_cmd(0x12); /* DISPLAY_REFRESH */
    epd_wait_busy_uc_idle_high();

    uc8279_stream_plane(0x10, fb); /* sync OLD <- just-shown frame */
}

static void uc8279_display_fast(const uint8_t *fb)
{
    uc8279_stream_plane(0x13, fb); /* NEW = fb; OLD already holds the previous frame */

    epd_cmd(0x50); epd_data1(0xD7);                  /* VCOM_DATA_INTERVAL, fast */
    epd_cmd(0xE0); epd_data1(0x02);
    epd_cmd(0xE5); epd_data1(0x5A);                  /* TSSET, fast */
    epd_cmd(0x03); epd_data1(0x20);                  /* PFS re-assert, fast-only */
    epd_cmd(0xE1); epd_data1(0x02);                  /* gate-scan re-assert, fast-only */

    uc8279_power_on_if_needed();

    const int x_end = PANEL_WIDTH - 1;
    const int y_start = UC8279_GATE_OFFSET;
    const int y_end = UC8279_GATE_OFFSET + PANEL_HEIGHT - 1;
    epd_cmd(0x91); /* PARTIAL_IN */
    epd_cmd(0x90); /* PARTIAL_WINDOW: full visible window, gate-offset addressed */
    epd_data1(0x00); epd_data1(0x00);
    epd_data1((uint8_t)((x_end >> 8) & 0xFF)); epd_data1((uint8_t)(x_end & 0xFF));
    epd_data1((uint8_t)((y_start >> 8) & 0xFF)); epd_data1((uint8_t)(y_start & 0xFF));
    epd_data1((uint8_t)((y_end >> 8) & 0xFF)); epd_data1((uint8_t)(y_end & 0xFF));
    epd_data1(0x01);

    epd_cmd(0x00); epd_data1(0x17); epd_data1(0x4D); /* PSR rewrite after PON + window */
    epd_cmd(0x12); /* DISPLAY_REFRESH */
    epd_wait_busy_uc_idle_high();
    epd_cmd(0x92); /* PARTIAL_OUT */

    uc8279_stream_plane(0x10, fb); /* sync OLD <- just-shown frame */
}

static void uc8279_deep_sleep(void)
{
    if (s_uc81xx_screen_on) {
        epd_cmd(0x02); /* POWER_OFF */
        epd_wait_busy_uc_idle_high();
        s_uc81xx_screen_on = false;
    }
    epd_cmd(0x07); epd_data1(0xA5); /* DEEP_SLEEP */
}

/* ---- Controller dispatch ---- */

static void ctrl_init(void)
{
    switch (s_ctrl) {
    case XTEINK_CTRL_SSD1677: ssd1677_init(); break;
    case XTEINK_CTRL_UC8179:  uc8179_init();  break;
    case XTEINK_CTRL_UC8279:  uc8279_init();  break;
    }
}

static void ctrl_display_full(const uint8_t *fb)
{
    switch (s_ctrl) {
    case XTEINK_CTRL_SSD1677: ssd1677_display_full(fb); break;
    case XTEINK_CTRL_UC8179:  uc8179_display_full(fb);  break;
    case XTEINK_CTRL_UC8279:  uc8279_display_full(fb);  break;
    }
}

static void ctrl_display_fast(const uint8_t *fb)
{
    switch (s_ctrl) {
    case XTEINK_CTRL_SSD1677: ssd1677_display_fast(fb); break;
    case XTEINK_CTRL_UC8179:  uc8179_display_fast(fb);  break;
    case XTEINK_CTRL_UC8279:  uc8279_display_fast(fb);  break;
    }
}

static void ctrl_deep_sleep(void)
{
    switch (s_ctrl) {
    case XTEINK_CTRL_SSD1677: ssd1677_deep_sleep(); break;
    case XTEINK_CTRL_UC8179:  uc8179_deep_sleep();  break;
    case XTEINK_CTRL_UC8279:  uc8279_deep_sleep();  break;
    }
}

#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
static void quick_param(const uint8_t *d, size_t n)
{
    esp_lcd_panel_io_tx_param(s_io, -1, d, n);
}

static bool quick_reinit(void)
{
    epd_reset_pulse(0);
    ssd1677_init();
    return true;
}
#endif

/* ============================================================
 * UC8179 fast refresh ("Refresh: fast"), XType's quick update for the
 * X4 Pro's UC8179 (github.com/arussellturner/XType, MIT, src/Hw.cpp):
 * the changed window, found by comparing the frame with the one on
 * the glass (s_uc_shown), is sent to NEW (DTM2) inside a PTL window
 * and driven with a custom LUT (registers 0x20-0x24, PSR REG=1) at the
 * fastest frame rate (PLL 0x0F, put back to 0x06 afterwards): "Type"
 * drives only the changing pixels, every 16th update and every window
 * over 4096 bytes "TypeHold" also holds the unchanged ones, and a
 * "Settle" pass over the panel follows 600 ms after typing stops.
 * Windows over 8192 bytes use the panel's OTP partial waveform
 * (uc8179_display_fast()), and the first update, Ctrl+R, a repaint
 * after display_clear() and the next large change after 250 updates
 * are clean full refreshes. Rails off (POWER_OFF) after 1.5 s idle.
 * Unlike epd_ssd1677_quick.cpp the update waits for BUSY (about
 * 30 ms + 5 ms a frame). Rows go to the controller bottom row first,
 * as in uc8179_stream_plane().
 * ============================================================ */
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)

static constexpr int      UCQ_FRAMES          = 12;   /* XType's X4 Pro default */
static constexpr int      UCQ_FRAME_SCALE     = 4;    /* PLL 0x0F frames per 50 Hz frame */
static constexpr uint8_t  UCQ_PLL_FAST        = 0x0F;
static constexpr uint8_t  UCQ_PLL_DEFAULT     = 0x06;
static constexpr size_t   UCQ_HOLD_BYTES      = 4096;
static constexpr size_t   UCQ_LARGE_BYTES     = 8192;
static constexpr int      UCQ_HOLD_EVERY      = 16;
static constexpr int      UCQ_BEFORE_CLEAN    = 250;
static constexpr uint32_t UCQ_SETTLE_AFTER_MS = 600;
static constexpr uint32_t UCQ_RAILS_OFF_MS    = 1500;
static constexpr uint32_t UCQ_BUSY_TIMEOUT_MS = 3000;

typedef enum { UCQ_LUT_NONE, UCQ_LUT_TYPE, UCQ_LUT_HOLD, UCQ_LUT_SETTLE } ucq_lut_t;

static bool        s_uc_quick = false;
static uint8_t    *s_uc_shown = NULL;
static ucq_lut_t   s_uc_lut = UCQ_LUT_NONE;
static bool        s_uc_clean_done = false;
static bool        s_uc_settle_pending = false;
static int         s_uc_since_hold = 0;
static int         s_uc_count = 0;
static uint32_t    s_uc_last_ms = 0;
static lv_timer_t *s_uc_timer = NULL;

static uint32_t ucq_now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void ucq_param(uint8_t cmd, const uint8_t *d, size_t n)
{
    esp_lcd_panel_io_tx_param(s_io, cmd, d, n);
}

static void ucq_param1(uint8_t cmd, uint8_t v) { ucq_param(cmd, &v, 1); }

/* BUSY_N: waits for the update to start (up to 50 ms), then for its
 * end. False on a timeout. */
static bool ucq_wait(bool for_start)
{
    int64_t t0 = esp_timer_get_time();
    if (for_start) {
        while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == 1 &&
               esp_timer_get_time() - t0 < 50 * 1000) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    } else {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    t0 = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == 0) {
        if (esp_timer_get_time() - t0 > (int64_t)UCQ_BUSY_TIMEOUT_MS * 1000) {
            ESP_LOGW(TAG, "UC8179 BUSY after %u ms", (unsigned)UCQ_BUSY_TIMEOUT_MS);
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return true;
}

static void ucq_rails_off(void)
{
    if (!s_uc81xx_screen_on) return;
    epd_cmd(0x02); /* POWER_OFF */
    (void)ucq_wait(true);
    s_uc81xx_screen_on = false;
}

static void ucq_load_lut(ucq_lut_t which)
{
    if (s_uc_lut == which) return;
    uint8_t sel[5] = {}; /* VCOM, WW, KW (black -> white), WK, KK */
    uint8_t p0 = UCQ_FRAMES, p1 = 0;
    if (which == UCQ_LUT_TYPE) {
        sel[2] = 0x80;
        sel[3] = 0x40;
    } else if (which == UCQ_LUT_HOLD) {
        p0 = UCQ_FRAME_SCALE;
        p1 = UCQ_FRAMES - UCQ_FRAME_SCALE;
        sel[1] = 0x80; /* white holds white (phase 0) */
        sel[2] = 0xA0; /* black -> white (phases 0, 1) */
        sel[3] = 0x50; /* white -> black (phases 0, 1) */
        sel[4] = 0x40; /* black holds black (phase 0) */
    } else {
        p0 = 4 * UCQ_FRAME_SCALE;
        sel[1] = 0x80;
        sel[4] = 0x40;
    }
    uint8_t lut[42] = {};
    lut[5] = 1; /* repeat */
    for (int i = 0; i < 5; ++i) {
        lut[0] = sel[i];
        lut[1] = p0;
        lut[2] = p1;
        ucq_param((uint8_t)(0x20 + i), lut, sizeof(lut));
    }
    s_uc_lut = which;
}

/* PTL in controller rows: frame row r is gate PANEL_HEIGHT - 1 - r. */
static void ucq_window(int col0, int row0, int cols, int rows)
{
    const uint16_t x0 = (uint16_t)(col0 * 8);
    const uint16_t x1 = (uint16_t)((col0 + cols) * 8 - 1);
    const uint16_t y0 = (uint16_t)(PANEL_HEIGHT - (row0 + rows));
    const uint16_t y1 = (uint16_t)(PANEL_HEIGHT - row0 - 1);
    const uint8_t w[9] = {
        (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xF8),
        (uint8_t)(x1 >> 8), (uint8_t)(x1 | 0x07),
        (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFF),
        (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF),
        0x01,
    };
    ucq_param(0x90, w, sizeof(w));
}

/* Sends the window of fb to a RAM plane, bottom row first, from
 * s_scratch (one queued transfer; the next command waits for it). */
static void ucq_send(uint8_t ram, const uint8_t *fb, int col0, int row0, int cols, int rows)
{
    uint8_t *dst = s_scratch;
    for (int r = row0 + rows - 1; r >= row0; --r) {
        memcpy(dst, fb + (size_t)r * PANEL_WIDTH_BYTES + col0, (size_t)cols);
        dst += cols;
    }
    epd_cmd(ram);
    epd_data(s_scratch, (size_t)cols * rows);
}

static void ucq_prepare(ucq_lut_t lut)
{
    ucq_param(0x00, (const uint8_t[]){ 0x3F, 0x0A }, 2); /* PSR: custom LUT */
    ucq_param1(0x03, 0x20);                               /* PFS */
    ucq_param1(0xE1, 0x02);                               /* GATE_SCAN */
    ucq_param(0x50, (const uint8_t[]){ 0x29, 0x07 }, 2);  /* CDI, active */
    ucq_param1(0xE0, 0x02);                               /* CCSET */
    ucq_param1(0xE5, 0x5A);                               /* TSSET, fast */
    ucq_param1(0x30, UCQ_PLL_FAST);
    ucq_load_lut(lut);
    if (!s_uc81xx_screen_on) {
        epd_cmd(0x04); /* POWER_ON */
        (void)ucq_wait(true);
        s_uc81xx_screen_on = true;
    }
}

/* One custom-LUT update of a window (whole panel for the settle pass,
 * cols == 0: nothing sent, both planes already hold the frame). */
static bool ucq_update(ucq_lut_t lut, const uint8_t *fb, int col0, int row0, int cols, int rows)
{
    epd_cmd(0x91); /* PARTIAL_IN */
    if (cols > 0) {
        ucq_window(col0, row0, cols, rows);
        ucq_send(0x13, fb, col0, row0, cols, rows);
    } else {
        ucq_window(0, 0, PANEL_WIDTH_BYTES, PANEL_HEIGHT);
    }
    ucq_prepare(lut);
    epd_cmd(0x12); /* DISPLAY_REFRESH */
    const bool ok = ucq_wait(true);
    ucq_param1(0x30, UCQ_PLL_DEFAULT);
    if (cols > 0) {
        ucq_window(col0, row0, cols, rows);
        ucq_send(0x10, fb, col0, row0, cols, rows); /* OLD <- shown */
        ucq_window(0, 0, PANEL_WIDTH_BYTES, PANEL_HEIGHT);
    }
    epd_cmd(0x92); /* PARTIAL_OUT */
    ucq_param(0x50, (const uint8_t[]){ 0xA9, 0x07 }, 2); /* CDI, idle */
    return ok;
}

static void ucq_clean(const uint8_t *fb)
{
    uc8179_display_full(fb);
    memcpy(s_uc_shown, fb, FRAMEBUFFER_BYTES);
    s_uc_lut = UCQ_LUT_NONE;
    s_uc_clean_done = true;
    s_uc_settle_pending = false;
    s_uc_since_hold = 0;
    s_uc_count = 0;
    s_uc_last_ms = ucq_now_ms();
}

/* The byte-aligned window that differs from the glass. */
static bool ucq_find_window(const uint8_t *fb, int *col0, int *row0, int *cols, int *rows)
{
    int r0 = -1, r1 = -1, c0 = PANEL_WIDTH_BYTES, c1 = -1;
    for (int r = 0; r < PANEL_HEIGHT; ++r) {
        const uint8_t *a = fb + (size_t)r * PANEL_WIDTH_BYTES;
        const uint8_t *b = s_uc_shown + (size_t)r * PANEL_WIDTH_BYTES;
        if (memcmp(a, b, PANEL_WIDTH_BYTES) == 0) continue;
        if (r0 < 0) r0 = r;
        r1 = r;
        int l = 0;
        while (a[l] == b[l]) ++l;
        int h = PANEL_WIDTH_BYTES - 1;
        while (a[h] == b[h]) --h;
        c0 = std::min(c0, l);
        c1 = std::max(c1, h);
    }
    if (r0 < 0) return false;
    *col0 = c0; *row0 = r0; *cols = c1 - c0 + 1; *rows = r1 - r0 + 1;
    return true;
}

static void ucq_timer_cb(lv_timer_t *t);

static void ucq_show(const uint8_t *fb, bool full)
{
    /* Created here, not in display_init(): that runs before lv_init(). */
    if (!s_uc_timer) s_uc_timer = lv_timer_create(ucq_timer_cb, 50, NULL);
    int col0 = 0, row0 = 0, cols = 0, rows = 0;
    const bool changed = ucq_find_window(fb, &col0, &row0, &cols, &rows);
    const size_t bytes = changed ? (size_t)cols * rows : 0;
    const bool large = bytes > UCQ_LARGE_BYTES;
    if (full || !s_uc_clean_done || (large && s_uc_count >= UCQ_BEFORE_CLEAN)) {
        ucq_clean(fb);
        return;
    }
    if (!changed) return;
    ++s_uc_count;
    bool ok;
    if (large) {
        uc8179_display_fast(fb); /* OTP partial over the panel */
        s_uc_lut = UCQ_LUT_NONE;
        s_uc_settle_pending = false;
        s_uc_since_hold = 0;
        ok = true;
    } else {
        bool hold = bytes > UCQ_HOLD_BYTES || ++s_uc_since_hold >= UCQ_HOLD_EVERY;
        if (hold) s_uc_since_hold = 0;
        ok = ucq_update(hold ? UCQ_LUT_HOLD : UCQ_LUT_TYPE, fb, col0, row0, cols, rows);
        s_uc_settle_pending = true;
    }
    memcpy(s_uc_shown, fb, FRAMEBUFFER_BYTES);
    s_uc_last_ms = ucq_now_ms();
    if (!ok) s_uc_clean_done = false; /* the next update is a clean one */
}

static void ucq_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_initialized || !s_uc_quick) return;
    const uint32_t since = ucq_now_ms() - s_uc_last_ms;
    if (s_uc_settle_pending && since >= UCQ_SETTLE_AFTER_MS) {
        s_uc_settle_pending = false;
        s_uc_since_hold = 0;
        if (!ucq_update(UCQ_LUT_SETTLE, NULL, 0, 0, 0, 0)) s_uc_clean_done = false;
    } else if (s_uc81xx_screen_on && since >= UCQ_RAILS_OFF_MS) {
        ucq_rails_off();
    }
}

static bool ucq_init(void)
{
    if (!s_uc_shown) {
        s_uc_shown = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_uc_shown) return false;
    memset(s_uc_shown, 0xFF, FRAMEBUFFER_BYTES);
    s_uc_lut = UCQ_LUT_NONE;
    s_uc_clean_done = s_uc_settle_pending = false;
    s_uc_since_hold = s_uc_count = 0;
    s_uc_last_ms = ucq_now_ms();
    ESP_LOGI(TAG, "UC8179 quick refresh, %d frames", UCQ_FRAMES);
    return true;
}

#endif /* CONFIG_DRAFTLING_EPD_SSD1677_QUICK */

/* ---- Front-light (dual-channel PWM) ---- */

#if defined(CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT)

static void backlight_pwm_init(void)
{
    if (s_bl_inited) return;
    /* Both front-light channels on one timer, off until set. */
    bl_ledc_setup(FRONTLIGHT_COOL_PIN, BL_LEDC_TIMER, BL_LEDC_CHANNEL_COOL,
                  BL_LEDC_DUTY_RES, BL_LEDC_FREQ_HZ, LEDC_AUTO_CLK, 0);
    bl_ledc_setup(FRONTLIGHT_WARM_PIN, BL_LEDC_TIMER, BL_LEDC_CHANNEL_WARM,
                  BL_LEDC_DUTY_RES, BL_LEDC_FREQ_HZ, LEDC_AUTO_CLK, 0);
    s_bl_inited = true;
}

extern "C" void display_set_backlight(int percent)
{
    if (!s_bl_inited) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    uint32_t duty = bl_ledc_percent_duty(percent, BL_LEDC_DUTY_MAX);
    bl_ledc_write(BL_LEDC_CHANNEL_COOL, duty);
    bl_ledc_write(BL_LEDC_CHANNEL_WARM, duty);
}

#else  /* !CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT -- Xteink X4 Classic */

static inline void backlight_pwm_init(void) {}

/* No front-light on this board. Kept as a no-op so the editor's
 * Ctrl+B / Settings path links even though its callers are compiled
 * out (matches display_ssd1683.cpp). */
extern "C" void display_set_backlight(int /*percent*/) {}

#endif /* CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT */

/* ---- display.h public API ---- */

extern "C" void display_set_shared_i2c_bus(void * /*bus_handle*/)
{
    /* This backend does not use I2C; the touchscreen and CW2017
     * battery backends get the shared bus directly from main.cpp. */
}

extern "C" void display_init(int, int, int, int, int, int, int width, int height)
{
    if (s_initialized) return;

    s_fb = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb) s_fb = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_8BIT);
    s_scratch = (uint8_t *)heap_caps_malloc(UC81XX_SCRATCH_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_scratch) s_scratch = (uint8_t *)heap_caps_malloc(UC81XX_SCRATCH_BYTES, MALLOC_CAP_8BIT);
    /* Separate, constant all-white buffer for the OLD-plane write in
     * uc8179/uc8279_display_full() -- see the race-condition comment
     * there. Never mutated after this point. */
    s_white_scratch = (uint8_t *)heap_caps_malloc(UC81XX_SCRATCH_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_white_scratch) s_white_scratch = (uint8_t *)heap_caps_malloc(UC81XX_SCRATCH_BYTES, MALLOC_CAP_8BIT);
    s_fb_inv = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb_inv) s_fb_inv = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_8BIT);
    if (!s_fb || !s_scratch || !s_white_scratch || !s_fb_inv) {
        ESP_LOGE(TAG, "Framebuffer/scratch allocation failed");
        return;
    }
    memset(s_fb, 0xFF, FRAMEBUFFER_BYTES);
    memset(s_white_scratch, 0xFF, UC81XX_SCRATCH_BYTES);

    s_width = PANEL_WIDTH;
    s_height = PANEL_HEIGHT;
    if (width != s_width || height != s_height) {
        ESP_LOGW(TAG, "Configured size %dx%d differs from panel %dx%d",
                 width, height, s_width, s_height);
    }

    /* Identify the panel controller before the SPI peripheral claims
     * the pins -- see the probe_* functions above. */
    s_ctrl = probe_controller();

    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num   = EPD_MOSI_PIN;
    bus_cfg.miso_io_num   = -1;
    bus_cfg.sclk_io_num   = EPD_SCLK_PIN;
    bus_cfg.quadwp_io_num = -1;
    bus_cfg.quadhd_io_num = -1;
    bus_cfg.max_transfer_sz = UC81XX_SCRATCH_BYTES;
    ESP_ERROR_CHECK(spi_bus_initialize(XTEINK_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.dc_gpio_num       = (gpio_num_t)EPD_DC_PIN;
    io_cfg.cs_gpio_num       = (gpio_num_t)EPD_CS_PIN;
    io_cfg.pclk_hz           = XTEINK_SPI_CLOCK_HZ;
    io_cfg.lcd_cmd_bits      = 8;
    io_cfg.lcd_param_bits    = 8;
    io_cfg.spi_mode          = 0;
    io_cfg.trans_queue_depth = 4;
    io_cfg.flags.psram_dma_direct = 1;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)XTEINK_SPI_HOST, &io_cfg, &s_io));

    gpio_config_t rst_cfg = {};
    rst_cfg.intr_type    = GPIO_INTR_DISABLE;
    rst_cfg.mode         = GPIO_MODE_OUTPUT;
    rst_cfg.pin_bit_mask = (1ULL << EPD_RST_PIN);
    gpio_config(&rst_cfg);

    gpio_config_t busy_cfg = {};
    busy_cfg.intr_type    = GPIO_INTR_DISABLE;
    busy_cfg.mode         = GPIO_MODE_INPUT;
    busy_cfg.pin_bit_mask = (1ULL << EPD_BUSY_PIN);
    gpio_config(&busy_cfg);

    /* UC8179/UC8279 begin() with a 50 ms extra settle after reset;
     * SSD1677 uses none (its own SOFT_RESET command handles the
     * logical reset with its own delay). */
    epd_reset_pulse((s_ctrl == XTEINK_CTRL_SSD1677) ? 0 : 50);
    ctrl_init();

    backlight_pwm_init();

    s_needs_initial_full = true;
    s_force_full = true;
    s_partial_count = 0;
    epd_fb_clear_dirty(&s_epdfb);
    s_initialized = true;

#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
    if (s_ctrl == XTEINK_CTRL_SSD1677 && display_refresh_fast()) {
        epd_quick_cfg_t qc = {};
        qc.cmd = epd_cmd;
        qc.param = quick_param;
        qc.data = epd_data;
        qc.busy_gpio = EPD_BUSY_PIN;
        qc.width = PANEL_WIDTH;
        qc.height = PANEL_HEIGHT;
        qc.type_frames = CONFIG_DRAFTLING_EPD_QUICK_FRAMES;
        qc.reinit = quick_reinit;
        s_quick = epd_quick_init(&qc);
    } else if (s_ctrl == XTEINK_CTRL_UC8179 && display_refresh_fast()) {
        s_uc_quick = ucq_init();
    }
#endif

    ESP_LOGI(TAG, "Xteink X4 e-paper initialized (%dx%d, controller=%d)",
             s_width, s_height, (int)s_ctrl);
}

extern "C" void display_clear(uint8_t color)
{
    if (!s_initialized || !s_fb) return;
    memset(s_fb, color ? 0xFF : 0x00, FRAMEBUFFER_BYTES);
    epd_fb_mark_dirty(&s_epdfb, 0, 0, s_width, s_height);
    s_force_full = true;
}

extern "C" void display_set_pixel(uint16_t x, uint16_t y, uint8_t color)
{
    if (!s_initialized || !s_fb) return;
    int px = (int)x + EPD_MARGIN_LEFT;
    int py = (int)y + EPD_MARGIN_TOP;
    epd_fb_fill_rect(&s_epdfb, px, py, 1, 1, color == 0);
    epd_fb_mark_dirty(&s_epdfb, px, py, 1, 1);
}

extern "C" bool display_push_rgb565(int x, int y, int w, int h, const void *color_map)
{
    if (!s_initialized || !s_fb || !color_map || w <= 0 || h <= 0) return false;
    int ox = x + EPD_MARGIN_LEFT;
    int oy = y + EPD_MARGIN_TOP;
    epd_fb_push_rgb565(&s_epdfb, ox, oy, w, h, color_map);
    return true;
}

extern "C" void display_set_partial_clip(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        return;
    }
    int ox = x + EPD_MARGIN_LEFT;
    int oy = y + EPD_MARGIN_TOP;
    s_clip_x0 = std::max(0, ox);
    s_clip_y0 = std::max(0, oy);
    s_clip_x1 = std::min(s_width  - 1, ox + w - 1);
    s_clip_y1 = std::min(s_height - 1, oy + h - 1);
}

extern "C" void display_flush(void)
{
    if (!s_initialized || !s_fb) return;
    if (s_dirty_x0 < 0) return;

#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
    if (s_quick) {
        /* The engine compares the whole frame with the glass, so the
         * dirty box and the typing clip are not needed. */
        epd_fb_clear_dirty(&s_epdfb);
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        epd_quick_show(s_fb, s_force_full);
        s_force_full = false;
        return;
    }
    if (s_uc_quick) {
        epd_fb_clear_dirty(&s_epdfb);
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        ucq_show(s_fb, s_force_full);
        s_force_full = false;
        return;
    }
#endif

    int x0 = s_dirty_x0, y0 = s_dirty_y0, x1 = s_dirty_x1, y1 = s_dirty_y1;
    epd_fb_clear_dirty(&s_epdfb);

    if (s_clip_x0 >= 0 && s_clip_y0 >= 0 && s_clip_x1 >= s_clip_x0 && s_clip_y1 >= s_clip_y0) {
        x0 = std::max(x0, s_clip_x0);
        y0 = std::max(y0, s_clip_y0);
        x1 = std::min(x1, s_clip_x1);
        y1 = std::min(y1, s_clip_y1);
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
    }

    if (x1 < x0 || y1 < y0) {
        s_force_full = false;
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        return;
    }

    long dirty_area = (long)(x1 - x0 + 1) * (y1 - y0 + 1);
    bool huge = dirty_area * 4 > (long)s_width * s_height * 3;
    bool do_full = s_needs_initial_full || s_force_full || huge ||
                   s_partial_count >= XTEINK_FULL_REFRESH_INTERVAL;

    if (do_full) {
        ctrl_display_full(s_fb);
        s_partial_count = 0;
        s_needs_initial_full = false;
    } else {
        ctrl_display_fast(s_fb);
        s_partial_count++;
    }

    s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
    s_force_full = false;
}

extern "C" void display_full_refresh(void)
{
    if (!s_initialized) return;
    s_force_full = true;
    s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
    epd_fb_mark_dirty(&s_epdfb, 0, 0, s_width, s_height);
    display_flush();
}

extern "C" void display_request_full_refresh(void)
{
    if (!s_initialized) return;
    s_force_full = true;
}

extern "C" void display_sleep(void)
{
    /* E-paper retains its image without power; nothing to do. */
}

extern "C" void display_wake(void)
{
}

extern "C" void display_deep_sleep_prepare(void)
{
#if defined(CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT)
    if (s_bl_inited) {
        bl_ledc_write(BL_LEDC_CHANNEL_COOL, 0);
        bl_ledc_write(BL_LEDC_CHANNEL_WARM, 0);
    }
    for (int pin : { FRONTLIGHT_COOL_PIN, FRONTLIGHT_WARM_PIN }) {
        gpio_hold_dis((gpio_num_t)pin);
        gpio_reset_pin((gpio_num_t)pin);
        gpio_set_direction((gpio_num_t)pin, GPIO_MODE_OUTPUT);
        gpio_set_level((gpio_num_t)pin, 0);
        gpio_hold_en((gpio_num_t)pin);
    }
#endif

    if (s_initialized) {
        bool asleep = false;
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
        if (s_quick) asleep = epd_quick_prepare_sleep();
#endif
        if (!asleep) ctrl_deep_sleep();
    }
    s_initialized = false;
}

#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
/* The UC8279 units have the standard method only. */
extern "C" bool display_fast_refresh_supported(void)
{
    return s_ctrl == XTEINK_CTRL_SSD1677 || s_ctrl == XTEINK_CTRL_UC8179;
}
#endif


const char *display_controller_name(void)
{
    switch (s_ctrl) {
    case XTEINK_CTRL_UC8179: return "UC8179";
    case XTEINK_CTRL_UC8279: return "UC8279";
    default:                 return "SSD1677";
    }
}

#endif /* CONFIG_DRAFTLING_DISPLAY_XTEINK_EPD */
