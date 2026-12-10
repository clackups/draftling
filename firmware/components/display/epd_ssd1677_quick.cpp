#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_QUICK)

/*
 * Quick refresh for SSD1677 e-paper panels -- see epd_ssd1677_quick.h.
 *
 * The method is XType's (github.com/arussellturner/XType, MIT
 * licensed, src/Hw.cpp, "Quick updates: talking to the SSD1677
 * directly"):
 *
 *   - only the window of the frame that changed is sent, and a short
 *     custom waveform drives only the pixels that change (the "Type"
 *     table: black -> white and white -> black for type_frames frames
 *     of 20 ms), so typed text appears without the background
 *     blinking;
 *   - every HOLD_EVERY updates the waveform also holds the unchanged
 *     pixels at their colour for two 5 ms frames ("TypeHold"): each
 *     scan nudges undriven pixels towards grey, and without it the
 *     screen turns speckled while a key is held down;
 *   - when typing pauses (SETTLE_AFTER_MS) one "Settle" pass drives
 *     every pixel towards the colour it already has, which darkens
 *     the text the short waveform drew and clears faint ghosts;
 *   - the analog rails stay up between updates and are switched off
 *     RAILS_OFF_AFTER_MS after the last one; with a reinit callback
 *     the controller is also put into deep sleep IDLE_SLEEP_AFTER_MS
 *     after it (in standby the panel still greys and speckles), and
 *     the next update resets it and paints the frame ("Wake");
 *   - a large change (a new screen, scrolling) uses the panel's own
 *     partial waveform from OTP, which is crisper on large areas, and
 *     after QUICK_BEFORE_CLEAN updates the next large change is a
 *     clean full refresh (the standard method of AGENTS.md: RED RAM
 *     loaded with the inverse of the frame and the 0xFC sequence).
 *
 * The controller compares its two RAM planes to pick a waveform row:
 * RED is what the glass shows, BW what it should show. After every
 * update both planes are written with the shown frame for the window
 * that changed (writing only RED is not enough: the next update then
 * drags the window back towards what it showed two updates ago).
 *
 * The waveform voltages are XType's for the Xteink X4's SSD1677 panel,
 * the same as the Seeed reTerminal Sticky's fast method uses.
 *
 * Updates are started without waiting for BUSY (this runs from the
 * LVGL flush callback, and blocking there stops input polling); the
 * next command waits first. Data sent to the controller is queued,
 * so it is always sent from s_shown / s_scratch, which are changed
 * only after a command (a command waits for queued data).
 */

#include "epd_ssd1677_quick.h"

#include <cstring>

#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lvgl.h>

static const char *TAG = "EpdQuick";

/* A window larger than this (bytes) is a
 * large change (a sixth of an 800x480 frame), shown with the panel's
 * own partial waveform. */
static constexpr size_t   LARGE_WINDOW_BYTES   = 8192;
static constexpr int      HOLD_EVERY           = 8;
static constexpr int      QUICK_BEFORE_CLEAN   = 250;
static constexpr uint32_t SETTLE_AFTER_MS      = 600;
static constexpr uint32_t RAILS_OFF_AFTER_MS   = 1500;
static constexpr uint32_t IDLE_SLEEP_AFTER_MS  = 2500;
static constexpr uint32_t TIMER_MS             = 50;
static constexpr int      BUSY_TIMEOUT_MS      = 3000;
static constexpr int      WAKE_PAGE_FRAMES     = 8;

/* Update-control-2 sequences: bit 7 clock on, bit 6 analog on, bits
 * 5..4 load temperature / OTP waveform, bits 3..2 display using RED
 * as the old image, bits 1..0 analog and clock off. */
static constexpr uint8_t SEQ_POWER_ON_SHOW   = 0xCC;
static constexpr uint8_t SEQ_SHOW            = 0x0C;
static constexpr uint8_t SEQ_OTP_POWER_ON    = 0xFC;
static constexpr uint8_t SEQ_OTP             = 0x3C;
static constexpr uint8_t SEQ_POWER_OFF       = 0x03;
static constexpr uint8_t BORDER_PARKED       = 0x80;
static constexpr uint8_t BORDER_ACTIVE       = 0xC0;

