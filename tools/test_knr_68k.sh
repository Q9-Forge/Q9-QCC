#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        test_knr_68k.sh
#
# Description: K&R function definitions on the REAL 68k target (68030 of the Q9-Flux emulator).
#              tools/test_knr_68k.c is built with the own tool chain (qcc, linked against qclib),
#              run on a copy of the system image, and every case is compared with the expected
#              value below.
#              Why in addition to Q9-PARSEC/runtests.sh: a K&R parameter gets its type in
#              tc_krend AFTERWARDS from the declaration behind the parenthesis. A wrong WIDTH or
#              byte order is invisible to the host VM -- it models typed cells instead of bytes.
#              The big-endian 68030 sees it at once.
#              Usage: tools/test_knr_68k.sh [-k]   (-k keeps the work directory)
#              Exit code: 0 all cases green, 1 a case red or missing, 2 setup error, 77 skipped.
# Owner:       afoe / cla
# Version:     0.20
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-17| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$PWD"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
KEEP=0
[ "${1:-}" = "-k" ] && KEEP=1
QCC="$REPO/Q9-QCC/build/qcc"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
q9_need_target
q9_need_rom

# id -> expected value. Order = order in the test program.
EXPECT_IDS=(1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20)
EXPECT_VALS=(7 42 23 567 0 0 5 121 7 34 6 6 42 120 16 33 50 10 123 -7)
EXPECT_WHAT=(
	"basic form: int a; int b;"
	"several declarators in one line"
	"declarations SWAPPED (parenthesis decides)"
	"mixed widths char/short/int, swapped"
	"narrow types negative: same as ANSI (difference)"
	"unsigned char: same as ANSI (difference)"
	"char* as K&R parameter"
	"char b[] is a pointer"
	"struct* as K&R parameter"
	"whole struct by value as K&R parameter"
	"double as K&R parameter"
	"same double through ANSI (must be equal)"
	"name without declaration is implicitly int"
	"recursion through a K&R function"
	"K&R calls ANSI"
	"void return as K&R"
	"unsigned int as K&R parameter"
	"K&R call as argument of a K&R function"
	"three parameters, order from the parenthesis"
	"negative int parameter"
)

WORK="$(mktemp -d /tmp/qcc-knr68k.XXXXXX)"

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

echo "== 1/4 build the module (own tool chain, qclib) =="
(cd "$REPO/Q9-QCC" && "$QCC" --stack 64K -o "$WORK/q9_knrtest" "$REPO/tools/test_knr_68k.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "the test program does not compile -- that is a finding in itself"; }
echo "  ok ($(wc -c < "$WORK/q9_knrtest" | tr -d ' ') bytes module)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_knrtest" /CMDS/q9_knrtest || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker, not for the prompt (see tests/hello68k.sh of qclib).
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_knrtest\r"
expect {
	-re {knr done}       { }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
EOF
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp"
[ -f "$WORK/run.log" ] || die "no emulator log -- did the emulator run?"
echo "  ok"

echo "== 4/4 check the output =="
# Only the "<id>:<value>" pairs, robust against CR and boot noise.
tr -d '\r' < "$WORK/run.log" | grep -oE '^[0-9]+:-?[0-9]+$' > "$WORK/got.txt" || true
crash=""
grep -q 'TEST: PMMU'           "$WORK/run.log" && crash="PMMU fault"
grep -q 'TEST: STACK OVERFLOW' "$WORK/run.log" && crash="stack overflow"
grep -q 'TEST: EMULATOR GONE'  "$WORK/run.log" && crash="emulator gone"

fail=0
last_seen=0
for i in "${!EXPECT_IDS[@]}"; do
	id="${EXPECT_IDS[$i]}"; want="${EXPECT_VALS[$i]}"; what="${EXPECT_WHAT[$i]}"
	got="$(grep -m1 "^$id:" "$WORK/got.txt" | cut -d: -f2)"
	if [ -z "$got" ]; then
		printf '  MISSING %-2s %-48s (expected %s)\n' "$id" "$what" "$want"; fail=1
	elif [ "$got" != "$want" ]; then
		printf '  FAIL    %-2s %-48s expected %s, got %s\n' "$id" "$what" "$want" "$got"; fail=1
		last_seen=$id
	else
		printf '  ok      %-2s %-48s = %s\n' "$id" "$what" "$got"; last_seen=$id
	fi
done

echo
if [ -n "$crash" ]; then
	echo "CRASH ($crash) -- last complete case: $last_seen,"
	echo "so the crash is in the case after it (see the list above)."
	fail=1
fi
if [ $fail -eq 0 ]; then
	echo "ALL ${#EXPECT_IDS[@]} CASES GREEN"
	if [ $KEEP -eq 1 ]; then echo "work directory: $WORK"; else rm -rf "$WORK"; fi
	exit 0
fi
echo "TEST RED (work directory: $WORK)"
exit 1
