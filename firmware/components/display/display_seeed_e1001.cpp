#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_SEEED_E1001)

/*
 * UC8179 SPI e-paper backend: the Seeed Studio reTerminal E1001, the
 * Seeed Studio TRMNL 7.5" (OG) DIY Kit and the Draftek experiments.
 *
 * 7.5-inch 800x480 monochrome e-paper display driven over SPI by the
 * UltraChip UC8179 controller (Good Display GDEY075T7 panel), or
 * another UC8179 panel of the size display_uc8179_config_t gives.
 *
 * The pins come from the board header through display_uc8179_config()
 * (display_uc8179_config_t), called by main.cpp before display_init().
 * BUSY is active low (0 while busy, 1 when ready). On the E1001 RST
 * also gates load switch U10, the panel's supply, and a MicroSD card
 * shares the bus (MISO, sd_cs, sd_en); the TRMNL kit's XIAO ePaper
 * driver board has no MISO and switches the panel's supply with its
 * own enable pin (power_en).
 *
 * Waveforms and commands match the official Seeed_GxEPD2 driver
 * (GxEPD2_750_GDEY075T7):
 *   - Full refresh: OTP LUT with TSSET 0x5A (~1.2 s)
 *   - Fast partial update: OTP fast waveform with TSSET 0x6E (~450 ms)
 *
 * Black / white / red panels (display_uc8179_config_t::tricolor, the
 * 5.83" 648x480 GDEW0583Z83 class) have only the KWR waveform in OTP:
 * every OTP refresh, full or windowed, takes about 23 s and flashes
 * red (GxEPD2_583c_Z83: PANEL_SETTING 0x0F, VCOM_DATA_INTERVAL 0x11,
 * DTM1 = black / white, DTM2 = red, 0 = no red). Red is never drawn.
 * The fast method drives them in KW mode with the engine's custom LUTs
 * (PANEL_SETTING 0x3F), as the u8g2 issue #1393 notes do on UC8151D
 * three-colour panels, and never uses the OTP partial waveform.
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

#include "display.h"
#include "epd_fb.h"
#include "display_margins.h"
#include "display_refresh_mode.h"
#include "epd_uc8179_quick.h"

static const char *TAG = "DisplayE1001";

/* ---- Panel geometry (display_uc8179_config(); 800 x 480 if unset) ---- */
static int s_panel_w = 800;
static int s_panel_h = 480;
#define PANEL_WIDTH         s_panel_w
#define PANEL_HEIGHT        s_panel_h
#define PANEL_WIDTH_BYTES   (PANEL_WIDTH / 8)
#define FRAMEBUFFER_BYTES   ((size_t)PANEL_WIDTH_BYTES * PANEL_HEIGHT)

/* ---- Hardware pins (display_uc8179_config()) ---- */
static display_uc8179_config_t s_pins = {
    -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, 0, 0, false,
};
#define TRICOLOR            (s_pins.tricolor)
/* Settings -> Display -> Ink: red (display_ink_red()), read at init */
static bool s_red_ink = false;
/* An OTP refresh of a black / white / red panel: about 23 s */
#define TRICOLOR_BUSY_MS    40000
/* The fast method's typing and settle frames (about 5 ms each) on such
 * a panel: its black and white particles are much slower, and with the
 * monochrome panels' 12 / 16 typed letters faded away within seconds
 * (Draftek experiment #002). */
#define TRICOLOR_QUICK_FRAMES   40
#define TRICOLOR_SETTLE_FRAMES  120
#define EPD_SCLK_PIN        (s_pins.sclk)
#define EPD_MISO_PIN        (s_pins.miso)
#define EPD_MOSI_PIN        (s_pins.mosi)
#define EPD_CS_PIN          (s_pins.cs)
#define EPD_DC_PIN          (s_pins.dc)
#define EPD_RST_PIN         (s_pins.rst)
#define EPD_BUSY_PIN        (s_pins.busy)
#define EPD_POWER_EN_PIN    (s_pins.power_en)
#define SD_SPI_CS_PIN       (s_pins.sd_cs)
#define SD_EN_PIN           (s_pins.sd_en)

