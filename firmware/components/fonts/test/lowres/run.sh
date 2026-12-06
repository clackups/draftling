#!/bin/bash
# Host test of the low-res font chain (lowres.c): the heading slots
# 26 / 30 / 34 / 41 are copies of the Hack fonts hires_14 / 16 / 18 / 22 with
# their subsets. Builds against the LVGL library of the Linux build
# (linux/, which must have been built: make there), with a non-HIDPI
# sdkconfig.h that turns on the Cyrillic, Hebrew, Latin Extended-A and
# Latin-extension subsets. Writes out/h.pgm: slots 22, 26, 30, 34 and 41.
#
#   ./run.sh            build into ./out and run
set -e
H=$(cd "$(dirname "$0")" && pwd)
F=$(cd "$H/../.." && pwd)
L=$(cd "$F/../../../linux" && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
[ -f "$L/build/liblvgl.a" ] || { echo "build linux/ first (make)"; exit 1; }
cd "$OUT"
# font_slots.h with every base font size (components/fonts/tools/font_slots.py).
python3 "$F/tools/font_slots.py" --hires "9 11 14 16 20 26" \
    --lowres "11 14 16 18 22 26" --header "$OUT/font_slots.h"
SRCS="$F/lowres.c"
for n in 11 14 16 18 22; do
    SRCS="$SRCS $F/lowres_$n.c"
    for s in cyrillic hebrew latina latinx; do SRCS="$SRCS $F/lowres_${s}_$n.c"; done
done
for n in 14 16 18 22; do
    SRCS="$SRCS $F/hires_$n.c"
    for s in cyrillic hebrew latina latinx; do SRCS="$SRCS $F/hires_${s}_$n.c"; done
done
gcc -g -O1 -fsanitize=address,undefined -DLV_CONF_INCLUDE_SIMPLE -Wno-cpp \
    -I"$H" -I"$OUT" -I"$L/shim" -I"$L/build/lvgl" -I"$F/include" \
    "$H/test.c" $SRCS "$L/build/liblvgl.a" -lm -lpthread -o lowres_test
./lowres_test
