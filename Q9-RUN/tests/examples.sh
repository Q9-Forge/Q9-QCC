#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        examples.sh
#
# Description: Run every example IR program with qrun and compare the output with tools/qccvm.py,
#              which defines the IR behaviour. The two parts of example 07 run only merged.
# Owner:       Q9-Forge
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-02| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
set -eu
runner=$1
dir=$(dirname "$0")/..
fail=0
for ir in "$dir"/examples/*.ir; do
    case "$ir" in
        *07_multifile_a.ir|*07_multifile_b.ir) continue ;;
    esac
    want=$(python3 -I "$dir/tools/qccvm.py" < "$ir" 2>&1) || :
    got=$("$runner" "$ir" 2>&1) || :
    if [ "$got" != "$want" ]; then
        echo "FAIL: $(basename "$ir"): qrun [$got], qccvm [$want]" >&2
        fail=1
    fi
done
[ "$fail" -eq 0 ] || exit 1
printf '%s\n' 'examples: OK'
