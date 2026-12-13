#include "sdkconfig.h"
#if defined(CONFIG_DRAFTLING_EPD_SSD1677_PULSE)

/*
 * SSD1677 controller for the pulse engine -- see epd_ssd1677_pulse.h
 * and epd_pulse.cpp.
 *
 * SolarOS's SSD1677 pulse mode (github.com/nilseuropa/solar_os, commit
 * e2e415f, Apache-2.0, src/drivers/epd_ssd1677.c) with the Mode 2
 * waveform of Fastwave (github.com/bootdsc/Fastwave-Eink-Driver,
 * ports/ssd1677-seeed-426, commit c7d20ee, Apache-2.0 -- Copyright 2026
 * Bootdsc) as SolarOS builds it (epd_ssd1677_waveform.c), with the
 * panel's nominal voltages:
 *
 *   - RAM: RED (0x26) holds the pixels to drive black, BW (0x24) those
 *     to drive white. LUT1 (RED 0 / BW 1) drives white and LUT2 (1 / 0)
 *     black for FRAMES frames at frame-rate code FR (5 ms frames), then
 *     one frame at VSS; LUT0 / LUT3 (00, 11) hold at VSS.
 *   - Activations: CTRL2 0xCC (rails on), then 0x0C while they stay on;
 *     0x03 switches them off.
 *   - Clean refresh: reset and init (back to the OTP waveform), then
 *     the standard method's full refresh (AGENTS.md "SSD1677 refresh
 *     method": RED = inverse frame, border 0xC0, 0xFC), or for the
 *     Sticky SolarOS's Mode 1 full refresh (both planes = frame, border
 *     0x01, 0xF7); afterwards both planes hold the frame.
 */

#include "epd_ssd1677_pulse.h"
#include "epd_pulse.h"

#include <cstring>

#include <driver/gpio.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static const char *TAG = "EpdSsd1677Pulse";

#define FRAMES    8
#define FR        8      /* frame-rate code: 5 ms frames */
#define LUT_BYTES 105

static epd_ssd1677_pulse_cfg_t s_cfg;
static int      s_stride = 0;
static uint8_t *s_mask_w = NULL;   /* white drives; inverse frame in a clean */
static uint8_t *s_mask_b = NULL;   /* black drives */
static bool     s_analog_on = false;

static void cmd(uint8_t c) { s_cfg.cmd(c); }
static void data1(uint8_t d) { s_cfg.param(&d, 1); }

/* RAM window in pixels (x and w multiples of 8): X counts up, Y counts
 * down, gates addressed from the bottom (as epd_ssd1677_quick.cpp). */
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
    cmd(0x44); s_cfg.param(xr, 4);
    cmd(0x45); s_cfg.param(yr, 4);
    cmd(0x4E); s_cfg.param(xr, 2);
    cmd(0x4F); s_cfg.param(yr, 2);
}

static void write_plane(uint8_t ram, const uint8_t *buf)
{
    set_window(0, 0, s_cfg.width, s_cfg.height);
    cmd(ram);
    s_cfg.data(buf, (size_t)s_stride * s_cfg.height);
}

/* Waits for an activation: BUSY rises (within 50 ms), then falls. */
static bool wait_done(int timeout_ms)
{
    int64_t t0 = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)s_cfg.busy_gpio) == 0 &&
           esp_timer_get_time() - t0 < 50 * 1000) {
        vTaskDelay(1);
    }
    t0 = esp_timer_get_time();
    while (gpio_get_level((gpio_num_t)s_cfg.busy_gpio) == 1) {
        if (esp_timer_get_time() - t0 > (int64_t)timeout_ms * 1000) {
            ESP_LOGE(TAG, "BUSY timeout");
            return false;
        }
        vTaskDelay(1);
    }
    return true;
}

