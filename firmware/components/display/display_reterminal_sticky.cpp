#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_RETERMINAL_STICKY)

/*
 * Seeed Studio reTerminal Sticky SPI e-paper backend.
 *
 * https://www.seeedstudio.com/sticky/docs/en/device-guide/hardware-overview/
 * -- a 3.97" 800x480 black/white e-paper panel driven directly over
 * SPI. Pin numbers come from Seeed's own hardware-overview page and
 * the FreeInk SDK's `STICKY` BoardProfile
 * (https://github.com/Free-Ink/freeink-sdk, MIT licensed), which
 * agree; see main/boards/seeed_reterminal_sticky.h.
 *
 * Panel: 800x480, no mirror. SPI: SCLK=13, MOSI=14, MISO=12, CS=15,
 * DC=16, RST=17, BUSY=18, panel power-enable EP_PWR_EN=47
 * (active-high plain GPIO, no PMIC). The bus is shared with the
 * MicroSD card (CS=8), which main.cpp powers and deselects before
 * display_init() runs: with the card unpowered, the panel never
 * received a usable image. No front-light.
 *
 * Controller: Sticky units ship with either an SSD1677 or an SSD2677
 * (Seeed_GFX2's Driver_Sticky_Auto); sticky_detect_controller() tells
 * them apart by a chip-ID read (command 0x70) or, where the panel SDO
 * is not wired to MISO, by BUSY polarity after reset.
 *
 * Both controllers have two refresh methods, chosen by the user (F1 ->
 * Settings -> Display -> "Refresh", display_refresh_mode.h, frozen at
 * boot):
 *
 *   - standard:
 *     - SSD1677: the same reset timing, booster, borders and 0xFC
 *       refresh sequences as display_ws_epd397.cpp (full refresh = RED
 *       loaded with the inverse frame), the standard SSD1677 method in
 *       AGENTS.md;
 *     - SSD2677: ported from Seeed_GFX2's Driver_SSD2677.cpp, with the
 *       frame turned 180 degrees; see the section below.
 *     Only the first refresh after power-on is a full one; every later
 *     refresh is a fast one (display_flush()).
 *   - fast (the default): SolarOS's pulse mode on either controller,
 *     see the block comment above pulse_start().
 *
 * SPI clock: a conservative 10 MHz (the vendor peripheral demo's
 * value) because the bus is shared with the SD card.
 */

#include <algorithm>
#include <cstring>

#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_lcd_panel_io.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "display.h"
#include "epd_fb.h"
#include "display_margins.h"
#include "display_refresh_mode.h"
#include "epd_pulse.h"
#include "epd_ssd1677_pulse.h"

static const char *TAG = "DisplayReterminalSticky";

/* ---- Panel geometry ---- */
#define PANEL_WIDTH         800
#define PANEL_HEIGHT        480
#define PANEL_WIDTH_BYTES   (PANEL_WIDTH / 8)
#define FRAMEBUFFER_BYTES   (PANEL_WIDTH_BYTES * PANEL_HEIGHT)

/* ---- Pins. This backend is used by exactly one board, so the pins
 * are hard-coded here rather than threaded through a board header --
 * matching display_ws_epd397.cpp / display_ili9341.cpp /
 * display_xteink_epd.cpp. MISO is wired (unlike display_ws_epd397.cpp)
 * because the MicroSD card shares this SPI bus -- see
 * main/boards/seeed_reterminal_sticky.h. ---- */
#define EPD_SCLK_PIN         13
#define EPD_MOSI_PIN         14
#define EPD_MISO_PIN         12
#define EPD_CS_PIN           15
#define EPD_DC_PIN           16
#define EPD_RST_PIN          17
#define EPD_BUSY_PIN         18
#define EPD_PWR_EN_PIN       47

#define STICKY_SPI_HOST      SPI2_HOST
/* See the file header comment: conservative 10 MHz, matching the
 * vendor peripheral demo, because this bus is shared with the SD
 * card. Revisit once real hardware confirms the bus tolerates more. */
#define STICKY_SPI_CLOCK_HZ  (10 * 1000 * 1000)

/* On enclosures whose cover overlaps the panel (user-adjustable via
 * Settings -> Screen margins, zero by default -- see
 * display_margins.h), every incoming coordinate (from LVGL, already
 * rendering at the margin-shrunk DISPLAY_LOGICAL_WIDTH/HEIGHT -- see
 * app_config.h) is offset by the left/top margin before it is
 * written into the physical panel framebuffer. */
#define EPD_MARGIN_LEFT      display_margin_left()
#define EPD_MARGIN_TOP       display_margin_top()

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
/* SSD2677: previous frame. */
static uint8_t  *s_prev = NULL;
static bool      s_initialized = false;
/* The user's refresh method for this session (see the top of the
 * file); true = fast, the pulse engine (epd_pulse.h) runs the panel. */
static bool      s_fast = false;
/* Fast method: the next frame is a clean refresh (Ctrl+R, after
 * display_clear()). */
static bool      s_fast_full = false;
/* SSD1677: the last frame sent to the panel. RED RAM is synchronized
 * from this snapshot after each differential refresh completes. */
static uint8_t  *s_shown = NULL;
static bool      s_refresh_pending = false;
static bool      s_ram_stale = false;
static int       s_pending_col0 = 0;
static int       s_pending_row0 = 0;
static int       s_pending_cols = PANEL_WIDTH_BYTES;
static int       s_pending_rows = PANEL_HEIGHT;

