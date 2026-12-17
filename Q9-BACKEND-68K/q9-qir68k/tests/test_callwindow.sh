#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         test_callwindow.sh
#
# Description:  Reentrant argument placement: calls with stack arguments to external functions
#               (CALLEXT, 4-byte and 8-byte arguments) and an indirect call with a type signature
#               must not use the static buffer tc_extcall_tmp; it may only be defined (runtime
#               part). The behaviour itself is checked by test_regabi_interop.sh (QCC and
#               reference objects on the emulator). Needs the frontend (QCC_P, default
#               Q9-FRONTEND-C/q9-qcir/build/qcir); without it the test reports SKIP (77).
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-17| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
set -u
here=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
repo=$(CDPATH= cd -- "$here/../.." && pwd)
QCC_P=${QCC_P:-$repo/Q9-FRONTEND-C/q9-qcir/build/qcir}
QIR=$here/build/qir68k
for need in "$QCC_P" "$QIR"; do
	if [ ! -x "$need" ]; then echo "SKIP  callwindow: $need missing"; exit 77; fi
done
tmp=$(mktemp -d "${TMPDIR:-/tmp}/qir68k-callwindow.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
cat > "$tmp/cw.c" <<'C'
extern int ext4(int a, int b, int c, int d);
extern double extd(double x, int k, double y);
typedef double (*dfn_t)(double x, int k, double y);
int f(int i) { return ext4(i, 2, 3, 4) + ext4(1, i, 3, i); }
double g(double x) { return extd(x, 3, x); }
double h(dfn_t p, double x) { return p(x, 1, x); }
C
"$QCC_P" "@$tmp/cw.c" > "$tmp/cw.ir" || { echo "FAIL  callwindow: qcir"; exit 1; }
for rt in "" -runtime; do
	"$QIR" "$tmp/cw.ir" "$tmp/cw.s68" -native -part $rt > /dev/null 2>&1 || { echo "FAIL  callwindow: qir68k $rt"; exit 1; }
	if grep -v '^tc_extcall_tmp:' "$tmp/cw.s68" | grep -q 'tc_extcall_tmp'; then
		echo "FAIL  callwindow: tc_extcall_tmp used ($rt)"; grep -n 'tc_extcall_tmp' "$tmp/cw.s68" | head -3; exit 1
	fi
done
echo "ok    callwindow: stack arguments placed on the stack, no static buffer"
