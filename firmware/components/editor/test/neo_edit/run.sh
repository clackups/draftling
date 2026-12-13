#!/bin/bash
# Host test of NEO's editing gestures in a chapter (neo_editor.cpp's
# Enter, Shift+Enter, Backspace / Delete and typing hooks on the real
# editor engine, editor.cpp) and of the typing rules (neo_typing.cpp):
# section breaks, the chapter split call, flush paragraphs, dashes,
# quotation marks, capitals. Needs g++.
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
    -DCONFIG_DRAFTLING_FEATURE_NEO=1 \
    -I"$H/stub" -I"$E/test/undo/stub" -I"$R/linux/shim/include" -I"$E/include" \
    -I"$E/private_include" -I"$R/firmware/components/sd_card/include" \
    "$E/editor.cpp" "$E/neo_html.cpp" "$E/neo_typing.cpp" "$E/neo_editor.cpp" "$H/test.cpp" \
    -o "$OUT/neo_edit_test"
"$OUT/neo_edit_test"
