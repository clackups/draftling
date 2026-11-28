#!/bin/bash
# Host test of book_image.cpp (EPUB pictures: JPEG / PNG decoding,
# scaling, dithering, the cache): builds it against the LVGL library of
# the Linux build (linux/, which must have been built: make there), with
# test pictures made by ImageMagick (convert).
#
#   ./run.sh            build into ./out and run
set -e
H=$(cd "$(dirname "$0")" && pwd)
E=$(cd "$H/../.." && pwd)
L=$(cd "$E/../../../linux" && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
[ -f "$L/build/liblvgl.a" ] || { echo "build linux/ first (make)"; exit 1; }
cd "$OUT"
# 640x480: left half red, right half blue, a white bar across the middle.
convert -size 640x480 xc:red -fill blue -draw "rectangle 320,0 639,479" \
        -fill white -draw "rectangle 0,220 639,259" -quality 95 base.jpg
convert base.jpg -interlace JPEG prog.jpg
convert base.jpg -resize 3200x2400! -quality 90 big.jpg   # 1/4 descale
# A left-to-right black-to-white gradient (detail inside every MCU),
# 4:2:0 as most book pictures.
convert -size 1200x1600 gradient:black-white -rotate -90 \
        -type TrueColor -sampling-factor 2x2 -quality 95 grad.jpg
convert grad.jpg -colorspace Gray -quality 95 gray.jpg       # one channel
convert -size 100x50 xc:none -fill black -draw "rectangle 0,0 49,49" alpha.png
convert -size 40x20 xc:gray50 small.png
printf 'GIF89a' > not.gif
F="-g -O0 -fsanitize=address,undefined -DLV_CONF_INCLUDE_SIMPLE -Wno-cpp"
SDK=$(ls -d "$L"/build/p/*/sdkconfig.h 2>/dev/null | head -1)
[ -n "$SDK" ] || { echo "build linux/ first (make)"; exit 1; }
I="-I$(dirname "$SDK") -I$L/shim -I$L/shim/include -I$L/build/lvgl -I$E/include -I$E/private_include"
gcc $F -std=gnu11 $I -c "$E/book_jpeg.c" -o book_jpeg.o
g++ $F -std=gnu++20 -Wall -Wextra -Werror $I "$E/book_image.cpp" "$H/test.cpp" \
    book_jpeg.o "$L/build/liblvgl.a" -lm -lpthread -o book_image_test
# The decoder must be the renamed copy, not one named jd_prepare (the
# ROM's on several ESP32 chips).
nm book_image_test | grep -q ' T book_jd_prepare$'
./book_image_test
