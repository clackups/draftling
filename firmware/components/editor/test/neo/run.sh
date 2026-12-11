#!/bin/bash
# Host test of the NEO chapter converter (neo_html.cpp) and the JSON
# model (neo_json.cpp): round trips of NEO's markup, the text syntax,
# fragments for darlings, the plain text anchors come from, and JSON
# written the way JSON.stringify(value, null, 2) writes it, and the
# library model (neo_lib.cpp) on a library in a temporary folder:
# books, chapters and their names, chapter files a sync left unlisted,
# darlings moved out and put back. Needs g++.
#
#   ./run.sh            build into ./out and run
#   OUT=/tmp/x ./run.sh build and run elsewhere
set -e
H=$(cd "$(dirname "$0")" && pwd)
E=$(cd "$H/../.." && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
R=$(cd "$E/../../.." && pwd)
g++ -g -O0 -fsanitize=address,undefined -std=gnu++17 -Wall -Wextra \
    -I"$E/private_include" -I"$R/linux/shim/include" -I"$E/../sd_card/include" \
    "$E/neo_html.cpp" "$E/neo_json.cpp" "$E/neo_lib.cpp" "$H/sd_stub.cpp" "$H/test.cpp" \
    -o "$OUT/neo_test"
"$OUT/neo_test"