#define E1001_SPI_HOST      SPI2_HOST
/* Use 2 MHz clock matching Seeed GxEPD2 demo (SPISettings 2000000) */
#define E1001_SPI_CLOCK_HZ  (2 * 1000 * 1000)

/* Margins (Settings -> Screen margins) */
#define EPD_MARGIN_LEFT     display_margin_left()
#define EPD_MARGIN_TOP      display_margin_top()

#ifdef CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#define E1001_FULL_REFRESH_INTERVAL CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#else
#define E1001_FULL_REFRESH_INTERVAL 30
#endif

static esp_lcd_panel_io_handle_t s_io = NULL;
static epd_fb_t s_epdfb = EPD_FB_INIT(800, 480);
#define s_fb              (s_epdfb.buf)
#define s_width           (s_epdfb.width)
#define s_height          (s_epdfb.height)
#define s_dirty_x0        (s_epdfb.x0)
#define s_dirty_y0        (s_epdfb.y0)
#define s_dirty_x1        (s_epdfb.x1)
#define s_dirty_y1        (s_epdfb.y1)
#define s_dirty_area_sum  (s_epdfb.area)
static uint8_t *s_scratch = NULL;
static uint8_t *s_zero = NULL;    /* black / white / red: no red */
static bool     s_initialized = false;
static bool     s_needs_initial_full = true;
static bool     s_force_full = true;
static bool     s_power_on = false;
static bool     s_using_partial_mode = false;
static int      s_partial_count = 0;

static int s_clip_x0 = -1, s_clip_y0 = -1, s_clip_x1 = -1, s_clip_y1 = -1;

/* ---- Low-level helpers ---- */

static inline void epd_cmd(uint8_t cmd)
{
    esp_err_t err = esp_lcd_panel_io_tx_param(s_io, cmd, NULL, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "epd_cmd(0x%02X) failed: %s", cmd, esp_err_to_name(err));
    }
}

static inline void epd_data1(uint8_t data)
{
    esp_err_t err = esp_lcd_panel_io_tx_param(s_io, -1, &data, 1);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "epd_data1(0x%02X) failed: %s", data, esp_err_to_name(err));
    }
}

static inline void epd_data(const uint8_t *data, size_t len)
{
    esp_err_t err = esp_lcd_panel_io_tx_color(s_io, -1, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "epd_data(len=%u) failed: %s", (unsigned)len, esp_err_to_name(err));
    }
}

static void epd_wait_busy(int timeout_ms)
{
    vTaskDelay(pdMS_TO_TICKS(1));
    int64_t start = esp_timer_get_time();
    int64_t timeout_us = (int64_t)timeout_ms * 1000;
    while (gpio_get_level((gpio_num_t)EPD_BUSY_PIN) == 0) {
        vTaskDelay(pdMS_TO_TICKS(1));
        if (timeout_ms > 0 && (esp_timer_get_time() - start) > timeout_us) {
            ESP_LOGW(TAG, "BUSY timeout after %d ms (raw pin=%d)", timeout_ms,
                     gpio_get_level((gpio_num_t)EPD_BUSY_PIN));
            break;
        }
    }
}

static void epd_reset_pulse(void)
{
    /* Power on load switch U10 and cycle reset */
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);
    vTaskDelay(pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "Post-reset BUSY pin level = %d", gpio_get_level((gpio_num_t)EPD_BUSY_PIN));
    epd_wait_busy(1000);
}

static void uc8179_power_on(void)
{
    if (!s_power_on) {
        epd_cmd(0x04); /* POWER_ON */
        epd_wait_busy(5000);
        s_power_on = true;
    }
}

static void uc8179_power_off(void)
{
    if (s_power_on) {
        epd_cmd(0x02); /* POWER_OFF */
        epd_wait_busy(5000);
        s_power_on = false;
    }
}

