#!/bin/sh
# Host test of the wifi.cfg reader / writer (wifi_cfg.c), with
# AddressSanitizer and UBSan. Run it after changing wifi_cfg.c.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
    -I"$here/../include" "$here/../wifi_cfg.c" "$here/test_wifi_cfg.c" -o "$out/test"
"$out/test"
