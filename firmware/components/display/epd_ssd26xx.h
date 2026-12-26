#pragma once

/*
 * What the SSD2677 (display_reterminal_sticky.cpp) and the SSD2683
 * (display_ssd2683.cpp) have in common: 2-bit pixel data, the partial
 * window, BUSY (active LOW) around a refresh and the pulse waveform of
 * their RAM LUT.
 *
 * The pulse waveform is SolarOS's (github.com/nilseuropa/solar_os,
 * commit e2e415f, Apache-2.0: epd_ssd2677_waveform.c,
 * doc/ssd2677-waveform.md), reimplemented; its transport is adapted
 * from the FreeInk SDK (github.com/Free-Ink/freeink-sdk, commit
 * f1e1d2b):
 *
 * MIT License
 *
 * Copyright (c) 2026 FreeInk
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ---- Pixel data: two bits per pixel, MSB first ---- */

/* The bits of v on the even bit positions of the result. */
static inline uint16_t ssd26xx_spread(uint8_t v)
{
    unsigned x = v;
    x = (x | (x << 4)) & 0x0F0F;
    x = (x | (x << 2)) & 0x3333;
    return (uint16_t)((x | (x << 1)) & 0x5555);
}

/* Eight mono pixels (1 = white) into two bytes of (hi << 1 | lo)
 * pairs: (previous << 1 | new) for the OTP waveforms. */
static inline void ssd26xx_pack(uint8_t hi, uint8_t lo, uint8_t *out)
{
    const uint16_t v = (uint16_t)((ssd26xx_spread(hi) << 1) | ssd26xx_spread(lo));
    out[0] = (uint8_t)(v >> 8);
    out[1] = (uint8_t)(v & 0xFF);
}

/* The same for the pulse waveform: a pixel with drv = 1 is driven to
 * cur (01 white, 10 black), drv = 0 is left alone (00). */
static inline void ssd26xx_pack_drive(uint8_t cur, uint8_t drv, uint8_t *out)
{
    ssd26xx_pack((uint8_t)(~cur & drv), (uint8_t)(cur & drv), out);
}

/* Parameters of the partial window command 0x83: byte columns
 * [c0, c1], pixel rows [y0, y1]. */
static inline void ssd26xx_window(uint8_t out[9], int c0, int c1, int y0, int y1)
{
    const int x0 = c0 * 8, x1 = c1 * 8 + 7;
    const uint8_t w[9] = {
        (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1,
        (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1, 0x01,
    };
    memcpy(out, w, sizeof(w));
}

/* ---- Pulse waveform (command 0x20) ---- */

#define SSD26XX_LUT_BYTES   535
#define SSD26XX_LUT_HEADER  7

/* SolarOS encode_count(): the RAM LUT's frame counter, bits 0..5 sent
 * as transport bits 4, 7, 6, 1, 0, 3 (calibrated by SolarOS with BUSY
 * on a Sticky V2). */
static inline uint8_t ssd26xx_lut_count(unsigned value)
{
    static const uint8_t bits[6] = { 4, 7, 6, 1, 0, 3 };
    uint8_t encoded = 0xFF;
    for (unsigned i = 0; i < 6; i++) {
        if (value & (1U << i)) encoded ^= (uint8_t)(1U << bits[i]);
    }
    return encoded;
}

/* SolarOS solar_os_ssd2677_waveform_build(): a 7-byte header (the
 * controller's voltages, VCOM and frame rate), then six 88-byte tables
 * (VCOM, codes 00 / 01 / 10 / 11, the last one power mode / border) of
 * eight 11-byte groups; only code 01 (white) and 10 (black) are
 * driven, for `frames` frames. */
static inline void ssd26xx_pulse_lut(uint8_t lut[SSD26XX_LUT_BYTES],
                                     const uint8_t header[SSD26XX_LUT_HEADER],
                                     unsigned frames)
{
    memset(lut, 0xFF, SSD26XX_LUT_BYTES);
    memcpy(lut, header, SSD26XX_LUT_HEADER);
    for (unsigned group = 0; group < 8; group++)
        lut[SSD26XX_LUT_HEADER + group * 11 + 1] = 0x7F;
    for (unsigned table = 0; table < 6; table++) {
        uint8_t *g = lut + SSD26XX_LUT_HEADER + table * 88;
        g[0] = ssd26xx_lut_count(frames);
        if (table == 0 || table == 1 || table == 4) g[1] = 0x7F;
        if (table == 2) g[1] = g[2] = 0xD5;
        if (table == 3) g[1] = g[2] = 0xBA;
        g[9] = g[10] = 0xEF;
    }
}

/* ---- Refresh (after command 0x12) ---- */

#ifdef ESP_PLATFORM
#include <driver/gpio.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

/* BUSY goes LOW within 50 ms (*started, if given: whether it did),
 * then HIGH when the refresh is over. False after timeout_ms. */
static inline bool ssd26xx_wait_refresh(gpio_num_t busy, int timeout_ms,
                                        bool *started)
{
    int64_t t0 = esp_timer_get_time();
    while (gpio_get_level(busy) != 0 && esp_timer_get_time() - t0 < 50 * 1000) {
        vTaskDelay(1);
    }
    if (started) *started = gpio_get_level(busy) == 0;
    t0 = esp_timer_get_time();
    while (gpio_get_level(busy) == 0) {
        if (esp_timer_get_time() - t0 > (int64_t)timeout_ms * 1000) return false;
        vTaskDelay(1);
    }
    return true;
}
#endif