static void uc8179_set_partial_ram_area(uint16_t x, uint16_t y, uint16_t w, uint16_t h)
{
    uint16_t xe = (x + w - 1) | 0x0007; /* byte boundary inclusive */
    uint16_t ye = y + h - 1;
    x &= 0xFFF8; /* byte boundary */

    epd_cmd(0x90); /* PARTIAL_WINDOW */
    epd_data1((uint8_t)(x / 256));
    epd_data1((uint8_t)(x % 256));
    epd_data1((uint8_t)(xe / 256));
    epd_data1((uint8_t)(xe % 256));
    epd_data1((uint8_t)(y / 256));
    epd_data1((uint8_t)(y % 256));
    epd_data1((uint8_t)(ye / 256));
    epd_data1((uint8_t)(ye % 256));
    epd_data1(0x01);
}

/* Black / white / red panel, KWR mode with the OTP waveform
 * (GxEPD2_583c_Z83::_InitDisplay()). */
static void uc8179_init_tricolor(void)
{
    epd_cmd(0x01); /* POWER_SETTING */
    epd_data1(0x07);
    epd_data1(0x07); /* VGH=20V, VGL=-20V */
    epd_data1(0x3F); /* VDH=15V */
    epd_data1(0x3F); /* VDL=-15V */

    epd_cmd(0x00); /* PANEL_SETTING */
    epd_data1(0x0F); /* KWR, LUT from OTP */

    epd_cmd(0x61); /* TRES */
    epd_data1((uint8_t)(PANEL_WIDTH / 256));
    epd_data1((uint8_t)(PANEL_WIDTH % 256));
    epd_data1((uint8_t)(PANEL_HEIGHT / 256));
    epd_data1((uint8_t)(PANEL_HEIGHT % 256));

    epd_cmd(0x15); /* DUSPI */
    epd_data1(0x00);

    epd_cmd(0x50); /* VCOM AND DATA INTERVAL SETTING */
    epd_data1(0x11);
    epd_data1(0x07);

    epd_cmd(0x60); /* TCON SETTING */
    epd_data1(0x22);

    /* The fast method fixes the temperature (CCSET TSFIX, TSSET 90),
     * which would select another OTP waveform: the sensor again. */
    epd_cmd(0xE0); /* CCSET */
    epd_data1(0x00);
}

static void uc8179_init_display(void)
{
    if (TRICOLOR) {
        uc8179_init_tricolor();
        return;
    }
    epd_cmd(0x00); /* PANEL_SETTING */
    epd_data1(0x1F); /* KW: 3f, KWR: 2F, BWROTP: 0f, BWOTP: 1f */

    epd_cmd(0x01); /* POWER_SETTING (same as OTP) */
    epd_data1(0x07); /* enable internal */
    epd_data1(0x07); /* VGH=20V, VGL=-20V */
    epd_data1(0x3F); /* VDH=15V */
    epd_data1(0x3F); /* VDL=-15V */
    epd_data1(0x09); /* VDHR=4.2V */

    epd_cmd(0x06); /* BOOSTER_SOFT_START */
    epd_data1(0x17);
    epd_data1(0x17);
    epd_data1(0x28);
    epd_data1(0x17);

    epd_cmd(0x61); /* TRES (Resolution Setting: 800 x 480) */
    epd_data1((uint8_t)(PANEL_WIDTH / 256));
    epd_data1((uint8_t)(PANEL_WIDTH % 256));
    epd_data1((uint8_t)(PANEL_HEIGHT / 256));
    epd_data1((uint8_t)(PANEL_HEIGHT % 256));

    epd_cmd(0x15); /* DUSPI */
    epd_data1(0x00); /* disabled */

    epd_cmd(0x50); /* VCOM AND DATA INTERVAL SETTING */
    epd_data1(0x29); /* LUTKW, N2OCP: copy new to old */
    epd_data1(0x07); /* CDI 10 hsync (default) */

    epd_cmd(0x60); /* TCON SETTING */
    epd_data1(0x22);

    epd_cmd(0xE3); /* PWS */
    epd_data1(0x22);
}

