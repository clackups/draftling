#!/bin/bash
# Deploy the web flasher (this folder, firmware/ included) to its
# hosting, served as https://flasher.draftling.art/:
#
#   flasher/deploy.sh <ssh destination>      e.g. flasher@host.example
#
# Checks that every file manifest.json and linux.html point to is in
# firmware/, copies the site into a new folder next to the live one on
# the host (<root>/www.new-<time>; files the live site already has
# unchanged are hard-linked, not sent again), then swaps it in for
# <root>/www with two renames and removes the old copy. A failed copy
# leaves the live site alone; the next deployment removes its
# leftovers. <root> is /opt/flasher.draftling.art (FLASHER_ROOT to
# change it). README.md, this script and dot files are not deployed.
set -euo pipefail

DEST=${1:-}
[ -n "$DEST" ] || { echo "usage: $0 <ssh destination>" >&2; exit 1; }
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=${FLASHER_ROOT:-/opt/flasher.draftling.art}
WWW=$ROOT/www

cd "$HERE"
for f in index.html app.js style.css manifest.json linux.html; do
    [ -f "$f" ] || { echo "deploy.sh: $f is missing" >&2; exit 1; }
done
python3 - <<'EOF'
import json, os, re, sys
paths = set()
def walk(o):
    if isinstance(o, dict):
        for k, v in o.items():
            if k == "path":
                paths.add(v)
            else:
                walk(v)
    elif isinstance(o, list):
        for v in o:
            walk(v)
walk(json.load(open("manifest.json")))
paths |= set(re.findall(r'(?:href|src)="(firmware/[^"]+)"', open("linux.html").read()))
missing = sorted(p for p in paths if not os.path.isfile(p))
if missing:
    sys.exit("deploy.sh: missing files referenced by manifest.json / linux.html:\n  "
             + "\n  ".join(missing))
print("== %d referenced files present" % len(paths))
EOF

ts=$(date +%Y%m%d-%H%M%S)
NEW=$ROOT/www.new-$ts

echo "== preparing $DEST:$NEW"
has_live=$(ssh "$DEST" "set -e
    rm -rf '$ROOT'/www.new-* '$ROOT'/www.old-*
    mkdir '$NEW'
    if [ -d '$WWW' ]; then echo yes; fi")

echo "== copying"
link=()
[ "$has_live" = yes ] && link=(--link-dest="$WWW")
rsync -rlt --delete --chmod=Du=rwx,Dg=rx,Do=,Fu=rw,Fg=r,Fo= "${link[@]}" \
    --exclude='.*' --exclude=/README.md --exclude=/deploy.sh \
    ./ "$DEST:$NEW/"

echo "== switching $WWW"
ssh "$DEST" "set -e
    cd '$ROOT'
    if [ -d www ]; then mv -T www 'www.old-$ts'; fi
    mv -T 'www.new-$ts' www
    rm -rf 'www.old-$ts'"
echo "== deployed to $DEST:$WWW"
