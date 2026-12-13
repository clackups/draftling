#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_WS_EPD397)

/*
 * Waveshare ESP32-S3-ePaper-3.97 SPI e-paper backend.
 *
 * https://docs.waveshare.com/ESP32-S3-ePaper-3.97 -- a 3.97" 800x480
 * black/white e-paper panel driven directly over SPI by a single
 * panel controller (unlike the Xteink X4 Pro, this board has no
 * manufacturing-run variance to probe for at boot). Pin numbers and
 * the AXP2101 PMIC register map below are facts read out of
 * Waveshare's official ESP-IDF example
 * (github.com/waveshareteam/ESP32-S3-ePaper-3.97); that repository
 * carries no LICENSE file / license grant, so none of its source was
 * copied -- the register sequence implemented here is this repo's
 * own code, following the standard SSD1677-family differential-
 * refresh protocol already used by
 * components/display/display_xteink_epd.cpp's ssd1677_* functions
 * (dual-RAM 0x24/0x26 writes, 0x22/0x20 update control / master
 * activation, busy-while-HIGH). This board has been tested on
 * physical hardware.
 *
 * Panel: 800x480, no mirror. SPI: SCLK=11, MOSI=12, CS=10, DC=9,
 * RST=46, BUSY=3, no MISO. No front-light (display_set_backlight()
 * is a no-op).
 *
 * Power-sequencing note: this panel's analog supply rail is switched
 * by the on-board AXP2101 PMIC's ALDO3 LDO output rather than a
 * plain GPIO (confirmed from the vendor example's EPD_Power_ON() /
 * EPD_Power_OFF(), which gate the panel via the PMIC before/after
 * every display bring-up). ALDO3 must therefore be enabled over I2C
 * *before* any SPI command reaches the panel, or it simply never
 * responds. display_set_shared_i2c_bus() -- which main.cpp calls
 * before display_init(), see the CONFIG_DRAFTLING_DISPLAY_WS_EPD397
 * arm of the shared-I2C-bus condition there -- is the hook used to do
 * this: it calls battery_axp2101_enable_display_rail() (components/
 * battery/battery.cpp) immediately, ahead of the normal
 * battery_init_axp2101() call later in boot.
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
#include <freertos/task.h>

#include "battery.h"
#include "display.h"
#include "epd_fb.h"
#include "display_margins.h"
#include "display_refresh_mode.h"
#include "epd_ssd1677_quick.h"
#include "epd_pulse.h"
#include "epd_ssd1677_pulse.h"

static const char *TAG = "DisplayWsEpd397";

/* ---- Panel geometry ---- */
#define PANEL_WIDTH         800
#define PANEL_HEIGHT        480
#define PANEL_WIDTH_BYTES   (PANEL_WIDTH / 8)
#define FRAMEBUFFER_BYTES   (PANEL_WIDTH_BYTES * PANEL_HEIGHT)

/* ---- Pins. This backend is used by exactly one board, so the pins
 * are hard-coded here rather than threaded through a board header --
 * matching display_ili9341.cpp / display_ssd1683.cpp /
 * display_xteink_epd.cpp. ---- */
#define EPD_SCLK_PIN         11
#define EPD_MOSI_PIN         12
#define EPD_CS_PIN           10
#define EPD_DC_PIN           9
#define EPD_RST_PIN          46
#define EPD_BUSY_PIN         3

#define WS_EPD397_SPI_HOST   SPI2_HOST
/* Waveshare's own ESP-IDF example for this exact board drives the
 * panel at 20 MHz over its short on-PCB SPI traces (unlike the
 * Xteink X4 Pro's SSD1677-family backend, which found 20 MHz produced
 * a partial/faded update over its longer hand-wired run and settled
 * on 5 MHz -- that finding doesn't transfer here since the wiring is
 * a fixed, vendor-designed board rather than an unknown cable run).
 * The framebuffer write is only a small slice of a full refresh's
 * total time (the GC16 waveform's internal settling passes dominate),
 * but it's free speed if the signal integrity holds up. Drop back
 * toward 5 MHz if real hardware shows a faded/partial update. */
#define WS_EPD397_SPI_CLOCK_HZ  (20 * 1000 * 1000)

/* On enclosures whose cover overlaps the panel (user-adjustable via
 * Settings -> Screen margins, zero by default -- see
 * display_margins.h), every incoming coordinate (from LVGL, already
 * rendering at the margin-shrunk DISPLAY_LOGICAL_WIDTH/HEIGHT -- see
 * app_config.h) is offset by the left/top margin before it is
 * written into the physical panel framebuffer. */