typedef enum {
    LUT_NONE, LUT_TYPE, LUT_TYPE_HOLD, LUT_SETTLE, LUT_WAKE, LUT_WAKE_PAGE,
} lut_t;

static epd_quick_cfg_t s_cfg;
static int       s_stride;          /* bytes per row */
static size_t    s_bytes;           /* bytes per frame */
static uint8_t  *s_shown = NULL;    /* what the glass shows */
static uint8_t  *s_scratch = NULL;  /* inverse frame of a clean refresh */
static bool      s_ready = false;

static bool      s_pending = false;      /* an update is running */
static bool      s_sync = false;         /* write the window to both planes when done */
static int       s_sync_col0, s_sync_row0, s_sync_cols, s_sync_rows;
static bool      s_rails_on = false;
static bool      s_asleep = false;       /* controller in deep sleep */
static lut_t     s_lut = LUT_NONE;
static bool      s_clean_done = false;   /* a clean refresh ran since power-on */
static bool      s_force_full = false;
static bool      s_settle_pending = false;
static int       s_since_hold = 0;
static int       s_quick_count = 0;
static uint32_t  s_last_update_ms = 0;
static lv_timer_t *s_timer = NULL;
static bool      s_timer_failed = false;

static uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void cmd(uint8_t c) { s_cfg.cmd(c); }
static void param(const uint8_t *d, size_t n) { s_cfg.param(d, n); }
static void data1(uint8_t d) { s_cfg.param(&d, 1); }
/* Queued: only s_shown / s_scratch. */
static void data(const uint8_t *d, size_t n) { s_cfg.data(d, n); }

static bool busy(void)
{
    return gpio_get_level((gpio_num_t)s_cfg.busy_gpio) == 1;
}

/* RAM window in pixels (x and w multiples of 8): X counts up, Y counts
 * down, gates addressed from the bottom -- as every SSD1677 backend of
 * these panels does. */
static void set_window(int x, int y, int w, int h)
{
    int y_win = s_cfg.height - y - h;
    int y_top = y_win + h - 1;
    int x_end = x + w - 1;
    cmd(0x11); data1(0x01); /* DATA_ENTRY_MODE */
    const uint8_t xr[4] = { (uint8_t)(x & 0xFF), (uint8_t)(x >> 8),
                            (uint8_t)(x_end & 0xFF), (uint8_t)(x_end >> 8) };
    const uint8_t yr[4] = { (uint8_t)(y_top & 0xFF), (uint8_t)(y_top >> 8),
                            (uint8_t)(y_win & 0xFF), (uint8_t)(y_win >> 8) };
    cmd(0x44); param(xr, 4);  /* SET_RAM_X_RANGE */
    cmd(0x45); param(yr, 4);  /* SET_RAM_Y_RANGE */
    cmd(0x4E); param(xr, 2);  /* SET_RAM_X_COUNTER */
    cmd(0x4F); param(yr, 2);  /* SET_RAM_Y_COUNTER */
}

/* Sends a window of buf into a RAM plane (0x24 BW, 0x26 RED); the
 * caller has set the RAM window. */
static void send_window(uint8_t ram, const uint8_t *buf,
                        int col0, int row0, int cols, int rows)
{
    cmd(ram);
    if (cols == s_stride) {
        data(buf + (size_t)row0 * s_stride, (size_t)cols * rows);
        return;
    }
    for (int r = row0; r < row0 + rows; ++r) {
        data(buf + (size_t)r * s_stride + col0, (size_t)cols);
    }
}

static void write_planes(int col0, int row0, int cols, int rows)
{
    set_window(col0 * 8, row0, cols * 8, rows);
    send_window(0x24, s_shown, col0, row0, cols, rows);
    set_window(col0 * 8, row0, cols * 8, rows);
    send_window(0x26, s_shown, col0, row0, cols, rows);
}

/* Records a started update; its window (cols > 0) is written to both
 * planes once it is done. */
static void started(int col0, int row0, int cols, int rows)
{
    vTaskDelay(pdMS_TO_TICKS(2)); /* let BUSY rise */
    s_pending = true;
    s_sync = cols > 0;
    s_sync_col0 = col0;
    s_sync_row0 = row0;
    s_sync_cols = cols;
    s_sync_rows = rows;
}

