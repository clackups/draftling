#!/bin/bash
# Host tests of saving a document through the save journal
# (sd_card.cpp, CONFIG_DRAFTLING_SD_SAVE_JOURNAL) and of the read-ahead
# (sd_read_ahead.cpp) on a simulated card. Needs g++.
#
#   ./run.sh            build into ./out and run
#   OUT=/tmp/x ./run.sh build and run elsewhere
set -e
H=$(cd "$(dirname "$0")" && pwd)
C=$(cd "$H/../.." && pwd)
R=$(cd "$C/../../.." && pwd)
OUT=${OUT:-$H/out}
mkdir -p "$OUT"
W=
for f in fopen fwrite fflush fsync ftruncate fclose rename remove; do W="$W,--wrap=$f"; done
g++ -g -O0 -std=gnu++17 -w -DCONFIG_DRAFTLING_SD_SAVE_JOURNAL=1 \
    -I"$H/stub" -I"$R/linux/shim/include" -I"$C/include" \
    "$C/sd_card.cpp" "$H/test_journal.cpp" -Wl${W} -o "$OUT/journal_test"
g++ -g -O0 -fsanitize=address,undefined -std=gnu++17 -Wall -DCONFIG_DRAFTLING_SD_READ_AHEAD=16 \
    -I"$H/stub_ra" -I"$C" "$C/sd_read_ahead.cpp" "$H/test_read_ahead.cpp" -o "$OUT/read_ahead_test"
"$OUT/journal_test"
"$OUT/read_ahead_test"
