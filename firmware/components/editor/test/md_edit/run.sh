#!/bin/bash
# Host test of Markdown's typing hook (md_editor.cpp on the real editor
# engine): numero signs at the start of a line become heading hashes.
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
g++ -g -O0 -fsanitize=address,undefined -std=gnu++17 -Wall -Wextra -Wno-unused-parameter \
    -I"$E/test/neo_edit/stub" -I"$E/test/undo/stub" -I"$R/linux/shim/include" -I"$E/include" \
    -I"$E/private_include" -I"$R/firmware/components/sd_card/include" \
    "$E/editor.cpp" "$E/md_parser.cpp" "$E/md_editor.cpp" "$H/test.cpp" \
    -o "$OUT/md_edit_test"
"$OUT/md_edit_test"
