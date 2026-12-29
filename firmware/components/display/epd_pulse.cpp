#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_EPD_PULSE)

/*
 * Pulse refresh engine -- see epd_pulse.h.
 *
 * The method is SolarOS's pulse mode (github.com/nilseuropa/solar_os,
 * commit e2e415f, Apache-2.0: src/drivers/epd_pixel_budget.c,
 * src/services/solar_os_epd.c, the pulse code of the controller
 * drivers), reimplemented:
 *
 *   - The controller RAM holds a drive mask, not the picture: each
 *     pixel is driven white, black or not at all (the backend's
 *     write_mask()). One activation is one short drive.
 *   - A pixel whose target colour changes gets `drives` drives, one per
 *     activation; a pixel changed again meanwhile starts over, one that
 *     keeps its target keeps its remaining drives. The mask is
 *     rewritten only when it changes, over the box of the pixels still
 *     being driven and the previous box (so finished pixels are
 *     cleared from it).
 *   - The activations run on a task of their own (pulse_task()), so
 *     display_flush() only hands it the new frame: a key typed while
 *     earlier ones are still being driven joins at the next activation.
 *     The analog rails stay on during a burst and are switched off when
 *     no pixel is left (idle_ms later, if the backend asks for it).
 *   - Clean refreshes with the controller's OTP waveform: the first
 *     frame, a submit with clean set (Ctrl+R, a repaint after
 *     display_clear()), and, once the panel has had CLEAN_AGE changed
 *     frames or one pixel CLEAN_EVERY * drives drives (SolarOS's
 *     adaptive cleanup), the next large change, or any change past
 *     twice those.
 *   - A backend may touch the panel up once typing pauses (settle()).
 *   - When an activation gets no answer, the frame is shown with a
 *     clean refresh rather than guessing the panel's state.
 */

#include "epd_pulse.h"

#include <algorithm>
#include <cstring>

#include <esp_heap_caps.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

static const char *TAG = "EpdPulse";

#define CLEAN_EVERY    64
#define CLEAN_AGE      (4 * CLEAN_EVERY)
#define SLEEP_WAIT_MS  15000
/* Per-pixel state: drives left in the low bits, drives since the last
 * clean refresh above them. */
#define PX_LEFT_MASK   0x1F
#define PX_HIST_SHIFT  5
#define PX_HIST_MAX    0x7FF

static epd_pulse_ops_t   s_ops;
static size_t            s_bytes = 0;      /* frame bytes */
static int               s_stride = 0;     /* frame bytes per row */
static SemaphoreHandle_t s_mtx = NULL;
static TaskHandle_t      s_task = NULL;
static uint8_t          *s_target = NULL;  /* latest frame, under s_mtx */
static uint32_t          s_target_seq = 0; /* bumped per frame, under s_mtx */
/* Rows of s_target newer than s_snap; none when y1 < y0. Under s_mtx. */
static int               s_new_y0 = 0, s_new_y1 = -1;
static bool              s_clean_req = false;  /* under s_mtx */
static volatile bool     s_busy = false;   /* worker has work in hand */
static volatile bool     s_draining = false;   /* do not wait idle_ms */

/* Worker-only state. */
static uint8_t  *s_snap = NULL;    /* the frame being driven to */
static uint8_t  *s_cur  = NULL;    /* each pixel's current target */
static uint8_t  *s_drv  = NULL;    /* 1 = pixel has drives left */
static uint16_t *s_px   = NULL;    /* per-pixel drives left / history */
/* Every set byte of s_drv is within [s_lo, s_hi]. */
static size_t    s_lo = SIZE_MAX, s_hi = 0;
static uint32_t  s_seen_seq = 0;
static size_t    s_pending = 0;    /* pixels with drives left */
static int       s_age = 0;        /* changed frames since the last clean */
static int       s_peak = 0;       /* most drives of one pixel since then */
static bool      s_baseline = false;   /* a clean refresh has run */
static bool      s_loaded = false;     /* custom waveform loaded */
static bool      s_mask_dirty = true;
static bool      s_rails_on = false;   /* waiting for idle_ms to pass */
static TickType_t s_last_drive = 0;
static bool      s_settle_due = false; /* driven since the last settle() */
static int       s_settle_age = 0;     /* changed frames since then */
static bool      s_win_valid = false;  /* RAM holds a drive mask */
static bool      s_win_has = false;    /* ... with pixels in s_win_* */
static int       s_win_c0, s_win_c1, s_win_y0, s_win_y1;

