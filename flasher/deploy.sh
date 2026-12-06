#!/bin/bash
# Deploy the web flasher (this folder, firmware/ included) to its
# hosting, served as https://flasher.draftling.art/:
#
#   flasher/deploy.sh <ssh destination>           add and update files
#   flasher/deploy.sh --prune <ssh destination>   also remove from the
#                                                 server what is not
#                                                 here any more
#
# 1. A copy of the live site, <root>/www, is made next to it
#    (<root>/www.new-<time>; hard links, so it takes no space).
# 2. This folder is copied over that copy: new and changed files are
#    sent (rsync writes a changed file anew, so the live site's file
#    is not touched). Nothing is removed, so old images stay on the
#    server even when this checkout no longer has them; --prune
#    removes them (only on the user's explicit request).
# 3. Every file manifest.json and linux.html point to must be in the
#    copy; otherwise the deployment stops and the live site stays.
# 4. The copy is renamed to <root>/www; the site it replaces is kept
#    as <root>/www.prev (the one before that is removed). To go back:
#    mv www www.bad && mv www.prev www, on the server.
#
# <root> is /opt/flasher.draftling.art (FLASHER_ROOT to change it).
# README.md, this script and dot files are not deployed. A failed run
# leaves the live site alone; the next run removes its leftovers.
set -euo pipefail

PRUNE=
if [ "${1:-}" = --prune ]; then PRUNE=1; shift; fi
DEST=${1:-}
[ -n "$DEST" ] || { echo "usage: $0 [--prune] <ssh destination>" >&2; exit 1; }
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=${FLASHER_ROOT:-/opt/flasher.draftling.art}

cd "$HERE"
for f in index.html app.js style.css manifest.json linux.html; do
    [ -f "$f" ] || { echo "deploy.sh: $f is missing" >&2; exit 1; }
done

# The files manifest.json and linux.html point to, one per line.
refs=$(python3 - <<'EOF'
import json, re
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
for p in sorted(paths):
    if "'" in p or "\n" in p or p.startswith("/") or ".." in p.split("/"):
        raise SystemExit("deploy.sh: odd path in manifest.json / linux.html: %r" % p)
    print(p)
EOF
)

ts=$(date +%Y%m%d-%H%M%S)
NEW=www.new-$ts

echo "== copying the live site on $DEST to $ROOT/$NEW"
ssh "$DEST" "set -e
    cd '$ROOT'
    rm -rf www.new-*
    if [ -d www ]; then cp -al www '$NEW'; else mkdir '$NEW'; fi"

echo "== sending new and changed files${PRUNE:+ (removing files not here)}"
rsync -rlt ${PRUNE:+--delete} --chmod=Du=rwx,Dg=rx,Do=,Fu=rw,Fg=r,Fo= \
    --exclude='.*' --exclude=/README.md --exclude=/deploy.sh \
    ./ "$DEST:$ROOT/$NEW/"

echo "== checking $(printf '%s\n' "$refs" | wc -l) referenced files"
missing=$(printf '%s\n' "$refs" | ssh "$DEST" "cd '$ROOT/$NEW' &&
    while IFS= read -r p; do [ -f \"\$p\" ] || echo \"\$p\"; done")
if [ -n "$missing" ]; then
    echo "deploy.sh: missing on the server and here (the live site is unchanged):" >&2
    printf '  %s\n' $missing >&2
    ssh "$DEST" "rm -rf '$ROOT/$NEW'"
    exit 1
fi

echo "== switching $ROOT/www (the previous site is kept as www.prev)"
ssh "$DEST" "set -e
    cd '$ROOT'
    rm -rf www.prev
    if [ -d www ]; then mv -T www www.prev; fi
    mv -T '$NEW' www"
echo "== deployed to $DEST:$ROOT/www"
