/* Run from here with c++ -std=c++17 -Wall -Wextra -Werror test.cpp \
 * -o /tmp/test_ssd2683 && /tmp/test_ssd2683 */
#include "../../ssd2683_pixels.h"
#include "../../ssd2683_waveform.h"

#include <cassert>
#include <cstdio>

int main()
{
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
    puts("SSD2683 waveform, transition codes and windows OK");
}
