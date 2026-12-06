#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        test_short_68k.sh
#
# Description: short regression test on the REAL 68k target (68030 of the Q9-Flux emulator).
#              tools/test_short_68k.c is built with the own tool chain (qcc, linked against qclib),
#              run on a copy of the system image, and every case is compared with the expected
#              value below.
#              Why not only in Q9-PARSEC/runtests.sh against qccvm.py: cases 8-11 (struct N:
#              "short a; short b; int c;") can NOT be checked by the host oracle --
#              pointer_index() computes offset // type_size(tag), and the 2-byte field b (byte
#              offset 2) and the 4-byte field c (byte offset 4) land on the same Python list
#              slot there (2/2=1, 4/4=1). On the real 68k (byte memory) the same IR is correct --
#              exactly that is what this run checks.
#              Usage: tools/test_short_68k.sh [-k]   (-k keeps the work directory)
#              Exit code: 0 all cases green, 1 a case red or missing, 2 setup error, 77 skipped.
# Owner:       afoe / cla
# Version:     0.22
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-10| 0.10| Initial version                                                          | afoe
# 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
# 26-12-05| 0.21| short is signed (KNOWN_BUGS 15): -1, -3 and -31072 instead of 65535,     | cla
#         |     | 65533 and 34464                                                          |
# 26-12-06| 0.22| Cases 16-20 from the review of Q9-QCC #67 (tags H and C in arrays)       | cla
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
EXPECT_VALS=(2 -1 301 10 7 200 8 11 22 99999 8 -3 -31072 40000 -31072 65535 -3 -2 -5 44)
EXPECT_WHAT=(
	"sizeof(short)"
	"local short, negative (-1; was 65535 before KNOWN_BUGS 15)"
	"global short, arithmetic"
	"short array, stride 2"
	"short written/read through a pointer"
	"struct M (int c; short a; short b;): field b"
	"sizeof(struct M)"
	"struct N (short a; short b; int c;): field a"
	"struct N: field b (checkable ONLY on the real 68k)"
	"struct N: field c (checkable ONLY on the real 68k)"
	"sizeof(struct N)"
	"short as parameter by value (-3)"
	"short return, NARROWH (100000 -> -31072)"
	"unsigned short"
	"explicit cast (short)100000 -> -31072, own emission site"
	"unsigned short array (tag H)"
	"signed char array (tag C)"
	"value of a signed char element assignment"
	"value of a short element assignment"
	"value of an unsigned char element assignment (300 -> 44)"
)

WORK="$(mktemp -d /tmp/qcc-short68k.XXXXXX)"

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
(cd "$REPO/Q9-QCC" && "$QCC" --stack 64K -o "$WORK/q9_shorttest" "$REPO/tools/test_short_68k.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "the test program does not compile -- that is a finding in itself"; }
echo "  ok ($(wc -c < "$WORK/q9_shorttest" | tr -d ' ') bytes module)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_shorttest" /CMDS/q9_shorttest || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker, not for the prompt (see tests/hello68k.sh of qclib).
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_shorttest\r"
expect {
	-re {short done}       { }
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
