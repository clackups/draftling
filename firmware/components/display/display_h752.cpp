/* Shift-register EPD47 backend on top of FastEPD (BitBank, vendored in
 * components/fastepd). Two boards drive their ED047TC1-class 960x540
 * panel through the same 74HC4094 control register (output enable,
 * mode, STV, panel power, row latch):
 *
 *   - DRAFTLING_DISPLAY_H752_EPD: the original LilyGO T5 E-Paper S3 Pro
 *     H752, FastEPD panel BB_PANEL_LILYGO_T5PRO, with a front-light on
 *     GPIO40 (DRAFTLING_DISPLAY_HAS_BACKLIGHT);
 *   - DRAFTLING_DISPLAY_T5_47_EPD: the LilyGO T5 4.7" e-paper, ESP32-S3
 *     version, FastEPD panel BB_PANEL_LILYGO_T5_47_S3 (a Draftling
 *     addition to the vendored library), no front-light -- GPIO40 is
 *     the panel's STH line there.
 *
 * epdiy cannot drive either board on the ESP32-S3: its LCD output path
 * needs the row latch (LE) and STV as plain GPIOs, and here both sit
 * behind the shift register. */
#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_DISPLAY_H752_EPD) || defined(CONFIG_DRAFTLING_DISPLAY_T5_47_EPD)

#include <algorithm>
#include <cstring>

#include <driver/gpio.h>
#include <driver/ledc.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <FastEPD.h>
#include "lvgl.h"

#include "display.h"
#include "bl_ledc.h"
#include "epd_fb.h"
#include "display_margins.h"
#include "display_refresh_mode.h"
#include "epd_pulse.h"

static const char *TAG = "DisplayEPD47";

#if defined(CONFIG_DRAFTLING_DISPLAY_T5_47_EPD)
#define EPD47_FASTEPD_PANEL   BB_PANEL_LILYGO_T5_47_S3
#define EPD47_BUS_HZ          0          /* panel default (20 MHz) */
#define EPD47_CONTROLLER_NAME "ED047TC1 (FastEPD)"
#else
#define EPD47_FASTEPD_PANEL   BB_PANEL_LILYGO_T5PRO
#define EPD47_BUS_HZ          28000000
#define EPD47_CONTROLLER_NAME "ED047TC2 (FastEPD)"
#endif

static constexpr int PANEL_WIDTH = 960;
static constexpr int PANEL_HEIGHT = 540;
static constexpr int FRAMEBUFFER_BYTES = PANEL_WIDTH * PANEL_HEIGHT / 8;


#ifdef CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#define H752_FULL_REFRESH_INTERVAL CONFIG_DRAFTLING_EPD_FULL_REFRESH_INTERVAL
#else
#define H752_FULL_REFRESH_INTERVAL 30
#endif

#if defined(CONFIG_DRAFTLING_DISPLAY_HAS_BACKLIGHT)
#define EPD47_HAS_FRONTLIGHT 1
#endif

/* LilyGO T5 4.7" S3: every refresh uses the partial waveform, see
 * display_flush(). The H752 keeps its flashing full refreshes. */
#if defined(CONFIG_DRAFTLING_DISPLAY_T5_47_EPD)
#define EPD47_PARTIAL_ONLY 1
#define EPD47_PARTIAL_PASSES 8
/* Minimum length of a partial pass, i.e. drive time per pass: see
 * setPartialPassTime() below. */
#define EPD47_PARTIAL_PASS_MIN_US 15000
/* Whitening passes once typing pauses, see touchup_cb(). */
#define EPD47_TOUCHUP_PASSES 1
#define EPD47_TOUCHUP_IDLE_MS 1000
#endif

#define H752_BL_LEDC_TIMER       LEDC_TIMER_0
#define H752_BL_LEDC_CHANNEL     LEDC_CHANNEL_0
#define H752_BL_LEDC_DUTY_RES    LEDC_TIMER_10_BIT
#define H752_BL_LEDC_DUTY_MAX    ((1 << 10) - 1)
#define H752_BL_LEDC_FREQ_HZ     5000
#define H752_BL_PIN              40

