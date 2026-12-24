#!/bin/bash
# Host test of the key matrix driver with the MicroJournal Rev.8 keymap
# (see test_rev8.cpp), of its UART source with the Zerowriter Ink+
# keymap (test_zerowriter.cpp), and of keyboard.json on the Rev.6 and Rev.8
# (test_json.cpp, with the upstream default keymaps and the example of
# docs/microjournal.md). kb_layout is built against the Linux program's
# sdkconfig.h, which has every layout: run `make` in linux/ first.
#
#   ./run.sh            build into ./out and run
#   OUT=/tmp/x ./run.sh build and run elsewhere
set -e
H=$(cd "$(dirname "$0")" && pwd)
C=$(cd "$H/../.." && pwd)
F=$(cd "$C/../.." && pwd)
OUT=${OUT:-$H/out}
SDK=$(ls -d "$F"/../linux/build/p/all-*/ 2>/dev/null | head -1)
if [ -z "$SDK" ] || [ ! -f "$SDK/sdkconfig.h" ]; then
    echo "no linux/build/p/all-*/sdkconfig.h: run make in linux/ first" >&2
    exit 1
fi
mkdir -p "$OUT"
g++ -Wall -Wextra -Werror -std=gnu++17 -fsanitize=address,undefined \
    -I"$H/stub" -I"$C/include" -I"$C/../ble_keyboard/include" \
    -I"$C/../kb_layout/include" -I"$F/main/boards" -I"$SDK" \
    "$H/test_rev8.cpp" "$C/../kb_layout/kb_layout.cpp" -o "$OUT/test_rev8"
g++ -Wall -Wextra -Werror -std=gnu++17 -fsanitize=address,undefined \
    -I"$H/stub" -I"$C/include" -I"$C/../ble_keyboard/include" \
    -I"$C/../kb_layout/include" -I"$F/main/boards" -I"$SDK" \
    "$H/test_zerowriter.cpp" "$C/../kb_layout/kb_layout.cpp" -o "$OUT/test_zerowriter"
echo "== Zerowriter Ink+ keyboard (UART)"
"$OUT/test_zerowriter"
"$OUT/test_rev8"
g++ -Wall -Wextra -Werror -std=gnu++17 -fsanitize=address,undefined \
    -I"$H/stub" -I"$C/include" -I"$C/../ble_keyboard/include" \
    -I"$C/../kb_layout/include" -I"$F/main/boards" -I"$SDK" \
    "$H/test_zerowriter.cpp" "$C/../kb_layout/kb_layout.cpp" -o "$OUT/test_zerowriter"
echo "== Zerowriter Ink+ keyboard (UART)"
"$OUT/test_zerowriter"
for b in rev6 rev8; do
    g++ -Wall -Wextra -Werror -std=gnu++17 -fsanitize=address,undefined \
        -I"$H/stub" -I"$C/include" -I"$C/../ble_keyboard/include" \
        -I"$C/../kb_layout/include" -I"$F/main/boards" -I"$SDK" \
        -DBOARD_HEADER="\"microjournal_$b.h\"" -DJSON_DIR="\"$H\"" \
        "$H/test_json.cpp" "$C/../kb_layout/kb_layout.cpp" -o "$OUT/test_json_$b"
    echo "== keyboard.json, $b"
    "$OUT/test_json_$b"
done
