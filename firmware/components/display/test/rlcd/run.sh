#!/bin/sh
set -eu
test_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
out_dir=${OUT:-"$test_dir/out"}
mkdir -p "$out_dir"
${CXX:-c++} -std=c++17 -Wall -Wextra -Werror -O1 -g \
    -fsanitize=address,undefined "$test_dir/test.cpp" -o "$out_dir/test_rlcd"
"$out_dir/test_rlcd"