static epd_fb_t s_epdfb = EPD_FB_INIT(PANEL_WIDTH, PANEL_HEIGHT);
#define s_fb              (s_epdfb.buf)
#define s_width           (s_epdfb.width)
#define s_height          (s_epdfb.height)
#define s_dirty_x0        (s_epdfb.x0)
#define s_dirty_y0        (s_epdfb.y0)
#define s_dirty_x1        (s_epdfb.x1)
#define s_dirty_y1        (s_epdfb.y1)
#define s_dirty_area_sum  (s_epdfb.area)
static FASTEPD *s_epd = nullptr;
static bool s_initialized = false;
static bool s_bl_inited = false;
static bool s_force_full = true;
/* The LCD peripheral scans the panel: no light sleep meanwhile. */
static KeepAwake s_awake("fastepd");
static int s_partial_count = 0;
static int s_clip_x0 = -1;
static int s_clip_y0 = -1;
static int s_clip_x1 = -1;
static int s_clip_y1 = -1;

#if defined(CONFIG_DRAFTLING_EPD_T5_47_PULSE)
/*
 * Fast refresh method ("Refresh: fast", display_refresh_mode.h): the
 * pulse engine (epd_pulse.h) on a panel without a controller. One
 * activation is one scan of the changed rows with the engine's drive
 * mask (FASTEPD::maskScan()). A pixel keeps its drive until the next
 * scan reaches its row, so the time from one scan to the next is the
 * pulse length: the scans, the closing neutral one included, start at
 * least PULSE_US apart. While many pixels change, updating their
 * budgets takes longer than that; an activation then counts as several
 * drives (pulse_units()) and repeats the scan for as long. The clean refresh is the standard method's
 * "full" one, the touch-up its touchup_cb().
 */
#define PULSE_DRIVES         CONFIG_DRAFTLING_EPD_T5_47_PULSE_DRIVES
#define PULSE_US             CONFIG_DRAFTLING_EPD_T5_47_PULSE_US
/* A scan darkens the white pixels of every row it opens, driven or not:
 * the neutral level is not exactly VCOM. maskScan() therefore opens only
 * the rows with changes, and there every scan also lightens the white
 * pixels of a fifth of the rows, in turn (all rows in every fifth scan
 * flickered). */
#define PULSE_WHITE_ROWS     5
#define PULSE_SETTLE_DRIVES  5          /* once typing pauses */
#define PULSE_SETTLE_MS      1000
#define PULSE_CLEAN_PASSES   12         /* 8 left dark traces */

static bool           s_pulse = false;
static bool           s_pulse_on = false;     /* rails on, a drive latched */
static int64_t        s_pulse_t0 = 0;         /* start of the last activation */
static int            s_pulse_units = 1;      /* its length in PULSE_US */
static int            s_pulse_work_us = 0;    /* the engine's work after it */
static int            s_pulse_next = 1;       /* units of the next one */
static const uint8_t *s_pulse_cur, *s_pulse_drv;
static int            s_pulse_y0, s_pulse_y1;
static int            s_band_y0 = 0, s_band_y1 = -1;  /* rows the last scan drove */
static int            s_used_y0 = PANEL_HEIGHT, s_used_y1 = -1;  /* ... since the touch-up */

/* Waits until the last activation has lasted its PULSE_US. Always sleeps
 * at least a tick: the worker outranks core 1's idle task. */
static void pulse_pace(void)
{
    if (!s_pulse_on) return;
    const int64_t len = (int64_t)s_pulse_units * PULSE_US;
    int64_t left = len - (esp_timer_get_time() - s_pulse_t0);
    vTaskDelay(left >= 2000 ? pdMS_TO_TICKS(left / 1000) : 1);
    while (esp_timer_get_time() - s_pulse_t0 < len) { }
}

/* Drives the mask for `units` drives; work_us of the last one are left
 * to the caller. white_phase: and the white
 * pixels of every PULSE_WHITE_ROWS-th row from there on towards white. */
