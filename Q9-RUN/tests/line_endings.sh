#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        line_endings.sh
#
# Description: Check that an IR program gives the same output with LF, CR and CRLF line ends.
# Owner:       Q9-Forge
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-01| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
set -eu
runner=$1
example=$2
work=$(mktemp -d "${TMPDIR:-/tmp}/qrun-eol.XXXXXX")
trap 'rm -rf "$work"' EXIT HUP INT TERM
tr -d '\r' < "$example" > "$work/lf.ir"
tr '\n' '\r' < "$work/lf.ir" > "$work/cr.ir"
awk '{ printf "%s\r\n", $0 }' "$work/lf.ir" > "$work/crlf.ir"
"$runner" "$work/lf.ir" > "$work/lf.out" 2>&1
if [ ! -s "$work/lf.out" ]; then
    echo 'FAIL: no output with LF line ends' >&2
    exit 1
fi
for eol in cr crlf; do
    "$runner" "$work/$eol.ir" > "$work/$eol.out" 2>&1 || :
    if ! cmp -s "$work/lf.out" "$work/$eol.out"; then
        echo "FAIL: output with $eol line ends differs from LF" >&2
        diff "$work/lf.out" "$work/$eol.out" >&2 || :
        exit 1
    fi
done
printf '%s\n' 'line endings: OK'
