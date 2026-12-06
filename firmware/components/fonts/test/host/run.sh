#!/bin/bash
# Host test of the shaped Indic scripts (Devanagari, Bengali, Telugu): builds
# indic_font.c and the vendored HarfBuzz natively (stub LVGL /
# sdkconfig headers), links the generated font data in and shapes and
# draws sample lines; the image is written to $OUT/indic.pgm.
#
#   ./run.sh            build into ./out and run
#   OUT=/tmp/x ./run.sh build and run elsewhere
set -e
H=$(cd "$(dirname "$0")" && pwd)
F=$(cd "$H/../.." && pwd)
HB=$(cd "$F/../harfbuzz" && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
# font_slots.h with every base font size (components/fonts/tools/font_slots.py).
python3 "$F/tools/font_slots.py" --hires "9 11 14 16 20 26" \
    --lowres "11 14 16 18 22 26" --header "$OUT/font_slots.h"
if [ ! -f "$OUT/hb.o" ] || [ "$HB/src/harfbuzz.cc" -nt "$OUT/hb.o" ]; then
    g++ -O1 -DHB_TINY -DHB_NO_MT -DHB_CONFIG_OVERRIDE_LAST_H='"hb_draftling_config.h"' \
        -I"$HB/config" -c "$HB/src/harfbuzz.cc" -o "$OUT/hb.o"
fi
# Link the font data in under the names ESP-IDF's EMBED_FILES gives it.
(cd "$F/deva" && ld -r -b binary -o "$OUT/deva_blobs.o" deva_layout.ttf deva_lowres_*.bin deva_hires_14.bin deva_hires_16.bin deva_hires_18.bin deva_hires_22.bin)
(cd "$F/beng" && ld -r -b binary -o "$OUT/beng_blobs.o" beng_layout.ttf beng_lowres_*.bin beng_hires_14.bin beng_hires_16.bin beng_hires_18.bin beng_hires_22.bin)
(cd "$F/telu" && ld -r -b binary -o "$OUT/telu_blobs.o" telu_layout.ttf telu_lowres_*.bin telu_hires_14.bin telu_hires_16.bin telu_hires_18.bin telu_hires_22.bin)
CFLAGS="-O1 -Wall -Wextra -Werror -I$OUT -I$H/stub -I$F/include -I$F -I$HB/src -DHB_TINY -DHB_NO_MT"
gcc $CFLAGS -c "$F/indic_font.c" -o "$OUT/indic_font.o"
gcc $CFLAGS -c "$H/test_indic.c" -o "$OUT/test_indic.o"
g++ "$OUT/indic_font.o" "$OUT/test_indic.o" "$OUT/hb.o" "$OUT/deva_blobs.o" \
    "$OUT/beng_blobs.o" "$OUT/telu_blobs.o" -lm -o "$OUT/test_indic"
cd "$OUT" && ./test_indic
