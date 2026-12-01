#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        mem68k.sh
#
# Description: MEASUREMENT, no pass/fail comparison: runs tests/target/memprobe.c (built with the
#              own tool chain against qclib, 64K stack) on the 68030 of the Q9-Flux emulator on a
#              copy of the system image and prints how much memory the machine gives: largest
#              free block before/after, the action log ladder of the parser, and how far the
#              ladder goes beyond. "mfree" runs first as a second, independent measure (the free
#              system memory as the target system itself sees it).
#              Exit code: 0 measurement printed (also when the run ended early; the log is kept
#              then), 2 setup error, 77 skipped.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-07| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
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

WORK="$(mktemp -d /tmp/qclib-mem68k.XXXXXX)"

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

#-------------------------------------------------------------------------------------------------
# Function:    build_obj
# Description: Compile a C source into a relocatable object with the single tools of the own
#              chain, large data model WITHOUT -remotedata (qcc --largedata would add it).
# Parameter:   src                                   C source
#              obj                                   object file to write
# Return:      0 on success, 1 otherwise (first error lines are printed)
#-------------------------------------------------------------------------------------------------
build_obj() {
	"$QCPP" -I"$REPO/Q9-FRONTEND-C/q9-qcpp/include" "$1" "$WORK/t.i" > "$WORK/qcpp.log" 2>&1 ||
		{ head -5 "$WORK/qcpp.log" | sed 's/^/    /'; return 1; }
	"$QCIR" "@$WORK/t.i" > "$WORK/t.ir" 2> "$WORK/qcir.err"
	[ "$(tail -1 "$WORK/t.ir")" = OK ] || { head -5 "$WORK/qcir.err" | sed 's/^/    /'; return 1; }
	"$QIR68K" "$WORK/t.ir" "$WORK/t.s68" -native -largedata > "$WORK/qir68k.log" 2>&1 ||
		{ head -5 "$WORK/qir68k.log" | sed 's/^/    /'; return 1; }
	"$QR68K" "$WORK/t.s68" "-o=$2" > "$WORK/qr68k.log" 2>&1 ||
		{ head -5 "$WORK/qr68k.log" | sed 's/^/    /'; return 1; }
}

echo "== 1/3 build the probe and link it =="
build_obj "$LIB/tests/target/memprobe.c" "$WORK/mp.r" || die "compiling memprobe.c failed"
"$QL68K" -a "$LIB/build/q9_start.r" "$WORK/mp.r" -l="$LIB/build/qclib.l" \
	-M=64K "-O=$WORK/q9_memprobe" > "$WORK/link.log" 2>&1
[ -f "$WORK/q9_memprobe" ] || { head -6 "$WORK/link.log" | sed 's/^/    /'; die "ql68k failed"; }
echo "  ok ($(wc -c < "$WORK/q9_memprobe" | tr -d ' ') bytes)"

echo "== 2/3 put it into a copy of the system image and run it =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_memprobe" /CMDS/q9_memprobe || die "ToolShed copy failed"
cat > "$WORK/body.exp" <<'EOF2'
send -s "mfree\r"
expect -re $prompt
send -s "/dd/CMDS/q9_memprobe\r"
expect {
	-re {probe finished}    { }
	-re {log [0-9]+: FAIL}  { send_log "\nTEST: LOG LADDER BROKE\n" }
	-re {Stack Overflow}    { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}              { send_log "\nTEST: PMMU\n" }
	timeout                 { send_log "\nTEST: TIMEOUT\n" }
}
expect -re $prompt
EOF2
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 600
[ -f "$WORK/run.log" ] || die "no emulator log"

echo "== 3/3 measured values =="
tr -d '\r' < "$WORK/run.log" |
	grep -E "largest|input buffer|log |beyond|used:|probe finished|TEST:|free RAM|MByte RAM" |
	sed 's/^/  /'
echo
if tr -d '\r' < "$WORK/run.log" | grep -q '^probe finished'; then
	rm -rf "$WORK"
else
	echo "(run ended early, log: $WORK/run.log)"
fi
exit 0
