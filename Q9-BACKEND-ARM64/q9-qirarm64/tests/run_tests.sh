#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        run_tests.sh
#
# Description: End-to-end and unit regression suite for qirarm64:
#              - Compiles C tests through qcir -> qirarm64 -> clang + runtime/arm64_darwin/start.s
#                and verifies native ARM64 execution matches the tools/qccvm.py reference oracle.
#              - Covers bitfields, varargs, function pointers, external calls, large stack frames,
#                64-bit double/long long, CPU profile flags and Q9-OS x28-relative ABI emission.
# Owner:       afoe / cla
# Version:     0.13
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-03| 0.10| Initial ARM64 regression suite                                           | agy
# 26-12-03| 0.11| 10: a 32-bit push popped as a pointer has no stale upper half (BUGS 25)  | ada
# 26-12-06| 0.12| 11-12: LP64 cases from the review of Q9-QCC #67 (structure before "...",| cla
#         |     | two va_lists, float ++/--, float argument classes, initializers)         |
# 26-12-13| 0.13| 13: pointer += / -= with an unsigned long offset (qmake.c on LP64)       | cla
#---------+-----+--------------------------------------------------------------------------+------
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
ROOT_DIR=$(CDPATH= cd -- "$SCRIPT_DIR/../../.." && pwd)
QIRARM64="$SCRIPT_DIR/../build/qirarm64"
QCIR="$ROOT_DIR/Q9-FRONTEND-C/q9-qcir/build/qcir"
QCCVM="$ROOT_DIR/tools/qccvm.py"
START_S="$ROOT_DIR/runtime/arm64_darwin/start.s"