/* True when the four bytes at i (aligned) are zero in a ^ b, so the
 * loops over the frame can skip them: the buffers are in PSRAM and few
 * pixels are active at a time. */
static inline bool skip4(const uint8_t *a, const uint8_t *b, size_t i)
{
    if ((i & 3) || i + 4 > s_bytes) return false;
    uint32_t va, vb = 0;
    memcpy(&va, a + i, 4);
    if (b) memcpy(&vb, b + i, 4);
    return va == vb;
}

static void clean(void)
{
    s_ops.power_off();
    s_rails_on = false;
    s_ops.clean(s_snap);
    memcpy(s_cur, s_snap, s_bytes);
    memset(s_drv, 0, s_bytes);
    memset(s_px, 0, (size_t)s_ops.width * s_ops.height * sizeof(uint16_t));
    s_lo = SIZE_MAX;
    s_hi = 0;
    s_pending = 0;
    s_age = 0;
    s_peak = 0;
    s_settle_due = false;
    s_settle_age = 0;
    s_baseline = true;
    s_loaded = false;
    s_win_valid = false;
    s_win_has = false;
    s_mask_dirty = true;
}

/* Give every pixel whose target changed a fresh set of drives.
 * Looks at rows [y0, y1]; returns the number of bytes that changed. */
static size_t retarget(int y0, int y1)
{
    const size_t end = (size_t)(y1 + 1) * s_stride;
    const uint16_t black = (uint16_t)s_ops.drives;
    const uint16_t white = (uint16_t)(s_ops.drives_white ? s_ops.drives_white : s_ops.drives);
    size_t changed = 0;
    for (size_t i = (size_t)y0 * s_stride; i < end; i++) {
        if (skip4(s_snap, s_cur, i)) { i += 3; continue; }
        uint8_t diff = (uint8_t)(s_snap[i] ^ s_cur[i]);
        if (!diff) continue;
        changed++;
        size_t px0 = (i / s_stride) * s_ops.width + (i % s_stride) * 8;
        for (int b = 0; b < 8; b++) {
            if (!(diff & (0x80 >> b))) continue;
            uint16_t *p = &s_px[px0 + b];
            if ((*p & PX_LEFT_MASK) == 0) s_pending++;
            *p = (uint16_t)((*p & ~PX_LEFT_MASK) |
                            ((s_snap[i] & (0x80 >> b)) ? white : black));
        }
        s_drv[i] |= diff;
        if (i < s_lo) s_lo = i;
        if (i > s_hi) s_hi = i;
        s_cur[i] = s_snap[i];
    }
    if (changed) s_mask_dirty = true;
    return changed;
}

/* Byte columns and rows holding pixels with drives left. */
static bool active_box(int *c0, int *c1, int *y0, int *y1)
{
    int cc0 = s_stride, cc1 = -1, yy0 = -1, yy1 = -1;
    size_t lo = SIZE_MAX, hi = 0;
    for (size_t i = s_lo & ~(size_t)3; i <= s_hi && i < s_bytes; i++) {
        if (skip4(s_drv, NULL, i)) { i += 3; continue; }
        if (!s_drv[i]) continue;
        if (lo == SIZE_MAX) lo = i;
        hi = i;
        const int y = (int)(i / s_stride), c = (int)(i % s_stride);
        if (c < cc0) cc0 = c;
        if (c > cc1) cc1 = c;
        if (yy0 < 0) yy0 = y;
        yy1 = y;
    }
    s_lo = lo;
    s_hi = hi;
    if (yy0 < 0) return false;
    *c0 = cc0; *c1 = cc1; *y0 = yy0; *y1 = yy1;
    return true;
}

static void write_mask(void)
{
    if (s_ops.full_mask) {
        s_ops.write_mask(s_cur, s_drv, 0, s_stride - 1, 0, s_ops.height - 1);
        s_mask_dirty = false;
        return;
    }
    int c0 = 0, c1 = 0, y0 = 0, y1 = 0;
    const bool active = active_box(&c0, &c1, &y0, &y1);
    if (active && s_ops.row_align > 1) {
        const int a = s_ops.row_align;
        y0 -= y0 % a;
        y1 = std::min(s_ops.height - 1, y1 - y1 % a + a - 1);
    }
    const int a_c0 = c0, a_c1 = c1, a_y0 = y0, a_y1 = y1;
    if (!s_win_valid) {
        /* The RAM still holds a frame: replace it whole once. */
        c0 = 0; c1 = s_stride - 1; y0 = 0; y1 = s_ops.height - 1;
    } else if (!active) {
        if (!s_win_has) { s_mask_dirty = false; return; }  /* already clear */
        c0 = s_win_c0; c1 = s_win_c1; y0 = s_win_y0; y1 = s_win_y1;
    } else if (s_win_has) {
        /* Also clear the bits of the previous mask. */
        c0 = std::min(c0, s_win_c0); c1 = std::max(c1, s_win_c1);
        y0 = std::min(y0, s_win_y0); y1 = std::max(y1, s_win_y1);
    }
    s_ops.write_mask(s_cur, s_drv, c0, c1, y0, y1);
    s_win_has = active;
    s_win_c0 = a_c0; s_win_c1 = a_c1; s_win_y0 = a_y0; s_win_y1 = a_y1;
    s_win_valid = true;
    s_mask_dirty = false;
}

