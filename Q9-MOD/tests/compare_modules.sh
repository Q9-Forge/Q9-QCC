#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        compare_modules.sh
#
# Description: Compare qmod with the module files of a Q9-OS build: for every "<dir>/<name>.elf"
#              with a "<dir>/<name>.mod" next to it (ARM64: build/modules, RV64:
#              build/module-objects/<name>/ with the module in build/modules), convert the ELF
#              with qmod and compare byte for byte. Stack, type/language and attribute/revision
#              are taken from the reference module, as the build scripts pass them in.
#              Usage: compare_modules.sh <qmod> <build-dir> <work-dir>
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-11| 0.10| Initial version: ARM64 and RV64                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
set -eu
qmod=$1
build=$2
work=$3
mkdir -p "$work"
same=0
differ=0
refused=0
: > "$work/refused.txt"
: > "$work/differ.txt"

field() {   # field <file> <offset> <bytes>: little-endian header value as 0x...
    od -An -tx1 -j "$2" -N "$3" "$1" | awk 'NF { v = ""; for (i = NF; i >= 1; --i) v = v $i; print "0x" v }'
}

for elf in $(find "$build" -name '*.elf' | sort); do
    name=$(basename "$elf" .elf)
    ref="$build/modules/$name.mod"
    [ -f "$ref" ] || continue
    out="$work/$name.mod"
    if ! "$qmod" -q -s "$(field "$ref" 48 4)" --tylan "$(field "$ref" 18 2)" \
            --attrev "$(field "$ref" 20 2)" -o "$out" "$elf" 2> "$work/$name.err"; then
        refused=$((refused + 1))
        echo "$name: $(head -1 "$work/$name.err")" >> "$work/refused.txt"
    elif cmp -s "$out" "$ref"; then
        same=$((same + 1))
    else
        differ=$((differ + 1))
        echo "$name" >> "$work/differ.txt"
    fi
done
echo "identical=$same different=$differ refused=$refused"
[ "$differ" -eq 0 ]