#define EPD_MARGIN_LEFT      display_margin_left()
#define EPD_MARGIN_TOP       display_margin_top()

#ifdef CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#define WS_EPD397_FULL_REFRESH_INTERVAL CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#else
#define WS_EPD397_FULL_REFRESH_INTERVAL 30
#endif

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
/* Bitwise-complement scratch copy of s_fb, used only by
 * ws_epd397_display_full() -- see its comment. */
static uint8_t  *s_fb_inv = NULL;
static bool      s_initialized = false;
static bool      s_needs_initial_full = true;
static bool      s_force_full = true;
static int       s_partial_count = 0;
static void     *s_shared_i2c_bus = NULL;
/* The fast refresh method (display_refresh_mode.h, epd_ssd1677_quick.h)
 * runs this session. */
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
static bool      s_quick = false;
#endif
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_PULSE)
/* The fast refresh method runs through the pulse engine instead
 * (epd_ssd1677_pulse.h). */
static bool      s_pulse = false;
#endif

static int s_clip_x0 = -1, s_clip_y0 = -1, s_clip_x1 = -1, s_clip_y1 = -1;
/* s_dirty_area_sum: the sum of the (clamped) area of every
 * epd_fb_mark_dirty() call since the last epd_fb_clear_dirty(), as
 * opposed to s_dirty_x0..y1's bounding box of
 * those same calls. A single keystroke's worth of navigation pushes
 * two small, unrelated regions in the same frame -- the title bar's
 * line counter near the top and the cursor's line wherever it is --
 * and lvgl_port.cpp deliberately batches both into one flush (see its
 * flush_cb() comment) to avoid a double refresh. Their *bounding box*
 * can span most of the panel height even though neither region is
 * actually large, so display_flush()'s "huge dirty area -> full
 * refresh" check uses this sum instead: it reflects how much content
 * actually changed, not how far apart the changes happen to be. */

/* ---- SPI command/data framing (esp_lcd_panel_io_spi) -- same
 * pattern as display_xteink_epd.cpp's epd_cmd()/epd_data1()/epd_data(). */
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

/* Busy while HIGH (SSD1677-family convention). */
static void epd_wait_busy(void)
{
    int64_t start = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == 1) {
        vTaskDelay(pdMS_TO_TICKS(1));
        if (esp_timer_get_time() - start > 30 * 1000 * 1000) break;
    }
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
 * SSD1677-family register sequence -- same protocol as
 * display_xteink_epd.cpp's ssd1677_* functions (dual-RAM BW=0x24 /
 * RED=0x26 differential refresh, no mirror), reimplemented here for
 * this board's own pins. See the file header comment for licensing
 * rationale.
 * ============================================================ */

