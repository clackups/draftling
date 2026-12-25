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

/* Four drives per changed pixel. Each bit records whether a pixel
 * needs >= 1, >= 2 or >= 3 more pulses after the previous drive.
 * Eight pixels at a time, with no per-pixel loop or allocations. */
struct PulseByte {
    uint8_t one, two, three;

    void pack_mask(uint8_t *out, uint8_t prev, uint8_t next) const
    {
        uint8_t drive = one | (prev ^ next);
        pack(out, drive & ~next, drive & next);
    }

    // Commit only after BUSY has asserted and cleared.
    bool complete(uint8_t changed)
    {
        one = two | changed;
        two = three | changed;
        three = changed;
        return one != 0;
    }
};
static_assert(sizeof(PulseByte) == 3);

} // namespace ssd2683