static void uc8179_init_full(void)
{
    uc8179_init_display();
    epd_cmd(0x00);   /* PANEL_SETTING */
    epd_data1(TRICOLOR ? 0x0F : 0x1F); /* full update LUT from OTP */
    uc8179_power_on();
    s_using_partial_mode = false;
}

static void uc8179_init_part(void)
{
    uc8179_init_display();
    epd_cmd(0xE0);   /* CCSET */
    epd_data1(0x02); /* TSFIX */
    epd_cmd(0xE5);   /* TSSET */
    epd_data1(0x6E); /* 110: fast partial from OTP */
    uc8179_power_on();
    s_using_partial_mode = true;
}

/* Black / white / red panel: the KWR waveform over a window, or the
 * whole panel outside partial mode for a full refresh (as GxEPD2's
 * refresh(false); started inside a whole-panel window, the refresh
 * left the screen dirty), DTM1 = the frame, DTM2 = no red. Both planes
 * hold the frame afterwards, as the fast method expects. */
static void uc8179_display_tricolor(const uint8_t *fb, int x, int y, int w, int h)
{
    const bool whole = x == 0 && y == 0 && w == PANEL_WIDTH && h == PANEL_HEIGHT;
    if (whole) {
        /* A full refresh starts from a reset controller, so no PLL,
         * temperature or LUT setting the fast method left behind can
         * change the OTP waveform. The RAM is rewritten below. */
        epd_reset_pulse();
        s_power_on = false;
    }
    uc8179_init_full();

    int x_start = x & ~7;
    int x_end   = (x + w - 1) | 7;
    int cols    = (x_end - x_start + 1) / 8;
    int rows    = h;
    size_t n    = (size_t)cols * rows;

    /* Black ink: DTM1 = the frame (0 = black), DTM2 = no red. Red ink:
     * DTM1 = white (s_zero holds 0xFF then), DTM2 = 1 where the frame
     * is black. */
    uint8_t *dst = s_scratch;
    for (int r = 0; r < rows; r++) {
        const uint8_t *src = fb + (size_t)(y + r) * PANEL_WIDTH_BYTES + (size_t)(x_start / 8);
        if (s_red_ink) {
            for (int c = 0; c < cols; c++) dst[c] = (uint8_t)~src[c];
        } else {
            memcpy(dst, src, (size_t)cols);
        }
        dst += cols;
    }

    if (!whole) {
        epd_cmd(0x91); /* PARTIAL_IN */
        uc8179_set_partial_ram_area((uint16_t)x_start, (uint16_t)y, (uint16_t)(cols * 8), (uint16_t)rows);
    }
    epd_cmd(0x10); /* DTM1: black / white */
    epd_data(s_red_ink ? s_zero : s_scratch, n);
    epd_cmd(0x13); /* DTM2: red */
    epd_data(s_red_ink ? s_scratch : s_zero, n);
    epd_cmd(0x12); /* DISPLAY_REFRESH */
    epd_wait_busy(TRICOLOR_BUSY_MS);
    if (!s_red_ink) {
        epd_cmd(0x13); /* DTM2 = the frame for the KW-mode fast method */
        epd_data(s_scratch, n);
    }
    if (!whole) epd_cmd(0x92); /* PARTIAL_OUT */
    ESP_LOGI(TAG, "Black / white / red refresh finished (%dx%d)", cols * 8, rows);
}

