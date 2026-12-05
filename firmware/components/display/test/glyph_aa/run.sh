#!/bin/bash
# Host test of lv_glyph_aa.c (anti-aliased text): draws text through
# LVGL's software renderer with the wrapper linked in as on the device
# (-Wl,--wrap=lv_font_get_glyph_bitmap_internal), against the LVGL
# library of the Linux build (linux/, which must have been built: make
# there). Writes out/aa.pgm: the text without, then with anti-aliasing.
#
#   ./run.sh            build into ./out and run
set -e
H=$(cd "$(dirname "$0")" && pwd)
D=$(cd "$H/../.." && pwd)
L=$(cd "$D/../../../linux" && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
[ -f "$L/build/liblvgl.a" ] || { echo "build linux/ first (make)"; exit 1; }
cd "$OUT"
F="-g -O1 -fsanitize=address,undefined -DLV_CONF_INCLUDE_SIMPLE -Wno-cpp"
I="-I$L/shim -I$L/build/lvgl -I$D/include"
gcc $F -std=gnu11 -Wall -Wextra -Werror $I "$H/test.c" "$D/lv_glyph_aa.c" \
    "$D/../fonts/hires_22.c" "$L/build/liblvgl.a" \
    -Wl,--wrap=lv_font_get_glyph_bitmap_internal -lm -lpthread -o glyph_aa_test
./glyph_aa_test
