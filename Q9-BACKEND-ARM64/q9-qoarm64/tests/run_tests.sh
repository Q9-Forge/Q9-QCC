#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        run_tests.sh
#
# Description: Regression and code-size reduction tests for qoarm64.
#              Verifies both individual peephole patterns and semantic equivalence on real
#              qirarm64 output (native ARM64 execution vs. unoptimized baseline).
# Owner:       afoe / cla
# Version:     0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-03| 0.10| Initial qoarm64 test suite                                               | agy
#---------+-----+--------------------------------------------------------------------------+------
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
QOARM64="$SCRIPT_DIR/../build/qoarm64"
QIRARM64="$ROOT_DIR/Q9-BACKEND-ARM64/q9-qirarm64/build/qirarm64"
QCIR="$ROOT_DIR/Q9-FRONTEND-C/q9-qcir/build/qcir"
START_S="$ROOT_DIR/runtime/arm64_darwin/start.s"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/qoarm64_tests.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

PASS=0
FAIL=0

ok() { PASS=$((PASS + 1)); printf "  [PASS] %s\n" "$1"; }
fail() { FAIL=$((FAIL + 1)); printf "  [FAIL] %s: %s\n" "$1" "$2" >&2; }

echo "=== qoarm64 regression tests ==="

# 1. Unit peephole pattern test
cat > "$TMP/pat.s" <<'EOF'
	.text
foo:
	mov	w0,#1
	str	w0,[sp,#-16]!
	ldr	w1,[sp]
	add	sp,sp,#16
	ldr	w0,[sp]
	add	sp,sp,#16
	add	sp,sp,#16
	str	x0,[sp,#-16]!
	ldr	x0,[sp]
	add	sp,sp,#16
	str	w0,[sp,#-16]!
	add	sp,sp,#16
	b	Lnext
Lnext:
	ret
EOF
if "$QOARM64" "$TMP/pat.s" "$TMP/pat.opt.s" --stats 2>"$TMP/pat.stats" && \
   grep -q "	mov	w1,#1" "$TMP/pat.opt.s" && \
   grep -q "	add	sp,sp,#32" "$TMP/pat.opt.s" && \
   ! grep -q "b	Lnext" "$TMP/pat.opt.s"; then
	ok "01_peephole_patterns"
else
	fail "01_peephole_patterns" "pattern optimization mismatch"
fi

# 2. End-to-end semantic equivalence + real size reduction on native ARM64
cat > "$TMP/fib.c" <<'EOF'
int fib(int n) {
	if (n <= 1) return n;
	return fib(n - 1) + fib(n - 2);
}
int main(void) {
	int i, sum = 0;
	for (i = 0; i <= 12; i++) sum = sum + fib(i);
	putint(sum);
	return 0;
}
EOF
"$QCIR" "$(cat "$TMP/fib.c")" > "$TMP/fib.ir"
"$QIRARM64" "$TMP/fib.ir" "$TMP/fib.s" -target=darwin -mcpu=apple-silicon
"$QOARM64" "$TMP/fib.s" "$TMP/fib.opt.s" --stats 2>"$TMP/fib.stats"
clang -arch arm64 -nostdlib -e _start -lSystem -o "$TMP/fib_raw" "$START_S" "$TMP/fib.s"
clang -arch arm64 -nostdlib -e _start -lSystem -o "$TMP/fib_opt" "$START_S" "$TMP/fib.opt.s"
in_lines=$(wc -l < "$TMP/fib.s" | tr -d ' ')
out_lines=$(wc -l < "$TMP/fib.opt.s" | tr -d ' ')
if [ "$("$TMP/fib_raw")" = "$("$TMP/fib_opt")" ] && [ "$out_lines" -lt "$in_lines" ]; then
	printf "    lines: %s -> %s (%s)\n" "$in_lines" "$out_lines" "$(head -n 1 "$TMP/fib.stats")"
	ok "02_native_equiv_and_reduction"
else
	fail "02_native_equiv_and_reduction" "mismatch or no reduction"
fi

echo "=== Result: $PASS passed, $FAIL failed ==="
[ "$FAIL" -eq 0 ]