static void uc8179_display_full(const uint8_t *fb)
{
    if (TRICOLOR) {
        uc8179_display_tricolor(fb, 0, 0, PANEL_WIDTH, PANEL_HEIGHT);
        return;
    }
    ESP_LOGI(TAG, "Executing full e-paper refresh (800x480)...");
    uc8179_init_full();

    /* Write DTM2 (0x13): new frame */
    epd_cmd(0x13);
    epd_data(fb, FRAMEBUFFER_BYTES);

    /* If initial refresh, write DTM1 (0x10): previous frame as all 0x00 */
    if (s_needs_initial_full) {
        memset(s_scratch, 0x00, FRAMEBUFFER_BYTES);
        epd_cmd(0x10);
        epd_data(s_scratch, FRAMEBUFFER_BYTES);
    }

    /* Update full matching Seeed GxEPD2 */
    epd_cmd(0xE0);   /* CCSET */
    epd_data1(0x02); /* TSFIX */
    epd_cmd(0xE5);   /* TSSET */
    epd_data1(0x5A); /* 90 */

    epd_cmd(0x12);   /* DISPLAY_REFRESH */
    epd_wait_busy(15000);
    ESP_LOGI(TAG, "Full e-paper refresh finished");

    /* Sync OLD plane (0x10) with the just-shown frame so subsequent
     * partial updates calculate accurate deltas.
     *
     * Send a snapshot, not fb itself: epd_data() only queues the DMA
     * (esp_lcd_panel_io_tx_color() is asynchronous, reading straight
     * from PSRAM at 2 MHz for ~190 ms), and nothing after this point
     * waits for it -- only the next epd_cmd() drains the queue. LVGL
     * keeps rendering into fb as soon as display_flush() returns, so
     * sending fb let the next frame's pixels leak into the OLD plane;
     * the following partial refresh then saw old == new for them and
     * left the previous text on the panel. s_scratch is safe: every
     * later write to it is preceded by an epd_cmd(). */
    memcpy(s_scratch, fb, FRAMEBUFFER_BYTES);
    epd_cmd(0x10);
    epd_data(s_scratch, FRAMEBUFFER_BYTES);
}

static void uc8179_display_fast(const uint8_t *fb, int x, int y, int w, int h)
{
    if (TRICOLOR) {
        uc8179_display_tricolor(fb, x, y, w, h);
        return;
    }
    if (!s_using_partial_mode) {
        uc8179_init_part();
    }

    int x_start = x & ~7;
    int x_end   = (x + w - 1) | 7;
    int cols    = (x_end - x_start + 1) / 8;
    int rows    = h;

    epd_cmd(0x91); /* PARTIAL_IN */
    uc8179_set_partial_ram_area((uint16_t)x_start, (uint16_t)y, (uint16_t)(cols * 8), (uint16_t)rows);

    /* Pack window lines into scratch buffer for single transfer */
    uint8_t *dst = s_scratch;
    for (int r = 0; r < rows; r++) {
        const uint8_t *src_line = fb + (size_t)(y + r) * PANEL_WIDTH_BYTES + (size_t)(x_start / 8);
        memcpy(dst, src_line, (size_t)cols);
        dst += cols;
    }

    epd_cmd(0x13); /* DTM2: new frame */
    epd_data(s_scratch, (size_t)cols * rows);

    epd_cmd(0x12); /* DISPLAY_REFRESH */
    epd_wait_busy(5000);
    epd_cmd(0x92); /* PARTIAL_OUT after refresh */

    /* Sync OLD plane (0x10) with the just-shown frame so subsequent
     * partial updates (like erasing characters with backspace)
     * correctly compute pixel deltas and drive particles back to white. */
    epd_cmd(0x91); /* PARTIAL_IN */
    uc8179_set_partial_ram_area((uint16_t)x_start, (uint16_t)y, (uint16_t)(cols * 8), (uint16_t)rows);
    epd_cmd(0x10); /* DTM1: old frame */
    epd_data(s_scratch, (size_t)cols * rows);
    epd_cmd(0x92); /* PARTIAL_OUT */
}

static void uc8179_deep_sleep(void)
{
    uc8179_power_off();
    epd_cmd(0x07); /* DEEP_SLEEP */
    epd_data1(0xA5);
}

/* ---- Fast refresh (epd_uc8179_quick.h) ---- */
#if defined(CONFIG_DRAFTLING_EPD_UC8179_QUICK)
static bool s_quick = false;

static void quick_param(uint8_t cmd, const uint8_t *d, size_t n)
{
    esp_lcd_panel_io_tx_param(s_io, cmd, d, n);
}

