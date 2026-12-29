#!/bin/sh
# Host test of the pulse refresh engine (epd_pulse.cpp, on the Linux
# program's FreeRTOS stand-in) and of epd_ssd26xx.h: ./run.sh
set -eu
test_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
display=$test_dir/../..
linux=$display/../../../linux
out_dir=${OUT:-"$test_dir/out"}
mkdir -p "$out_dir"
: > "$out_dir/sdkconfig.h"
san="-g -O1 -fsanitize=address,undefined"
inc="-I$out_dir -I$test_dir/stub -I$display -I$linux/shim/include -DCONFIG_DRAFTLING_EPD_PULSE=1"
${CC:-cc} $san $inc -D_GNU_SOURCE -Wno-format-truncation -c "$linux/src/freertos_linux.c" -o "$out_dir/freertos.o"
${CXX:-c++} -std=c++17 -Wall -Wextra -Werror $san $inc \
    "$test_dir/test.cpp" "$display/epd_pulse.cpp" "$out_dir/freertos.o" \
    -lpthread -o "$out_dir/test_pulse"
# One engine per process.
"$out_dir/test_pulse" codes
"$out_dir/test_pulse" window
"$out_dir/test_pulse" full
"$out_dir/test_pulse" drain
"$out_dir/test_pulse" settle
"$out_dir/test_pulse" units
"$out_dir/test_pulse" white
