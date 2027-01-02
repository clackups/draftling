#pragma once

/*
 * Pixel conversion of the ST7586S backend (display_st7586.cpp), without
 * ESP-IDF dependencies: RGB565 to 4 levels of darkness (0 white ..
 * 3 black), and a row of levels to the controller's RAM bytes.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Darkness of an RGB565 colour, rounded to the nearest of 4 levels. */
static inline uint8_t st7586_level(uint16_t c)
{
    if (c == 0xFFFF) return 0;
    if (c == 0x0000) return 3;
    unsigned r = (c >> 11) << 1, g = (c >> 5) & 0x3F, b = (c & 0x1F) << 1;
    unsigned lum = (r * 77 + g * 150 + b * 29) >> 8;     /* 0 .. 62 */
    return (uint8_t)(3 - (lum * 3 + 31) / 62);
}

/* Copy a tightly packed RGB565 tile into the frame (a byte per pixel),
 * clipped to the panel; rows that changed are marked in row_dirty. */
static inline void st7586_blit_rgb565(uint8_t *fb, bool *row_dirty,
                                      int panel_w, int panel_h,
                                      int x, int y, int w, int h,
                                      const uint16_t *src)
{
    int x0 = x < 0 ? 0 : x, x1 = x + w < panel_w ? x + w : panel_w;
    int y0 = y < 0 ? 0 : y, y1 = y + h < panel_h ? y + h : panel_h;
    for (int py = y0; py < y1; py++) {
        const uint16_t *s = src + (size_t)(py - y) * w + (x0 - x);
        uint8_t *d = fb + (size_t)py * panel_w + x0;
        for (int px = x0; px < x1; px++, s++, d++) {
            uint8_t v = st7586_level(*s);
            if (*d != v) {
                *d = v;
                row_dirty[py] = true;
            }
        }
    }
}

/* width (a multiple of 3) pixels to width / 3 RAM bytes: bits 7-5, 4-2
 * and 1-0 are the pixels from left to right. */
static inline void st7586_pack_row(uint8_t *out, const uint8_t *levels,
                                   int width, bool invert)
{
    static const uint8_t code[4] = { 0x0, 0x2, 0x4, 0x7 };
    const uint8_t flip = invert ? 3 : 0;
    for (int i = 0; i + 2 < width; i += 3, levels += 3)
        *out++ = (uint8_t)((code[levels[0] ^ flip] << 5) |
                           (code[levels[1] ^ flip] << 2) |
                           (code[levels[2] ^ flip] >> 1));
}
