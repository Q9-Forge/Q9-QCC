#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:         test_regabi_interop.sh
#
# Description:  Compatibility proof of the 68k register convention (step 6 of
#               docs/PLAN_REGISTER_ABI.md) on the real target (68030 of the Q9-Flux emulator).
#               tests/regabi_interop_qcc.c is built with "qcc -c", tests/
#               regabi_interop_ref.c with the reference C compiler (tools/q9xcc, no stack check);
#               both objects are linked with ql68k against q9_start.r and the repository qclib
#               and run on a copy of the system image. The program calls in both directions:
#               1 to 6 int/long/pointer arguments, int and pointer results, variadic functions
#               (int, pointer and, QCC to reference, double values), double arguments and results
#               from QCC to reference code, callbacks with register keeping in the reference
#               caller, function pointers both ways, data of both halves through pointers and
#               the variadic sprintf of qclib called from reference code. Every case prints
#               "<id>:<value>", compared with the list below.
#               The same program is built twice, in the default data model and with
#               --largedata; both modules run in one emulator session.
#
#               Not covered, because the convention of QCC still differs (docs/ABI_68K.md,
#               section 11): double parameters and results of QCC functions called from
#               reference code (QCC passes a double internally as the address of a buffer),
#               double values in the "..." part of a variadic QCC function (va_arg expects that
#               address), structures by value and structure results, float, prototyped
#               char/short arguments on the stack (QCC passes a long, the value in the last
#               bytes of the slot; the reference reads the first byte/word of the slot), and
#               globals named in the other half: QCC
#               names a global tc_g_<name> and keeps initialized globals in the code area
#               (PC-relative), the reference uses <name> in the static storage (a6).
#
#               Usage: tests/test_regabi_interop.sh [-k]   (-k keeps the work directory)
#               Exit code: 0 all cases green, 1 a case red or missing, 2 setup error,
#               77 skipped (reference compiler, ToolShed, emulator or image not configured).
# Owner:        cla / afoe
# Version:      0.11
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-06| 0.10| Initial version (register convention step 6)                             | ada
# 26-12-06| 0.11| qcc without --regabi: the register convention is the only mode (step 8)  | cla
#---------+-----+--------------------------------------------------------------------------+------
set -uo pipefail