static void ws_epd397_set_ram_area_full(void)
{
    /* Data-entry: X increment, Y decrement (no mirror). Gates are
     * addressed from the bottom, so the Y window is computed from
     * the bottom -- y_win is 0 for the full-frame window. */
    int y = 0, h = PANEL_HEIGHT, w = PANEL_WIDTH;
    int y_win = PANEL_HEIGHT - y - h;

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

static void ws_epd397_ctrl_init(void)
{
    static const uint8_t booster[5] = { 0xAE, 0xC7, 0xC3, 0xC0, 0x80 };

    epd_cmd(0x12); /* SOFT_RESET */
    vTaskDelay(pdMS_TO_TICKS(10));
    epd_wait_busy();

    epd_cmd(0x18); epd_data1(0x80); /* TEMP_SENSOR_CONTROL: internal */

    epd_cmd(0x0C); /* BOOSTER_SOFT_START */
    for (uint8_t b : booster) epd_data1(b);

    epd_cmd(0x01); /* DRIVER_OUTPUT_CONTROL: height - 1, scan byte */
    epd_data1((uint8_t)((PANEL_HEIGHT - 1) & 0xFF));
    epd_data1((uint8_t)(((PANEL_HEIGHT - 1) >> 8) & 0xFF));
    epd_data1(0x02);

    epd_cmd(0x3C); epd_data1(0x80); /* BORDER_WAVEFORM init value */

    ws_epd397_set_ram_area_full();

    epd_cmd(0x46); epd_data1(0xF7); epd_wait_busy(); /* AUTO_WRITE_BW_RAM */
    epd_cmd(0x47); epd_data1(0xF7); epd_wait_busy(); /* AUTO_WRITE_RED_RAM */
}

static void ws_epd397_refresh(uint8_t ctrl1, uint8_t seq)
{
    epd_cmd(0x21); epd_data1(ctrl1);  /* DISPLAY_UPDATE_CTRL1 */
    epd_cmd(0x3C); epd_data1(0xC0);   /* BORDER_WAVEFORM, all modes */
    epd_cmd(0x22); epd_data1(seq);    /* DISPLAY_UPDATE_CTRL2 */
    epd_cmd(0x20);                    /* MASTER_ACTIVATION */
    epd_wait_busy();
}

static void ws_epd397_display_full(const uint8_t *fb)
{
    /* Reuse ws_epd397_display_fast()'s 0xFC differential waveform
     * instead of the flood-fill Mode 1/2 waveforms (0xF7, or repeated
     * 0xC7) this function used before -- on real hardware those left
     * black text visibly faded even after three passes, while the
     * 0xFC path partial refreshes already use reaches true black
     * cleanly in one activation. The controller's differential engine
     * only re-drives a pixel whose RAM_BW (new) bit differs from its
     * RAM_RED (previous-frame) bit, which is normally exactly the
     * point -- but for a *full* refresh we want every pixel re-driven
     * regardless, since pixels that ghosted without changing value are
     * the entire reason periodic full refreshes exist. Loading RAM_RED
     * with the bitwise complement of the new frame instead of the
     * real previous frame makes every pixel read as "changed" (old
     * black/new white or old white/new black), so the whole panel
     * gets the same crisp transition a partial update gives a single
     * character. */
    for (size_t i = 0; i < FRAMEBUFFER_BYTES; ++i) {
        s_fb_inv[i] = (uint8_t)~fb[i];
    }

    ws_epd397_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES);      /* WRITE_RAM_BW = new frame */
    epd_cmd(0x26); epd_data(s_fb_inv, FRAMEBUFFER_BYTES); /* WRITE_RAM_RED = forced-different baseline */

    ws_epd397_refresh(0x00 /* CTRL1_NORMAL, same differential mode as fast */, 0xFC);

    /* Re-sync both planes to the just-shown frame so the next fast
     * refresh diffs against a clean baseline (same as
     * ws_epd397_display_fast()'s post-sync below). */
    ws_epd397_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES);
    epd_cmd(0x26); epd_data(fb, FRAMEBUFFER_BYTES);
}

static void ws_epd397_display_fast(const uint8_t *fb)
{
    ws_epd397_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES); /* WRITE_RAM_BW = new frame */
    /* Single-buffer mode: RED already holds the previous frame from
     * the last refresh's post-sync below, so no pre-write here. */
    ws_epd397_refresh(0x00 /* CTRL1_NORMAL */, 0xFC);

    /* Re-sync both planes to the just-shown frame so the next fast
     * refresh diffs against a clean baseline. */
    ws_epd397_set_ram_area_full();
    epd_cmd(0x24); epd_data(fb, FRAMEBUFFER_BYTES);
    epd_cmd(0x26); epd_data(fb, FRAMEBUFFER_BYTES);
}

static void ws_epd397_deep_sleep(void)
{
    epd_cmd(0x3C); epd_data1(0x80);
    epd_cmd(0x22); epd_data1(0x03);
    epd_cmd(0x20);
    vTaskDelay(pdMS_TO_TICKS(200));
    epd_wait_busy();

    epd_cmd(0x10); epd_data1(0x03); /* DEEP_SLEEP mode 2 */
}

#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK) || defined(CONFIG_DRAFTLING_EPD_SSD1677_PULSE)
static void quick_param(const uint8_t *d, size_t n)
{
    esp_lcd_panel_io_tx_param(s_io, -1, d, n);
}

static bool quick_reinit(void)
{
    epd_reset_pulse();
    ws_epd397_ctrl_init();
    return true;
}
#endif

/* ---- display.h public API ---- */