TMP=$(mktemp -d "${TMPDIR:-/tmp}/qirarm64_tests.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

PASS=0
FAIL=0

ok() {
	PASS=$((PASS + 1))
	printf "  [PASS] %s\n" "$1"
}

fail() {
	FAIL=$((FAIL + 1))
	printf "  [FAIL] %s: %s\n" "$1" "$2" >&2
}

# Compile a C snippet through qcir -> qirarm64 -> native binary and compare stdout with qccvm.py.
run_e2e_oracle() {
	name="$1"
	src="$TMP/$name.c"
	ir="$TMP/$name.ir"
	asm="$TMP/$name.s"
	bin="$TMP/$name.bin"
	vm_out="$TMP/$name.vm.out"
	nat_out="$TMP/$name.nat.out"

	cat > "$src"
	if ! "$QCIR" "$(cat "$src")" > "$ir" 2>"$TMP/$name.qcir.err"; then
		fail "$name" "qcir failed: $(cat "$TMP/$name.qcir.err") $(tail -n 3 "$ir")"
		return
	fi
	if ! "$QIRARM64" "$ir" "$asm" -target=darwin -mcpu=apple-silicon 2>"$TMP/$name.qir.err"; then
		fail "$name" "qirarm64 failed: $(cat "$TMP/$name.qir.err")"
		return
	fi
	if ! clang -arch arm64 -nostdlib -e _start -lSystem -o "$bin" "$START_S" "$asm" 2>"$TMP/$name.cc.err"; then
		fail "$name" "clang/ld failed: $(cat "$TMP/$name.cc.err")"
		return
	fi
	if ! python3 "$QCCVM" "$ir" > "$vm_out" 2>"$TMP/$name.vm.err"; then
		fail "$name" "qccvm failed: $(cat "$TMP/$name.vm.err")"
		return
	fi
	if ! "$bin" > "$nat_out"; then
		fail "$name" "native binary exited non-zero"
		return
	fi
	if diff -u "$vm_out" "$nat_out" > "$TMP/$name.diff"; then
		ok "$name"
	else
		fail "$name" "output mismatch vs qccvm:\n$(cat "$TMP/$name.diff")"
	fi
}

echo "=== qirarm64 regression tests ==="

# 1. Basic arithmetic, short, double, long long
run_e2e_oracle "01_types_arith" <<'EOF'
int main(void) {
	short s = 30000;
	long long q;
	double d;
	q = 1000000;
	q = q * 5000 + 42;
	d = 3.5 * 2.0 + 1.0;
	putint(s + 123);
	putint((int)(q / 1000000));
	putint((int)d);
	return 0;
}
EOF

# 2. Bitfields (BFLOAD, BFSTORE, BFSTOREKEEP - signed & unsigned, 1/2/4-byte units)
run_e2e_oracle "02_bitfields" <<'EOF'
struct Flags {
	unsigned int a : 3;
	int b : 5;
	unsigned int c : 12;
	int d : 6;
};
int main(void) {
	struct Flags f;
	int k;
	f.a = 5;
	f.b = -7;
	f.c = 0xabc;
	k = (f.d = -19);
	putint(f.a);
	putint(f.b);
	putint(f.c);
	putint(f.d);
	putint(k);
	return 0;
}
EOF

# 3. Variadic functions (VAREVERSE, VASTART, VAARG)
run_e2e_oracle "03_varargs" <<'EOF'
int sum_va(int count, ...) {
	va_list ap;
	int i;
	int total = 0;
	va_start(ap, count);
	for (i = 0; i < count; i++) {
		total = total + va_arg(ap, int);
	}
	return total;
}
int main(void) {
	putint(sum_va(4, 10, 20, 30, 40));
	putint(sum_va(2, -5, 17));
	return 0;
}
EOF

# 4. Function pointers & indirect calls (PUSHFN, CALLIND, CALLINDP)
run_e2e_oracle "04_fnptr_callind" <<'EOF'
int add1(int x) { return x + 1; }
int mul3(int x) { return x * 3; }
int apply(int (*fn)(int), int v) {
	return fn(v);
}
int main(void) {
	int (*f)(int);
	f = add1;
	putint(apply(f, 10));
	f = mul3;
	putint(apply(f, 10));
	return 0;
}
EOF

# 5. Large stack frame (> 20 locals => negative fp offsets beyond -256 bytes)
run_e2e_oracle "05_large_frame" <<'EOF'
int main(void) {
	int v01 = 1, v02 = 2, v03 = 3, v04 = 4, v05 = 5;
	int v06 = 6, v07 = 7, v08 = 8, v09 = 9, v10 = 10;
	int v11 = 11, v12 = 12, v13 = 13, v14 = 14, v15 = 15;
	int v16 = 16, v17 = 17, v18 = 18, v19 = 19, v20 = 20;
	int v21 = 21, v22 = 22, v23 = 23, v24 = 24, v25 = 25;
	int arr[1024];
	arr[0] = 100;
	arr[1023] = 200;
	putint(v01 + v05 + v10 + v15 + v20 + v25 + arr[0] + arr[1023]);
	return 0;
}
EOF

# 6. External C call (CALLEXT / CALLEXTP) linked with a tiny C helper
cat > "$TMP/ext_helper.c" <<'EOF'
int ext_sum9(int a, int b, int c, int d, int e, int f, int g, int h, int i) {
	return a + b + c + d + e + f + g + h + i;
}
EOF
cat > "$TMP/06_callext.ir" <<'EOF'
FUNC main 0 0 0
PUSH 1
PUSH 2
PUSH 3
PUSH 4
PUSH 5
PUSH 6
PUSH 7
PUSH 8
PUSH 9
CALLEXT ext_sum9 9 9 444444444
PRINT
PUSH 0
RET
ENDFUNC
EOF
if "$QIRARM64" "$TMP/06_callext.ir" "$TMP/06_callext.s" -target=darwin -mcpu=apple-silicon && \
   clang -arch arm64 -nostdlib -e _start -lSystem -o "$TMP/06_callext.bin" "$START_S" "$TMP/06_callext.s" "$TMP/ext_helper.c" && \
   [ "$("$TMP/06_callext.bin")" = "45" ]; then
	ok "06_callext_9args"
else
	fail "06_callext_9args" "CALLEXT 9-arg test failed"
fi

# 7. CPU profile flags (cortex-a72, apple-m1..m6, invalid rejection)
cpu_ok=1
for cpu in cortex-a72 apple-silicon apple-m1 apple-m2 apple-m3 apple-m4 apple-m5 apple-m6; do
	if ! "$QIRARM64" "$TMP/06_callext.ir" "$TMP/cpu_$cpu.s" -mcpu="$cpu" 2>/dev/null; then
		cpu_ok=0
	fi
done
if "$QIRARM64" "$TMP/06_callext.ir" "$TMP/cpu_bad.s" -mcpu=invalid-cpu 2>/dev/null; then
	cpu_ok=0
fi
if [ "$cpu_ok" -eq 1 ]; then
	ok "07_cpu_profiles"
else
	fail "07_cpu_profiles" "CPU profile selection or validation failed"
fi

# 8. Q9-OS ARM64 ABI mode (-target=q9 -mcpu=cortex-a72): x28-relative globals, MODHEADER, Q9SRC
cat > "$TMP/08_q9_abi.ir" <<'EOF'
MODHEADER name=demo type=PROGRAM attr=0xa0 edition=1 stack=4096
ENTRY main
GLOBAL counter 7 i 0
; @Q9SRC demo.c 10
FUNC main 0 0 0
LOADG counter
PUSH 1
ADD
STOREG counter
LOADG counter
RET
ENDFUNC
EOF
if "$QIRARM64" "$TMP/08_q9_abi.ir" "$TMP/08_q9_abi.s" -target=q9 -mcpu=cortex-a72 --stats 2>"$TMP/08.stats" && \
   grep -q "\.arch	armv8-a" "$TMP/08_q9_abi.s" && \
   grep -q "x28" "$TMP/08_q9_abi.s" && \
   grep -q "// @Q9SRC demo.c 10" "$TMP/08_q9_abi.s" && \
   grep -q "// MODHEADER name=demo" "$TMP/08_q9_abi.s"; then
	ok "08_q9_abi_cortex_a72"
else
	fail "08_q9_abi_cortex_a72" "Q9-OS ABI assembly missing expected directives"
fi

# 9. Bidirectional AAPCS64 clang <-> qcc interoperability (callbacks, 10-arg stack overflow, 10-arg varargs)
cat > "$TMP/clang_interop.c" <<'EOF'
int clang_call_cb(int (*cb)(int, int), int a, int b) {
	return cb(a, b);
}
int clang_sum9(int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, long a9) {
	return a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + (int)a9;
}
EOF
cat > "$TMP/09_interop.c" <<'EOF'
typedef int (*CB)(int, int);
extern int clang_call_cb(CB cb, int a, int b);
extern int clang_sum9(int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9);

int qcc_cb(int x, int y) {
	return x * 10 + y;
}
int qcc_sum10(int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8, int a9, int a10) {
	return a1 + a2 + a3 + a4 + a5 + a6 + a7 + a8 + a9 + a10;
}
int qcc_va_sum(int n, ...) {
	va_list ap;
	int i;
	int s = 0;
	va_start(ap, n);
	for (i = 0; i < n; i++) s = s + va_arg(ap, int);
	return s;
}
int main(void) {
	CB f;
	f = qcc_cb;
	putint(clang_call_cb(f, 7, 5));
	putint(clang_sum9(1, 2, 3, 4, 5, 6, 7, 8, 9));
	putint(qcc_sum10(1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
	putint(qcc_va_sum(10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
	return 0;
}
EOF
if "$QCIR" "$(cat "$TMP/09_interop.c")" > "$TMP/09_interop.ir" && \
   "$QIRARM64" "$TMP/09_interop.ir" "$TMP/09_interop.s" -target=darwin -mcpu=apple-silicon && \
   clang -arch arm64 -nostdlib -e _start -lSystem -o "$TMP/09_interop.bin" "$START_S" "$TMP/09_interop.s" "$TMP/clang_interop.c" && \
   [ "$("$TMP/09_interop.bin")" = "$(printf '75\n45\n55\n55')" ]; then
	ok "09_aapcs64_clang_interop"
else
	fail "09_aapcs64_clang_interop" "clang <-> qcc AAPCS64 interop failed"
fi

# 10. A 32-bit value pushed and popped as a pointer (NULL compare, KNOWN_BUGS 25): no push may
#     store a W register, and the compare after a stack full of -1 must see a null pointer.
cat > "$TMP/10_pushwidth.c" <<'EOF'
int fill(void) {
	long long a = -1;
	long long b = -1;
	long long c = -1;
	return (int)(a + b + c);
}
int main(void) {
	char *p;
	fill();
	p = 0;
	if (p != 0) putint(1); else putint(0);
	return 0;
}
EOF
if "$QCIR" "$(cat "$TMP/10_pushwidth.c")" > "$TMP/10_pushwidth.ir" && \
   "$QIRARM64" "$TMP/10_pushwidth.ir" "$TMP/10_pushwidth.s" -target=darwin -mcpu=apple-silicon && \
   ! grep -q 'str[[:space:]]*w[0-9]*,\[sp,#-16\]!' "$TMP/10_pushwidth.s" && \
   clang -arch arm64 -nostdlib -e _start -lSystem -o "$TMP/10_pushwidth.bin" "$START_S" "$TMP/10_pushwidth.s" && \
   [ "$("$TMP/10_pushwidth.bin")" = "0" ]; then
	ok "10_push_width_null_compare"
else
	fail "10_push_width_null_compare" "32-bit push popped as a pointer"
fi

# 11-12. LP64 (#defmodel LP64) with fixed expected output: tools/qccvm.py does not run LP64
#        va_arg(double), so these cases compare against hand-computed values.
run_lp64_expect() {
	name="$1"
	want="$2"
	src="$TMP/$name.c"
	{ echo '#defmodel LP64'; cat; } > "$src"
	if "$QCIR" "$(cat "$src")" > "$TMP/$name.ir" 2>"$TMP/$name.qcir.err" && \
	   "$QIRARM64" "$TMP/$name.ir" "$TMP/$name.s" -target=darwin -mcpu=apple-silicon 2>"$TMP/$name.qir.err" && \
	   clang -arch arm64 -nostdlib -e _start -lSystem -o "$TMP/$name.bin" "$START_S" "$TMP/$name.s" 2>"$TMP/$name.cc.err" && \
	   [ "$("$TMP/$name.bin" | tr '\n' ' ')" = "$want" ]; then
		ok "$name"
	else
		fail "$name" "expected '$want'"
	fi
}

# 11. Named structure parameters of a variadic function (GR and HFA classes) and two va_lists
#     with their own cursors.
run_lp64_expect "11_lp64_variadic_struct" "7 1018 36 20 " <<'EOF'
struct S { int x; };
struct P { int a; int b; int c; };
struct D { double u; double v; };
int f(struct S s, ...) { return s.x; }
int g(struct P p, int n, ...) {
	va_list a;
	va_list b;
	int r;
	va_start(a, n);
	va_start(b, n);
	r = p.a + p.c + n + va_arg(a, int) + va_arg(b, int) * 100;
	va_end(a);
	va_end(b);
	return r;
}
double h(struct D d, int n, ...) {
	va_list a;
	double r;
	va_start(a, n);
	r = d.u + d.v + n + va_arg(a, double);
	va_end(a);
	return r;
}
int k(int n, ...) {
	va_list a;
	va_list b;
	va_start(a, n);
	va_start(b, n);
	return va_arg(a, int) + va_arg(b, int);
}
int main(void) {
	struct S t;
	struct P p;
	struct D d;
	t.x = 7;
	p.a = 1; p.b = 2; p.c = 3;
	d.u = 1.5; d.v = 2.25;
	putint(f(t, 1));
	putint(g(p, 4, 10, 20));
	putint((int)(h(d, 5, 0.25) * 4.0));
	putint(k(2, 10, 20));
	return 0;
}
EOF

# 12. float ++/--, float arguments for double and variadic parameters, float subnormal and
#     64-bit long initializers.
run_lp64_expect "12_lp64_float_long" "25 35 25 77 650 275 50 1 1 65536 -65536 " <<'EOF'
float gf = 1.5;
int gguard = 77;
float sub = 1e-40;
long big = 4294967296L;
long negbig = -4294967297L;
double twice(double x) { return x * 2.0; }
float half(float x) { return x / 2.0; }
int vsum(int n, ...) {
	va_list a;
	double s;
	int i;
	s = 0.0;
	va_start(a, n);
	for (i = 0; i < n; i++) s = s + va_arg(a, double);
	va_end(a);
	return (int)(s * 10.0);
}
int main(void) {
	float x;
	float y;
	double z;
	float l;
	x = 1.5; x++; ++x; y = x--;
	putint((int)(x * 10.0));
	putint((int)(y * 10.0));
	gf++; --gf; ++gf;
	putint((int)(gf * 10.0));
	putint(gguard);
	x = 3.25; z = twice(x); putint((int)(z * 100.0));
	z = 5.5; y = half(z); putint((int)(y * 100.0));
	x = 1.25; putint(vsum(3, x, 2.5, x));
	l = 1e-40;
	putint(sub == l ? 1 : 0);
	putint(sub > 0.0 ? 1 : 0);
	putint((int)(big / 65536));
	putint((int)(negbig / 65536));
	return 0;
}
EOF

# 13. Pointer += / -= with an unsigned long offset (size_t on LP64), as qmake.c does: the
#     offset is narrowed like for "p + n".
run_lp64_expect "13_lp64_pointer_compound_long" "108 101 104 3 " <<'EOF'
char text[] = "hello";
int main(void) {
	char *p;
	unsigned long n;
	char *start;
	p = text; start = p;
	n = 2; p += n; putint(*p);
	n = 1; p -= n; putint(*p);
	p = start; n = 0; p += n; putint(*p);
	n = 3; p += n; putint((int)(p - start));
	return 0;
}
EOF

echo "=== Result: $PASS passed, $FAIL failed ==="
[ "$FAIL" -eq 0 ]