/* One activation; then one drive less for every pixel driven.
 * False when the panel did not answer. */
static bool cycle(void)
{
    const unsigned units = s_ops.units ? (unsigned)s_ops.units(s_pending) : 1;
    if (!s_loaded) {
        s_ops.load();
        s_loaded = true;
        s_win_valid = false;
        s_win_has = false;
        s_mask_dirty = true;
    }
    if (s_mask_dirty || s_ops.full_mask) write_mask();
    if (!s_ops.activate()) return false;
    s_rails_on = true;
    s_last_drive = xTaskGetTickCount();
    s_settle_due = s_ops.settle != NULL;
    for (size_t i = s_lo & ~(size_t)3; i <= s_hi && i < s_bytes; i++) {
        if (skip4(s_drv, NULL, i)) { i += 3; continue; }
        uint8_t m = s_drv[i];
        if (!m) continue;
        size_t px0 = (i / s_stride) * s_ops.width + (i % s_stride) * 8;
        for (int b = 0; b < 8; b++) {
            uint8_t bit = (uint8_t)(0x80 >> b);
            if (!(m & bit)) continue;
            uint16_t *p = &s_px[px0 + b];
            unsigned hist = *p >> PX_HIST_SHIFT;
            unsigned left = *p & PX_LEFT_MASK;
            hist = std::min<unsigned>(hist + units, PX_HIST_MAX);
            if ((int)hist > s_peak) s_peak = (int)hist;
            left -= std::min(left, units);
            *p = (uint16_t)((hist << PX_HIST_SHIFT) | left);
            if (left == 0) {
                s_drv[i] &= (uint8_t)~bit;
                s_pending--;
                s_mask_dirty = true;
            }
        }
    }
    return true;
}

/* How long the rails may still stay on; 0: switch them off now. */
static TickType_t idle_left(void)
{
    if (!s_rails_on || s_draining || s_ops.idle_ms <= 0) return 0;
    const TickType_t idle = pdMS_TO_TICKS(s_ops.idle_ms);
    const TickType_t gone = xTaskGetTickCount() - s_last_drive;
    return gone < idle ? idle - gone : 0;
}

/* How long until the touch-up after a typing pause; 0: now. */
static TickType_t settle_left(void)
{
    if (!s_settle_due || s_draining) return portMAX_DELAY;
    const TickType_t wait = pdMS_TO_TICKS(s_ops.settle_ms);
    const TickType_t gone = xTaskGetTickCount() - s_last_drive;
    return gone < wait ? wait - gone : 0;
}