/* Sticky units ship with one of two panel controllers, mixed in
 * production (Seeed_GFX2's Driver_Sticky_Auto): an SSD1677, or an
 * SSD2677 -- an UltraChip-style command set with 2-bit pixel data and
 * no RAM windows. Both sit on identical wiring but drive BUSY with
 * opposite polarity (SSD1677 busy HIGH, SSD2677 busy LOW), which is
 * also how sticky_detect_controller() tells them apart. */
typedef enum {
    STICKY_CTRL_SSD1677,
    STICKY_CTRL_SSD2677,
} sticky_ctrl_t;
static sticky_ctrl_t s_ctrl = STICKY_CTRL_SSD1677;

/* SSD2677 only: the frame currently on the glass (the "old" half of
 * each fast-refresh transition pair), the 2bpp transfer buffer, the
 * waveform currently latched (0 = none) and whether the panel's
 * driving voltages are on (fast refreshes leave them on). */
#define SSD2677_TX_BYTES     (FRAMEBUFFER_BYTES * 2)
static uint8_t  *s_tx = NULL;
static uint8_t   s_ssd2677_latched = 0;
static bool      s_ssd2677_powered = false;
static bool      s_needs_initial_full = true;

static int s_clip_x0 = -1, s_clip_y0 = -1, s_clip_x1 = -1, s_clip_y1 = -1;

/* ---- SPI command/data framing (esp_lcd_panel_io_spi) -- same
 * pattern as display_ws_epd397.cpp's epd_cmd()/epd_data1()/epd_data(). */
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

/* Parameter bytes sent before the call returns (stack buffers). */
static inline void epd_param(const uint8_t *d, size_t n)
{
    esp_lcd_panel_io_tx_param(s_io, -1, d, n);
}

/* Busy while HIGH on the SSD1677, while LOW on the SSD2677. */
/* Returns false (and logs) when BUSY did not clear within timeout_ms. */
static bool epd_wait_busy_ms(int timeout_ms)
{
    int busy_level = (s_ctrl == STICKY_CTRL_SSD2677) ? 0 : 1;
    int64_t start = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == busy_level) {
        vTaskDelay(pdMS_TO_TICKS(1));
        if (esp_timer_get_time() - start > (int64_t)timeout_ms * 1000) {
            ESP_LOGW(TAG, "BUSY still active after %d ms", timeout_ms);
            return false;
        }
    }
    return true;
}

static void epd_wait_busy(void)
{
    (void)epd_wait_busy_ms(30 * 1000);
}

static void epd_reset_pulse(void)
{
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
}

/* ============================================================
 * SSD1677 register sequence (dual-RAM BW=0x24 / RED=0x26 differential
 * refresh) -- same as display_ws_epd397.cpp.
 * ============================================================ */

static void sticky_set_ram_area(int x, int y, int w, int h)
{
    /* Data-entry: X increment, Y decrement (no mirror). Gates are
     * addressed from the bottom, so the Y window is computed from
     * the bottom. */
    int y_win = PANEL_HEIGHT - y - h;
    int y_top = y_win + h - 1;
    int x_end = x + w - 1;

    epd_cmd(0x11); epd_data1(0x01); /* DATA_ENTRY_MODE */

    epd_cmd(0x44); /* SET_RAM_X_RANGE */
    epd_data1((uint8_t)(x & 0xFF)); epd_data1((uint8_t)((x >> 8) & 0xFF));
    epd_data1((uint8_t)(x_end & 0xFF)); epd_data1((uint8_t)((x_end >> 8) & 0xFF));

    epd_cmd(0x45); /* SET_RAM_Y_RANGE */
    epd_data1((uint8_t)(y_top & 0xFF)); epd_data1((uint8_t)((y_top >> 8) & 0xFF));
    epd_data1((uint8_t)(y_win & 0xFF)); epd_data1((uint8_t)((y_win >> 8) & 0xFF));

    epd_cmd(0x4E); epd_data1((uint8_t)(x & 0xFF)); epd_data1((uint8_t)((x >> 8) & 0xFF));

    epd_cmd(0x4F); /* SET_RAM_Y_COUNTER */
    epd_data1((uint8_t)(y_top & 0xFF)); epd_data1((uint8_t)((y_top >> 8) & 0xFF));
}

static void sticky_set_ram_area_full(void)
{
    sticky_set_ram_area(0, 0, PANEL_WIDTH, PANEL_HEIGHT);
}

static void sticky_send_window(uint8_t ram_command, const uint8_t *fb,
                              int col0, int row0, int cols, int rows)
{
    epd_cmd(ram_command);
    for (int row = row0; row < row0 + rows; ++row) {
        epd_data(fb + (size_t)row * PANEL_WIDTH_BYTES + col0, (size_t)cols);
    }
}

/* BUSY bound for the controller init sequences. Each step takes a few
 * ms to tens of ms; a timeout means the other controller is fitted
 * (see display_init()). */
#define STICKY_INIT_BUSY_MS 2000