static bool pulse_scan(const uint8_t *cur, const uint8_t *drv, int y0, int y1,
                       int units, int work_us, int white_phase = -1)
{
    s_awake.hold(true);      /* until pulse_power_off() */
    pulse_pace();
    /* Also the rows of the last scan, or they would keep its drive. */
    const int b0 = y0, b1 = y1;
    if (s_pulse_on && s_band_y1 >= s_band_y0) {
        const bool none = y1 < y0;
        y0 = none ? s_band_y0 : std::min(y0, s_band_y0);
        y1 = none ? s_band_y1 : std::max(y1, s_band_y1);
    }
    s_band_y0 = b0;
    s_band_y1 = b1;
    const int64_t t0 = esp_timer_get_time();
    if (s_pulse_on) ESP_LOGD(TAG, "pulse %d us", (int)(t0 - s_pulse_t0));
    s_pulse_t0 = t0;
    s_pulse_units = units;
    const int64_t len = (int64_t)units * PULSE_US;
    const bool long_work = units >= PULSE_DRIVES && units > 1;
    int64_t now = t0, scan_us;
    do {
        const int64_t t = now;
        if (s_epd->maskScan(cur, drv, y0, y1, white_phase >= 0 ? PULSE_WHITE_ROWS : 0,
                            white_phase) != BBEP_SUCCESS) {
            s_awake.hold(false);
            return false;
        }
        now = esp_timer_get_time();
        scan_us = now - t;
        ESP_LOGD(TAG, "scan %d us", (int)scan_us);
    } while (now - t0 + scan_us + (long_work ? 0 : work_us) <= len);
    s_pulse_on = true;
    if (long_work) {
        /* The work would stretch the last scan's drive, or leave no time
         * for more than one: let go of the pixels first. */
        pulse_pace();
        s_pulse_t0 = esp_timer_get_time();
        s_pulse_units = 1;
        s_band_y1 = -1;
        return s_epd->maskScan(NULL, NULL, y0, y1) == BBEP_SUCCESS;
    }
    return true;
}

static void pulse_load(void) { }

/* cur and drv stay valid, and change only together with a new call. */
static void pulse_write_mask(const uint8_t *cur, const uint8_t *drv,
                             int, int, int y0, int y1)
{
    s_pulse_cur = cur;
    s_pulse_drv = drv;
    s_pulse_y0 = y0;
    s_pulse_y1 = y1;
    s_used_y0 = std::min(s_used_y0, y0);
    s_used_y1 = std::max(s_used_y1, y1);
}

/* The engine takes about 1.1 us per driven pixel, a scan with many of
 * them 23 ms instead of 11 (the mask comes from PSRAM). Leave room for
 * two scans: a pixel's charge leaks away between them. */
static int pulse_units(size_t pending)
{
    s_pulse_work_us = 1500 + (int)(pending * 11 / 10);
    int units = 1;
    if (pending > 2500) {
        while (units < PULSE_DRIVES &&
               (PULSE_DRIVES % units || units * PULSE_US < 2 * 23000 + s_pulse_work_us)) units++;
    }
    s_pulse_next = units;
    return units;
}

static bool pulse_activate(void)
{
    static int phase = 0;
    phase = (phase + 1) % PULSE_WHITE_ROWS;
    return pulse_scan(s_pulse_cur, s_pulse_drv, s_pulse_y0, s_pulse_y1,
                      s_pulse_next, s_pulse_work_us, phase);
}

static void pulse_power_off(void)
{
    if (s_pulse_on) {
        pulse_scan(NULL, NULL, 0, -1, 1, PULSE_US);
        s_pulse_on = false;
        s_epd->einkPower(0);
    }
    s_awake.hold(false);
}

static void pulse_clean(const uint8_t *frame)
{
    uint8_t *cur = s_epd->currentBuffer(), *prev = s_epd->previousBuffer();
    memcpy(cur, frame, FRAMEBUFFER_BYTES);
    for (int i = 0; i < FRAMEBUFFER_BYTES; i++) prev[i] = (uint8_t)~frame[i];
    s_awake.hold(true);
    s_epd->partialUpdate(false, 0, PANEL_HEIGHT - 1);
    s_awake.hold(false);
    s_used_y0 = PANEL_HEIGHT;
    s_used_y1 = -1;
}

/* A short drive towards white for the white pixels of the rows used since
 * the last one, see touchup_cb(). */
static void pulse_settle(const uint8_t *frame)
{
    pulse_scan(frame, frame, s_used_y0, s_used_y1, PULSE_SETTLE_DRIVES, 0);
    s_used_y0 = PANEL_HEIGHT;
    s_used_y1 = -1;
}

static bool pulse_start(void)
{
    s_epd->setPasses(PULSE_CLEAN_PASSES);
    epd_pulse_ops_t ops = {};
    ops.width = PANEL_WIDTH;
    ops.height = PANEL_HEIGHT;
    ops.drives = PULSE_DRIVES;
    ops.row_align = 1;
    ops.own_core = true;
    ops.clean_large = true;
    ops.settle_ms = PULSE_SETTLE_MS;
    ops.load = pulse_load;
    ops.write_mask = pulse_write_mask;
    ops.units = pulse_units;
    ops.activate = pulse_activate;
    ops.power_off = pulse_power_off;
    ops.clean = pulse_clean;
    ops.settle = pulse_settle;
    return epd_pulse_start(&ops);
}

