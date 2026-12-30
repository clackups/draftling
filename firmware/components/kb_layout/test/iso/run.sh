#!/bin/bash
# Host test of the two extra ISO keys on every layout. Uses the Linux
# program's sdkconfig.h, which has all of them: run `make` in linux/ first.
set -e
H=$(cd "$(dirname "$0")" && pwd)
C=$(cd "$H/../.." && pwd)
OUT=${OUT:-$H/out}
SDK=$(ls -d "$C"/../../../linux/build/p/all-*/ 2>/dev/null | head -1)
if [ -z "$SDK" ] || [ ! -f "$SDK/sdkconfig.h" ]; then
    echo "no linux/build/p/all-*/sdkconfig.h: run make in linux/ first" >&2
    exit 1
fi
mkdir -p "$OUT"
g++ -Wall -Wextra -Werror -std=gnu++17 -fsanitize=address,undefined \
    -I"$C/include" -I"$C/../ble_keyboard/include" -I"$SDK" \
    "$H/test.cpp" "$C/kb_layout.cpp" -o "$OUT/test_iso"
"$OUT/test_iso"