static void pulse_task(void *)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, s_pending ? 0 :
                                 s_rails_on ? idle_left() : settle_left());

        bool do_clean = false, fresh = false;
        int y0 = 0, y1 = -1;
        /* Do not hold a drive up while a frame is being copied in: it
         * joins at the next one. */
        if (xSemaphoreTake(s_mtx, s_pending ? 0 : portMAX_DELAY) != pdTRUE) {
            if (!cycle()) {
                ESP_LOGW(TAG, "no answer from the panel, clean refresh");
                clean();
            }
            continue;
        }
        if (s_target_seq != s_seen_seq) {
            y0 = s_new_y0;
            y1 = s_new_y1;
            s_new_y1 = -1;
            if (y1 >= y0) {
                const size_t o = (size_t)y0 * s_stride;
                memcpy(s_snap + o, s_target + o, (size_t)(y1 - y0 + 1) * s_stride);
            }
            s_seen_seq = s_target_seq;
            fresh = true;
        }
        do_clean = s_clean_req;
        s_clean_req = false;
        const bool pause = !s_pending && !fresh && settle_left() == 0;
        bool settle = pause;
        s_busy = fresh || do_clean || s_pending || s_rails_on || settle;
        xSemaphoreGive(s_mtx);

        if (fresh && s_baseline && !do_clean) {
            size_t changed = retarget(y0, y1);
            if (changed) {
                const int limit = CLEAN_EVERY * std::max(s_ops.drives, s_ops.drives_white);
                s_age++;
                s_settle_age++;
                if (s_ops.settle && s_ops.settle_frames > 0 &&
                    s_settle_age >= s_ops.settle_frames) settle = true;
                bool due  = s_ops.clean_large || s_age >= CLEAN_AGE || s_peak >= limit;
                bool over = s_age >= 2 * CLEAN_AGE || s_peak >= 2 * limit;
                if (over || (due && changed > s_bytes / 6)) do_clean = true;
            }
        }
        if (do_clean || (fresh && !s_baseline)) {
            clean();
            settle = false;
        }
        if (settle) {
            s_ops.settle(s_cur, pause);
            s_rails_on = true;
            s_settle_due = false;
            s_settle_age = 0;
        }

        if (s_pending && !cycle()) {
            ESP_LOGW(TAG, "no answer from the panel, clean refresh");
            clean();
        }
        if (!s_pending && idle_left() == 0) {
            s_ops.power_off();
            s_rails_on = false;
            xSemaphoreTake(s_mtx, portMAX_DELAY);
            if (s_target_seq == s_seen_seq && !s_clean_req) s_busy = false;
            xSemaphoreGive(s_mtx);
        }
    }
}

extern "C" bool epd_pulse_start(const epd_pulse_ops_t *ops)
{
    s_ops = *ops;
    s_stride = s_ops.width / 8;
    s_bytes = (size_t)s_stride * s_ops.height;
    const size_t px = (size_t)s_ops.width * s_ops.height;
    s_target = (uint8_t *)heap_caps_malloc(s_bytes, MALLOC_CAP_SPIRAM);
    s_snap   = (uint8_t *)heap_caps_malloc(s_bytes, MALLOC_CAP_SPIRAM);
    s_cur    = (uint8_t *)heap_caps_malloc(s_bytes, MALLOC_CAP_SPIRAM);
    s_drv    = (uint8_t *)heap_caps_calloc(1, s_bytes, MALLOC_CAP_SPIRAM);
    s_px     = (uint16_t *)heap_caps_calloc(px, sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    s_mtx    = xSemaphoreCreateMutex();
    s_new_y1 = -1;
    if (!s_target || !s_snap || !s_cur || !s_drv || !s_px || !s_mtx) {
        ESP_LOGE(TAG, "out of memory, standard refresh");
        return false;
    }
    /* Internal-RAM stack; below the LVGL task (5), which only hands
     * frames over, unless the backend scans the panel itself. */
    BaseType_t ok = s_ops.own_core
        ? xTaskCreatePinnedToCore(pulse_task, "epd_pulse", 4096, NULL, 6, &s_task, 1)
        : xTaskCreate(pulse_task, "epd_pulse", 4096, NULL, 4, &s_task);
    if (ok != pdPASS) {
        ESP_LOGE(TAG, "no task, standard refresh");
        return false;
    }
    ESP_LOGI(TAG, "pulse refresh, %d drives", s_ops.drives);
    return true;
}

extern "C" void epd_pulse_submit(const uint8_t *fb, bool clean_req)
{
    epd_pulse_submit_rows(fb, clean_req, 0, s_ops.height - 1);
}

extern "C" void epd_pulse_submit_rows(const uint8_t *fb, bool clean_req, int y0, int y1)
{
    y0 = std::max(y0, 0);
    y1 = std::min(y1, s_ops.height - 1);
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    if (y1 >= y0) {
        const size_t o = (size_t)y0 * s_stride;
        memcpy(s_target + o, fb + o, (size_t)(y1 - y0 + 1) * s_stride);
        const bool none = s_new_y1 < s_new_y0;
        s_new_y0 = none ? y0 : std::min(s_new_y0, y0);
        s_new_y1 = none ? y1 : std::max(s_new_y1, y1);
    }
    s_target_seq++;
    if (clean_req) s_clean_req = true;
    s_busy = true;
    xSemaphoreGive(s_mtx);
    xTaskNotifyGive(s_task);
}

extern "C" void epd_pulse_drain(void)
{
    s_draining = true;
    if (s_ops.idle_ms > 0) xTaskNotifyGive(s_task);
    for (int ms = 0; ms < SLEEP_WAIT_MS && s_busy; ms += 10) {
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (s_busy) ESP_LOGW(TAG, "still busy before sleep");
    vTaskSuspend(s_task);
}

#endif /* CONFIG_DRAFTLING_EPD_PULSE */