static bool sticky_ctrl_init(void)
{
    static const uint8_t booster[5] = { 0xAE, 0xC7, 0xC3, 0xC0, 0x80 };

    epd_cmd(0x12); /* SOFT_RESET */
    vTaskDelay(pdMS_TO_TICKS(10));
    if (!epd_wait_busy_ms(STICKY_INIT_BUSY_MS)) return false;

    epd_cmd(0x18); epd_data1(0x80); /* TEMP_SENSOR_CONTROL: internal */

    epd_cmd(0x0C); /* BOOSTER_SOFT_START */
    for (uint8_t b : booster) epd_data1(b);

    epd_cmd(0x01); /* DRIVER_OUTPUT_CONTROL: height - 1, scan byte */
    epd_data1((uint8_t)((PANEL_HEIGHT - 1) & 0xFF));
    epd_data1((uint8_t)(((PANEL_HEIGHT - 1) >> 8) & 0xFF));
    epd_data1(0x02);

    epd_cmd(0x3C); epd_data1(0x80); /* BORDER_WAVEFORM init value */

    sticky_set_ram_area_full();

    epd_cmd(0x46); epd_data1(0xF7); /* AUTO_WRITE_BW_RAM */
    if (!epd_wait_busy_ms(STICKY_INIT_BUSY_MS)) return false;
    epd_cmd(0x47); epd_data1(0xF7); /* AUTO_WRITE_RED_RAM */
    return epd_wait_busy_ms(STICKY_INIT_BUSY_MS);
}

/* Starts the refresh and returns without waiting for it: the
 * waveform takes about 0.2 s, and blocking here would block the LVGL task
 * (this runs from its flush callback), so touch input would not be
 * polled and the second tap of a double-tap would be lost.
 * sticky_wait_idle() waits before the next command. */
static void sticky_refresh(uint8_t sequence, int col0, int row0,
                           int cols, int rows, bool red_stale)
{
    epd_cmd(0x21); epd_data1(0x00); /* DISPLAY_UPDATE_CTRL1 */
    epd_cmd(0x3C); epd_data1(0xC0); /* BORDER_WAVEFORM, all modes */
    epd_cmd(0x22); epd_data1(sequence); /* DISPLAY_UPDATE_CTRL2 */
    epd_cmd(0x20);                  /* MASTER_ACTIVATION */
    vTaskDelay(pdMS_TO_TICKS(2));   /* let BUSY rise */
    s_refresh_pending = true;
    s_ram_stale = red_stale;
    s_pending_col0 = col0;
    s_pending_row0 = row0;
    s_pending_cols = cols;
    s_pending_rows = rows;
}

/* Finish an asynchronous SSD1677 refresh and synchronize both controller
 * RAM planes for the window now shown on glass. */
static void sticky_complete_refresh(void)
{
    s_refresh_pending = false;
    if (s_ram_stale) {
        sticky_set_ram_area(s_pending_col0 * 8, s_pending_row0,
                            s_pending_cols * 8, s_pending_rows);
        sticky_send_window(0x24, s_shown, s_pending_col0, s_pending_row0,
                           s_pending_cols, s_pending_rows);
        sticky_set_ram_area(s_pending_col0 * 8, s_pending_row0,
                            s_pending_cols * 8, s_pending_rows);
        sticky_send_window(0x26, s_shown, s_pending_col0, s_pending_row0,
                           s_pending_cols, s_pending_rows);
        s_ram_stale = false;
    }
}

/* Waits for any outstanding update and synchronizes its changed window
 * before the next differential update. */
static void sticky_wait_idle(void)
{
    if (s_refresh_pending) {
        epd_wait_busy();
        sticky_complete_refresh();
    }
}

/* Standard method: CTRL1 normal, border 0xC0 and the 0xFC
 * differential sequence, as display_ws_epd397.cpp does; a full refresh
 * differs only in loading RED with the inverse of the new frame. Fast:
 * RED already holds the previous frame (sticky_wait_idle() re-syncs
 * both planes to it). */
static void sticky_display_std(const uint8_t *fb, bool full)
{
    sticky_wait_idle();

    /* sticky_wait_idle() may have queued writes from s_shown; this
     * sends commands, which waits for the queued transfers to finish,
     * so s_shown is free to overwrite below. */
    sticky_set_ram_area_full();

    /* Snapshot the frame: the SPI transfers below are queued, and LVGL
     * may change fb again once this returns. The last command sent
     * here (in sticky_refresh()) drains the queue. */
    memcpy(s_shown, fb, FRAMEBUFFER_BYTES);

    epd_cmd(0x24); epd_data(s_shown, FRAMEBUFFER_BYTES); /* WRITE_RAM_BW = new frame */
    if (full) {
        /* RED = inverse of the new frame, so every pixel reads as
         * changed and is re-driven by the differential waveform. The
         * SSD2677's previous-frame buffer is free on the SSD1677. */
        for (size_t i = 0; i < FRAMEBUFFER_BYTES; ++i) {
            s_prev[i] = (uint8_t)~s_shown[i];
        }
        epd_cmd(0x26); epd_data(s_prev, FRAMEBUFFER_BYTES); /* WRITE_RAM_RED */
    }
    sticky_refresh(0xFC, 0, 0, PANEL_WIDTH_BYTES, PANEL_HEIGHT, true);
}

/* ============================================================
 * SSD2677 register sequence, ported from Seeed_GFX2's
 * Driver_SSD2677.cpp (aligned with the Sticky product firmware's
 * seeed_epaper/driver/ssd2677.c). Pixels are sent through DTM1 (0x10)
 * as 2-bit codes, 0b00 = black, 0b11 = white. A full refresh sends the
 * new frame; a fast refresh sends (old << 1 | new) transition pairs
 * under the partial waveform, so unchanged pixels are not driven. The
 * controller has no window registers: every refresh sends the whole
 * frame. Rows go bottom to top (the picture is turned 180 degrees from
 * Seeed's SSD2677 config, which showed it upside down on hardware).
 * ============================================================ */

