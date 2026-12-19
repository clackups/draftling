#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_EPD_UC8179_QUICK)

/*
 * UC8179 fast refresh, XType's quick update for the UC8179
 * (github.com/arussellturner/XType, MIT, src/Hw.cpp): the changed
 * window, found by comparing the frame with the one on the glass
 * (s_shown), is sent to NEW (DTM2) inside a PTL window and driven with
 * a custom LUT (registers 0x20-0x24, PANEL_SETTING REG = 1) at the
 * fastest frame rate (PLL 0x0F, put back to 0x06 afterwards): "Type"
 * drives only the changing pixels, every 16th update and every window
 * over 4096 bytes "TypeHold" also holds the unchanged ones, and a
 * "Settle" pass over the panel follows 600 ms after typing stops.
 * Windows over 8192 bytes use the backend's OTP partial refresh (or,
 * without one, TypeHold as well: black / white / red panels), and
 * the first update, Ctrl+R, a repaint after display_clear() and the
 * next large change after 250 updates its clean refresh. Rails off
 * (POWER_OFF) after 1.5 s idle. The update waits for BUSY (about
 * 30 ms + 5 ms a frame plus the transfer).
 */

#include <algorithm>
#include <cstring>

#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lvgl.h>

#include "epd_uc8179_quick.h"

static const char *TAG = "EpdUc8179Quick";

static constexpr int      FRAME_SCALE      = 4;    /* PLL 0x0F frames per 50 Hz frame */
static constexpr uint8_t  PLL_FAST         = 0x0F;
static constexpr uint8_t  PLL_DEFAULT      = 0x06;
static constexpr size_t   HOLD_BYTES       = 4096;
static constexpr size_t   LARGE_BYTES      = 8192;
static constexpr int      HOLD_EVERY       = 16;
static constexpr int      BEFORE_CLEAN     = 250;
static constexpr uint32_t SETTLE_AFTER_MS  = 600;
static constexpr uint32_t RAILS_OFF_MS     = 1500;
static constexpr uint32_t BUSY_TIMEOUT_MS  = 3000;
static constexpr uint32_t TIMER_MS         = 50;

typedef enum { LUT_NONE, LUT_TYPE, LUT_HOLD, LUT_SETTLE } lut_t;

static epd_uc8179_quick_cfg_t s_cfg;
static bool        s_ready = false;
static int         s_stride = 0;
static size_t      s_bytes = 0;
static uint8_t    *s_shown = NULL;
static uint8_t    *s_win = NULL;     /* a window to send: LARGE_BYTES, the
                                      * frame without otp_partial */
static lut_t       s_lut = LUT_NONE;
static bool        s_clean_done = false;
static bool        s_settle_pending = false;
static int         s_since_hold = 0;
static int         s_count = 0;
static uint32_t    s_last_ms = 0;
static lv_timer_t *s_timer = NULL;

