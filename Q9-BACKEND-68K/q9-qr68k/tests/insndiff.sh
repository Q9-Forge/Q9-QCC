#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        insndiff.sh
#
# Description: Instruction comparison with the reference assembler, source line by source line:
#              the reference listing maps every difference to its line (tools/insncmp.py), then
#              the complete ROF files are compared (tools/rofcmp.py).
#              Usage: tests/insndiff.sh [file.a ...]; RFLAGS adds flags for both sides.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-03| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
# shellcheck disable=SC1091
. ../../tools/target_env.sh
QR68=build/qr68k
[ -x "$QR68" ] || { echo "ERROR: $QR68 missing -- run 'make' first"; exit 2; }
q9_need_ref

TMP="$(mktemp -d /tmp/qr68-insn.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

: "${RFLAGS:=}"

files=("$@")
[ ${#files[@]} -gt 0 ] || files=(tests/insn.a tests/dir.a tests/mac.a)

fail=0
for f in "${files[@]}"; do
	base="$(basename "$f" .a)"
	cp "$f" "$TMP/$base.a"
	echo "=== $f ==="
	q9_ref_run "$TMP" "$Q9_REF_ASM" "$base.a -o=$base.r -l $RFLAGS" > "$TMP/$base.lst" 2>&1
	tr -d '\r' < "$TMP/$base.lst" > "$TMP/$base.lst2"
	mv "$TMP/$base.lst2" "$TMP/$base.lst"
	if grep -q "^\*\*\* error" "$TMP/$base.lst"; then
		echo "  reference assembler reports errors:"
		grep -A2 "^\*\*\* error" "$TMP/$base.lst" | head -12 | sed 's/^/    /'
		fail=1
		continue
	fi
	stamp="$(q9_rof_stamp "$TMP/$base.r")"
	if ! "$QR68" $RFLAGS "-fdate=$stamp" "$TMP/$base.a" "$TMP/$base.q" > "$TMP/$base.msg" 2>&1; then
		echo "  qr68k aborts:"
		sed 's/^/    /' "$TMP/$base.msg" | head -5
		fail=1
		continue
	fi
	python3 tools/insncmp.py "$TMP/$base.lst" "$TMP/$base.r" "$TMP/$base.q" \
		"$TMP/$base.a" || fail=1
	# The complete file as well, so references and header are covered.
	python3 tools/rofcmp.py "$base:$TMP/$base.r:$TMP/$base.q" > "$TMP/$base.full" ||
		{ sed 's/^/  /' "$TMP/$base.full" | head -6; fail=1; }
done
exit $fail
