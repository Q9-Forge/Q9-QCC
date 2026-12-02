#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:         build_native.sh
#
# Description:  Build Q9-Run as a 68k module with the own tool chain only: qcpp -DQRUN_NATIVE,
#               qcir, qir68k (-native -largedata -remotedata), qr68k, ql68k with q9_start.r and
#               qclib. The module header is checked (sync $4AFC, module size equal to the file
#               size).
#               Usage: tools/build_native.sh [output directory]   (default: build/native)
#               STACK_KB sets the stack size (default 64).
# Owner:        afoe / cla
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-01| 0.10| Initial version                                                          | cla
# 26-12-02| 0.11| Library path Q9-QCLIB/68k (moved from Q9-BACKEND-68K/q9-qclib)           | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail
REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ROOT="$(cd "$REPO/.." && pwd)"
: "${STACK_KB:=64}"
WORK="${1:-$REPO/build/native}"
QCPP="$ROOT/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
QCIR="$ROOT/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR="$ROOT/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QR="$ROOT/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL="$ROOT/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
LIB="$ROOT/Q9-QCLIB/68k/build"
die() { echo "ERROR: $*" >&2; exit 2; }
for t in "$QCPP" "$QCIR" "$QIR" "$QR" "$QL" "$LIB/qclib.l" "$LIB/q9_start.r"; do
	[ -e "$t" ] || die "missing: $t (build the tool chain first)"
done
mkdir -p "$WORK" || die "cannot create $WORK"
cd "$WORK" || die "cannot enter $WORK"
rm -f qrun qrun.i qrun.ir qrun.err qrun.s68 qrun.r q9_start.r qclib.l ql.log
echo "== 1/5 qcpp =="
"$QCPP" -DQRUN_NATIVE -I"$REPO/src" "$REPO/src/qrun_all.c" qrun.i || die "qcpp"
echo "== 2/5 qcir =="
"$QCIR" @qrun.i > qrun.ir 2> qrun.err
last="$(tail -1 qrun.ir)"
msgs="$(wc -l < qrun.err | tr -d ' ')"
echo "  $(wc -l < qrun.ir | tr -d ' ') IR lines, final word $last, $msgs messages"
[ "$last" = OK ] || { head -10 qrun.err; die "qcir rejects qrun_all.c"; }
[ "$msgs" = 0 ]  || { head -10 qrun.err; die "semantic messages"; }
echo "== 3/5 qir68k (-native -largedata -remotedata) =="
"$QIR" qrun.ir qrun.s68 -native -largedata -remotedata > /dev/null || die "qir68k"
echo "== 4/5 qr68k =="
"$QR" qrun.s68 qrun.r || die "qr68k"
echo "== 5/5 ql68k with qclib =="
cp "$LIB/q9_start.r" "$LIB/qclib.l" .
"$QL" -a q9_start.r qrun.r -l=qclib.l -M="${STACK_KB}K" -O=qrun > ql.log 2>&1
[ -f qrun ] || { head -10 ql.log; die "ql68k"; }
size="$(wc -c < qrun | tr -d ' ')"
hdr="$(od -A n -t x1 -N 8 qrun | tr -d ' \n')"
[ "${hdr:0:4}" = "4afc" ] || die "module header without sync 4AFC: $hdr"
msize=$((0x${hdr:8:8}))
[ "$msize" = "$size" ] || die "module size ($msize) does not match the file size ($size)"
echo "  module: $size bytes, header ok (sync 4AFC, size == file size)"
echo "done: $WORK/qrun"
