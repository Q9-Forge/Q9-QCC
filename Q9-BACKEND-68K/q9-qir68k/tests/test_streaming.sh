#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         test_streaming.sh
# Description:  Compare streaming output with a supplied baseline in all four memory modes.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
# 26-12-05 | 0.10 | Add streaming regression comparison | luc
#-------------------------------------------------------------------------------------------------
set -eu
here=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
baseline=${1:?pass the baseline qir68k executable}
tmp=$(mktemp -d "${TMPDIR:-/tmp}/qir68k-streaming.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
mkdir "$tmp/before" "$tmp/after"
for mode in default native largedata both; do
    case "$mode" in
        default) set -- ;;
        native) set -- -native ;;
        largedata) set -- -largedata ;;
        both) set -- -native -largedata ;;
    esac
    "$baseline" "$here/tests/streaming.ir" "$tmp/before/out.s68" "$@"
    "$here/build/qir68k" "$here/tests/streaming.ir" "$tmp/after/out.s68" "$@"
    cmp "$tmp/before/out.s68" "$tmp/after/out.s68"
done
echo 'streaming regression: four modes match'