/* Waits for the running update and writes its window to both planes.
 * A timeout leaves the planes unknown: the next update is a clean
 * one. */
static void wait_idle(void)
{
    if (!s_pending) return;
    int64_t start = esp_timer_get_time();
    while (busy()) {
        if (esp_timer_get_time() - start > (int64_t)BUSY_TIMEOUT_MS * 1000) {
            ESP_LOGW(TAG, "BUSY still active after %d ms", BUSY_TIMEOUT_MS);
            s_force_full = true;
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    s_pending = false;
    if (s_sync) {
        write_planes(s_sync_col0, s_sync_row0, s_sync_cols, s_sync_rows);
        s_sync = false;
    }
}

/* XType's waveform tables in the 110-byte layout of the LUT register:
 * five rows of ten voltage-select bytes (row = old/new pairing: 0
 * black stays black, 1 black -> white, 2 white -> black, 3 white
 * stays white; two bits per phase, 01 = black voltage, 10 = white),
 * ten timing groups of five bytes (frames of phases A, B, ...), five
 * frame-rate bytes, then VGH / VSH1 / VSH2 / VSL / VCOM. */
static void load_lut(lut_t which)
{
    if (s_lut == which) return;
    int f = s_cfg.type_frames;
    const uint8_t frames = (uint8_t)(f < 1 ? 1 : (f > 60 ? 60 : f));
    uint8_t lut[110] = {};
    uint8_t rate = 0x22; /* 50 Hz, 20 ms frames */
    switch (which) {
    case LUT_TYPE:
        lut[10] = 0x80;  /* black -> white: phase A at white */
        lut[20] = 0x40;  /* white -> black: phase A at black */
        lut[50] = frames;
        break;
    case LUT_TYPE_HOLD: {
        /* At 200 Hz (5 ms frames), with two frames at the end that
         * hold the unchanged pixels at their colour. */
        const uint8_t total = (uint8_t)(frames * 4 > 60 ? 60 : frames * 4);
        lut[0]  = 0x10;  /* black stays black: phase B at black */
        lut[10] = 0xA0;  /* black -> white: phases A and B */
        lut[20] = 0x50;  /* white -> black: phases A and B */
        lut[30] = 0x20;  /* white stays white: phase B at white */
        lut[50] = (uint8_t)(total - 2);
        lut[51] = 2;
        rate = 0x88;
        break;
    }
    case LUT_SETTLE:
        lut[0]  = 0x40;  /* black stays black: 2 frames at black */
        lut[30] = 0x80;  /* white stays white: 2 frames at white */
        lut[50] = 2;
        break;
    case LUT_WAKE:
    case LUT_WAKE_PAGE:
        /* After a reset both planes hold the new frame: drive every
         * pixel towards it. */
        lut[0]  = 0x40;
        lut[30] = 0x80;
        lut[50] = which == LUT_WAKE ? frames : (uint8_t)WAKE_PAGE_FRAMES;
        break;
    case LUT_NONE:
        return;
    }
    for (int i = 100; i < 105; ++i) lut[i] = rate;
    lut[105] = 0x17; /* VGH */
    lut[106] = 0x41; /* VSH1 */
    lut[107] = 0xA8; /* VSH2 */
    lut[108] = 0x32; /* VSL */
    lut[109] = 0x30; /* VCOM */
    cmd(0x32); param(lut, 105);     /* WRITE_LUT_REGISTER */
    cmd(0x03); data1(lut[105]);     /* GATE_VOLTAGE */
    cmd(0x04); param(&lut[106], 3); /* SOURCE_VOLTAGE */
    cmd(0x2C); data1(lut[109]);    /* VCOM */
    s_lut = which;
}

/* Runs the loaded custom waveform, powering the rails up first if
 * they are off. */
static void activate_custom(void)
{
    if (!s_rails_on) {
        cmd(0x3C); data1(BORDER_ACTIVE);
    }
    cmd(0x21); data1(0x00); /* DISPLAY_UPDATE_CTRL1: BW against RED */
    cmd(0x22); data1(s_rails_on ? SEQ_SHOW : SEQ_POWER_ON_SHOW);
    cmd(0x20);              /* MASTER_ACTIVATION */
    s_rails_on = true;
}

/* Runs the panel's own waveform from OTP (loading it replaces the
 * custom one). */
static void activate_otp(void)
{
    cmd(0x3C); data1(BORDER_ACTIVE);
    cmd(0x18); data1(0x80); /* TEMP_SENSOR_CONTROL: internal */
    cmd(0x21); data1(0x00);
    cmd(0x22); data1(s_rails_on ? SEQ_OTP : SEQ_OTP_POWER_ON);
    cmd(0x20);
    s_rails_on = true;
    s_lut = LUT_NONE;
}

static void copy_rows(const uint8_t *fb, int col0, int row0, int cols, int rows)
{
    for (int r = row0; r < row0 + rows; ++r) {
        const size_t off = (size_t)r * s_stride + col0;
        memcpy(s_shown + off, fb + off, (size_t)cols);
    }
}

/* Byte-aligned bounds of what differs between fb and the glass. */
static bool find_window(const uint8_t *fb, int *col0, int *row0,
                        int *cols, int *rows)
{
    int c0 = s_stride, r0 = s_cfg.height, c1 = -1, r1 = -1;
    for (int r = 0; r < s_cfg.height; ++r) {
        const size_t off = (size_t)r * s_stride;
        if (memcmp(fb + off, s_shown + off, (size_t)s_stride) == 0) continue;
        for (int c = 0; c < s_stride; ++c) {
            if (fb[off + c] == s_shown[off + c]) continue;
            if (c < c0) c0 = c;
            if (c > c1) c1 = c;
        }
        if (r < r0) r0 = r;
        r1 = r;
    }
    if (c1 < 0) return false;
    *col0 = c0;
    *row0 = r0;
    *cols = c1 - c0 + 1;
    *rows = r1 - r0 + 1;
    return true;
}

/* The standard full refresh: RED = inverse of the frame, so every
 * pixel counts as changed and the OTP waveform re-drives it. */
static void clean_refresh(const uint8_t *fb)
{
    set_window(0, 0, s_cfg.width, s_cfg.height);
    memcpy(s_shown, fb, s_bytes);
    for (size_t i = 0; i < s_bytes; ++i) s_scratch[i] = (uint8_t)~s_shown[i];
    cmd(0x24); data(s_shown, s_bytes);
    cmd(0x26); data(s_scratch, s_bytes);
    activate_otp();
    started(0, 0, s_stride, s_cfg.height);
    s_clean_done = true;
    s_force_full = false;
    s_settle_pending = false;
    s_since_hold = 0;
    s_quick_count = 0;
}

/* Resets the controller out of deep sleep (both planes white). False:
 * the next update is a clean one. */
static bool wake_controller(void)
{
    s_asleep = false;
    s_rails_on = false;
    s_lut = LUT_NONE;
    if (!s_cfg.reinit()) {
        ESP_LOGW(TAG, "controller did not wake");
        s_force_full = true;
        return false;
    }
    return true;
}

/* After wake_controller(): paints fb on the glass with the Wake
 * waveform (both planes hold fb). */
static void wake_paint(const uint8_t *fb, bool large)
{
    set_window(0, 0, s_cfg.width, s_cfg.height);
    memcpy(s_shown, fb, s_bytes);
    cmd(0x24); data(s_shown, s_bytes);
    cmd(0x26); data(s_shown, s_bytes);
    load_lut(large ? LUT_WAKE_PAGE : LUT_WAKE);
    activate_custom();
    started(0, 0, s_stride, s_cfg.height);
    s_settle_pending = true;
    s_since_hold = 0;
}

static void timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_ready || s_asleep) return;
    if (s_pending) {
        if (busy()) return;
        wait_idle();
    }
    const uint32_t since = now_ms() - s_last_update_ms;
    if (s_settle_pending && since >= SETTLE_AFTER_MS) {
        load_lut(LUT_SETTLE);
        activate_custom();
        started(0, 0, 0, 0);
        s_settle_pending = false;
        s_since_hold = 0;
    } else if (s_rails_on && since >= RAILS_OFF_AFTER_MS) {
        cmd(0x3C); data1(BORDER_PARKED);
        cmd(0x22); data1(SEQ_POWER_OFF);
        cmd(0x20);
        started(0, 0, 0, 0);
        s_rails_on = false;
    } else if (s_cfg.reinit && !s_rails_on && s_clean_done &&
               since >= IDLE_SLEEP_AFTER_MS) {
        cmd(0x10); data1(0x03); /* DEEP_SLEEP mode 2 */
        s_asleep = true;
        s_lut = LUT_NONE;
    }
}

