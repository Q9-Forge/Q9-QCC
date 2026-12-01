#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        difftest.sh
#
# Description: Reference test of qr68k: assemble small probes (or the given sources) with the
#              reference assembler and with qr68k and compare the ROF files byte for byte. The
#              reference timestamp is passed to qr68k with -fdate=, so the comparison stays
#              strict. Usage: tests/difftest.sh [file.a ...]
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-02| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QR68=build/qr68k
[ -x "$QR68" ] || { echo "ERROR: $QR68 missing -- run 'make' first"; exit 2; }
q9_need_ref

TMP="$(mktemp -d /tmp/qr68-diff.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

pairs=""
n=0

# probe <name> <source text>
probe() {
	printf '%s' "$2" > "$TMP/$1.a"
	pairs="$pairs $1"
	n=$((n + 1))
}

if [ $# -gt 0 ]; then
	for f in "$@"; do
		base="$(basename "$f" .a)"
		cp "$f" "$TMP/$base.a"
		pairs="$pairs $base"
		n=$((n + 1))
	done
else
	probe empty '         psect   mini,0,0,1,0,0
start    rts
         ends
'
	probe short '         psect   mi,0,0,1,0,0
         rts
         ends
'
	probe long '         psect   minixyz,0,0,1,0,0
         rts
         ends
'
	probe two '         psect   mi,0,0,1,0,0
         rts
         nop
         ends
'
	probe global '         psect   mi,0,0,1,0,0
start:   rts
         ends
'
	probe extern '         psect   mi,0,0,1,0,0
         jsr      other
         rts
         ends
'
	# Alphabetical order of the globals and grouping of the references by name.
	probe several '         psect   mi,0,0,1,0,0
a:       rts
b:       rts
c:       nop
         jsr      x1
         jsr      x2
         jsr      x1
         ends
'
	# Separate address spaces for initialized and reserved data, independent of source order.
	probe vsect '         psect   mi,0,0,1,0,0
         vsect
value:   dc.l    5
buffer:  ds.b    16
         ends
start:   rts
         ends
'
	probe vsect2 '         psect   mi,0,0,1,0,0
         vsect
d1:      dc.l    1
d2:      dc.l    2
u1:      ds.b    4
u2:      ds.b    4
         ends
         rts
         ends
'
	probe expr '         psect   mi,0,0,1,0,0
VALUE    equ     $10
TWO      set     VALUE>>3
         vsect
tab:     dc.l    VALUE,VALUE*2,(VALUE!1)&$ff,-VALUE
chain:   dc.b    "abc",0
         ends
         rts
         ends
'
fi

echo "=== Reference test qr68k ($n cases) ==="
args=""
fail=0
for name in $pairs; do
	if ! q9_ref_run "$TMP" "$Q9_REF_ASM" "$name.a -o=$name.r" >> "$TMP/wine.log" 2>&1 || [ ! -f "$TMP/$name.r" ]; then
		echo "  $name: reference assembler FAILED -- skipped"
		grep -iE "error" "$TMP/wine.log" | tail -3 | sed 's/^/      /'
		continue
	fi
	stamp="$(q9_rof_stamp "$TMP/$name.r")"
	if ! "$QR68" "-fdate=$stamp" "$TMP/$name.a" "$TMP/$name.q" > "$TMP/$name.msg" 2>&1; then
		echo "  $name: qr68k aborts:"
		sed 's/^/      /' "$TMP/$name.msg" | head -3
		fail=1
		continue
	fi
	args="$args $name:$TMP/$name.r:$TMP/$name.q"
done

python3 tools/rofcmp.py $args || fail=1
exit $fail
