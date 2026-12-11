#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        compare_esp32.sh
#
# Description: Compare qmod with the modules of the Q9-OS ESP32 build (kernel_esp32/modules.py):
#              for every "build/modules/<offset>-<name>.bin" convert "build/<name>/<name>.elf"
#              with qmod (--resident when the module has no QXR1 marker) and compare byte for
#              byte. modules.py appends four zero bytes and q9x86_modfix four more, so its modules
#              are four bytes longer than the layout; the reference is checked to have exactly
#              these four zero bytes before the trailer, then shortened and sealed again.
#              Usage: compare_esp32.sh <qmod> <kernel_esp32/build> <work-dir>
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-11| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
set -eu
qmod=$1
build=$2
work=$3
mkdir -p "$work"
same=0
differ=0
refused=0
resident=0
: > "$work/refused.txt"
: > "$work/differ.txt"

for ref in $(find "$build/modules" -name '*.bin' | sort); do
    name=$(basename "$ref" .bin)
    name=${name#*-}
    elf="$build/$name/$name.elf"
    [ -f "$elf" ] || continue
    expected="$work/$name.expected"
    if ! python3 -I - "$ref" "$expected" <<'PY'
import struct, sys
data = bytearray(open(sys.argv[1], 'rb').read())
if data[-8:-4] != bytes(4):
    sys.exit('no extra zero bytes before the trailer')
data = data[:-4]
struct.pack_into('<I', data, 4, len(data))
struct.pack_into('<H', data, 0x56, 0)
parity = 0
for (word,) in struct.iter_unpack('<H', data[:0x58]):
    parity ^= word
struct.pack_into('<H', data, 0x56, ~parity & 0xffff)
data[-4:] = bytes(4)
crc = 0xffffff
for byte in data[:-3]:
    crc ^= byte << 16
    for _ in range(8):
        crc = ((crc << 1) ^ (0x800063 if crc & 0x800000 else 0)) & 0xffffff
data[-3:] = (crc ^ 0xffffff).to_bytes(3, 'big')
open(sys.argv[2], 'wb').write(data)
PY
    then
        differ=$((differ + 1))
        echo "$name: reference layout unexpected" >> "$work/differ.txt"
        continue
    fi
    mode=
    if [ "$(dd if="$ref" bs=1 skip=72 count=4 2>/dev/null)" != "QXR1" ]; then
        mode=--resident
        resident=$((resident + 1))
    fi
    out="$work/$name.mod"
    if ! "$qmod" -q $mode -o "$out" "$elf" 2> "$work/$name.err"; then
        refused=$((refused + 1))
        echo "$name: $(head -1 "$work/$name.err")" >> "$work/refused.txt"
    elif cmp -s "$out" "$expected"; then
        same=$((same + 1))
    else
        differ=$((differ + 1))
        echo "$name" >> "$work/differ.txt"
    fi
done
echo "identical=$same (resident $resident) different=$differ refused=$refused"
[ "$differ" -eq 0 ] && [ "$refused" -eq 0 ]