here=$(CDPATH= cd -- "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
REPO=$(CDPATH= cd -- "$here/../.." && pwd)
# shellcheck disable=SC1091
. "$REPO/tools/target_env.sh"
KEEP=0
[ "${1:-}" = "-k" ] && KEEP=1

QCC="$REPO/Q9-QCC/build/qcc"
QL68K="$REPO/Q9-BACKEND-68K/q9-ql68k/build/ql68k"
LIBDIR="$REPO/Q9-QCLIB/68k/build"
for need in "$QCC" "$QL68K" "$LIBDIR/qclib.l" "$LIBDIR/q9_start.r"; do
	[ -f "$need" ] || { echo "ERROR: $need missing -- build Q9-QCC, q9-ql68k and Q9-QCLIB/68k first"; exit 2; }
done

# Reference compiler: tools/q9xcc reads EXT_CC from the environment or the local settings file.
local_env=${Q9_LOCAL_ENV:-$HOME/.config/q9/env.sh}
# shellcheck disable=SC1090
[ -z "${EXT_CC:-}" ] && [ -f "$local_env" ] && . "$local_env"
[ -n "${EXT_CC:-}" ] && [ -f "$EXT_CC" ] || q9_skip "reference compiler not configured (EXT_CC)"
q9_need_target
q9_need_rom

# Expected values (id -> value), in the order of the program.
EXPECT_IDS=(1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17
	21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40 41 42)
EXPECT_VALS=(1 21 321 4321 54321 654321 100022 27 7 123456 547 1074003968 -1717986918 625 11 625 22
	1 21 321 4321 54321 654321 27 12345 347003 -28187 12 498 6 42 73 42042 100 1234 1251 117
	255-ok-ff-z 11)
EXPECT_WHAT=(
	"QCC -> ref: 1 int argument (d0)"
	"QCC -> ref: 2 int arguments (d0, d1)"
	"QCC -> ref: 3 int arguments (d0, d1, stack)"
	"QCC -> ref: 4 int arguments"
	"QCC -> ref: 5 int arguments"
	"QCC -> ref: 6 int arguments"
	"QCC -> ref: 3 long arguments"
	"QCC -> ref: 6 pointer/int arguments, pointer result"
	"QCC -> ref: variadic, 1 named + 1 value"
	"QCC -> ref: variadic, 1 named + 6 values"
	"QCC -> ref: variadic int/string/pointer values"
	"QCC -> ref: double argument in d0:d1 (high half)"
	"QCC -> ref: double argument in d0:d1 (low half)"
	"QCC -> ref: int, double (stack), int; double result"
	"QCC -> ref: the int arguments around the double"
	"QCC -> ref: double, int, double with arithmetic"
	"QCC -> ref: variadic double/int values"
	"ref -> QCC: 1 int argument"
	"ref -> QCC: 2 int arguments"
	"ref -> QCC: 3 int arguments"
	"ref -> QCC: 4 int arguments"
	"ref -> QCC: 5 int arguments"
	"ref -> QCC: 6 int arguments"
	"ref -> QCC: 6 pointer/int arguments, pointer result"
	"ref -> QCC: variadic, 1 named + 5 int values"
	"ref -> QCC: variadic int/string/pointer values"
	"ref -> QCC callback: registers kept across 12 calls"
	"ref -> QCC callback: number of calls"
	"QCC function pointer called by ref"
	"ref function pointer (static function) called by QCC"
	"ref function pointer (public function) called by QCC"
	"QCC takes the address of a ref function, ref calls it"
	"ref calls a stored QCC pointer and its own pointer to QCC"
	"QCC calls a QCC pointer taken in ref"
	"ref reads a QCC global through a pointer"
	"ref writes a QCC global through a pointer"
	"QCC reads/writes a ref global through a pointer"
	"ref calls sprintf of qclib (variadic): text"
	"ref calls sprintf of qclib (variadic): result"
)
MODES=(default largedata)

WORK="$(mktemp -d "${TMPDIR:-/tmp}/qir68k-interop.XXXXXX")"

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

echo "== 1/5 reference half (tools/q9xcc, 68030, no stack check) =="
cp "$here/tests/regabi_interop_ref.c" "$here/tests/regabi_interop_qcc.c" "$WORK/" || die "copy failed"
# stdin from /dev/null: the compiler waits for input otherwise when started through Wine.
(cd "$WORK" && "$REPO/tools/q9xcc" -e=as -r -tp=68030 regabi_interop_ref.c < /dev/null) \
	> "$WORK/ref.log" 2>&1
[ -f "$WORK/regabi_interop_ref.r" ] || { sed 's/^/    /' "$WORK/ref.log" | head -10; die "reference compile failed"; }
mv "$WORK/regabi_interop_ref.r" "$WORK/ref_part.r"
echo "  ok ($(wc -c < "$WORK/ref_part.r" | tr -d ' ') bytes object)"

echo "== 2/5 QCC half (qcc -c) and link (ql68k, qclib) =="
for mode in "${MODES[@]}"; do
	extra=()
	[ "$mode" = largedata ] && extra=(--largedata)
	# qcc reads config/qcc.conf relative to its working directory.
	(cd "$REPO/Q9-QCC" && QCC_LIBDIR="$LIBDIR" "$QCC" ${extra[@]+"${extra[@]}"} -c \
		-o "$WORK/qcc_part_$mode.r" "$WORK/regabi_interop_qcc.c") > "$WORK/qcc_$mode.log" 2>&1 ||
		{ grep -v peephole "$WORK/qcc_$mode.log" | head -5 | sed 's/^/    /'; die "QCC half does not compile ($mode)"; }
	"$QL68K" "$LIBDIR/q9_start.r" "$WORK/qcc_part_$mode.r" "$WORK/ref_part.r" -l="$LIBDIR/qclib.l" \
		-a -M=16 -O="$WORK/q9_interop_$mode" > "$WORK/link_$mode.log" 2>&1 ||
		{ sed 's/^/    /' "$WORK/link_$mode.log" | head -5; die "link failed ($mode)"; }
	echo "  ok $mode ($(wc -c < "$WORK/q9_interop_$mode" | tr -d ' ') bytes module)"
done

echo "== 3/5 put the modules into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
for mode in "${MODES[@]}"; do
	q9_image_put "$WORK/img.hda" "$WORK/q9_interop_$mode" "/CMDS/q9_interop_$mode" || die "ToolShed copy failed"
done
echo "  ok"

echo "== 4/5 run them in the emulator =="
# Wait for the program's own end marker, not for the prompt; a marker line separates the modes.
: > "$WORK/body.exp"
for mode in "${MODES[@]}"; do
	cat >> "$WORK/body.exp" <<EOF
send -s "echo MODE $mode\r"
expect -re {MODE $mode\r?\n}
send -s "/dd/CMDS/q9_interop_$mode\r"
expect {
	-re {interop done}   { }
	-re {Stack Overflow} { send_log "\nTEST: STACK OVERFLOW\n" }
	-re {PMMU}           { send_log "\nTEST: PMMU\n" }
	-re {Error #}        { send_log "\nTEST: ERROR\n" }
	eof                  { send_log "\nTEST: EMULATOR GONE\n"; exit 1 }
	timeout              { send_log "\nTEST: TIMEOUT\n"; exit 1 }
}
expect -re \$prompt
EOF
done
q9_target_run "$WORK/img.hda" "$WORK/run.log" "$WORK/body.exp"
[ -f "$WORK/run.log" ] || die "no emulator log -- did the emulator run?"
echo "  ok"

echo "== 5/5 check the output =="
fail=0
tr -d '\r' < "$WORK/run.log" > "$WORK/run.txt"
for mode in "${MODES[@]}"; do
	echo "-- $mode"
	# Lines of this mode: from its marker to the next marker (or the end).
	awk -v m="MODE $mode" '$0 == m { on = 1; next } /^MODE / { on = 0 } on' "$WORK/run.txt" |
		grep -E '^[0-9]+:' > "$WORK/got_$mode.txt" || true
	grep -q "^interop done" <(awk -v m="MODE $mode" '$0 == m { on = 1; next } /^MODE / { on = 0 } on' "$WORK/run.txt") ||
		{ echo "  program of mode $mode did not reach its end marker"; fail=1; }
	for i in "${!EXPECT_IDS[@]}"; do
		id="${EXPECT_IDS[$i]}"; want="${EXPECT_VALS[$i]}"; what="${EXPECT_WHAT[$i]}"
		got="$(grep -m1 "^$id:" "$WORK/got_$mode.txt" | cut -d: -f2-)"
		if [ -z "$got" ]; then
			printf '  MISSING %-2s %-58s (expected %s)\n' "$id" "$what" "$want"; fail=1
		elif [ "$got" != "$want" ]; then
			printf '  FAIL    %-2s %-58s expected %s, got %s\n' "$id" "$what" "$want" "$got"; fail=1
		else
			printf '  ok      %-2s %-58s = %s\n' "$id" "$what" "$got"
		fi
	done
done
grep -h '^TEST:' "$WORK/run.txt" | sed 's/^/  /'
grep -q '^TEST:' "$WORK/run.txt" && fail=1

echo
if [ $fail -eq 0 ]; then
	echo "ALL ${#EXPECT_IDS[@]} CASES GREEN IN ${#MODES[@]} MODES"
	if [ $KEEP -eq 1 ]; then echo "work directory: $WORK"; else rm -rf "$WORK"; fi
	exit 0
fi
echo "TEST RED (work directory: $WORK)"
exit 1