extern "C" bool display_fast_refresh_supported(void)
{
    return true;
}
#endif /* CONFIG_DRAFTLING_EPD_T5_47_PULSE */

static void backlight_pwm_init(void)
{
#if defined(EPD47_HAS_FRONTLIGHT)
    if (s_bl_inited) return;
    bl_ledc_setup(H752_BL_PIN, H752_BL_LEDC_TIMER, H752_BL_LEDC_CHANNEL,
                  H752_BL_LEDC_DUTY_RES, H752_BL_LEDC_FREQ_HZ, LEDC_AUTO_CLK, 0);
    s_bl_inited = true;
#endif
}

static bool ensure_epd(void)
{
    if (s_epd) return true;

    s_epd = new FASTEPD();
    if (!s_epd) {
        ESP_LOGE(TAG, "Failed to allocate FastEPD backend");
        return false;
    }

    int rc = s_epd->initPanel(EPD47_FASTEPD_PANEL, EPD47_BUS_HZ);
    if (rc != BBEP_SUCCESS) {
        ESP_LOGE(TAG, "FastEPD initPanel failed: %d", rc);
        delete s_epd;
        s_epd = nullptr;
        return false;
    }

    s_epd->setMode(BB_MODE_1BPP);
#if defined(EPD47_PARTIAL_ONLY)
    /* The skipped rows make a partial pass far shorter than FastEPD's
     * default ~45 ms frame, and each pixel is driven only for about one
     * frame per pass, so 4 passes left shadows of text that moved
     * (black -> white). More passes restore the drive. */
    s_epd->setPasses(EPD47_PARTIAL_PASSES);
    /* ... and skipping the unchanged rows made a pass a few ms long, so
     * typing got a fraction of the drive the whole-screen passes
     * (~32 ms) get, and left the changed letters grey. */
    s_epd->setPartialPassTime(EPD47_PARTIAL_PASS_MIN_US);
#endif
    if (!s_epd->currentBuffer()) {
        ESP_LOGE(TAG, "FastEPD did not allocate a current buffer");
        s_epd->deInit();
        delete s_epd;
        s_epd = nullptr;
        return false;
    }

    return true;
}

extern "C" void display_set_shared_i2c_bus(void *bus_handle)
{
    (void)bus_handle;
}

extern "C" void display_init(int, int, int, int, int, int, int width, int height)
{
    if (s_initialized) return;

    s_fb = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb) {
        s_fb = (uint8_t *)heap_caps_malloc(FRAMEBUFFER_BYTES, MALLOC_CAP_8BIT);
    }
    if (!s_fb) {
        ESP_LOGE(TAG, "Failed to allocate %d-byte framebuffer", FRAMEBUFFER_BYTES);
        return;
    }

    if (!ensure_epd()) {
        heap_caps_free(s_fb);
        s_fb = nullptr;
        return;
    }

    s_width = PANEL_WIDTH;
    s_height = PANEL_HEIGHT;
    if (width != s_width || height != s_height) {
        ESP_LOGW(TAG, "Configured size %dx%d differs from EPD47 panel %dx%d",
                 width, height, s_width, s_height);
    }

    memset(s_fb, 0xFF, FRAMEBUFFER_BYTES);
    s_epd->setMode(BB_MODE_1BPP);
    s_epd->fillScreen(BBEP_WHITE);
    s_epd->backupPlane();

    backlight_pwm_init();
    s_force_full = true;
    epd_fb_clear_dirty(&s_epdfb);
    s_initialized = true;
#if defined(CONFIG_DRAFTLING_EPD_T5_47_PULSE)
    if (display_refresh_fast()) s_pulse = pulse_start();
#endif

    ESP_LOGI(TAG, "EPD47 display initialized (%dx%d panel)", s_width, s_height);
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
    /* Coordinates are *logical* (margin-shrunk) pixels -- offset by
     * the left/top margin into the full physical panel (same
     * convention as display_ws_epd397.cpp / display_xteink_epd.cpp). */
    int px = (int)x + display_margin_left();
    int py = (int)y + display_margin_top();
    epd_fb_fill_rect(&s_epdfb, px, py, 1, 1, color == 0);
    epd_fb_mark_dirty(&s_epdfb, px, py, 1, 1);
}

extern "C" bool display_push_rgb565(int x, int y, int w, int h, const void *color_map)
{
    if (!s_initialized || !s_fb || !color_map || w <= 0 || h <= 0) return false;
    int ox = x + display_margin_left();
    int oy = y + display_margin_top();
    epd_fb_push_rgb565(&s_epdfb, ox, oy, w, h, color_map);
    return true;
}

