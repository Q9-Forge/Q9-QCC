#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        fprun68k.sh
#
# Description: Does the FPU really compute on the target? -- cross-check of the FPU instruction
#              test of qr68k. That test shows that qr68k produces the same BYTES as the reference
#              assembler; whether these bytes DO the right thing on the target is a different
#              question: the 68030 has no FPU, and the target system traps the F-line
#              instructions in its FPU emulation module and computes them there. Only this run
#              closes the gap between "byte-identical" and "runs".
#              tests/target/fprun.c (checks, compiled with qcc --largedata) and
#              tests/target/fprun.a (the floating point part, assembled by qr68k -- that is the
#              case under test) are linked against qclib and run on the 68030 of the Q9-Flux
#              emulator on a copy of the system image; all six results must be right.
#              Exit code: 0 all six right, 1 wrong results or run error, 2 setup error,
#              77 skipped.
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-16| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
# 26-12-06| 0.21| QCC_LIBDIR = repository build (qcc linked the staged SDK library)        | ada
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
LIB="$PWD"
REPO="$(cd ../.. && pwd)"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
QCC="$REPO/Q9-QCC/build/qcc"
# qcc links the repository build of qclib, also when Q9SDK selects an installed SDK
export QCC_LIBDIR="$PWD/build"
QR68K="$REPO/Q9-BACKEND-68K/q9-qr68k/build/qr68k"
QL68K="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
for t in "$QCC" "$QR68K" "$QL68K"; do
	[ -x "$t" ] || { echo "ERROR: $t missing -- run 'make' there first"; exit 2; }
done
[ -f "$LIB/build/q9_start.r" ] && [ -f "$LIB/build/qclib.l" ] ||
	{ echo "ERROR: build/q9_start.r or build/qclib.l missing -- run 'make' first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-fprun68k.XXXXXX)"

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

echo "== 1/3 compile, assemble, link (own tool chain) =="
(cd "$REPO/Q9-QCC" && "$QCC" -c --largedata -o "$WORK/fprun_c.r" "$LIB/tests/target/fprun.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -c failed"; }
# The floating point part -- assembled by qr68k, that is the case under test here.
"$QR68K" "$LIB/tests/target/fprun.a" -o="$WORK/fprun_a.r" > "$WORK/qr68k_a.log" 2>&1 ||
	{ head -5 "$WORK/qr68k_a.log" | sed 's/^/    /'; die "qr68k (floating point part) failed"; }
"$QL68K" -a "$LIB/build/q9_start.r" "$WORK/fprun_c.r" "$WORK/fprun_a.r" \
	-l="$LIB/build/qclib.l" -M=8K "-O=$WORK/q9_fprun" > "$WORK/link.log" 2>&1
[ -f "$WORK/q9_fprun" ] || { head -10 "$WORK/link.log" | sed 's/^/    /'; die "ql68k failed"; }
echo "  ok ($(wc -c < "$WORK/q9_fprun" | tr -d ' ') bytes)"

echo "== 2/3 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_fprun" /CMDS/q9_fprun || die "ToolShed copy failed"
echo "  ok"

echo "== 3/3 run it in the emulator =="
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_fprun\r"
expect {
	-re {wrong[\r\n]}    { }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 300
[ -f "$WORK/run.log" ] || die "no emulator log"
grep -E '^(ok|WRONG) ' "$WORK/run.log" | sed 's/^/  /'
if grep -q 'fprun done: 0 of 6 wrong' "$WORK/run.log" && ! grep -q "TEST: " "$WORK/run.log"; then
	echo
	echo "THE FPU COMPUTES ON THE 68030 -- all six calculations are right"
	rm -rf "$WORK"
	exit 0
fi
echo
echo "TEST FAILED -- excerpt:"
tail -20 "$WORK/run.log" | sed 's/^/    /'
echo "  (log: $WORK/run.log)"
exit 1