static void quick_clean(const uint8_t *fb)
{
    uc8179_display_full(fb);
    s_needs_initial_full = false;
}

/* The OTP fast waveform over the whole panel; re-runs its init, since
 * the engine changed PLL, TSSET and the LUT registers. */
static void quick_otp_partial(const uint8_t *fb)
{
    s_using_partial_mode = false;
    uc8179_display_fast(fb, 0, 0, PANEL_WIDTH, PANEL_HEIGHT);
}
#endif

/* ---- Framebuffer dirty tracking ---- */

/* ---- Public API ---- */

extern "C" void display_uc8179_config(const display_uc8179_config_t *cfg)
{
    if (!cfg) return;
    s_pins = *cfg;
    if (cfg->width > 0 && cfg->height > 0 && cfg->width % 8 == 0) {
        s_panel_w = cfg->width;
        s_panel_h = cfg->height;
    }
    s_width  = s_panel_w;
    s_height = s_panel_h;
}

extern "C" void display_init(int /*pin_a*/, int /*pin_b*/, int /*pin_c*/,
                             int /*pin_d*/, int /*pin_e*/, int /*pin_f*/,
                             int width, int height)
{
    if (s_initialized) return;

    if (EPD_SCLK_PIN < 0 || EPD_MOSI_PIN < 0 || EPD_CS_PIN < 0 ||
        EPD_DC_PIN < 0 || EPD_RST_PIN < 0 || EPD_BUSY_PIN < 0) {
        ESP_LOGE(TAG, "display_uc8179_config() was not called");
        return;
    }

    if (width > 0 && height > 0 && (width != s_width || height != s_height)) {
        ESP_LOGW(TAG, "Requested geometry %dx%d does not match physical panel %dx%d",
                 width, height, s_width, s_height);
    }

    /* Allocate buffers with 64-byte alignment for DMA compatibility */
    s_fb = (uint8_t *)heap_caps_aligned_alloc(64, FRAMEBUFFER_BYTES,
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_scratch = (uint8_t *)heap_caps_aligned_alloc(64, FRAMEBUFFER_BYTES,
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (TRICOLOR) {
#if defined(CONFIG_DRAFTLING_DISPLAY_FAST_REFRESH_OPTION)
        s_red_ink = display_ink_red();
#endif
        s_zero = (uint8_t *)heap_caps_aligned_calloc(64, 1, FRAMEBUFFER_BYTES,
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        assert(s_zero);
        /* Red ink: DTM1 all white instead of DTM2 all "no red" */
        if (s_red_ink) memset(s_zero, 0xFF, FRAMEBUFFER_BYTES);
    }
    assert(s_fb && s_scratch);
    memset(s_fb, 0xFF, FRAMEBUFFER_BYTES); /* default white */

    /* First, safely initialize SD card pins (E1001):
     * the MicroSD slot shares SCK and MOSI with the display. SD_EN
     * gates U13 power to the slot. If left off/floating, an inserted
     * card clamps the SPI bus lines via its ESD diodes. SD_CS must be
     * driven HIGH to deselect the card. */
    if (SD_SPI_CS_PIN >= 0 || SD_EN_PIN >= 0) {
        gpio_config_t sd_cfg = {};
        sd_cfg.intr_type    = GPIO_INTR_DISABLE;
        sd_cfg.mode         = GPIO_MODE_OUTPUT;
        if (SD_SPI_CS_PIN >= 0) sd_cfg.pin_bit_mask |= 1ULL << SD_SPI_CS_PIN;
        if (SD_EN_PIN >= 0)     sd_cfg.pin_bit_mask |= 1ULL << SD_EN_PIN;
        gpio_config(&sd_cfg);
        if (SD_SPI_CS_PIN >= 0) gpio_set_level((gpio_num_t)SD_SPI_CS_PIN, 1);
        if (SD_EN_PIN >= 0)     gpio_set_level((gpio_num_t)SD_EN_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    /* Panel supply switch (TRMNL kit driver board), HIGH = on. The
     * pad may still be held from the last deep sleep. */
    if (EPD_POWER_EN_PIN >= 0) {
        gpio_hold_dis((gpio_num_t)EPD_POWER_EN_PIN);
        gpio_config_t pw_cfg = {};
        pw_cfg.intr_type    = GPIO_INTR_DISABLE;
        pw_cfg.mode         = GPIO_MODE_OUTPUT;
        pw_cfg.pin_bit_mask = 1ULL << EPD_POWER_EN_PIN;
        gpio_config(&pw_cfg);
        gpio_set_level((gpio_num_t)EPD_POWER_EN_PIN, 1);
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    /* Initialize control output pins: CS HIGH, DC HIGH, RST HIGH */
    gpio_config_t out_cfg = {};
    out_cfg.intr_type    = GPIO_INTR_DISABLE;
    out_cfg.mode         = GPIO_MODE_OUTPUT;
    out_cfg.pin_bit_mask = (1ULL << EPD_CS_PIN) | (1ULL << EPD_DC_PIN) | (1ULL << EPD_RST_PIN);
    gpio_config(&out_cfg);
    gpio_set_level((gpio_num_t)EPD_CS_PIN, 1);
    gpio_set_level((gpio_num_t)EPD_DC_PIN, 1);
    gpio_set_level((gpio_num_t)EPD_RST_PIN, 1);

    /* Configure BUSY input pin with pull-up */
    gpio_config_t busy_cfg = {};
    busy_cfg.intr_type    = GPIO_INTR_DISABLE;
    busy_cfg.mode         = GPIO_MODE_INPUT;
    busy_cfg.pull_up_en   = GPIO_PULLUP_ENABLE;
    busy_cfg.pin_bit_mask = (1ULL << EPD_BUSY_PIN);
    gpio_config(&busy_cfg);

    /* Initialize SPI bus (SPI2_HOST) BEFORE reset so bus signals are stable.
     * On the E1001 the EPD and MicroSD slot share this bus. */
    spi_bus_config_t bus_cfg = {};
    bus_cfg.mosi_io_num     = EPD_MOSI_PIN;
    bus_cfg.miso_io_num     = EPD_MISO_PIN; /* MicroSD; -1 if not wired */
    bus_cfg.sclk_io_num     = EPD_SCLK_PIN;
    bus_cfg.quadwp_io_num   = -1;
    bus_cfg.quadhd_io_num   = -1;
    bus_cfg.max_transfer_sz = FRAMEBUFFER_BYTES + 64;
    esp_err_t ret = spi_bus_initialize(E1001_SPI_HOST, &bus_cfg, SPI_DMA_CH_AUTO);
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(ret);
    }
    if (EPD_MISO_PIN >= 0) {
        gpio_set_pull_mode((gpio_num_t)EPD_MISO_PIN, GPIO_PULLUP_ONLY);
    }

    esp_lcd_panel_io_spi_config_t io_cfg = {};
    io_cfg.dc_gpio_num       = (gpio_num_t)EPD_DC_PIN;
    io_cfg.cs_gpio_num       = (gpio_num_t)EPD_CS_PIN;
    io_cfg.pclk_hz           = E1001_SPI_CLOCK_HZ;
    io_cfg.lcd_cmd_bits      = 8;
    io_cfg.lcd_param_bits    = 8;
    io_cfg.spi_mode          = 0;
    io_cfg.trans_queue_depth = 4;
    io_cfg.flags.psram_dma_direct = 1;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)E1001_SPI_HOST, &io_cfg, &s_io));

    /* Now pulse reset to energize panel through U10 and initialize UC8179 */
    epd_reset_pulse();

    uc8179_init_full();

    s_needs_initial_full = true;
    s_force_full = true;
    s_partial_count = 0;
    epd_fb_clear_dirty(&s_epdfb);
    s_initialized = true;

#if defined(CONFIG_DRAFTLING_EPD_UC8179_QUICK)
    /* Red ink needs the panel's own three-colour refresh every time. */
    if (display_refresh_fast() && !s_red_ink) {
        epd_uc8179_quick_cfg_t qc = {};
        qc.param = quick_param;
        qc.cmd = epd_cmd;
        qc.data = epd_data;
        qc.busy_gpio = EPD_BUSY_PIN;
        qc.width = PANEL_WIDTH;
        qc.height = PANEL_HEIGHT;
        qc.rows_bottom_first = false;
        qc.psr_custom[0] = 0x3F; /* KW, custom LUT */
        qc.psr_otp[0] = TRICOLOR ? 0x0F : 0x1F;
        qc.psr_len = 1;
        /* as uc8179_init_display() */
        qc.cdi_idle[0] = TRICOLOR ? 0x11 : 0x29; qc.cdi_idle[1] = 0x07;
        qc.pfs = -1;       /* neither is set by uc8179_init_display() */
        qc.gate_scan = -1;
        qc.frames = TRICOLOR ? TRICOLOR_QUICK_FRAMES
                             : CONFIG_DRAFTLING_EPD_UC8179_QUICK_FRAMES;
        qc.settle_frames = TRICOLOR ? TRICOLOR_SETTLE_FRAMES : 0;
        qc.power_on = &s_power_on;
        qc.clean = quick_clean;
        /* No OTP partial waveform on a black / white / red panel: the
         * engine drives large windows with its own LUT. */
        qc.otp_partial = TRICOLOR ? NULL : quick_otp_partial;
        s_quick = epd_uc8179_quick_init(&qc);
    }
#endif

    ESP_LOGI(TAG, "UC8179 e-paper initialized (%dx%d%s, 2 MHz; CS=%d DC=%d "
                  "RST=%d BUSY=%d)", s_width, s_height,
             TRICOLOR ? ", black / white / red" : "", EPD_CS_PIN,
             EPD_DC_PIN, EPD_RST_PIN, EPD_BUSY_PIN);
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

#if defined(CONFIG_DRAFTLING_EPD_UC8179_QUICK)
    if (s_quick) {
        /* The engine compares the whole frame with the glass. */
        epd_fb_clear_dirty(&s_epdfb);
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        epd_uc8179_quick_show(s_fb, s_force_full);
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

    bool huge = dirty_area_sum * 4 > (long)s_width * s_height * 3;
    bool do_full = s_needs_initial_full || s_force_full || huge ||
                   s_partial_count >= E1001_FULL_REFRESH_INTERVAL;

    if (do_full) {
        uc8179_display_full(s_fb);
        s_partial_count = 0;
        s_needs_initial_full = false;
    } else {
        int w = x1 - x0 + 1;
        int h = y1 - y0 + 1;
        uc8179_display_fast(s_fb, x0, y0, w, h);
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
    /* E-paper retains its image without power */
}

extern "C" void display_wake(void)
{
}

extern "C" void display_set_backlight(int /*percent*/)
{
    /* No backlight / front-light on this board */
}

extern "C" void display_deep_sleep_prepare(void)
{
    if (s_initialized) {
        uc8179_deep_sleep();
        if (EPD_POWER_EN_PIN >= 0) {
            /* Let the last command go out, then cut the panel's
             * supply (the image stays) and keep it off in sleep. */
            vTaskDelay(pdMS_TO_TICKS(10));
            gpio_set_level((gpio_num_t)EPD_POWER_EN_PIN, 0);
            gpio_hold_en((gpio_num_t)EPD_POWER_EN_PIN);
        }
    }
    s_initialized = false;
}


const char *display_controller_name(void)
{
    return "UC8179";
}

#if defined(CONFIG_DRAFTLING_EPD_UC8179_QUICK)
extern "C" bool display_fast_refresh_supported(void)
{
    return true;
}
#endif

extern "C" bool display_red_ink_supported(void)
{
    return TRICOLOR;
}

#endif /* CONFIG_DRAFTLING_DISPLAY_SEEED_E1001 */
