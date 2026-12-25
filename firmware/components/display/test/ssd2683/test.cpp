/* Run from here with c++ -std=c++17 -Wall -Wextra -Werror test.cpp \
 * -o /tmp/test_ssd2683 && /tmp/test_ssd2683 */
#include "../../ssd2683_pixels.h"
#include "../../ssd2683_waveform.h"

#include <cassert>
#include <cstdio>

static void test_pulses()
{
    // Both hold codes follow VCOM. Only 01 and 10 drive the panel.
    using namespace ssd2683_waveform;
    const auto &lut = kPulseWaveform;
    for (size_t i = 0; i < kRecordSize; ++i) {
        assert(lut[7 + i] == lut[7 + kTableSize + i]);
        assert(lut[7 + i] == lut[7 + 4 * kTableSize + i]);
    }
    assert(lut[6] == 0x05 && lut[7] == 0xBF);
    assert(lut[184] == 0xD5 && lut[185] == 0xD5);
    assert(lut[272] == 0xBA && lut[273] == 0xBA);

    // Compare the packed budget with independent pixel countdowns.
    // Overlapping changes, reversals and finally four identical frames.
    for (unsigned pattern = 0; pattern < 65536; ++pattern) {
        ssd2683::PulseByte budget = {};
        uint8_t prev = 0x55;
        int left[8] = {};
        for (int step = 0; step < 12; ++step) {
            const uint8_t next = step < 8 ? uint8_t(pattern >> step) : prev;
            uint8_t data[2];
            budget.pack_mask(data, prev, next);
            bool pending = false;
            for (int bit = 0; bit < 8; ++bit) {
                const uint8_t m = 0x80 >> bit;
                if ((prev ^ next) & m) left[bit] = 4;
                const int code = (data[bit / 4] >> (6 - 2 * (bit % 4))) & 3;
                assert(code == (left[bit] ? (next & m ? 1 : 2) : 0));
                if (left[bit]) --left[bit];
                pending |= left[bit] != 0;
            }
            assert(budget.complete(prev ^ next) == pending);
            prev = next;
        }
    }
}

int main()
{
    test_pulses();
    /* All eight pixels, including unchanged white, unchanged black and
     * both directions of a cursor move or a typed then erased letter. */
    for (int old = 0; old < 256; ++old) {
        for (int next = 0; next < 256; ++next) {
            uint8_t data[2];
            ssd2683::pack(data, old, next);
            for (int x = 0; x < 8; ++x) {
                const int code = (data[x / 4] >> (6 - (x % 4) * 2)) & 3;
                const int mask = 0x80 >> x;
                assert(code == ((old & mask) ? 2 : 0) + ((next & mask) ? 1 : 0));
            }
        }
    }

    uint8_t old[300][50] = {}, next[300][50] = {};
    auto diff = [&] { return ssd2683::changes(&old[0][0], &next[0][0], 50, 300); };
    assert(diff().empty());
    next[299][49] = 0x01;
    auto w = diff();
    assert(w.c0 == 49 && w.c1 == 49 && w.y0 == 299 && w.y1 == 299);
    old[260][32] = 0x80;
    w = diff();
    assert(w.c0 == 32 && w.c1 == 49 && w.y0 == 260 && w.y1 == 299);
    next[0][0] = 0x80;
    w = diff();
    assert(w.c0 == 0 && w.c1 == 49 && w.y0 == 0 && w.y1 == 299);
    puts("SSD2683 waveform, pulse budgets, transition codes and windows OK");
}