/* Seeed falls back to 25 C whenever the panel's temperature cannot be
 * read back (MISO is shared with the SD card and not wired to the
 * panel SDO on every unit); this driver never reads it. */
#define SSD2677_WAVEFORM_FULL     0xEE  /* 21-30 C full-refresh bucket */
#define SSD2677_WAVEFORM_PARTIAL  0x19  /* 21-30 C partial bucket */

/* Expand 8 mono pixels (bit 1 = white, MSB leftmost) into two bytes of
 * 2-bit pairs; with `prev` set, each pair is (old << 1 | new). */
static inline void ssd2677_pack(uint8_t prev, uint8_t cur, bool diff,
                                uint8_t *o0, uint8_t *o1)
{
    uint16_t out = 0;
    for (int bit = 0; bit < 8; ++bit) {
        uint8_t n = (uint8_t)((cur >> (7 - bit)) & 1);
        uint8_t pair = diff ? (uint8_t)((((prev >> (7 - bit)) & 1) << 1) | n)
                            : (uint8_t)(n ? 0x03 : 0x00);
        out |= (uint16_t)pair << (14 - bit * 2);
    }
    *o0 = (uint8_t)(out >> 8);
    *o1 = (uint8_t)(out & 0xFF);
}

static void ssd2677_send_frame(const uint8_t *fb, const uint8_t *prev)
{
    uint8_t *o = s_tx;
    /* Rows bottom to top, columns left to right: Seeed's orientation
     * (rows top to bottom, each mirrored) showed the picture upside
     * down on a Sticky with an SSD2677. */
    for (int row = PANEL_HEIGHT - 1; row >= 0; --row) {
        const uint8_t *cur_row  = fb + (size_t)row * PANEL_WIDTH_BYTES;
        const uint8_t *prev_row = prev ? prev + (size_t)row * PANEL_WIDTH_BYTES : NULL;
        for (int i = 0; i < PANEL_WIDTH_BYTES; ++i) {
            uint8_t c = cur_row[i];
            uint8_t p = prev_row ? prev_row[i] : 0;
            ssd2677_pack(p, c, prev_row != NULL, &o[0], &o[1]);
            o += 2;
        }
    }
    epd_cmd(0x10); /* DTM1 */
    epd_data(s_tx, SSD2677_TX_BYTES);
}

static void ssd2677_latch_waveform(uint8_t waveform)
{
    if (s_ssd2677_latched == waveform) return;
    epd_cmd(0xE0); epd_data1(0x12);
    epd_cmd(0xE6); epd_data1(waveform);
    epd_cmd(0xA5);
    epd_wait_busy();
    vTaskDelay(pdMS_TO_TICKS(10));
    s_ssd2677_latched = waveform;
}

static void ssd2677_power_on(void)
{
    if (s_ssd2677_powered) return;
    epd_cmd(0x04); /* PON */
    epd_wait_busy();
    s_ssd2677_powered = true;
}

static void ssd2677_power_off(void)
{
    if (!s_ssd2677_powered) return;
    epd_cmd(0x02); epd_data1(0x00); /* POF */
    epd_wait_busy();
    s_ssd2677_powered = false;
}

static bool ssd2677_ctrl_init(void)
{
    static const uint8_t timing[8] = { 0x76, 0x76, 0x76, 0x5A, 0x9D, 0x8A, 0x76, 0x62 };

    if (!epd_wait_busy_ms(STICKY_INIT_BUSY_MS)) return false;
    epd_cmd(0x00); epd_data1(0x2F); epd_data1(0x0E); /* PSR */
    if (!epd_wait_busy_ms(STICKY_INIT_BUSY_MS)) return false;
    epd_cmd(0x06); /* booster */
    epd_data1(0x0F); epd_data1(0x8B); epd_data1(0x93); epd_data1(0xC1);
    epd_cmd(0xE7); epd_data1(0xC1);
    epd_cmd(0x30); epd_data1(0x08); /* PLL */
    epd_cmd(0x50); epd_data1(0x77); /* CDI */
    epd_cmd(0x62); /* timing */
    for (uint8_t b : timing) epd_data1(b);
    epd_cmd(0x61); /* RES = 800x680 (680 gate lines scanned, 480 visible) */
    epd_data1(0x03); epd_data1(0x20); epd_data1(0x02); epd_data1(0xA8);
    epd_cmd(0xE0); epd_data1(0x10);
    epd_cmd(0x65); /* GSST */
    epd_data1(0x00); epd_data1(0x00); epd_data1(0x00); epd_data1(0x00);
    epd_cmd(0xE9); epd_data1(0x01);
    bool ok = epd_wait_busy_ms(STICKY_INIT_BUSY_MS);

    s_ssd2677_latched = 0;
    s_ssd2677_powered = false;
    return ok;
}

static void ssd2677_display_full(const uint8_t *fb)
{
    ssd2677_latch_waveform(SSD2677_WAVEFORM_FULL);
    ssd2677_send_frame(fb, NULL);
    ssd2677_power_on();
    epd_cmd(0x12); epd_data1(0x00); /* DRF */
    epd_wait_busy();
    ssd2677_power_off();
    memcpy(s_prev, fb, FRAMEBUFFER_BYTES);
}

