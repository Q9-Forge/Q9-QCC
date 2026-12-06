#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        clibgaps68k.sh
#
# Description: Target test of assert (with and without NDEBUG), _os_getime, _os_ticks,
#              _os_setcrc, _os_gs_fdaddr and sethostname: tests/target/clibgaps.c is built with
#              the own tool chain against qclib and runs on the 68030 of the Q9-Flux emulator on
#              a copy of the system image. Every case checks its own expected value (time() for
#              _os_getime, the unchanged check sum for _os_setcrc, gethostname for sethostname);
#              a second run with -a must end with the message of a failing assert.
#              Exit code: 0 all cases passed, 1 a case failed or run error, 2 setup error,
#              77 skipped.
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-06| 0.10| Initial version                                                          | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
LIB="$PWD"
REPO="$(cd ../.. && pwd)"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
QCPP="$REPO/Q9-FRONTEND-C/q9-qcpp/build/qcpp"
QCIR="$REPO/Q9-FRONTEND-C/q9-qcir/build/qcir"
QIR68K="$REPO/Q9-BACKEND-68K/q9-qir68k/build/qir68k"
QR68K="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL68K="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
for t in "$QCPP" "$QCIR" "$QIR68K" "$QR68K" "$QL68K"; do
	[ -x "$t" ] || { echo "ERROR: $t missing -- run 'make' there first"; exit 2; }
done
[ -f "$LIB/build/q9_start.r" ] && [ -f "$LIB/build/qclib.l" ] ||
	{ echo "ERROR: build/q9_start.r or build/qclib.l missing -- run 'make' first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-clibgaps68k.XXXXXX)"
SRC="tests/target/clibgaps.c"           # path as it appears in the assert message

#-------------------------------------------------------------------------------------------------
# Function:    die
# Description: Report a setup error and leave with exit code 2 (the work directory is kept).
# Parameter:   text                                  message
# Return:      does not return
#-------------------------------------------------------------------------------------------------
die() {
	echo "ERROR: $* (work directory: $WORK)" >&2
	exit 2
}

echo "== 1/3 build against qclib (own tool chain) =="
"$QCPP" -I"$REPO/Q9-DEFS/include" "$SRC" "$WORK/t.i" > "$WORK/qcpp.log" 2>&1 ||
	{ head -5 "$WORK/qcpp.log" | sed 's/^/    /'; die "qcpp failed"; }
"$QCIR" "@$WORK/t.i" > "$WORK/t.ir" 2> "$WORK/qcir.err"
[ "$(tail -1 "$WORK/t.ir")" = OK ] || { head -5 "$WORK/qcir.err" | sed 's/^/    /'; die "qcir failed"; }
"$QIR68K" "$WORK/t.ir" "$WORK/t.s68" -native > "$WORK/qir68k.log" 2>&1 ||
	{ head -5 "$WORK/qir68k.log" | sed 's/^/    /'; die "qir68k failed"; }
"$QR68K" "$WORK/t.s68" "-o=$WORK/t.r" > "$WORK/qr68k.log" 2>&1 ||
	{ head -5 "$WORK/qr68k.log" | sed 's/^/    /'; die "qr68k failed"; }
"$QL68K" -a "$LIB/build/q9_start.r" "$WORK/t.r" -l="$LIB/build/qclib.l" \
	-M=64K "-O=$WORK/q9_clibgaps" > "$WORK/link.log" 2>&1
[ -f "$WORK/q9_clibgaps" ] || { head -6 "$WORK/link.log" | sed 's/^/    /'; die "ql68k failed"; }
echo "  ok ($(wc -c < "$WORK/q9_clibgaps" | tr -d ' ') bytes)"

echo "== 2/3 run it in the emulator =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_clibgaps" /CMDS/q9_clibgaps || die "ToolShed copy failed"
# Wait for the program's own last lines, not for the prompt (still in the buffer after the login).
cat > "$WORK/body.exp" <<'EXP'
send -s "/dd/CMDS/q9_clibgaps\r"
expect {
	-re {done [0-9]+}         { }
	-re {Stack Overflow}      { send_log "\nTEST: STACK OVERFLOW\n" }
	eof                       { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout                   { send_log "\nTEST: TIMEOUT\n" }
}
expect -re $prompt
send -s "/dd/CMDS/q9_clibgaps -a\r"
expect {
	-re {Assertion failed[^\r\n]*line [0-9]+} { }
	-re {not reached}         { send_log "\nTEST: ASSERT DID NOT STOP\n" }
	eof                       { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout                   { send_log "\nTEST: TIMEOUT\n" }
}
expect -re $prompt
EXP
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp"
[ -f "$WORK/run.log" ] || die "no emulator log"
tr -d '\r' < "$WORK/run.log" > "$WORK/run.txt"
if grep -q "TEST: " "$WORK/run.txt"; then
	echo "  run did not end normally:"
	grep "TEST: " "$WORK/run.txt" | sed 's/^/    /'
	tail -12 "$WORK/run.txt" | sed 's/^/    /'
	echo "  (log: $WORK/run.log)"
	exit 1
fi
echo "  ok"

echo "== 3/3 check =="
grep -E '^(CASE|getime|ticks|setcrc|fdaddr|old|after|too|restored|done|Assertion) ' "$WORK/run.txt" |
	sed 's/^/    /'
line="$(grep -n 'assert(argc < 0);' "$SRC" | cut -d: -f1)"
fail=0
grep -q '^done 0$' "$WORK/run.txt" || { echo "  a case failed"; fail=1; }
grep -q ': fail' "$WORK/run.txt" && fail=1
grep -qF "Assertion failed: argc < 0, file $SRC, line $line" "$WORK/run.txt" ||
	{ echo "  assert message missing or wrong (expected line $line)"; fail=1; }
if [ "$fail" -eq 0 ]; then
	echo "  *** all cases passed ***"
	rm -rf "$WORK"
	exit 0
fi
echo "  (log: $WORK/run.log)"
exit 1
