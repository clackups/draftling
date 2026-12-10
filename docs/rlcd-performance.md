# RLCD input latency

The ST7305 reflective LCD and the software pipeline both contribute to
key-to-visible latency. The display is not an e-paper panel, but its
scan/optical response is still separate from the time the CPU spends
rendering. The BLE keyboard link adds another independent delay.

## Software changes

The previous RLCD path rendered all 120,000 pixels for every GUI update,
then called a per-pixel converter that read two column-major PSRAM
lookup tables. The GUI task also imposed a 50 ms minimum sleep even
though its keyboard-queue timer was configured for 20 ms.

Both reflective LCD boards (Waveshare ESP32-S3-RLCD-4.2 and
MicroJournal Rev.8) now use LVGL PARTIAL rendering. On the panels with
the 2x4-pixel RAM layout (the Waveshare panel and the Rev.8 type 2
module) only invalidated tiles are converted, directly to packed
ST7305 bytes; the Rev.8 type 1 module converts the same tiles pixel
by pixel into its row-major frame. Odd tile boundaries, screen
margins, clipping and monochrome thresholds preserve the old mapping.
The GUI sleep floor is 5 ms, allowing the existing 20 ms input timer
to run at its intended cadence. Explicit refresh and invert still
force a transfer; identical pixels skip a transfer.

| Item at 400x300 | Before | After |
| --- | --- | --- |
| LVGL render mode | FULL | PARTIAL |
| Two RGB565 draw buffers | 480,000 bytes | 60,000 bytes |
| Pixel lookup tables (2x4 layout) | 360,000 bytes | 0 |
| GUI minimum sleep | 50 ms | 5 ms |
| CPU clock | 80 MHz | 80 MHz |
| SPI clock | 10 MHz | 10 MHz |
| Packed panel transfer when changed | 15,000 bytes | 15,000 bytes |

This frees 780,000 bytes of display allocations. More frequent timer
service can increase idle CPU wakeups; the CPU clock and the panel's
voltage, scan configuration and SPI clock are unchanged.

Panel init sequences, the CPU clock and the SPI clock are not
changed.

## Long paragraphs

The editor shows a paragraph as one label that wraps over several
rows, and rebuilds the cursor line's label on every edit. Two costs
grew with the paragraph's length:

- The right-to-left row fix (`lv_rtl_line_width.c`) asked
  `lv_bidi_detect_base_dir()` about every soft-wrapped row, and that
  function decodes the text to its end: each measurement of the label
  walked the rest of the paragraph once per row. Measuring a
  620-character paragraph at the 26 px font took 68 ms on the device;
  with the byte scan that replaces the call, 10 ms. Typing in a
  13-row paragraph went from 70-100 ms to about 35 ms per key (all
  boards gain from this, not only the RLCD).
- LVGL invalidates the whole label, so every row of the paragraph was
  drawn again. `RowClipGuard` (editor) cuts those areas down to the
  rows from the first changed character on.

LVGL still measures the whole label on each key (twice for its size,
once for the cursor position), so a long paragraph stays somewhat
slower to type in than a short one.

## Reproducible checks

Run the pixel-conversion tests with AddressSanitizer and UBSan:

```sh
sh firmware/components/display/test/rlcd/run.sh
```

They compare physical corners and 1,600 randomized/clipped tiles with
the original scalar mapping, including odd X/Y edges, threshold colors,
unchanged pixels and source stride at clipped panel edges.

The same directory contains a headless real-LVGL comparison. With CMake,
Ninja and the pinned managed LVGL component present, from the repo root:

```sh
cmake -S firmware/components/display/test/rlcd -B /tmp/rlcd-render-bench \
  -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLVGL_SOURCE="$PWD/firmware/managed_components/lvgl__lvgl"
cmake --build /tmp/rlcd-render-bench
/tmp/rlcd-render-bench/render_bench
```

It updates a typing row and a status row in a 400x300 scene 100 times,
asserting that all final packed frames match. One run on an ARM64 Mac
processed 120,000 pixels per update in FULL mode and 19,200 in PARTIAL
mode (84% less); mean host CPU rendering/conversion time was 244 us
versus 46 us. These numbers describe that synthetic scene and host,
not a universal speedup or a measurement on the ESP32-S3.

## What the numbers do not measure

The host comparison excludes BLE radio timing, the ESP32's CPU/cache,
SPI transfer, panel scanning and optical pixel response. A full 15 KB
frame at the configured 10 MHz takes at least 12 ms on the SPI wire,
before software overhead. Partial GUI rendering does not change that
transfer size. The configured LVGL refresh period remains 33 ms and
the keyboard-queue period remains 20 ms; neither is an optical response
specification.

For an on-device comparison, use the same keyboard, BLE connection,
document, font and screen settings with both firmware versions. Measure
isolated English keystrokes, pinyin candidate updates and a long
document separately. A slow-motion recording can measure physical
key-to-visible response; MCU timestamps only measure the software and
transfer stages they surround. A host benchmark alone cannot establish
the keyboard's negotiated BLE interval or the panel's optical limit.
