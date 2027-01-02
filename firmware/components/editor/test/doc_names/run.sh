#!/bin/bash
# Host test of doc_names.cpp (the file browser's search, file names made
# from a document's text). Needs g++.
#
#   ./run.sh            build into ./out and run
#   OUT=/tmp/x ./run.sh build and run elsewhere
set -e
H=$(cd "$(dirname "$0")" && pwd)
E=$(cd "$H/../.." && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
g++ -g -O0 -Wall -Wextra -Werror -fsanitize=address,undefined -std=gnu++20 \
    -I"$E/private_include" "$E/doc_names.cpp" "$H/test.cpp" -o "$OUT/doc_names_test"
"$OUT/doc_names_test"