static void load(void)
{
    uint8_t lut[LUT_BYTES] = {};
    lut[10] = 0x80;
    lut[20] = 0x40;
    lut[50] = FRAMES;
    lut[51] = 1;
    for (int i = 100; i < 105; i++) lut[i] = (FR << 4) | FR;

    cmd(0x22); data1(0x80); /* clock on */
    cmd(0x20);
    (void)wait_done(2000);
    cmd(0x32); s_cfg.param(lut, sizeof(lut));
    cmd(0x03); data1(0x17);                                 /* VGH */
    static const uint8_t source[3] = { 0x41, 0xA8, 0x32 };   /* VSH1, VSH2, VSL */
    cmd(0x04); s_cfg.param(source, sizeof(source));
    cmd(0x2C); data1(0x30);                                 /* VCOM */
    cmd(0x3C); data1(0x80);                                 /* border */
    static const uint8_t ram_opt[10] = {};                  /* no RAM ping-pong */
    cmd(0x37); s_cfg.param(ram_opt, sizeof(ram_opt));
}

static void write_mask(const uint8_t *cur, const uint8_t *drv,
                       int c0, int c1, int y0, int y1)
{
    const int cols = c1 - c0 + 1, rows = y1 - y0 + 1;
    uint8_t *w = s_mask_w, *b = s_mask_b;
    for (int y = y0; y <= y1; y++) {
        const size_t o = (size_t)y * s_stride;
        for (int c = c0; c <= c1; c++) {
            uint8_t t = cur[o + c], m = drv[o + c];
            *w++ = (uint8_t)(t & m);
            *b++ = (uint8_t)(~t & m);
        }
    }
    const size_t n = (size_t)cols * (size_t)rows;
    cmd(0x21); data1(0x00);
    set_window(c0 * 8, y0, cols * 8, rows);
    cmd(0x26); s_cfg.data(s_mask_b, n);
    set_window(c0 * 8, y0, cols * 8, rows);
    cmd(0x24); s_cfg.data(s_mask_w, n);
}

static bool activate(void)
{
    cmd(0x22); data1(s_analog_on ? 0x0C : 0xCC);
    cmd(0x20);
    s_analog_on = true;
    if (!wait_done(2000)) {
        s_analog_on = false;
        return false;
    }
    return true;
}

static void power_off(void)
{
    if (!s_analog_on) return;
    cmd(0x22); data1(0x03);
    cmd(0x20);
    (void)wait_done(2000);
    s_analog_on = false;
}

static void clean(const uint8_t *frame)
{
    const size_t bytes = (size_t)s_stride * s_cfg.height;
    s_cfg.reinit();
    write_plane(0x24, frame);
    if (s_cfg.mode1_clean) {
        write_plane(0x26, frame);
    } else {
        for (size_t i = 0; i < bytes; i++) s_mask_w[i] = (uint8_t)~frame[i];
        write_plane(0x26, s_mask_w);
    }
    cmd(0x21); data1(0x00);
    cmd(0x3C); data1(s_cfg.mode1_clean ? 0x01 : 0xC0);
    cmd(0x22); data1(s_cfg.mode1_clean ? 0xF7 : 0xFC);
    cmd(0x20);
    (void)wait_done(10000);
    /* 0xF7 ends with the rails off, 0xFC leaves them on. */
    s_analog_on = !s_cfg.mode1_clean;
    write_plane(0x24, frame);
    write_plane(0x26, frame);
}

extern "C" bool epd_ssd1677_pulse_start(const epd_ssd1677_pulse_cfg_t *cfg)
{
    s_cfg = *cfg;
    s_stride = s_cfg.width / 8;
    const size_t bytes = (size_t)s_stride * s_cfg.height;
    s_mask_w = (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    s_mask_b = (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM);
    if (!s_mask_w || !s_mask_b) {
        ESP_LOGE(TAG, "out of memory, standard refresh");
        return false;
    }
    s_analog_on = false;
    epd_pulse_ops_t ops = {};
    ops.width = s_cfg.width;
    ops.height = s_cfg.height;
    ops.drives = s_cfg.drives;
    ops.row_align = 1;
    ops.load = load;
    ops.write_mask = write_mask;
    ops.activate = activate;
    ops.power_off = power_off;
    ops.clean = clean;
    return epd_pulse_start(&ops);
}

#endif /* CONFIG_DRAFTLING_EPD_SSD1677_PULSE */
