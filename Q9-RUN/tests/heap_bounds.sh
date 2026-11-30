#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        heap_bounds.sh
#
# Description: Check that invalid array sizes are rejected before heap access.
# Owner:       Q9-Forge
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-29| 0.10| Add a regression case for overflowing array sizes                         | codex
#---------+-----+--------------------------------------------------------------------------+------
set -eu
runner=$1
work=$(mktemp -d "${TMPDIR:-/tmp}/qrun-bounds.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
cat > "$work/negative.ir" <<'IR'
FUNC main 0 0
LARRAY 0 i 1
LARRAY 1 i -1
PUSH 0
RET
ENDFUNC
OK
IR
"$runner" "$work/negative.ir" > "$work/out" 2> "$work/err" || :
if ! grep -q 'LARRAY: heap overflow' "$work/err"; then
    cat "$work/err" >&2
    echo 'FAIL: invalid local array size was not rejected' >&2
    exit 1
fi
printf '%s\n' 'heap bounds: OK'
