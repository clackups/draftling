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

The packed RLCD path now uses LVGL PARTIAL rendering and converts only invalidated
tiles directly to packed ST7305 bytes. Odd tile boundaries, screen
margins, clipping and monochrome thresholds preserve the old mapping.
The GUI sleep floor is 5 ms, allowing the existing 20 ms input timer
to run at its intended cadence. Explicit refresh and invert still
force a transfer; identical pixels skip a transfer.

| Item at 400x300 | Before | After |
| --- | --- | --- |
| LVGL render mode | FULL | PARTIAL |
| Two RGB565 draw buffers | 480,000 bytes | 60,000 bytes |
| Pixel lookup tables | 360,000 bytes | 0 |
| GUI minimum sleep | 50 ms | 5 ms |
| CPU clock | 80 MHz | 80 MHz |
| SPI clock | 10 MHz | 10 MHz |
| Packed panel transfer when changed | 15,000 bytes | 15,000 bytes |

This frees 780,000 bytes of display allocations. More frequent timer
service can increase idle CPU wakeups; the CPU clock and the panel's
voltage, scan configuration and SPI clock are unchanged.

`DRAFTLING_RLCD_PACKED_RENDER` selects this path only for RLCD images
without `DRAFTLING_RLCD_REV8_TYPE1`. Switchable images containing the
older type 1 panel retain their existing FULL rendering, pixel mapping,
lookup tables and 50 ms GUI sleep floor. Panel init sequences are not
changed.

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

For an optional startup conversion/SPI profiler, enable
`CONFIG_DRAFTLING_RLCD_STARTUP_BENCH` in menuconfig and rebuild. It runs
before editor initialization using temporary PSRAM, compares legacy
full-frame lookup conversion with two packed 24-row dirty bands,
checks identical output, and logs 20 samples after two warmups. It also
times full uploads fenced by a blocking panel-parameter transaction.
The profiler does not read or write documents; disable it for normal
firmware. It excludes LVGL painting, keyboard transport and optical
response, so its conversion timings are not total input latency.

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