#if defined(EPD47_PARTIAL_ONLY) && EPD47_TOUCHUP_PASSES > 0
/* Driving the changed pixels darkens the whole panel evenly (also the
 * rows an update leaves alone; updates without changes do not). Once
 * typing pauses for EPD47_TOUCHUP_IDLE_MS, the white pixels get a short
 * drive towards white: with the previous plane all black (0), only the
 * pixels that are white now count as changed, and the black text is left
 * alone. Running it after every keystroke made each one flicker. The
 * LVGL timer runs on the LVGL task, like display_flush(). */
static lv_timer_t *s_touchup_timer;

static void touchup_cb(lv_timer_t *t)
{
    if (s_dirty_x0 >= 0) return;   /* a flush is pending: try again later */
    lv_timer_pause(t);
    if (!s_initialized || !s_epd || !s_fb) return;
    uint8_t *prev = s_epd->previousBuffer();
    uint8_t *cur = s_epd->currentBuffer();
    if (!prev || !cur) return;
    memcpy(cur, s_fb, FRAMEBUFFER_BYTES);
    memset(prev, 0x00, FRAMEBUFFER_BYTES);
    s_epd->setPasses(EPD47_TOUCHUP_PASSES);
    s_epd->setPartialPassTime(0);
    s_awake.hold(true);
    s_epd->partialUpdate(false, 0, s_height - 1);
    s_awake.hold(false);
    s_epd->setPasses(EPD47_PARTIAL_PASSES);
    s_epd->setPartialPassTime(EPD47_PARTIAL_PASS_MIN_US);
}

static void touchup_schedule(void)
{
    if (!s_touchup_timer) {
        s_touchup_timer = lv_timer_create(touchup_cb, EPD47_TOUCHUP_IDLE_MS, NULL);
        if (!s_touchup_timer) return;
    }
    lv_timer_reset(s_touchup_timer);
    lv_timer_resume(s_touchup_timer);
}

static void touchup_cancel(void)
{
    if (s_touchup_timer) lv_timer_pause(s_touchup_timer);
}
#endif

