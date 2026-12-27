#!/bin/bash
# Host test of the per-file sidecar in editor.cpp (.<name>.meta: cursor,
# scroll line, keyboard layout), on files in a temporary folder.
# Needs g++.
#
#   ./run.sh            build into ./out and run
#   OUT=/tmp/x ./run.sh build and run elsewhere
set -e
H=$(cd "$(dirname "$0")" && pwd)
E=$(cd "$H/../.." && pwd)
R=$(cd "$E/../../.." && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
g++ -g -O0 -fsanitize=address,undefined -std=gnu++17 -w \
    -I"$E/test/undo/stub" -I"$R/linux/shim/include" -I"$E/include" -I"$E/private_include" \
    -I"$R/firmware/components/sd_card/include" \
    "$E/editor.cpp" "$H/test.cpp" -o "$OUT/meta_test"
"$OUT/meta_test"
