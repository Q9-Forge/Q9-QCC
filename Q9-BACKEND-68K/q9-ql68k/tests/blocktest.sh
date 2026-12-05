#!/usr/bin/env bash
set -euo pipefail

if [ "$#" -ne 4 ]; then
    echo "usage: $0 <baseline-ql68k> <root.r> <large-object.r> <library.l>" >&2
    exit 2
fi
BASELINE="$1"
ROOT="$2"
OBJECT="$3"
LIBRARY="$4"
QL68="$(cd "$(dirname "$0")/.." && pwd)/build/ql68k"
TMP="$(mktemp -d /tmp/ql68-blocktest.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/before" "$TMP/after"
"$BASELINE" -a "$ROOT" "$OBJECT" -l="$LIBRARY" -M=512K -O="$TMP/before/module"
"$QL68" -a "$ROOT" "$OBJECT" -l="$LIBRARY" -M=512K -O="$TMP/after/module"
cmp "$TMP/before/module" "$TMP/after/module"
echo "ql68k block test: byte-identical"