static uint32_t now_ms(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

static void param1(uint8_t cmd, uint8_t v) { s_cfg.param(cmd, &v, 1); }

/* BUSY_N: waits for the operation to start (up to 50 ms), then for
 * its end. False on a timeout. */
static bool wait_busy(bool for_start)
{
    const gpio_num_t pin = (gpio_num_t)s_cfg.busy_gpio;
    int64_t t0 = esp_timer_get_time();
    if (for_start) {
        while (gpio_get_level(pin) == 1 && esp_timer_get_time() - t0 < 50 * 1000) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    } else {
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    t0 = esp_timer_get_time();
    while (gpio_get_level(pin) == 0) {
        if (esp_timer_get_time() - t0 > (int64_t)BUSY_TIMEOUT_MS * 1000) {
            ESP_LOGW(TAG, "BUSY after %u ms", (unsigned)BUSY_TIMEOUT_MS);
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return true;
}

static void rails_off(void)
{
    if (!*s_cfg.power_on) return;
    s_cfg.param(0x02, NULL, 0); /* POWER_OFF */
    (void)wait_busy(true);
    *s_cfg.power_on = false;
}

static void load_lut(lut_t which)
{
    if (s_lut == which) return;
    const int frames = std::clamp(s_cfg.frames, FRAME_SCALE + 1, 255);
    uint8_t sel[5] = {}; /* VCOM, WW, KW (black -> white), WK, KK */
    uint8_t p0 = (uint8_t)frames, p1 = 0;
    if (which == LUT_TYPE) {
        sel[2] = 0x80;
        sel[3] = 0x40;
    } else if (which == LUT_HOLD) {
        p0 = FRAME_SCALE;
        p1 = (uint8_t)(frames - FRAME_SCALE);
        sel[1] = 0x80; /* white holds white (phase 0) */
        sel[2] = 0xA0; /* black -> white (phases 0, 1) */
        sel[3] = 0x50; /* white -> black (phases 0, 1) */
        sel[4] = 0x40; /* black holds black (phase 0) */
    } else {
        p0 = (uint8_t)std::clamp(s_cfg.settle_frames > 0 ? s_cfg.settle_frames
                                                         : 4 * FRAME_SCALE, 1, 255);
        sel[1] = 0x80;
        sel[4] = 0x40;
    }
    uint8_t lut[42] = {};
    lut[5] = 1; /* repeat */
    for (int i = 0; i < 5; ++i) {
        lut[0] = sel[i];
        lut[1] = p0;
        lut[2] = p1;
        s_cfg.param((uint8_t)(0x20 + i), lut, sizeof(lut));
    }
    s_lut = which;
}

static void set_window(int col0, int row0, int cols, int rows)
{
    const uint16_t x0 = (uint16_t)(col0 * 8);
    const uint16_t x1 = (uint16_t)((col0 + cols) * 8 - 1);
    uint16_t y0 = (uint16_t)row0, y1 = (uint16_t)(row0 + rows - 1);
    if (s_cfg.rows_bottom_first) {
        y0 = (uint16_t)(s_cfg.height - (row0 + rows));
        y1 = (uint16_t)(s_cfg.height - row0 - 1);
    }
    const uint8_t w[9] = {
        (uint8_t)(x0 >> 8), (uint8_t)(x0 & 0xF8),
        (uint8_t)(x1 >> 8), (uint8_t)(x1 | 0x07),
        (uint8_t)(y0 >> 8), (uint8_t)(y0 & 0xFF),
        (uint8_t)(y1 >> 8), (uint8_t)(y1 & 0xFF),
        0x01,
    };
    s_cfg.param(0x90, w, sizeof(w)); /* PARTIAL_WINDOW */
}

/* A window of s_shown to a RAM plane through s_win (one queued
 * transfer; the next command waits for it, and s_win is rewritten only
 * after a command). */
static void send_window(uint8_t ram, int col0, int row0, int cols, int rows)
{
    uint8_t *dst = s_win;
    for (int i = 0; i < rows; ++i) {
        const int r = s_cfg.rows_bottom_first ? row0 + rows - 1 - i : row0 + i;
        memcpy(dst, s_shown + (size_t)r * s_stride + col0, (size_t)cols);
        dst += cols;
    }
    s_cfg.cmd(ram);
    s_cfg.data(s_win, (size_t)cols * rows);
}

static void prepare(lut_t lut)
{
    s_cfg.param(0x00, s_cfg.psr_custom, s_cfg.psr_len); /* custom LUT */
    if (s_cfg.pfs >= 0) param1(0x03, (uint8_t)s_cfg.pfs);
    if (s_cfg.gate_scan >= 0) param1(0xE1, (uint8_t)s_cfg.gate_scan);
    static const uint8_t cdi_active[2] = { 0x29, 0x07 };
    s_cfg.param(0x50, cdi_active, 2);
    param1(0xE0, 0x02);                                  /* CCSET */
    param1(0xE5, 0x5A);                                  /* TSSET */
    param1(0x30, PLL_FAST);
    load_lut(lut);
    if (!*s_cfg.power_on) {
        s_cfg.param(0x04, NULL, 0); /* POWER_ON */
        (void)wait_busy(true);
        *s_cfg.power_on = true;
    }
}

/* One custom-LUT update of a window of s_shown, or of the whole panel
 * without sending anything (cols == 0, the settle pass). */
static bool update(lut_t lut, int col0, int row0, int cols, int rows)
{
    s_cfg.param(0x91, NULL, 0); /* PARTIAL_IN */
    if (cols > 0) {
        set_window(col0, row0, cols, rows);
        send_window(0x13, col0, row0, cols, rows); /* NEW */
    } else {
        set_window(0, 0, s_stride, s_cfg.height);
    }
    prepare(lut);
    s_cfg.param(0x12, NULL, 0); /* DISPLAY_REFRESH */
    const bool ok = wait_busy(true);
    param1(0x30, PLL_DEFAULT);
    if (cols > 0) {
        set_window(col0, row0, cols, rows);
        send_window(0x10, col0, row0, cols, rows); /* OLD <- shown */
        set_window(0, 0, s_stride, s_cfg.height);
    }
    s_cfg.param(0x92, NULL, 0); /* PARTIAL_OUT */
    s_cfg.param(0x50, s_cfg.cdi_idle, 2);
    s_cfg.param(0x00, s_cfg.psr_otp, s_cfg.psr_len); /* the backend's LUTs */
    return ok;
}

static void clean(const uint8_t *fb)
{
    s_cfg.clean(fb);
    memcpy(s_shown, fb, s_bytes);
    s_lut = LUT_NONE;
    s_clean_done = true;
    s_settle_pending = false;
    s_since_hold = 0;
    s_count = 0;
    s_last_ms = now_ms();
}

/* The byte-aligned window that differs from the glass. */
static bool find_window(const uint8_t *fb, int *col0, int *row0, int *cols, int *rows)
{
    int r0 = -1, r1 = -1, c0 = s_stride, c1 = -1;
    for (int r = 0; r < s_cfg.height; ++r) {
        const uint8_t *a = fb + (size_t)r * s_stride;
        const uint8_t *b = s_shown + (size_t)r * s_stride;
        if (memcmp(a, b, (size_t)s_stride) == 0) continue;
        if (r0 < 0) r0 = r;
        r1 = r;
        int l = 0;
        while (a[l] == b[l]) ++l;
        int h = s_stride - 1;
        while (a[h] == b[h]) --h;
        c0 = std::min(c0, l);
        c1 = std::max(c1, h);
    }
    if (r0 < 0) return false;
    *col0 = c0; *row0 = r0; *cols = c1 - c0 + 1; *rows = r1 - r0 + 1;
    return true;
}

static void timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_ready) return;
    const uint32_t since = now_ms() - s_last_ms;
    if (s_settle_pending && since >= SETTLE_AFTER_MS) {
        s_settle_pending = false;
        s_since_hold = 0;
        if (!update(LUT_SETTLE, 0, 0, 0, 0)) s_clean_done = false;
    } else if (*s_cfg.power_on && since >= RAILS_OFF_MS) {
        rails_off();
    }
}

extern "C" void epd_uc8179_quick_show(const uint8_t *fb, bool full)
{
    if (!s_ready) return;
    /* Created here, not in init: display_init() runs before lv_init(). */
    if (!s_timer) s_timer = lv_timer_create(timer_cb, TIMER_MS, NULL);
    int col0 = 0, row0 = 0, cols = 0, rows = 0;
    const bool changed = find_window(fb, &col0, &row0, &cols, &rows);
    const size_t bytes = changed ? (size_t)cols * rows : 0;
    const bool large = bytes > LARGE_BYTES;
    const bool otp = large && s_cfg.otp_partial;
    if (full || !s_clean_done || (large && s_count >= BEFORE_CLEAN)) {
        clean(fb);
        return;
    }
    if (!changed) return;
    ++s_count;
    bool ok = true;
    if (otp) {
        s_cfg.otp_partial(fb);
        memcpy(s_shown, fb, s_bytes);
        s_lut = LUT_NONE;
        s_settle_pending = false;
        s_since_hold = 0;
    } else {
        /* Send from s_shown, which LVGL does not touch. */
        for (int r = row0; r < row0 + rows; ++r) {
            memcpy(s_shown + (size_t)r * s_stride + col0,
                   fb + (size_t)r * s_stride + col0, (size_t)cols);
        }
        const bool hold = bytes > HOLD_BYTES || ++s_since_hold >= HOLD_EVERY;
        if (hold) s_since_hold = 0;
        ok = update(hold ? LUT_HOLD : LUT_TYPE, col0, row0, cols, rows);
        s_settle_pending = true;
    }
    s_last_ms = now_ms();
    if (!ok) s_clean_done = false; /* the next update is a clean one */
}

extern "C" bool epd_uc8179_quick_init(const epd_uc8179_quick_cfg_t *cfg)
{
    if (!cfg || !cfg->param || !cfg->cmd || !cfg->data || !cfg->power_on ||
        !cfg->clean || cfg->width % 8 ||
        cfg->psr_len < 1 || cfg->psr_len > 2) {
        return false;
    }
    s_cfg = *cfg;
    s_stride = cfg->width / 8;
    s_bytes = (size_t)s_stride * cfg->height;
    if (!s_shown) s_shown = (uint8_t *)heap_caps_malloc(s_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    const size_t win = cfg->otp_partial ? LARGE_BYTES : s_bytes;
    if (!s_win) s_win = (uint8_t *)heap_caps_malloc(win, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_shown || !s_win) {
        ESP_LOGE(TAG, "no memory for the quick refresh");
        return false;
    }
    memset(s_shown, 0xFF, s_bytes);
    s_lut = LUT_NONE;
    s_clean_done = s_settle_pending = false;
    s_since_hold = s_count = 0;
    s_last_ms = now_ms();
    s_ready = true;
    ESP_LOGI(TAG, "UC8179 quick refresh, %d frames", cfg->frames);
    return true;
}

#endif /* CONFIG_DRAFTLING_EPD_UC8179_QUICK */
