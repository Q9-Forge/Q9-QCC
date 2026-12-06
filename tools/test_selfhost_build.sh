#!/usr/bin/env bash
#--------------------------------------------------------------------------------------------------
# File:        test_selfhost_build.sh
#
# Description: Check that the tools of the own chain can translate themselves: qcpp, qcir,
#              qir68k, qr68k and ql68k are each compiled with qcpp -> qcir -> qir68k -> qr68k and
#              linked with ql68k against qclib (on the host, target 68k).
#              Background: self-translation once broke unnoticed (duplicate declarations in
#              stdio.h/stdlib.h, function-pointer parameters in extern prototypes, sizeof on a
#              struct member), because only small programs ran through the chain regularly.
#              Usage: tools/test_selfhost_build.sh [--regabi] [output directory]
#                     (default: build/selfhost, with --regabi build/selfhost_regabi)
#              --regabi builds every tool with the 68k register calling convention (qir68k
#              -regabi, docs/PLAN_REGISTER_ABI.md step 7); the library is the same in both modes.
#              Result: one 68k module per tool (module name = tool name) in the output directory;
#              exit status 0 only if all five were compiled and linked without errors.
# Owner:       afoe / cla
# Version:     0.22
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-27| 0.10| Initial version                                                          | afoe
# 26-11-30| 0.20| Migration: English, file header                                          | cla
# 26-12-02| 0.21| Library path Q9-QCLIB/68k (moved from Q9-BACKEND-68K/q9-qclib)           | cla
# 26-12-06| 0.22| Option --regabi (register calling convention, PLAN_REGISTER_ABI step 7)  | ada
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
REGABI=()
if [ "${1:-}" = "--regabi" ]; then
	REGABI=(-regabi)
	shift
	OUT="${1:-$REPO/build/selfhost_regabi}"
else
	OUT="${1:-$REPO/build/selfhost}"
fi
INC="$REPO/Q9-DEFS/include"
QCPP="$REPO/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR="$REPO/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QR="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
LIB="$REPO/Q9-QCLIB/68k/build"

for t in "$QCPP" "$QCIR" "$QIR" "$QR" "$QL" "$LIB/qclib.l" "$LIB/q9_start.r"; do
	[ -e "$t" ] || { echo "missing: $t (run make first)" >&2; exit 2; }
done
mkdir -p "$OUT"
fail=0

#--------------------------------------------------------------------------------------------------
# Function:    build_tool
# Description: Compile one tool through the whole chain and link it against qclib.
# Parameter:   $1 module name, $2 source file, $3 stack size in KB, $4... extra qcpp options
# Return:      sets fail=1 on any error
#--------------------------------------------------------------------------------------------------
build_tool() {
	local name="$1" src="$2" stack="$3"; shift 3
	local d="$OUT/$name.work"
	rm -rf "$d"; mkdir -p "$d"
	if ! "$QCPP" "$@" -I"$INC" -I"$(dirname "$src")" "$src" "$d/x.i" 2>"$d/qcpp.err"; then
		echo "ERROR $name: qcpp"; head -3 "$d/qcpp.err"; fail=1; return
	fi
	"$QCIR" "@$d/x.i" >"$d/x.ir" 2>"$d/qcir.err"
	if [ "$(tail -1 "$d/x.ir")" != OK ] || [ -s "$d/qcir.err" ]; then
		echo "ERROR $name: qcir ($(tail -1 "$d/x.ir"))"; head -5 "$d/qcir.err"; fail=1; return
	fi
	if ! "$QIR" "$d/x.ir" "$d/x.s68" -native -largedata -remotedata ${REGABI[@]+"${REGABI[@]}"} >"$d/qir.log" 2>&1; then
		echo "ERROR $name: qir68k"; tail -3 "$d/qir.log"; fail=1; return
	fi
	if ! "$QR" "$d/x.s68" -o="$d/x.r" >"$d/qr.log" 2>&1; then
		echo "ERROR $name: qr68k"; tail -3 "$d/qr.log"; fail=1; return
	fi
	cp "$LIB/q9_start.r" "$LIB/qclib.l" "$d/"
	"$QL" -a "$d/q9_start.r" "$d/x.r" -l="$d/qclib.l" -M="${stack}K" -O="$OUT/$name" >"$d/ql.log" 2>&1
	if [ ! -f "$OUT/$name" ]; then
		echo "ERROR $name: ql68k"; head -5 "$d/ql.log"; fail=1; return
	fi
	printf "  ok  %-7s %7d byte module  (%d IR lines)\n" "$name" "$(wc -c <"$OUT/$name")" "$(wc -l <"$d/x.ir")"
}

echo "== self-translation of the chain (own tools, against qclib${REGABI[0]:+, ${REGABI[0]}}) -> $OUT"
build_tool qcpp   "$REPO/Q9-FRONTEND-C/q9-qcpp/src/qcpp.c"                  512 -D_Q9OS
build_tool qcir   "$REPO/Q9-FRONTEND-C/q9-qcir/data/qcc_p.c"               1024
build_tool qir68k "$REPO/Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp"     64
build_tool qr68k  "$REPO/Q9-BACKEND-68K/q9-qr68k/src/qr68.c"                512 -D_Q9OS
build_tool ql68k  "$REPO/Q9-BACKEND-68K/q9-ql68k/src/ql68.c"                512 -D_Q9OS

[ $fail = 0 ] && echo "== all five ok" || echo "== FAILED"
exit $fail
