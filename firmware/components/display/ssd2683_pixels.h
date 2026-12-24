#pragma once

#include <algorithm>
#include <cstdint>

namespace ssd2683 {

/* Byte columns, pixel rows, inclusive. The OTP partial window is
 * byte-aligned. Compare with the frame that actually reached the glass,
 * since the UI may have submitted several frames in the meantime. */
struct Window {
    int c0, c1, y0, y1;

    bool empty() const { return c1 < c0; }
};

inline Window changes(const uint8_t *prev, const uint8_t *next, int stride, int rows)
{
    Window w = {stride, -1, rows, -1};
    for (int y = 0; y < rows; ++y) {
        for (int c = 0; c < stride; ++c) {
            if (*prev++ == *next++) continue;
            w.c0 = std::min(w.c0, c);
            w.c1 = std::max(w.c1, c);
            w.y0 = std::min(w.y0, y);
            w.y1 = y;
        }
    }
    return w;
}

/* DTM1 takes two bits per pixel, MSB first, 1 = white. Place the
 * previous bit above the new bit. OTP full always uses 0 as previous. */
inline uint16_t spread(uint8_t bits)
{
    unsigned v = bits;
    v = (v | (v << 4)) & 0x0F0F;
    v = (v | (v << 2)) & 0x3333;
    return (v | (v << 1)) & 0x5555;
}

inline void pack(uint8_t *out, uint8_t prev, uint8_t next)
{
    const uint16_t pairs = (spread(prev) << 1) | spread(next);
    out[0] = pairs >> 8;
    out[1] = pairs & 0xFF;
}

} // namespace ssd2683
