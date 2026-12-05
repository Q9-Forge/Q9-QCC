#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:         blocktest.sh
#
# Description:  Verify that block-backed ql68k output matches the baseline linker.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-05| 0.10| Add byte comparison for block-backed linker output                       | luc
#---------+-----+--------------------------------------------------------------------------+------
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