static void ssd2677_display_fast(const uint8_t *fb)
{
    ssd2677_latch_waveform(SSD2677_WAVEFORM_PARTIAL);
    ssd2677_send_frame(fb, s_prev);
    /* The firmware keeps the panel powered across consecutive partial
     * refreshes; deep sleep powers it off (after the first refresh
     * there are only partial ones, see display_flush()). */
    ssd2677_power_on();
    epd_cmd(0x12); epd_data1(0x00); /* DRF */
    epd_wait_busy();
    memcpy(s_prev, fb, FRAMEBUFFER_BYTES);
}

static void ssd2677_deep_sleep(void)
{
    ssd2677_power_off();
    epd_cmd(0x07); epd_data1(0xA5); /* DSLP */
}

/* Seeed_GFX2 Driver_Sticky_Auto::init(), in two stages.
 *
 * Stage 1, the Sticky product firmware's probe: reset (low 20 ms,
 * high 10 ms), command 0x70, read one byte. 0x07 is an SSD2677, any
 * other actively driven value an SSD1677. 0x00 / 0xFF means nothing
 * drives MISO (the panel SDO is not wired on every unit).
 *
 * Stage 2, probeByBusyPolarity(): after a reset each controller is
 * busy in its own polarity and then settles at its ready level
 * (SSD1677 ready LOW, SSD2677 ready HIGH), so the first BUSY
 * transition -- or the level once it has been stable for 200 ms --
 * names the chip.
 *
 * display_init() retries with the other controller if the init
 * sequence of the detected one times out. */
static sticky_ctrl_t sticky_detect_controller(void)
{
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));
    uint8_t id = 0;
    esp_err_t err = esp_lcd_panel_io_rx_param(s_io, 0x70, &id, 1);
    ESP_LOGI(TAG, "Controller ID probe (0x70): 0x%02x (%s)", id,
             esp_err_to_name(err));
    if (err == ESP_OK) {
        if (id == 0x07) return STICKY_CTRL_SSD2677;
        if (id != 0x00 && id != 0xFF) return STICKY_CTRL_SSD1677;
    }

    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(1));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));

    int level = gpio_get_level((gpio_num_t)EPD_BUSY_PIN);
    int stable = 1;
    int64_t start = esp_timer_get_time();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(2));
        int now = gpio_get_level((gpio_num_t)EPD_BUSY_PIN);
        if (now != level) { level = now; break; }
        if (++stable >= 100) break;
        if (esp_timer_get_time() - start >= 1500 * 1000) break;
    }
    ESP_LOGI(TAG, "BUSY polarity probe: ready level %s", level ? "HIGH" : "LOW");
    return level ? STICKY_CTRL_SSD2677 : STICKY_CTRL_SSD1677;
}

/* Reset and initialize the controller in s_ctrl. False when one of
 * its BUSY waits timed out. */
static bool sticky_start_controller(void)
{
    if (s_ctrl == STICKY_CTRL_SSD2677) {
        if (!s_tx) {
            s_tx = (uint8_t *)heap_caps_malloc(SSD2677_TX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!s_tx) {
                ESP_LOGE(TAG, "SSD2677 transfer buffer allocation failed");
                return false;
            }
        }
        /* Seeed's SSD2677 reset timing: low 20 ms, then 50 ms settle. */
        gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
        vTaskDelay(pdMS_TO_TICKS(20));
        gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(50));
        memset(s_prev, 0xFF, FRAMEBUFFER_BYTES);
        return ssd2677_ctrl_init();
    }
    epd_reset_pulse();
    return sticky_ctrl_init();
}

/* The 0xFC sequence leaves analog and clock on, so power them off
 * with a 0x03 activation before DEEP_SLEEP, as display_ws_epd397.cpp
 * does. The BUSY waits are bounded: a 30 s hang here once left the
 * wake pin LOW when standby armed the wake source. */
static void sticky_deep_sleep(void)
{
    if (s_refresh_pending) {
        (void)epd_wait_busy_ms(3000);
        s_refresh_pending = false;
    }
    epd_cmd(0x3C); epd_data1(0x80);
    epd_cmd(0x22); epd_data1(0x03);
    epd_cmd(0x20);
    vTaskDelay(pdMS_TO_TICKS(200));
    (void)epd_wait_busy_ms(3000);

    epd_cmd(0x10); epd_data1(0x03); /* DEEP_SLEEP mode 2 */
}

#if CONFIG_DRAFTLING_EPD_STICKY_PULSE
/*
 * Fast refresh method ("Refresh: fast", display_refresh_mode.h): the
 * pulse mode of SolarOS (github.com/nilseuropa/solar_os, commit
 * e2e415f, Apache-2.0) on both Sticky controllers, through the shared
 * engine (epd_pulse.h), with SolarOS's Sticky parameters:
 *
 *   - SSD1677: epd_ssd1677_pulse.h, 5 drives per change, and SolarOS's
 *     Mode 1 full refresh for the Sticky as the clean refresh;
 *   - SSD2677: the callbacks below, after SolarOS's epd_ssd2677.c: the
 *     drive mask as (black << 1 | white) pairs through DTM1 into the
 *     partial window (PTLW), SolarOS's RAM LUT (epd_ssd2677_waveform.c,
 *     its transport adapted from the FreeInk SDK, github.com/Free-Ink/
 *     freeink-sdk, commit f1e1d2b, MIT -- Copyright (c) 2026 FreeInk):
 *     4 frames at PLL 0x05, 8 drives per change; the clean refresh is
 *     the standard method's full refresh.
 */
