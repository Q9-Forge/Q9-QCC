#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        build_native.sh
#
# Description: Build qr68k as a 68k module with the own tool chain only: qcpp -D_Q9OS, qcir,
#              qir68k (-native -largedata -remotedata), qr68k assembles its own source, ql68k
#              links it with q9_start.r and qclib. The module header is checked (sync $4AFC,
#              module size equal to the file size).
#              Usage: tools/build_native.sh [output directory]; STACK_KB sets the stack size.
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-11-30| 0.10| Initial version                                                          | cla
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#         |     | linker and library                                                       |
# 26-12-02| 0.21| Library path Q9-QCLIB/68k (moved from Q9-BACKEND-68K/q9-qclib)           | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROOT="$(cd "$REPO/../.." && pwd)"
: "${STACK_KB:=512}"
WORK="${1:-/tmp/qr68-native}"
QCPP="$ROOT/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
QCIR="$ROOT/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR="$ROOT/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QL="$ROOT/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
LIB="$ROOT/Q9-QCLIB/68k/build"

die() { echo "ERROR: $*" >&2; exit 2; }

for t in "$REPO/build/qr68k" "$QCPP" "$QCIR" "$QIR" "$QL" "$LIB/qclib.l" "$LIB/q9_start.r"; do
	[ -e "$t" ] || die "missing: $t (run make first)"
done
rm -rf "$WORK"; mkdir -p "$WORK"

echo "== 1/5 qcpp =="
"$QCPP" -D_Q9OS -I"$ROOT/Q9-DEFS/include" "$REPO/src/qr68.c" "$WORK/qr68.i" || die "qcpp"
echo "  $(wc -c < "$WORK/qr68.i" | tr -d ' ') bytes"

echo "== 2/5 qcir =="
"$QCIR" "@$WORK/qr68.i" > "$WORK/qr68.ir" 2> "$WORK/qr68.err"
last="$(tail -1 "$WORK/qr68.ir")"
msgs="$(wc -l < "$WORK/qr68.err" | tr -d ' ')"
echo "  $(wc -l < "$WORK/qr68.ir" | tr -d ' ') IR lines, final word $last, $msgs messages"
[ "$last" = OK ] || { head -10 "$WORK/qr68.err"; die "qcir rejects qr68.c"; }
[ "$msgs" = 0 ]  || { head -10 "$WORK/qr68.err"; die "semantic messages"; }

echo "== 3/5 qir68k (-native -largedata -remotedata) =="
# -largedata is required: qr68k holds far more than 32 KB of global state.
"$QIR" "$WORK/qr68.ir" "$WORK/qr68.s68" -native -largedata -remotedata >/dev/null || die "qir68k"
echo "  $(wc -c < "$WORK/qr68.s68" | tr -d ' ') bytes of assembly"

echo "== 4/5 qr68k assembles itself =="
"$REPO/build/qr68k" "$WORK/qr68.s68" "$WORK/qr68.r" || die "qr68k on its own source"
echo "  $(wc -c < "$WORK/qr68.r" | tr -d ' ') bytes ROF"

echo "== 5/5 ql68k with qclib =="
cp "$LIB/q9_start.r" "$LIB/qclib.l" "$WORK/"
"$QL" -a "$WORK/q9_start.r" "$WORK/qr68.r" -l="$WORK/qclib.l" -M="${STACK_KB}K" -O="$WORK/q9_qr68" \
	> "$WORK/ql.log" 2>&1
[ -f "$WORK/q9_qr68" ] || { head -10 "$WORK/ql.log"; die "ql68k"; }
size="$(wc -c < "$WORK/q9_qr68" | tr -d ' ')"

# Read the module header directly: sync $4AFC, module size at offset 4.
hdr="$(od -A n -t x1 -N 8 "$WORK/q9_qr68" | tr -d ' \n')"
[ "${hdr:0:4}" = "4afc" ] || die "module header without sync 4AFC: $hdr"
msize=$((0x${hdr:8:8}))
[ "$msize" = "$size" ] || die "module size ($msize) does not match the file size ($size)"
echo "  module: $size bytes, header ok (sync 4AFC, size == file size)"
echo
echo "done: $WORK/q9_qr68"
