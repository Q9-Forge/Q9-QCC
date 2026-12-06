#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        double68k.sh
#
# Description: double from C on a real 68030 -- the run through the whole chain. The probe
#              tests/target/double68k.c is compiled with the own tool chain (qcc --largedata:
#              qcpp, qcir, qir68k -largedata -remotedata, qr68k, ql68k) and run on the 68030 of
#              the Q9-Flux emulator on a copy of the system image. The arithmetic is done by the
#              target system's F-line trap: the 68030 has no FPU. Between "the assembler knows
#              the instructions" (tests/fpu.a in q9-qr68k) and "a C program with double computes
#              correctly" lies exactly this run.
#              Exit code: 0 all 85 cases right, 1 cases wrong or missing, 2 setup error,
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
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
q9_need_target
q9_need_rom

CASES=85
WORK="$(mktemp -d /tmp/qclib-double68k.XXXXXX)"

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

# qcc gets a private intermediate directory: its default build/qcc-tmp is shared, and parallel
# test runs would overwrite each other's files there.
echo "== 1/4 compile, assemble, link (own tool chain) =="
SRC="$LIB/tests/target/double68k.c"
(cd "$REPO/Q9-QCC" && "$QCC" --tmpdir "$WORK/qcc" -S --largedata -o "$WORK/d.s68" "$SRC") > "$WORK/asm.log" 2>&1 ||
	{ grep -v peephole "$WORK/asm.log" | head -5 | sed 's/^/    /'; die "qcc -S failed"; }
grep -q 'fmove' "$WORK/d.s68" || die "not a single FPU instruction in the assembler output"
(cd "$REPO/Q9-QCC" && "$QCC" --tmpdir "$WORK/qcc" --largedata -o "$WORK/q9_double" "$SRC") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_double" | tr -d ' ') bytes, $(grep -c 'f[a-z]*\.[xdl]' "$WORK/d.s68") FPU instructions)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_double" /CMDS/q9_double || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker ("... wrong"), not for the prompt.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_double\r"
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
echo "  ok"

echo "== 4/4 check the output =="
tr -d '\r' < "$WORK/run.log" > "$WORK/out.txt"
grep -E '^(ok|WRONG) ' "$WORK/out.txt" | sed 's/^/  /'
ok=$(grep -c '^ok ' "$WORK/out.txt")
echo
echo "  $ok of $CASES cases correct"
if [ "$ok" -eq "$CASES" ] && grep -qxF "double68k done: 0 of $CASES wrong" "$WORK/out.txt" &&
	! grep -q "TEST: " "$WORK/out.txt"; then
	echo "double from C computes correctly on the 68030 -- all $CASES cases right"
	rm -rf "$WORK"
	exit 0
fi
grep "TEST: " "$WORK/out.txt" | sed 's/^/  aborted in the emulator: /'
echo "  FAILED -- excerpt:"
tail -20 "$WORK/out.txt" | sed 's/^/    /'
echo "  (log: $WORK/run.log)"
exit 1
