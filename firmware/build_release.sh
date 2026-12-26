#!/usr/bin/env bash
# Build every web-flasher image of a release in parallel: every
# language pack for every flasher board (only the default pack on
# boards with a 4 MB flash, where the others do not fit). Run from
# anywhere with ESP-IDF exported.
#
#   ./build_release.sh                 # all flasher boards
#   ./build_release.sh xteink_x4_pro   # only the boards named
#
# Builds of one project tree share managed_components/,
# dependencies.lock and the component manager's cache (its git checkout
# of epdiy takes a lock, so two CMake runs at once fail), and the
# component manager deletes the components the board being configured
# does not use. So the CMake step (where the component manager runs)
# is done for one build at a time ("reconfigure"), and only the
# compile / link step ("build", which then finds nothing to
# reconfigure) runs in parallel. Even that may only overlap for boards
# with the same dependency set: the boards are split into groups by
# dependency set, and the groups run one after the other.
#
# PARALLEL builds run at once (default: half the CPUs), each with
# IDF_PY_BUILD_JOBS compile jobs (default: 4). Incremental builds spend
# much of their time in single-threaded steps (linking, image
# generation), so the two together deliberately oversubscribe the
# CPUs. Logs go to
# build/release-logs/<board>-<pack>.log.

set -u
cd "$(dirname "$0")"
# Release images carry no feature packs (idf.py --feature-pack): they
# are for users who build the firmware themselves.
unset DRAFTLING_FEATURE_PACKS

ALL_PACKS="default jkv chinese indic"
# The flasher boards, one line per dependency set: every board of the
# "Ready-made consumer grade hardware" list in README.md, and the DIY
# boards the flasher already offers.
DEP_GROUPS=(
    "xteink_x4_pro xteink_x4_classic seeed_reterminal_sticky m5stack_papermono lilygo_t5_epd_s3_pro lilygo_t5_epd_s3_pro_h752 waveshare_touch_lcd_349 seeed_reterminal_e1001 m5stack_papers3 microjournal_rev8 waveshare_rlcd42 waveshare_epaper_397 seeed_trmnl_75_og_diy freenove_fnk0104a freenove_fnk0104s elecrow_crowpanel_579 waveshare_touch_lcd_7b"
    "microjournal_rev5 microjournal_rev7"
    "microjournal_rev6 microjournal_rev6_n8r2"
    "m5stack_tab5"
    "onepage_c61"
    "zerowriter_ink"
)

NCPU=$(nproc)
PARALLEL=${PARALLEL:-$(( NCPU / 2 > 0 ? NCPU / 2 : 1 ))}
export IDF_PY_BUILD_JOBS=${IDF_PY_BUILD_JOBS:-4}
LOGDIR=build/release-logs
mkdir -p "$LOGDIR"
: > "$LOGDIR/failed"

flash_4mb() {   # board: true when its flash is 4 MB or smaller
    grep -qE '^CONFIG_ESPTOOLPY_FLASHSIZE_(2|4)MB=y' "sdkconfig.defaults.$1" 2>/dev/null
}

wanted() {   # board
    [ ${#ONLY[@]} -eq 0 ] && return 0
    local w
    for w in "${ONLY[@]}"; do [ "$w" = "$1" ] && return 0; done
    return 1
}
ONLY=("$@")

configure_one() {   # board pack
    local log="$LOGDIR/$1-$2.log"
    if ! idf.py --preset "$1" --lang-pack "$2" reconfigure > "$log" 2>&1; then
        echo "FAILED  $1 $2 configure (see $log)"
        echo "$1 $2" >> "$LOGDIR/failed"
    fi
}

build_one() {   # board pack
    local log="$LOGDIR/$1-$2.log"
    grep -qx "$1 $2" "$LOGDIR/failed" && return   # configure failed
    if idf.py --preset "$1" --lang-pack "$2" build >> "$log" 2>&1; then
        echo "ok      $1 $2"
    else
        echo "FAILED  $1 $2 (see $log)"
        echo "$1 $2" >> "$LOGDIR/failed"
    fi
}
export -f build_one
export LOGDIR

for group in "${DEP_GROUPS[@]}"; do
    queue=()
    for b in $group; do
        if wanted "$b"; then
            for p in $ALL_PACKS; do
                # Only the default pack fits a 4 MB flash
                # (CMakeLists.txt refuses the others there).
                if flash_4mb "$b" && [ "$p" != default ]; then
                    echo "skip    $b $p (does not fit 4 MB flash)"
                    continue
                fi
                queue+=("$b $p")
            done
        fi
    done
    [ ${#queue[@]} -eq 0 ] && continue
    for item in "${queue[@]}"; do configure_one $item; done
    printf '%s\n' "${queue[@]}" |
        xargs -r -P "$PARALLEL" -L 1 bash -c 'build_one "$0" "$1"'
done

if [ -s "$LOGDIR/failed" ]; then
    echo "Failed builds:"; cat "$LOGDIR/failed"; exit 1
fi
echo "All builds succeeded."
