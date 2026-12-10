#pragma once

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

/* ST7305 landscape RAM: each byte holds two columns by four rows,
 * with the panel Y axis reversed. RGB565 polarity/threshold matches
 * the LVGL port's legacy monochrome conversion exactly.
 *
 * Source rows are tightly packed at the ORIGINAL tile width. Clip
 * writes at the physical panel edges without changing that stride;
 * partial tiles may start/end inside a byte, whose other bits stay
 * untouched. Returns true only if a framebuffer byte changed. */
static inline bool rlcd_blit_rgb565(uint8_t *dst, int panel_w, int panel_h,
                                   int x, int y, int w, int h,
                                   const uint16_t *src)
{
    if (!dst || !src || w <= 0 || h <= 0 || panel_w <= 0 ||
        panel_h <= 0 || (panel_w & 1) || (panel_h & 3)) return false;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w < panel_w ? x + w : panel_w;
    int y1 = y + h < panel_h ? y + h : panel_h;
    if (x0 >= x1 || y0 >= y1) return false;

    const int blocks = panel_h / 4;
    bool changed = false;
    for (int py = y0; py < y1; py++) {
        const int inv_y = panel_h - 1 - py;
        const int block = inv_y / 4;
        const int shift = 6 - 2 * (inv_y & 3);
        const uint16_t *row = src + (size_t)(py - y) * w + (x0 - x);
        int px = x0;
        if (px & 1) {
            uint8_t *d = dst + (px / 2) * blocks + block;
            uint8_t mask = (uint8_t)(1u << shift);
            uint8_t value = *row++ >= 0x7FFF ? (uint8_t)(*d | mask)
                                              : (uint8_t)(*d & ~mask);
            changed |= value != *d;
            *d = value;
            px++;
        }
        for (; px + 1 < x1; px += 2, row += 2) {
            uint8_t *d = dst + (px / 2) * blocks + block;
            unsigned bits = (row[0] >= 0x7FFF ? 2u : 0u) |
                            (row[1] >= 0x7FFF ? 1u : 0u);
            uint8_t mask = (uint8_t)(3u << shift);
            uint8_t value = (uint8_t)((*d & ~mask) | (bits << shift));
            changed |= value != *d;
            *d = value;
        }
        if (px < x1) {
            uint8_t *d = dst + (px / 2) * blocks + block;
            uint8_t mask = (uint8_t)(2u << shift);
            uint8_t value = *row >= 0x7FFF ? (uint8_t)(*d | mask)
                                            : (uint8_t)(*d & ~mask);
            changed |= value != *d;
            *d = value;
        }
    }
    return changed;
}
