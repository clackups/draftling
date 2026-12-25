#!/bin/sh
# Host test of the BLE HID host's discovery wrappers (hid_discovery.c),
# with AddressSanitizer and UBSan. Run it after changing hid_discovery.c.
set -e
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
    -I"$here" "$here/test.c" -o "$out/test"
"$out/test"