#define PULSE_SSD2677_DRIVES  8
#define PULSE_SSD2677_FRAMES  4
#define PULSE_SSD2677_PLL     0x05
#define PULSE_SSD2677_LUT     535

static uint8_t s_lut2677[PULSE_SSD2677_LUT];

/* SolarOS encode_count(): the RAM LUT's frame counter, bits 0..5 sent
 * as transport bits 4, 7, 6, 1, 0, 3 (calibrated by SolarOS with BUSY
 * on a Sticky V2). */
static uint8_t pulse_ssd2677_count(unsigned value)
{
    static const uint8_t bits[6] = { 4, 7, 6, 1, 0, 3 };
    uint8_t encoded = 0xFF;
    for (unsigned i = 0; i < 6; i++) {
        if (value & (1U << i)) encoded ^= (uint8_t)(1U << bits[i]);
    }
    return encoded;
}

/* SolarOS solar_os_ssd2677_waveform_build(): a 7-byte header, then six
 * 88-byte tables (VCOM, codes 00 / 01 / 10 / 11, power mode) of eight
 * 11-byte groups; only code 01 (white) and 10 (black) are driven. */
static void pulse_ssd2677_build(uint8_t *lut)
{
    memset(lut, 0xFF, PULSE_SSD2677_LUT);
    static const uint8_t header[7] = { 0x00, 0x78, 0x78, 0x78, 0x78, 0x2C, 0x08 };
    memcpy(lut, header, sizeof(header));
    for (unsigned group = 0; group < 8; group++) lut[7 + group * 11 + 1] = 0x7F;
    for (unsigned table = 0; table < 6; table++) {
        uint8_t *g = lut + 7 + table * 88;
        g[0] = pulse_ssd2677_count(PULSE_SSD2677_FRAMES);
        if (table == 0 || table == 1 || table == 4) g[1] = 0x7F;
        if (table == 2 || table == 3) {
            const bool white = (table == 2);
            g[1] = g[2] = white ? 0xD5 : 0xBA;
        }
        g[9] = g[10] = 0xEF;
    }
}

static void ssd2677_reset(void)
{
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
}

/* SolarOS load_fastwave(): reset and init clear the factory waveform
 * latch; then the RAM LUT and the frame rate. The panel's OTP analog
 * settings stay. */
static void pulse2677_load(void)
{
    ssd2677_power_off();
    ssd2677_reset();
    (void)ssd2677_ctrl_init();
    pulse_ssd2677_build(s_lut2677);
    epd_cmd(0x20); epd_param(s_lut2677, sizeof(s_lut2677));
    epd_cmd(0x30); epd_data1(PULSE_SSD2677_PLL);
}

/* PTLW 0x83 over the window (physical rows counted from the bottom, as
 * ssd2677_send_frame() sends them), then (black << 1 | white) pairs. */
static void pulse2677_write_mask(const uint8_t *cur, const uint8_t *drv,
                                 int c0, int c1, int y0, int y1)
{
    const int x0 = c0 * 8, x1 = c1 * 8 + 7;
    const int py0 = PANEL_HEIGHT - 1 - y1, py1 = PANEL_HEIGHT - 1 - y0;
    const uint8_t ptl[9] = {
        (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1,
        (uint8_t)(py0 >> 8), (uint8_t)py0, (uint8_t)(py1 >> 8), (uint8_t)py1, 0x01,
    };
    epd_cmd(0x83); epd_param(ptl, sizeof(ptl));
    uint8_t *o = s_tx;
    for (int y = y1; y >= y0; --y) {
        const size_t r = (size_t)y * PANEL_WIDTH_BYTES;
        for (int c = c0; c <= c1; c++) {
            uint8_t t = cur[r + c], m = drv[r + c];
            ssd2677_pack((uint8_t)(~t & m), (uint8_t)(t & m), true, &o[0], &o[1]);
            o += 2;
        }
    }
    epd_cmd(0x10); /* DTM1 */
    epd_data(s_tx, (size_t)(o - s_tx));
}

/* One drive: BUSY (active LOW) asserts within 50 ms, then clears. */
static bool pulse2677_activate(void)
{
    ssd2677_power_on();
    epd_cmd(0x12); epd_data1(0x00); /* DRF */
    int64_t t0 = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) != 0 &&
           esp_timer_get_time() - t0 < 50 * 1000) {
        vTaskDelay(1);
    }
    t0 = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == 0) {
        if (esp_timer_get_time() - t0 > 2000 * 1000) {
            ESP_LOGE(TAG, "pulse: BUSY timeout");
            s_ssd2677_powered = false;
            return false;
        }
        vTaskDelay(1);
    }
    return true;
}

static void pulse2677_power_off(void)
{
    ssd2677_power_off();
}

/* Reset (back to the OTP waveforms) and the standard full refresh. */
static void pulse2677_clean(const uint8_t *frame)
{
    ssd2677_reset();
    (void)ssd2677_ctrl_init();
    ssd2677_display_full(frame);
}

static bool sticky_reinit_ssd1677(void)
{
    epd_reset_pulse();
    return sticky_ctrl_init();
}