extern "C" void display_set_shared_i2c_bus(void *bus_handle)
{
    s_shared_i2c_bus = bus_handle;
    if (!bus_handle) return;

    /* Bring up the AXP2101's ALDO3 rail (the panel's analog supply)
     * NOW, before display_init() sends anything over SPI -- see the
     * file header comment. This does not select AXP2101 as the
     * active battery-monitor backend; battery_init_axp2101() (called
     * later in main.cpp's normal boot sequence) does that, reusing
     * the same cached I2C device handle. */
    if (battery_axp2101_enable_display_rail(bus_handle) != 0) {
        ESP_LOGE(TAG, "Failed to enable AXP2101 ALDO3 (e-paper panel "
                      "rail) -- panel will not respond");
    }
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

    s_fb_inv = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb_inv) s_fb_inv = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_8BIT);
    if (!s_fb_inv) {
        ESP_LOGE(TAG, "Full-refresh scratch buffer allocation failed");
        return;
    }

    s_width = PANEL_WIDTH;
    s_height = PANEL_HEIGHT;
    if (width != s_width || height != s_height) {
        ESP_LOGW(TAG, "Configured size %dx%d differs from panel %dx%d",
                 width, height, s_width, s_height);
    }

    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num   = EPD_MOSI_PIN;
    bus_cfg.miso_io_num   = -1;
    bus_cfg.sclk_io_num   = EPD_SCLK_PIN;
    bus_cfg.quadwp_io_num = -1;
    bus_cfg.quadhd_io_num = -1;
    bus_cfg.max_transfer_sz = FRAMEBUFFER_BYTES;
    ESP_ERROR_CHECK(spi_bus_initialize(WS_EPD397_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO));

    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.dc_gpio_num       = (gpio_num_t)EPD_DC_PIN;
    io_cfg.cs_gpio_num       = (gpio_num_t)EPD_CS_PIN;
    io_cfg.pclk_hz           = WS_EPD397_SPI_CLOCK_HZ;
    io_cfg.lcd_cmd_bits      = 8;
    io_cfg.lcd_param_bits    = 8;
    io_cfg.spi_mode          = 0;
    io_cfg.trans_queue_depth = 4;
    io_cfg.flags.psram_dma_direct = 1;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)WS_EPD397_SPI_HOST, &io_cfg, &s_io));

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

    epd_reset_pulse();
    ws_epd397_ctrl_init();

    s_needs_initial_full = true;
    s_force_full = true;
    s_partial_count = 0;
    epd_fb_clear_dirty(&s_epdfb);
    s_initialized = true;

#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
    if (display_refresh_fast()) {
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
    }
#endif
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_PULSE)
    if (display_refresh_fast()) {
        epd_ssd1677_pulse_cfg_t pc = {};
        pc.cmd = epd_cmd;
        pc.param = quick_param;
        pc.data = epd_data;
        pc.busy_gpio = EPD_BUSY_PIN;
        pc.width = PANEL_WIDTH;
        pc.height = PANEL_HEIGHT;
        pc.drives = CONFIG_DRAFTLING_EPD_SSD1677_PULSE_DRIVES;
        pc.reinit = quick_reinit;
        s_pulse = epd_ssd1677_pulse_start(&pc);
    }
#endif

    ESP_LOGI(TAG, "Waveshare ESP32-S3-ePaper-3.97 e-paper initialized (%dx%d)",
             s_width, s_height);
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
#endif
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_PULSE)
    if (s_pulse) {
        /* The engine compares the whole frame with the glass. */
        epd_fb_clear_dirty(&s_epdfb);
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        epd_pulse_submit(s_fb, s_force_full);
        s_force_full = false;
        return;
    }
#endif

    int x0 = s_dirty_x0, y0 = s_dirty_y0, x1 = s_dirty_x1, y1 = s_dirty_y1;
    long dirty_area_sum = s_dirty_area_sum;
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

    /* "huge" drives the fast-vs-full waveform choice below, so it
     * should reflect how much content actually changed -- use the sum
     * of the individual pushed regions (dirty_area_sum), not the area
     * of the bounding box that merely encloses them (x0..y1). See the
     * comment on s_dirty_area_sum. */
    bool huge = dirty_area_sum * 4 > (long)s_width * s_height * 3;
    bool do_full = s_needs_initial_full || s_force_full || huge ||
                   s_partial_count >= WS_EPD397_FULL_REFRESH_INTERVAL;

    if (do_full) {
        ws_epd397_display_full(s_fb);
        s_partial_count = 0;
        s_needs_initial_full = false;
    } else {
        ws_epd397_display_fast(s_fb);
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

extern "C" void display_set_backlight(int /*percent*/)
{
    /* No front-light on this board. */
}

extern "C" void display_deep_sleep_prepare(void)
{
    if (s_initialized) {
        bool asleep = false;
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)
        if (s_quick) asleep = epd_quick_prepare_sleep();
#endif
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_PULSE)
        /* The engine leaves the rails off; the controller is awake. */
        if (s_pulse) epd_pulse_drain();
#endif
        if (!asleep) ws_epd397_deep_sleep();
    }
    s_initialized = false;
}

#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK) || defined(CONFIG_DRAFTLING_EPD_SSD1677_PULSE)
extern "C" bool display_fast_refresh_supported(void)
{
    return true;
}
#endif


const char *display_controller_name(void)
{
    return "SSD1677";
}

#endif /* CONFIG_DRAFTLING_DISPLAY_WS_EPD397 */
