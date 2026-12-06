#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        dec2ieee68k.sh
#
# Description: Decimal -> IEEE-754 on a real 68030. Why this MUST run on the target: the
#              converter computes the bit patterns with integers, in limbs of 16 bits whose
#              products just fit into 32 bits. On the host "long" has 64 bits -- an overflow
#              does not show there at all. Only the 68030 with its 32 bits shows whether the
#              arithmetic holds. The program (tools/dec2ieee.c + tools/dec2ieee_test.c) is
#              compiled with QCC itself (qcc --largedata --stack 32K), because that is where the
#              converter is meant to live later, and run in the Q9-Flux emulator on a copy of
#              the system image. All 25 bit patterns must be right.
#              Exit code: 0 all 25 right, 1 patterns wrong or missing, 2 setup error, 77 skipped.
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
REPO="$(cd ../.. && pwd)"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
QCC="$REPO/Q9-QCC/build/qcc"
# qcc links the repository build of qclib, also when Q9SDK selects an installed SDK
export QCC_LIBDIR="$PWD/build"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
[ -f "$REPO/tools/dec2ieee.c" ] && [ -f "$REPO/tools/dec2ieee_test.c" ] ||
	{ echo "ERROR: tools/dec2ieee.c or tools/dec2ieee_test.c missing"; exit 2; }
q9_need_target
q9_need_rom

CASES=25
WORK="$(mktemp -d /tmp/qclib-dec2ieee68k.XXXXXX)"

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

cat "$REPO/tools/dec2ieee.c" "$REPO/tools/dec2ieee_test.c" > "$WORK/d2i.c"

# qcc gets a private intermediate directory: its default build/qcc-tmp is shared, and parallel
# test runs would overwrite each other's files there.
echo "== 1/4 compile and link (own tool chain) =="
(cd "$REPO/Q9-QCC" && "$QCC" --tmpdir "$WORK/qcc" --largedata --stack 32K -o "$WORK/q9_d2i" "$WORK/d2i.c") > "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "qcc -o failed"; }
echo "  ok ($(wc -c < "$WORK/q9_d2i" | tr -d ' ') bytes)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_d2i" /CMDS/q9_d2i || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker ("dec2ieee done: <n> of 25 wrong"), not for the prompt.
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_d2i\r"
expect {
	-re {wrong[\r\n]}    { }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp" 600
[ -f "$WORK/run.log" ] || die "no emulator log"
echo "  ok"

echo "== 4/4 check the output =="
tr -d '\r' < "$WORK/run.log" > "$WORK/out.txt"
ok=$(grep -c '^ok ' "$WORK/out.txt")
echo "  reported right: $ok of $CASES"
# every other line of the program output is a failure report
sed -n '/q9_d2i$/,/ wrong$/p' "$WORK/out.txt" | sed '1d;$d' | grep -v '^ok ' | grep -v '^$' |
	head -10 | sed 's/^/    /'
if [ "$ok" -eq "$CASES" ] && grep -qxF "dec2ieee done: 0 of $CASES wrong" "$WORK/out.txt" &&
	! grep -q "TEST: " "$WORK/out.txt"; then
	echo
	echo "decimal -> IEEE-754 runs on the 68030 -- all $CASES bit patterns right"
	rm -rf "$WORK"
	exit 0
fi
grep "TEST: " "$WORK/out.txt" | sed 's/^/  aborted in the emulator: /'
echo
echo "  FAILED -- excerpt:"
tail -25 "$WORK/out.txt" | sed 's/^/    /'
echo "  (log: $WORK/run.log)"
exit 1
