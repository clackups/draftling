#pragma once

/* SSD2683 analog settings, integrity check and controller setup from
 * itopinion/zectrix-note4-epd-demo ca285c9. Short drives follow
 * display_reterminal_sticky.cpp and the SSD2677 transport described
 * by nilseuropa/solar_os (doc/ssd2677-waveform.md, 4af2eed), based
 * on Free-Ink/freeink-sdk f1e1d2b. Keep the SSD2683 voltages.
 *
 * MIT License
 *
 * Copyright (c) 2026 Zectrix Lab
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

#include <array>
#include <cstddef>
#include <cstdint>

namespace ssd2683_waveform {

constexpr size_t kWaveformSize = 535;
constexpr size_t kAnalogConfigSize = 7;
constexpr size_t kTableCount = 6;
constexpr size_t kTableSize = 88;
constexpr size_t kRecordsPerTable = 8;
constexpr size_t kRecordSize = 11;

static_assert(kAnalogConfigSize + kTableCount * kTableSize == kWaveformSize,
              "Unexpected SSD2683 waveform layout");
static_assert(kRecordsPerTable * kRecordSize == kTableSize,
              "Unexpected SSD2683 table layout");

/* One active record per table. The order is VCOM, pixel codes
 * 00/01/10/11, then the border. Only 01 and 10 drive pigment. */
constexpr std::array<uint8_t, kWaveformSize> make_pulse_waveform()
{
    // Power, VCOM and the fixed 85 Hz scan rate.
    std::array<uint8_t, kWaveformSize> lut = {
        0x00, 0x2D, 0x2C, 0x78, 0x2D, 0x94, 0x05
    };
    for (size_t i = kAnalogConfigSize; i < lut.size(); ++i) lut[i] = 0xFF;
    for (size_t i = 0; i < kRecordsPerTable; ++i)
        lut[kAnalogConfigSize + i * kRecordSize + 1] = 0x7F;
    for (size_t table = 0; table < kTableCount; ++table) {
        auto *g = lut.data() + kAnalogConfigSize + table * kTableSize;
        g[0] = 0xBF; // four scans per activation
        g[9] = g[10] = 0xEF;
        if (table == 0 || table == 1 || table == 4) g[1] = 0x7F;
        if (table == 2) g[1] = g[2] = 0xD5; // 01 -> white
        if (table == 3) g[1] = g[2] = 0xBA; // 10 -> black
    }
    return lut;
}

constexpr uint32_t Fnv1a32(
        const std::array<uint8_t, kWaveformSize>& waveform) {
    uint32_t hash = 2166136261u;
    for (uint8_t value : waveform) {
        hash ^= value;
        hash *= 16777619u;
    }
    return hash;
}

constexpr auto kPulseWaveform = make_pulse_waveform();
static_assert(Fnv1a32(kPulseWaveform) == 0x962E1D48u,
              "SSD2683 pulse waveform payload changed");
} // namespace ssd2683_waveform
