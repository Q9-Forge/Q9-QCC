#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        test_float_68k.sh
#
# Description: float regression test on the REAL 68k target (68030 of the Q9-Flux emulator).
#              float is a 4-byte IEEE single, computed as double (see test_float_68k.c).
# Owner:       afoe / cla
# Version:     0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-05| 0.10| Initial version, derived from test_short_68k.sh                          | cla
# 26-12-06| 0.11| Cases 21-26 from the review of Q9-QCC #67                                | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
REPO="$PWD"
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
KEEP=0
[ "${1:-}" = "-k" ] && KEEP=1
QCC="$REPO/Q9-QCC/build/qcc"
# The sscanf cases need the qclib of this repository, not an installed SDK library.
export QCC_LIBDIR="${QCC_LIBDIR:-$REPO/Q9-QCLIB/68k/build}"
[ -x "$QCC" ] || { echo "ERROR: $QCC missing -- run 'make' in Q9-QCC first"; exit 2; }
q9_need_target
q9_need_rom

# id -> expected value. Order = order in the test program.
EXPECT_IDS=(1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26)
EXPECT_VALS=(4 12 16 275 14 100000001 30 50 15 225 -250 7 15 100000001 -325 70 75 333333343 2134 250 25035 351 11 250 175 -131072)
EXPECT_WHAT=(
	"sizeof(float)"
	"sizeof(struct P) (float x; float y; int k;)"
	"sizeof(float[4])"
	"local float"
	"double -> float store rounds (error of 0.1f, x 1e10)"
	"explicit cast (float)0.1 (x 1e9)"
	"float array, stride 4"
	"float written/read through a pointer"
	"neighbour element untouched"
	"struct field x through a pointer"
	"struct field y (offset 4)"
	"struct field k (offset 8)"
	"initialized global float"
	"initialized global float array, element 0"
	"initialized global float array, element 2"
	"float parameter and return"
	"float and double parameters"
	"1.0f / 3 stored as float (x 1e9)"
	"sscanf %f: 2 conversions, 1.25, neighbour 9 untouched"
	"sscanf %lf: 2.5"
	"float ++/--: x 2.5, postfix result 3.5"
	"global float ++/--, neighbour global untouched"
	"subnormal global float initializers (1e-40, smallest)"
	"float argument for a double parameter"
	"float as a variadic argument (promoted to double)"
	"64-bit global initializers (2^32, -(2^32+1))"
)

WORK="$(mktemp -d /tmp/qcc-float68k.XXXXXX)"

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
(cd "$REPO/Q9-QCC" && "$QCC" --stack 64K -o "$WORK/q9_floattest" "$REPO/tools/test_float_68k.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "the test program does not compile -- that is a finding in itself"; }
echo "  ok ($(wc -c < "$WORK/q9_floattest" | tr -d ' ') bytes module)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_floattest" /CMDS/q9_floattest || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker, not for the prompt (see tests/hello68k.sh of qclib).
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_floattest\r"
expect {
	-re {float done}       { }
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
		printf '  MISSING %-2s %-52s (expected %s)\n' "$id" "$what" "$want"; fail=1
	elif [ "$got" != "$want" ]; then
		printf '  FAIL    %-2s %-52s expected %s, got %s\n' "$id" "$what" "$want" "$got"; fail=1
		last_seen=$id
	else
		printf '  ok      %-2s %-52s = %s\n' "$id" "$what" "$got"; last_seen=$id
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
