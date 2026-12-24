#pragma once

/* Only the fast 1-bit table and its integrity check, from
 * itopinion/zectrix-note4-epd-demo ca285c9, components/zectrix_epd/
 * private_include/ssd2683_waveform.h. The controller setup in
 * display_ssd2683.cpp follows the same project's zectrix_epd.cc.
 *
 * MIT License
 *
 * Copyright (c) 2026 Zectrix Lab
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

struct ProgrammedByte {
    size_t offset;
    uint8_t value;
};

// Exact reconstruction of docs/0.3s.h. The original file contains 479 bytes
// of 0xFF, so storing only programmed bytes keeps this header reviewable.
// SHA-256 of the expanded 535-byte payload:
// 62aa8a14381c62a78c60ef34ab323c1fda3f96472bee44971fa84b9bd0a925ee
constexpr std::array<ProgrammedByte, 56> kFastBwProgrammedBytes = {{
    {0, 0x00},   {1, 0x2D},   {2, 0x2C},   {3, 0x78},   {4, 0x2D},
    {5, 0x94},   {6, 0x08},   {7, 0xEF},   {9, 0xEF},   {10, 0xEE},
    {11, 0xBF},  {13, 0xEF},  {14, 0xEF},  {17, 0xEF},  {19, 0x7F},
    {30, 0x7F},  {41, 0x7F},  {52, 0x7F},  {63, 0x7F},  {74, 0x7F},
    {85, 0x7F},  {95, 0xEF},  {96, 0xFB},  {98, 0x7F},  {99, 0x6E},
    {101, 0xEF}, {102, 0xEF}, {105, 0xEF}, {183, 0xEF}, {184, 0xD7},
    {185, 0xDF}, {186, 0xEE}, {187, 0xBF}, {189, 0xEF}, {190, 0xEF},
    {193, 0xEF}, {204, 0xEF}, {271, 0xEF}, {272, 0xFA}, {274, 0xEE},
    {275, 0xBF}, {277, 0xEF}, {278, 0xEF}, {281, 0xEF}, {359, 0xEF},
    {362, 0xEE}, {363, 0xBF}, {365, 0xEF}, {366, 0xEF}, {369, 0xEF},
    {447, 0xEF}, {450, 0xEE}, {451, 0xBF}, {453, 0xEF}, {454, 0xEF},
    {457, 0xEF},
}};

constexpr std::array<uint8_t, kWaveformSize> MakeFastBwWaveform() {
    std::array<uint8_t, kWaveformSize> waveform = {};
    for (size_t i = 0; i < waveform.size(); ++i) {
        waveform[i] = 0xFF;
    }
    for (const ProgrammedByte& item : kFastBwProgrammedBytes) {
        waveform[item.offset] = item.value;
    }
    return waveform;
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

constexpr auto kFastBwWaveform = MakeFastBwWaveform();
static_assert(Fnv1a32(kFastBwWaveform) == 0x6AFBA464u,
              "SSD2683 fast waveform payload changed");
} // namespace ssd2683_waveform