extern "C" void display_flush(void)
{
    if (!s_initialized || !s_fb) return;
    if (!ensure_epd()) return;
    if (s_dirty_x0 < 0) return;

#if defined(CONFIG_DRAFTLING_EPD_T5_47_PULSE)
    if (s_pulse) {
        /* The engine compares the rows with the glass. */
        const int y0 = s_dirty_y0, y1 = s_dirty_y1;
        epd_fb_clear_dirty(&s_epdfb);
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        epd_pulse_submit_rows(s_fb, s_force_full, y0, y1);
        s_force_full = false;
        return;
    }
#endif

    int x0 = s_dirty_x0;
    int y0 = s_dirty_y0;
    int x1 = s_dirty_x1;
    int y1 = s_dirty_y1;
    s_dirty_x0 = s_dirty_y0 = s_dirty_x1 = s_dirty_y1 = -1;

    /* s_clip_* use -1 as the "unset" sentinel; require a non-negative
     * origin so an unset clip is not applied (-1 >= -1 is true and
     * would clamp every flush to an empty rect). */
    if (s_clip_x0 >= 0 && s_clip_y0 >= 0 &&
        s_clip_x1 >= s_clip_x0 && s_clip_y1 >= s_clip_y0) {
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

    s_epd->setMode(BB_MODE_1BPP);
    uint8_t *target = s_epd->currentBuffer();
    if (!target) {
        ESP_LOGE(TAG, "FastEPD current buffer unavailable");
        return;
    }
    memcpy(target, s_fb, FRAMEBUFFER_BYTES);

    long dirty_area = (long)(x1 - x0 + 1) * (y1 - y0 + 1);
    bool huge = dirty_area * 4 > (long)s_width * s_height * 3;
    bool do_full = s_force_full || huge ||
                   s_partial_count >= H752_FULL_REFRESH_INTERVAL;

    int rc;
    s_awake.hold(true);
#if defined(EPD47_PARTIAL_ONLY)
    /* Partial updates only, as on the SSD1677 boards
     * (display_ws_epd397.cpp): no flashing fullUpdate. A "full" refresh
     * (requested, most of the screen dirty, or every
     * H752_FULL_REFRESH_INTERVAL partials) is the same partialUpdate
     * over every row with the previous plane loaded with the inverse of
     * the new frame, so every pixel counts as changed and is re-driven
     * towards its target colour. partialUpdate then copies the new
     * frame into the previous plane itself. */
    if (do_full) {
        uint8_t *prev = s_epd->previousBuffer();
        if (prev) {
            for (int i = 0; i < FRAMEBUFFER_BYTES; i++) prev[i] = (uint8_t)~target[i];
        }
        y0 = 0;
        y1 = s_height - 1;
        s_partial_count = 0;
        ESP_LOGD(TAG, "EPD47 full (partial waveform, all pixels)");
    } else {
        s_partial_count++;
        ESP_LOGD(TAG, "EPD47 partial rows %d-%d", y0, y1);
    }
    rc = s_epd->partialUpdate(false, y0, y1);
    if (rc != BBEP_SUCCESS) {
        ESP_LOGW(TAG, "FastEPD partialUpdate failed: %d", rc);
    }
#if EPD47_TOUCHUP_PASSES > 0
    if (do_full) touchup_cancel();
    else touchup_schedule();
#endif
#else
    /* Small changes (typing, cursor, deletions) go through FastEPD's
     * partialUpdate: it diffs the current plane against the previous
     * plane and drives only the changed pixels in the given row range,
     * in both directions (white->black and black->white), with no
     * full-screen flash. Promote to a flashing fullUpdate when one was
     * explicitly requested, when the dirty area covers most of the
     * screen (a giant partial is slower and dirtier than a full), or
     * every H752_FULL_REFRESH_INTERVAL partials to clear the residual
     * ghosting partial waveforms accumulate. */
    if (do_full) {
        int clear_mode = s_force_full ? CLEAR_SLOW : CLEAR_FAST;
        ESP_LOGD(TAG, "H752 full %d,%d-%d,%d clear=%d", x0, y0, x1, y1, clear_mode);
        rc = s_epd->fullUpdate(clear_mode, false);
        if (rc != BBEP_SUCCESS) {
            ESP_LOGW(TAG, "FastEPD fullUpdate failed: %d", rc);
        }
        s_epd->backupPlane();
        s_partial_count = 0;
    } else {
        ESP_LOGD(TAG, "H752 partial rows %d-%d", y0, y1);
        /* partialUpdate copies the driven rows into the previous plane
         * itself; calling backupPlane() here would also back up rows it
         * did NOT drive and leave them permanently undrawn. */
        rc = s_epd->partialUpdate(false, y0, y1);
        if (rc != BBEP_SUCCESS) {
            ESP_LOGW(TAG, "FastEPD partialUpdate failed: %d", rc);
        }
        s_partial_count++;
    }
#endif
    s_awake.hold(false);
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

extern "C" void display_set_partial_clip(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        s_clip_x0 = s_clip_y0 = s_clip_x1 = s_clip_y1 = -1;
        return;
    }
    s_clip_x0 = std::max(0, x);
    s_clip_y0 = std::max(0, y);
    s_clip_x1 = std::min(s_width  - 1, x + w - 1);
    s_clip_y1 = std::min(s_height - 1, y + h - 1);
}

extern "C" void display_set_backlight(int percent)
{
    if (!s_bl_inited) return;
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    bl_ledc_write(H752_BL_LEDC_CHANNEL, bl_ledc_percent_duty(percent, H752_BL_LEDC_DUTY_MAX));
}

extern "C" void display_sleep(void)
{
}

extern "C" void display_wake(void)
{
}

extern "C" void display_deep_sleep_prepare(void)
{
#if defined(EPD47_HAS_FRONTLIGHT)
    if (s_bl_inited) {
        bl_ledc_write(H752_BL_LEDC_CHANNEL, 0);
    }
    gpio_hold_dis((gpio_num_t)H752_BL_PIN);
    gpio_reset_pin((gpio_num_t)H752_BL_PIN);
    gpio_set_direction((gpio_num_t)H752_BL_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)H752_BL_PIN, 0);
    gpio_hold_en((gpio_num_t)H752_BL_PIN);
#endif

#if defined(CONFIG_DRAFTLING_EPD_T5_47_PULSE)
    if (s_pulse && s_initialized) epd_pulse_drain();
#endif
    if (s_epd) {
        s_epd->deInit();
        delete s_epd;
        s_epd = nullptr;
    }
    s_initialized = false;
}


const char *display_controller_name(void)
{
    return EPD47_CONTROLLER_NAME;
}

#endif /* CONFIG_DRAFTLING_DISPLAY_H752_EPD || CONFIG_DRAFTLING_DISPLAY_T5_47_EPD */