static bool pulse_start(void)
{
    if (s_ctrl == STICKY_CTRL_SSD1677) {
        epd_ssd1677_pulse_cfg_t pc = {};
        pc.cmd = epd_cmd;
        pc.param = epd_param;
        pc.data = epd_data;
        pc.busy_gpio = EPD_BUSY_PIN;
        pc.width = PANEL_WIDTH;
        pc.height = PANEL_HEIGHT;
        pc.drives = CONFIG_DRAFTLING_EPD_SSD1677_PULSE_DRIVES;
        pc.mode1_clean = true;
        pc.reinit = sticky_reinit_ssd1677;
        return epd_ssd1677_pulse_start(&pc);
    }
    if (!s_tx) {
        s_tx = (uint8_t *)heap_caps_malloc(SSD2677_TX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_tx) return false;
    }
    epd_pulse_ops_t ops = {};
    ops.width = PANEL_WIDTH;
    ops.height = PANEL_HEIGHT;
    ops.drives = PULSE_SSD2677_DRIVES;
    ops.row_align = 8;
    ops.load = pulse2677_load;
    ops.write_mask = pulse2677_write_mask;
    ops.activate = pulse2677_activate;
    ops.power_off = pulse2677_power_off;
    ops.clean = pulse2677_clean;
    return epd_pulse_start(&ops);
}
#endif /* CONFIG_DRAFTLING_EPD_STICKY_PULSE */

/* ---- display.h public API ---- */

extern "C" void display_set_shared_i2c_bus(void *)
{
    /* No PMIC on this board's panel rail -- EPD_PWR_EN_PIN is a plain
     * GPIO, driven in display_init() below. */
}

extern "C" void display_init(int, int, int, int, int, int, int width, int height)
{
    if (s_initialized) return;

    s_fb = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb) s_fb = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_8BIT);
    if (!s_fb) {
        ESP_LOGE(TAG, "Framebuffer allocation failed");
        return;
    }
    memset(s_fb, 0xFF, FRAMEBUFFER_BYTES);

    /* Previous frame for the SSD2677 fast-transition encoding; the
     * SSD1677's standard full refresh uses it for the inverse frame. */
    s_prev = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_prev) s_prev = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_8BIT);
    if (!s_prev) {
        ESP_LOGE(TAG, "Previous-frame buffer allocation failed");
        return;
    }

    s_shown = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_shown) s_shown = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_8BIT);
    if (!s_shown) {
        ESP_LOGE(TAG, "Shown-frame buffer allocation failed");
        return;
    }

    s_width = PANEL_WIDTH;
    s_height = PANEL_HEIGHT;
    if (width != s_width || height != s_height) {
        ESP_LOGW(TAG, "Configured size %dx%d differs from panel %dx%d",
                 width, height, s_width, s_height);
    }

    /* Panel power-enable, active-high. Drive it before any SPI
     * traffic -- there is no PMIC sequencing dependency on this board
     * (unlike the Waveshare ESP32-S3-ePaper-3.97's AXP2101 ALDO3
     * rail), just a plain GPIO. */
    gpio_config_t pwr_cfg = {};
    pwr_cfg.intr_type    = GPIO_INTR_DISABLE;
    pwr_cfg.mode         = GPIO_MODE_OUTPUT;
    pwr_cfg.pin_bit_mask = (1ULL << EPD_PWR_EN_PIN);
    gpio_config(&pwr_cfg);
    /* A deep-sleep pad hold on this pin survives the wake reset and
     * would swallow the HIGH write below, leaving the panel unpowered. */
    gpio_hold_dis((gpio_num_t)EPD_PWR_EN_PIN);
    gpio_set_level((gpio_num_t)EPD_PWR_EN_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(10));

    /* MISO is wired (unlike display_ws_epd397.cpp) because the
     * MicroSD card shares this bus; sd_card_init_spi() later finds
     * the bus already initialized and just adds its own device with
     * its own CS. */
    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num   = EPD_MOSI_PIN;
    bus_cfg.miso_io_num   = EPD_MISO_PIN;
    bus_cfg.sclk_io_num   = EPD_SCLK_PIN;
    bus_cfg.quadwp_io_num = -1;
    bus_cfg.quadhd_io_num = -1;
    bus_cfg.max_transfer_sz = FRAMEBUFFER_BYTES;
    ESP_ERROR_CHECK(spi_bus_initialize(STICKY_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.dc_gpio_num       = (gpio_num_t)EPD_DC_PIN;
    io_cfg.cs_gpio_num       = (gpio_num_t)EPD_CS_PIN;
    io_cfg.pclk_hz           = STICKY_SPI_CLOCK_HZ;
    io_cfg.lcd_cmd_bits      = 8;
    io_cfg.lcd_param_bits    = 8;
    io_cfg.spi_mode          = 0;
    io_cfg.trans_queue_depth = 4;
    io_cfg.flags.psram_dma_direct = 1;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)STICKY_SPI_HOST, &io_cfg, &s_io));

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

    s_ctrl = sticky_detect_controller();
    if (!sticky_start_controller()) {
        /* A wrong guess shows up as a BUSY timeout (each controller is
         * busy in the other's ready level), as in Seeed's
         * Driver_Sticky_Auto safety net. */
        ESP_LOGW(TAG, "%s init timed out; trying %s",
                 s_ctrl == STICKY_CTRL_SSD2677 ? "SSD2677" : "SSD1677",
                 s_ctrl == STICKY_CTRL_SSD2677 ? "SSD1677" : "SSD2677");
        s_ctrl = (s_ctrl == STICKY_CTRL_SSD2677) ? STICKY_CTRL_SSD1677
                                                 : STICKY_CTRL_SSD2677;
        if (!sticky_start_controller()) {
            ESP_LOGE(TAG, "Panel controller init timed out for both "
                          "SSD1677 and SSD2677");
        }
    }

    s_needs_initial_full = true;
    epd_fb_clear_dirty(&s_epdfb);
    s_initialized = true;

