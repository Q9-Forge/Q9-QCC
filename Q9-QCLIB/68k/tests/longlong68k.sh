#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        longlong68k.sh
#
# Description: long long FROM C on a real 68030 -- the run through the whole chain.
#              tests/target/longlong68k.c is compiled with the own tool chain (qcc --largedata:
#              qcpp, qcir, qir68k, qr68k, ql68k) against qclib and run on the 68030 of the
#              Q9-Flux emulator on a copy of the system image; every case must be right.
#              Unlike double, long long has NO FPU dependency -- the arithmetic runs entirely in
#              plain move.l/add.l/sub.l chains (68000-capable) plus a shift-and-add
#              multiplication/division without MULU.L (68020+). Exactly THAT is checked here:
#              the VM (Python, arbitrary precision) and the plain assembler syntax check of the
#              compiler tests never execute QMUL/QDIV/QMOD on 32-bit registers -- only real
#              hardware or the emulator does.
#              History: on the first run of this test (26-09-23) a completely fresh 'make' of
#              q9-qclib produced a qclib.l that crashed even an empty main() (PMMU: unhandled
#              table A mode 0), independent of long long and of q9_start.r. The test therefore
#              once took the library from an override variable; that override is gone, the
#              test links build/qclib.l like all other target tests.
#              Exit code: 0 all cases right, 1 wrong results or run error, 2 setup error,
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
# 26-09-23| 0.10| Initial version                                                          | afoe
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
[ -f "$LIB/build/q9_start.r" ] && [ -f "$LIB/build/qclib.l" ] ||
	{ echo "ERROR: build/q9_start.r or build/qclib.l missing -- run 'make' first"; exit 2; }
q9_need_target
q9_need_rom

WORK="$(mktemp -d /tmp/qclib-longlong68k.XXXXXX)"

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
(cd "$REPO/Q9-QCC" && "$QCC" -S --largedata -o "$WORK/ll.s68" "$LIB/tests/target/longlong68k.c") \
	> "$WORK/build_s.log" 2>&1 ||
	{ grep -v peephole "$WORK/build_s.log" | head -5 | sed 's/^/    /'; die "qcc -S failed"; }
grep -qE 'QMUL|Q64|tc_mul_i64|tc_div_i64' "$WORK/ll.s68" ||
	echo "  warning: no 64-bit mul/div helper found in the assembler output -- check whether the program needs one"
(cd "$REPO/Q9-QCC" && "$QCC" --largedata -o "$WORK/q9_longlong" "$LIB/tests/target/longlong68k.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_longlong" | tr -d ' ') bytes)"

echo "== 2/3 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_longlong" /CMDS/q9_longlong || die "ToolShed copy failed"
echo "  ok"

echo "== 3/3 run it in the emulator =="
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_longlong\r"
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
if grep -q 'longlong68k done: 0 wrong' "$WORK/run.log" && ! grep -q "TEST: " "$WORK/run.log"; then
	echo
	echo "LONG LONG FROM C COMPUTES ON THE 68030 -- all cases are right"
	rm -rf "$WORK"
	exit 0
fi
echo
echo "TEST FAILED -- excerpt:"
tail -30 "$WORK/run.log" | sed 's/^/    /'
echo "  (log: $WORK/run.log)"
exit 1