extern "C" bool epd_quick_init(const epd_quick_cfg_t *cfg)
{
    if (!cfg || !cfg->cmd || !cfg->param || !cfg->data || cfg->width % 8) return false;
    s_cfg = *cfg;
    s_stride = cfg->width / 8;
    s_bytes = (size_t)s_stride * cfg->height;
    if (!s_shown) {
        s_shown = (uint8_t *)heap_caps_malloc(s_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_scratch) {
        s_scratch = (uint8_t *)heap_caps_malloc(s_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_shown || !s_scratch) {
        ESP_LOGE(TAG, "no memory for the quick refresh");
        return false;
    }
    memset(s_shown, 0xFF, s_bytes);
    s_pending = s_sync = s_rails_on = s_asleep = false;
    s_clean_done = s_force_full = s_settle_pending = false;
    s_lut = LUT_NONE;
    s_since_hold = s_quick_count = 0;
    s_last_update_ms = now_ms();
    s_ready = true;
    ESP_LOGI(TAG, "quick refresh, %d frames", cfg->type_frames);
    return true;
}

extern "C" void epd_quick_show(const uint8_t *fb, bool full)
{
    if (!s_ready || !fb) return;
    if (!s_timer && !s_timer_failed) {
        s_timer = lv_timer_create(timer_cb, TIMER_MS, NULL);
        if (!s_timer) {
            s_timer_failed = true;
            ESP_LOGE(TAG, "no idle timer: no settle pass or rails off");
        }
    }
    wait_idle();

    int col0 = 0, row0 = 0, cols = s_stride, rows = s_cfg.height;
    bool changed = find_window(fb, &col0, &row0, &cols, &rows);
    bool large = changed && (size_t)cols * rows > LARGE_WINDOW_BYTES;

    bool clean = full || s_force_full || !s_clean_done ||
                 (large && s_quick_count >= QUICK_BEFORE_CLEAN);
    if (s_asleep) {
        if (!changed && !clean) return;
        if (!wake_controller()) return;
        if (!clean) {
            wake_paint(fb, large);
            s_last_update_ms = now_ms();
            return;
        }
    }
    if (clean) {
        clean_refresh(fb);
        s_last_update_ms = now_ms();
        return;
    }
    if (!changed) return;
    ++s_quick_count;

    if (large) {
        set_window(0, 0, s_cfg.width, s_cfg.height);
        memcpy(s_shown, fb, s_bytes);
        cmd(0x24); data(s_shown, s_bytes); /* RED holds the old frame */
        activate_otp();
        started(0, 0, s_stride, s_cfg.height);
        s_settle_pending = false;
        s_since_hold = 0;
    } else {
        bool hold = ++s_since_hold >= HOLD_EVERY;
        if (hold) s_since_hold = 0;
        load_lut(hold ? LUT_TYPE_HOLD : LUT_TYPE);
        set_window(col0 * 8, row0, cols * 8, rows);
        copy_rows(fb, col0, row0, cols, rows);
        send_window(0x24, s_shown, col0, row0, cols, rows);
        activate_custom();
        started(col0, row0, cols, rows);
        s_settle_pending = true;
    }
    s_last_update_ms = now_ms();
}

extern "C" bool epd_quick_prepare_sleep(void)
{
    if (!s_ready) return false;
    if (s_asleep) return true;
    wait_idle();
    if (s_settle_pending) {
        load_lut(LUT_SETTLE);
        activate_custom();
        started(0, 0, 0, 0);
        s_settle_pending = false;
        wait_idle();
    }
    if (s_rails_on) {
        cmd(0x3C); data1(BORDER_PARKED);
        cmd(0x22); data1(SEQ_POWER_OFF);
        cmd(0x20);
        started(0, 0, 0, 0);
        wait_idle();
        s_rails_on = false;
    }
    return false;
}

#endif /* CONFIG_DRAFTLING_EPD_SSD1677_QUICK */
