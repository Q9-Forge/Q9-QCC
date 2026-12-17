#!/usr/bin/env bash
#--------------------------------------------------------------------------------------------------
# File:        golden.sh
#
# Description: Golden-file regression test for qr68k. Assembles every tests/*.a source with a fixed
#              object date and compares the ROF object byte for byte with tests/expect/<name>.r.
#              With --update the expected objects are regenerated from the current build.
# Owner:       afoe / cla
# Version:     0.12
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-30| 0.10| Initial version (replaces the comparison runs against external tools)    | cla
# 26-12-17| 0.11| farbsr, farbsr_b: bsr beyond the word range (far call sequence)          | cla
# 26-12-17| 0.12| longbr, farbsr_m3: long branch forms from -m2 on                         | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
QR68="$PWD/build/qr68k"
EXPECT="$PWD/tests/expect"
STAMP="126,11,30,0,0,0"
[ -x "$QR68" ] || { echo "ERROR: $QR68 missing -- run 'make' first"; exit 2; }

update=0
[ "${1:-}" = "--update" ] && update=1
mkdir -p "$EXPECT"
TMP="$(mktemp -d /tmp/qr68-golden.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

ok=0
bad=0
# name|source|extra assembler options
CASES="
insn|insn.a|
bopt|bopt.a|-b
dir|dir.a|
mac|mac.a|
farbsr|farbsr.a|
farbsr_b|farbsr.a|-b
longbr|longbr.a|-m3
farbsr_m3|farbsr.a|-m3
"
while IFS='|' read -r name src opts; do
	[ -n "$name" ] || continue
	if ! "$QR68" $opts "-fdate=$STAMP" "tests/$src" "$TMP/$name.r" > "$TMP/$name.msg" 2>&1; then
		echo "  $name: qr68k failed:"
		sed 's/^/      /' "$TMP/$name.msg" | head -3
		bad=$((bad + 1)); continue
	fi
	if [ $update -eq 1 ]; then
		cp "$TMP/$name.r" "$EXPECT/$name.r"
		echo "  $name: updated"
		ok=$((ok + 1))
	elif cmp -s "$TMP/$name.r" "$EXPECT/$name.r"; then
		ok=$((ok + 1))
	else
		echo "  $name: differs from tests/expect/$name.r"
		cmp "$TMP/$name.r" "$EXPECT/$name.r" 2>&1 | head -1 | sed 's/^/      /'
		bad=$((bad + 1))
	fi
done <<< "$CASES"

echo "qr68k golden: $ok ok, $bad failed"
[ $bad -eq 0 ]
