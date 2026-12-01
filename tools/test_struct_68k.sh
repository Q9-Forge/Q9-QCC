#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        test_struct_68k.sh
#
# Description: struct regression test on the REAL 68k target (68030 of the Q9-Flux emulator).
#              tools/test_struct_68k.c is built with the own tool chain (qcc, linked against qclib),
#              run on a copy of the system image, and every case is compared with the expected
#              value below.
#              Why this does not run in Q9-PARSEC/runtests.sh against qccvm.py: the host VM is
#              no valid oracle for structs (see the header of test_struct_68k.c). A case it
#              reports as 0 can be entirely right on the 68k -- and vice versa.
#              Usage: tools/test_struct_68k.sh [-k]   (-k keeps the work directory)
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
# 26-09-01| 0.10| Initial version                                                          | afoe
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
EXPECT_IDS=(1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31 32 33 34 35 36 37 38 39 40 41 42 43 44 45 46 49 50 51 52 53 54 55 56 57 58 59 60 61 62 63 64 65 66 67 68 47 48 69 70 71 72 73 74 75 76 77 78 79 80 81 82 83 84 85 86 87 88 89 90 91 92 93)
EXPECT_VALS=(98 3 11 98 98 98 3 98 5 7 105 63 105 2 1 41 42 7 88 1 71 72 73 74 75 32 55 56 81 82 83 84 85 86 87 91 92 93 94 4 95 50 96 97 6 3 81 82 83 52 53 54 55 56 57 58 59 60 61 123 42 64 65 66 67 68 71 72 99 70 136 702 16 19 456 456 456 22 5 5 5 17 -1 5 8388607 4 65300 5 17 5 6 6 5)
EXPECT_WHAT=(
	"assignment local -> local"
	"initialization from variable"
	"initialization from function return"
	"assignment local -> global"
	"initialization from global"
	"assignment to array element"
	"reading a whole array element"
	"struct as parameter by value"
	"value semantics: original unchanged"
	"ternary + pre-decrement + return"
	"same path, second pop"
	"empty stack -> other ternary branch"
	"f().field -- field access on a return value"
	"f().field, computed value"
	"return value directly as argument"
	"&structVar hits the object"
	"&structVar, second field"
	"&& (tcTypePop4 path)"
	"read a struct from a 2D array"
	"2D array struct as argument"
	"pointer array field, fixed index"
	"pointer array field, variable index"
	"pointer array field, write with variable index"
	"pointer array field through -> (pointer to struct)"
	"pointer array field of a global struct"
	"size with pointer array field (layout)"
	"&arr[i] on a struct array, global (stride)"
	"&arr[i] on a struct array, local (stride)"
	"s.ptrfield[j] read, global"
	"s.ptrfield[j] write, global"
	"sp->ptrfield[j] read (char*, stride 1)"
	"sp->ptrfield[j] write"
	"s.ptrfield[j] read, local"
	"s.ptrfield[j] write, local"
	"v = p[i] -- whole struct through a pointer"
	"f(*p) -- whole struct by value from *p"
	"f(gp[i]) -- whole struct by value, global pointer"
	"f(g()[i]) -- whole struct by value from a call index"
	"union: two fields of equal size share the memory"
	"union: size is the largest field"
	"union through a pointer (->)"
	"union big-endian: u.i=5 is in c[3], not in c[0]"
	"self-referential: read own field"
	"self-referential: access through next"
	"linked list: sum"
	"linked list: count"
	"linked: read q->next->v"
	"linked: x.next->next->v (three levels)"
	"linked: write q->next->v"
	"nested: read o.in.a"
	"nested: o.in.b (second inner field)"
	"field BEHIND the embedded struct"
	"field BEFORE it -- inner offset shifted"
	"inner struct with char before int: read int"
	"inner struct with char before int: read char"
	"two equal structs side by side"
	"three levels through a pointer (p->d.in.a)"
	"global nested struct"
	"2D parameter: read m[1][2]"
	"2D parameter: all cells distinguishable"
	"2D parameter: write, neighbors untouched"
	"2D parameter: first dimension open m[][3]"
	"2D parameter: sum over two loops"
	"3D parameter m[2][3][4]"
	"char matrix as parameter (stride 1)"
	"1D neighbor form unchanged"
	"global struct initializer: first field"
	"global struct initializer: second field"
	"pointer to array: write through p, a[1][0] changed"
	"pointer to array: 3 dimensions (row length 3*4)"
	"pointer to array: discriminating read test"
	"pointer to array AS PARAMETER"
	"mixed: pointer-to-array parameter, then function pointer parameter"
	"mixed: function pointer parameter, then pointer-to-array parameter"
	"pointer arithmetic scaling: local int(*p)[3], p=p+1"
	"pointer arithmetic scaling: decayed 2D array parameter, p=p+1"
	"pointer arithmetic scaling: p=p+2 then p=p-1 (int(*p)[3])"
	"cross-check: plain pointer without row length unchanged"
	"pointer to function pointer: local int(**q)(int), call through a temporary"
	"pointer to function pointer: PARAMETER form (out parameter pattern)"
	"bit field: 3-bit field a read after write"
	"bit field: 5-bit field b (shares byte 0 with a)"
	"bit field: 24-bit signed field c (-1)"
	"bit field: read through a pointer (p->a)"
	"bit field: largest positive 24-bit value (8388607)"
	"bit field: sizeof(struct with 3+5+24 bits) = 4"
	"struct ABI: global char+int initializer (alignment <=2 as in the reference compiler)"
	"bit field char base type: a read after write (3+5 bits = 1 byte)"
	"bit field char base type: read b"
	"bit field indexed: arr[i].a write+read, local"
	"bit field indexed: p[i].a write+read through a pointer, local"
	"bit field linked: write x.n->a, read through n"
	"bit field linked: write n.a, read through x.n->a"
)

WORK="$(mktemp -d /tmp/qcc-struct68k.XXXXXX)"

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
(cd "$REPO/Q9-QCC" && "$QCC" --stack 64K -o "$WORK/q9_structtest" "$REPO/tools/test_struct_68k.c") \
	> "$WORK/build.log" 2>&1 ||
	{ grep -v peephole "$WORK/build.log" | head -5 | sed 's/^/    /'; die "the test program does not compile -- that is a finding in itself"; }
echo "  ok ($(wc -c < "$WORK/q9_structtest" | tr -d ' ') bytes module)"

echo "== 2/4 put it into a copy of the system image =="
q9_image_copy "$WORK/img.hda" || die "image copy failed"
q9_image_put "$WORK/img.hda" "$WORK/q9_structtest" /CMDS/q9_structtest || die "ToolShed copy failed"
echo "  ok"

echo "== 3/4 run it in the emulator =="
# Wait for the program's own end marker, not for the prompt (see tests/hello68k.sh of qclib).
cat > "$WORK/body.exp" <<'EOF'
send -s "/dd/CMDS/q9_structtest\r"
expect {
	-re {struct done}       { }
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
