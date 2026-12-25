#!/bin/bash
# Host test of the Colemak layout (ASan / UBSan): every key with Shift
# and Caps Lock, shortcut letters, Caps Lock as Backspace, switching.
#
#   ./run.sh            build into ./out and run
#   OUT=/tmp/x ./run.sh build and run elsewhere
set -e
H=$(cd "$(dirname "$0")" && pwd)
C=$(cd "$H/../.." && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
${CXX:-g++} -std=c++17 -g -Wall -fsanitize=address,undefined \
    -fno-sanitize-recover=all -I"$H" -I"$C/include" \
    "$C/kb_layout.cpp" "$H/test.cpp" -o "$OUT/test_colemak"
"$OUT/test_colemak"
