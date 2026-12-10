#include "../../rlcd_rgb565.h"

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

/* Independent scalar reference: original per-pixel ST7305 mapping. */
static void reference(std::vector<uint8_t> &fb, int pw, int ph,
                      int x, int y, int w, int h, const uint16_t *src)
{
    for (int sy = 0; sy < h; sy++) {
        for (int sx = 0; sx < w; sx++) {
            int px = x + sx, py = y + sy;
            if (px < 0 || py < 0 || px >= pw || py >= ph) continue;
            int flipped_y = ph - 1 - py;
            size_t index = (size_t)(px / 2) * (ph / 4) + flipped_y / 4;
            uint8_t bit = (uint8_t)(1u << (7 - (flipped_y % 4) * 2 - px % 2));
            if (src[sy * w + sx] < 0x7FFF) fb[index] &= (uint8_t)~bit;
            else fb[index] |= bit;
        }
    }
}

int main()
{
    const int pw = 400, ph = 300;
    const size_t bytes = (size_t)pw * ph / 8;
    std::vector<uint8_t> guarded(bytes + 32, 0xA5), expected(bytes);
    uint8_t *fb = guarded.data() + 16;

    /* Explicit physical corner bytes; guard against a mirrored map. */
    const int corners[][3] = {{0, 0, 74}, {1, 0, 74},
                              {0, 299, 0}, {399, 299, 14925}};
    const uint8_t bits[] = {2, 1, 128, 64};
    uint16_t white = 0xFFFF;
    for (int i = 0; i < 4; i++) {
        std::fill(fb, fb + bytes, 0);
        assert(rlcd_blit_rgb565(fb, pw, ph, corners[i][0], corners[i][1], 1, 1, &white));
        assert(fb[corners[i][2]] == bits[i]);
        size_t sum = 0;
        for (size_t j = 0; j < bytes; j++) sum += fb[j];
        assert(sum == bits[i]);
    }

    std::mt19937 rng(0x7305);
    for (int trial = 0; trial < 1600; trial++) {
        for (size_t i = 0; i < bytes; i++) fb[i] = expected[i] = (uint8_t)rng();
        int x = (int)(rng() % 440) - 20;
        int y = (int)(rng() % 340) - 20;
        int w = 1 + (int)(rng() % 420), h = 1 + (int)(rng() % 320);
        if (trial < 32) {
            /* All odd/even X and four Y bit positions, narrow tiles. */
            x = trial % 4; y = trial / 4; w = 1 + trial % 7; h = 1 + trial % 5;
        }
        if (trial == 32) { x = 0; y = 0; w = pw; h = ph; }
        std::vector<uint16_t> src((size_t)w * h);
        for (auto &v : src) v = (uint16_t)rng();
        if (trial % 3 == 0)
            for (size_t i = 0; i < src.size(); i++) src[i] = i % 2 ? 0x7FFF : 0x7FFE;
        auto before = expected;
        reference(expected, pw, ph, x, y, w, h, src.data());
        bool changed = rlcd_blit_rgb565(fb, pw, ph, x, y, w, h, src.data());
        assert(changed == (expected != before));
        assert(std::equal(expected.begin(), expected.end(), fb));
        assert(!rlcd_blit_rgb565(fb, pw, ph, x, y, w, h, src.data()));
        for (int i = 0; i < 16; i++) {
            assert(guarded[i] == 0xA5);
            assert(guarded[bytes + 16 + i] == 0xA5);
        }
    }
    assert(!rlcd_blit_rgb565(fb, pw, ph, 0, 0, 0, 1, &white));
    assert(!rlcd_blit_rgb565(fb, pw, ph, 0, 0, 1, 0, &white));
    assert(!rlcd_blit_rgb565(fb, pw - 1, ph, 0, 0, 1, 1, &white));
    assert(!rlcd_blit_rgb565(fb, pw, ph, 0, 0, 1, 1, nullptr));
    puts("RLCD packing: physical corners and 1600 clipped/random tiles passed");
}