#if CONFIG_DRAFTLING_EPD_STICKY_PULSE
    if (display_refresh_fast()) s_fast = pulse_start();
#endif

    ESP_LOGI(TAG, "Seeed reTerminal Sticky e-paper initialized (%dx%d, %s, %s refresh)",
             s_width, s_height,
             s_ctrl == STICKY_CTRL_SSD2677 ? "SSD2677" : "SSD1677",
             s_fast ? "fast" : "standard");
}

extern "C" void display_clear(uint8_t color)
{
    if (!s_initialized || !s_fb) return;
    memset(s_fb, color ? 0xFF : 0x00, FRAMEBUFFER_BYTES);
    epd_fb_mark_dirty(&s_epdfb, 0, 0, s_width, s_height);
    /* Fast method: the repaint that follows is a clean refresh. */
    if (s_fast) s_fast_full = true;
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
    int cx0 = std::max(0, ox);
    int cy0 = std::max(0, oy);
    int cx1 = std::min(s_width  - 1, ox + w - 1);
    int cy1 = std::min(s_height - 1, oy + h - 1);
    /* Several keys can be handled before the next flush, each setting
     * a clip for its own edit. Keep the union, or the last key's clip
     * drops the earlier edits (two quick Backspaces left part of the
     * first erased letter on the panel). */
    if (s_clip_x0 >= 0) {
        cx0 = std::min(cx0, s_clip_x0);
        cy0 = std::min(cy0, s_clip_y0);
        cx1 = std::max(cx1, s_clip_x1);
        cy1 = std::max(cy1, s_clip_y1);
    }
    s_clip_x0 = cx0;
    s_clip_y0 = cy0;
    s_clip_x1 = cx1;
    s_clip_y1 = cy1;
}

extern "C" void display_flush(void)
{
    if (!s_initialized || !s_fb) return;
    if (s_dirty_x0 < 0) return;

#if CONFIG_DRAFTLING_EPD_STICKY_PULSE
    if (s_fast) {
        /* The worker compares the whole frame with what it drives, so
         * the dirty box and the typing clip are not needed. */
        epd_fb_clear_dirty(&s_epdfb);
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        epd_pulse_submit(s_fb, s_fast_full);
        s_fast_full = false;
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
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        return;
    }

    /* Standard method and the SSD2677: only the first refresh after
     * power-on is a full one -- what the glass still shows from before
     * is unknown, and a fast refresh only drives pixels that differ
     * from the previous frame. Every other refresh, a whole-screen
     * change, Ctrl+R and the pre-sleep screen included, is a fast
     * refresh: on hardware (SSD1677) a full refresh made the following
     * fast refreshes darken the whole screen much sooner, while fast
     * refreshes alone keep it clean. */
    if (s_ctrl == STICKY_CTRL_SSD1677) {
        sticky_display_std(s_fb, s_needs_initial_full);
        s_needs_initial_full = false;
    } else if (s_ctrl == STICKY_CTRL_SSD2677) {
        if (s_needs_initial_full) {
            ssd2677_display_full(s_fb);
            s_needs_initial_full = false;
        } else {
            ssd2677_display_fast(s_fb);
        }
    }

    s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
}

/* Fast method: a clean refresh with the panel's OTP waveform.
 * Otherwise a fast refresh like everything else (see
 * display_flush()). */
extern "C" void display_full_refresh(void)
{
    if (!s_initialized) return;
    s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
    if (s_fast) s_fast_full = true;
    epd_fb_mark_dirty(&s_epdfb, 0, 0, s_width, s_height);
    display_flush();
}

/* Fast method only; the others never do a full refresh after the
 * first one (see display_flush()). */
extern "C" void display_request_full_refresh(void)
{
    if (s_initialized && s_fast) {
        s_fast_full = true;
    }
}

extern "C" void display_sleep(void)
{
    /* E-paper retains its image without power; nothing to do. */
}

extern "C" void display_wake(void)
{
}

extern "C" void display_set_backlight(int /*percent*/)
{
    /* No front-light on this board. */
}

extern "C" void display_deep_sleep_prepare(void)
{
    if (s_initialized) {
#if CONFIG_DRAFTLING_EPD_STICKY_PULSE
        /* The worker owns the panel in fast mode: let it finish. */
        if (s_fast) epd_pulse_drain();
#endif
        if (s_ctrl == STICKY_CTRL_SSD2677) {
            ssd2677_deep_sleep();
        } else {
            sticky_deep_sleep();
        }
    }
    s_initialized = false;
}


extern "C" bool display_fast_refresh_supported(void)
{
    return true;
}

const char *display_controller_name(void)
{
    return (s_ctrl == STICKY_CTRL_SSD2677) ? "SSD2677" : "SSD1677";
}

#endif /* CONFIG_DRAFTLING_DISPLAY_RETERMINAL_STICKY */
