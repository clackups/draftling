#!/bin/bash
# Host test of the undo / redo history in editor.cpp: builds it
# natively against the Linux program's ESP-IDF stand-ins
# (linux/shim/include), with the SD card and EPUB functions stubbed
# out, and checks the grouping of actions, undo / redo, the 10-action
# limit, the modified flag and the memory budget. Needs g++.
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
    -I"$H/stub" -I"$R/linux/shim/include" -I"$E/include" -I"$E/private_include" \
    -I"$R/firmware/components/sd_card/include" \
    "$E/editor.cpp" "$E/neo_html.cpp" "$H/test.cpp" -o "$OUT/undo_test"
"$OUT/undo_test"
