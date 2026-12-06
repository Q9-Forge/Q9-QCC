#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         test_regabi.sh
#
# Description:  Run C test programs through qir68k (register convention, docs/ABI_68K.md; added
#               in step 2 of docs/PLAN_REGISTER_ABI.md) on an emulated 68040: 1 to 6 arguments, int and double mixed, results, indirect
#               calls, recursion, narrow parameters, variadic functions with one to three named
#               parameters (step 3), and hand-written callers that check that a QCC function
#               keeps every register except d0/d1 and finds its "..." arguments on the stack, as
#               a caller compiled by the reference compiler expects.
#               Needs the frontend (Q9-PARSEC/build/qcc_p, built by Q9-PARSEC/runtests.sh), vasm
#               and the Musashi sources of Q9-Flux; without them the test reports SKIP (77).
#               Overrides: QCC_P, VASM, MUSASHI_DIR.
# Owner:        cla / afoe
# Version:      0.40
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-06| 0.10| Initial version                                                          | ada
# 26-12-06| 0.20| Variadic functions (step 3): one to three named parameters, mixed and    | ada
#         |     | nested "..." arguments, hand-written variadic callers                    |
# 26-12-06| 0.30| CALLEXT of variadic externals (step 5): only the fixedCount named        | ada
#         |     | arguments in d0/d1, every "..." argument on the stack, in both modes     |
# 26-12-06| 0.40| Register convention is the only mode (step 8): runs without -regabi,    | cla
#         |     | control runs in the old convention removed                               |
#---------+-----+--------------------------------------------------------------------------+------
set -u
here=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
repo=$(CDPATH= cd -- "$here/../.." && pwd)
QCC_P=${QCC_P:-$repo/Q9-PARSEC/build/qcc_p}
VASM=${VASM:-$repo/Q9-PARSEC/tools/vasmm68k_mot}
MUSASHI_DIR=${MUSASHI_DIR:-$repo/../Q9-Flux/Q9-Flux-68k/third_party/musashi}
CC=${CC:-cc}
SKIP=77

for need in "$QCC_P" "$VASM"; do
	if [ ! -x "$need" ]; then echo "SKIP  regabi: $need missing"; exit $SKIP; fi
done
if [ ! -f "$MUSASHI_DIR/m68kcpu.c" ]; then echo "SKIP  regabi: Musashi sources missing ($MUSASHI_DIR)"; exit $SKIP; fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/qir68k-regabi.XXXXXX")
trap 'rm -rf "$tmp"' EXIT HUP INT TERM
emu="$here/build/regabi"
mkdir -p "$emu/gen"

# The backend under test, built with the strict flags of the coding rules.
$CC -x c -std=c11 -O2 -Wall -Wextra -Werror -o "$tmp/qir68k" "$here/src/qcc_backend_c.cpp" || exit 1

# CPU runner: Musashi generates its opcode table first; its own sources are third-party code
# and are compiled without -Werror, the runner itself with the strict flags.
if [ ! -x "$emu/regabi_cpu" ] || [ "$here/tests/regabi_cpu.c" -nt "$emu/regabi_cpu" ]; then
	$CC -std=c99 -O2 -o "$emu/m68kmake" "$MUSASHI_DIR/m68kmake.c" || exit 1
	"$emu/m68kmake" "$emu/gen/" "$MUSASHI_DIR/m68k_in.c" >/dev/null || exit 1
	for f in "$MUSASHI_DIR/m68kcpu.c" "$MUSASHI_DIR/softfloat/softfloat.c" "$emu/gen/m68kops.c"; do
		$CC -std=c99 -O2 -w -I"$MUSASHI_DIR" -I"$emu/gen" -c "$f" -o "$emu/$(basename "$f" .c).o" || exit 1
	done
	$CC -std=c11 -O2 -Wall -Wextra -Werror -I"$MUSASHI_DIR" -I"$emu/gen" -c "$here/tests/regabi_cpu.c" \
		-o "$emu/regabi_cpu.o" || exit 1
	# the large static tables of the CPU core give a harmless alignment note on some linkers;
	# the link output is shown only when the link fails
	if ! $CC -o "$emu/regabi_cpu" "$emu/regabi_cpu.o" "$emu/m68kcpu.o" "$emu/softfloat.o" "$emu/m68kops.o" -lm \
		>"$tmp/link.log" 2>&1; then
		cat "$tmp/link.log"; exit 1
	fi
fi

fail=0
count=0

# run_case <name> <backend options> <C source> <expected output> [assembler appendix]
# The output stubs tc_putint/tc_putuint/tc_putchar become writes to the ports of the runner.
run_case() {
	name=$1; opts=$2; src=$3; exp=$(printf '%b' "$4"); extra=${5:-}
	count=$((count + 1))
	if ! "$QCC_P" "$src" > "$tmp/t.ir" 2>/dev/null || ! tail -1 "$tmp/t.ir" | grep -q '^OK'; then
		echo "FAIL  regabi $name [$opts]: frontend"; fail=1; return
	fi
	# shellcheck disable=SC2086
	if ! "$tmp/qir68k" "$tmp/t.ir" "$tmp/t.s68" $opts 2>"$tmp/t.err"; then
		echo "FAIL  regabi $name [$opts]: backend: $(head -1 "$tmp/t.err")"; fail=1; return
	fi
	{
		echo "	org	\$1000"
		sed -e 's/^tc_putint:.*$/tc_putint:	move.l	d0,$00FFF000\
	rts/' -e 's/^tc_putuint:.*$/tc_putuint:	move.l	d0,$00FFF004\
	rts/' -e 's/^tc_putchar:.*$/tc_putchar:	move.l	d0,$00FFF008\
	rts/' "$tmp/t.s68"
		[ -n "$extra" ] && printf '%s\n' "$extra"
	} > "$tmp/run.s68"
	first=$(grep -v '^[;[:space:]]' "$tmp/run.s68" | grep -v '^$' | head -1)
	case "$first" in tc_start:*) ;; *) echo "FAIL  regabi $name [$opts]: tc_start is not the entry"; fail=1; return ;; esac
	if ! "$VASM" -Fbin -quiet -m68000 -m68881 -o "$tmp/run.bin" "$tmp/run.s68" >"$tmp/vasm.log" 2>&1; then
		echo "FAIL  regabi $name [$opts]: vasm"; head -5 "$tmp/vasm.log"; fail=1; return
	fi
	got=$("$emu/regabi_cpu" "$tmp/run.bin" 2>"$tmp/cpu.err")
	rc=$?
	if [ $rc -ne 0 ] || [ "$got" != "$exp" ]; then
		echo "FAIL  regabi $name [$opts]: got [$got] expected [$exp] $(cat "$tmp/cpu.err")"; fail=1
	fi
}

# run_modes <name> <C source> <expected output>: small and large data model and the peephole
# pass.
run_modes() {
	for m in "" "-largedata" "-peephole"; do
		run_case "$1" "$m" "$2" "$3"
	done
}

# 1 to 6 int arguments: d0, d0:d1, then one to four stack arguments in ascending order.
run_modes args16 'int f1(int a){ return a; }
int f2(int a, int b){ return a*10+b; }
int f3(int a, int b, int c){ return a*100+b*10+c; }
int f4(int a, int b, int c, int d){ return a*1000+b*100+c*10+d; }
int f5(int a, int b, int c, int d, int e){ return a*10000+b*1000+c*100+d*10+e; }
int f6(int a, int b, int c, int d, int e, int f){ return a*100000+b*10000+c*1000+d*100+e*10+f; }
int main(){ putint(f1(7)); putint(f2(1,2)); putint(f3(1,2,3)); putint(f4(1,2,3,4)); putint(f5(1,2,3,4,5)); putint(f6(1,2,3,4,5,6)); return 0; }' \
	'7\n12\n123\n1234\n12345\n123456'

# int and double mixed (doubles travel boxed inside QCC, see the report), double results and a
# double result passed straight on as an argument.
run_modes doubles 'double dmix(double a, int b, double c){ return a * b + c; }
double dd4(int a, double b, int c, double d){ return a + b * c - d; }
double half(double x){ return x / 2.0; }
int i6(int a, double b, int c, double d, int e, double f){ return (int)(a + b + c + d + e + f); }
int main(){ double r; r = dmix(1.5, 4, 0.25); putint((int)(r * 100.0)); r = dd4(2, 1.5, 3, 0.5); putint((int)(r * 10.0)); r = half(half(10.0)); putint((int)(r * 100.0)); putint(i6(1, 2.5, 3, 4.5, 5, 6.0)); return 0; }' \
	'625\n60\n250\n22'

# indirect calls: a function pointer as a parameter (PUSHFN at the call site, CALLIND inside),
# a local function pointer with three arguments.
run_modes indirect 'int add(int a, int b){ return a + b; }
int mul3(int a, int b, int c){ return a * b * c; }
int apply(int (*f)(int, int), int x, int y){ return f(x, y); }
int main(){ int (*g)(int, int, int); g = mul3; putint(apply(add, 3, 4)); putint(g(2, 3, 4)); putint(apply(add, g(1, 2, 3), 10)); return 0; }' \
	'7\n24\n16'

# recursion and nested calls: the arguments of an outer call stay on the operand stack while the
# inner calls run, so stack balance and the callee-saved registers are both exercised.
run_modes recursion 'int fact(int n){ if (n <= 1) return 1; return n * fact(n - 1); }
int fib(int n){ if (n < 2) return n; return fib(n - 1) + fib(n - 2); }
int sum3(int a, int b, int c){ return a + b + c; }
int main(){ putint(fact(6)); putint(fib(15)); putint(sum3(fact(3), sum3(1, 2, fib(10)), fact(4))); return 0; }' \
	'720\n610\n88'

# narrow parameters in a register and on the stack, a local array behind the register slots,
# a static function with returns inside a switch (operand stack not balanced at the return).
run_modes frame 'int ch(char a, short b, int c, char d){ return a * 1000 + b * 10 + c + d; }
int arr(int a, int b){ int t[4]; int i; for (i = 0; i < 4; i = i + 1) t[i] = a * i + b; return t[0] + t[1] + t[2] + t[3]; }
static int sw(int x){ switch (x) { case 1: return 10; case 2: return 20; default: return 30; } return 0; }
int main(){ int i; int s; putint(ch(65, 300, 7, 2)); putint(arr(2, 1)); s = 0; for (i = 0; i < 1000; i = i + 1) s = s + sw(i % 3); putint(s); return 0; }' \
	'68009\n16\n20010'

# Variadic functions (step 3): the named parameters use the d0:d1 window, every "..." argument
# lies on the stack, ascending behind the named stack parameters. One, two and three named
# parameters, calls without any "..." argument, and a three-step accumulation that would show a
# "..." argument taken from d1 instead of the stack.
run_modes variadic 'int sum(int n, ...) { va_list ap; int i; int t; va_start(ap,n); t=0; i=0; while(i<n){ t=t*10+va_arg(ap,int); i=i+1; } va_end(ap); return t; }
int two(int a, int b, ...) { va_list ap; int t; va_start(ap,b); t = a*10+b; if (a > 0) t = t*100 + va_arg(ap,int); if (a > 1) t = t*100 + va_arg(ap,int); va_end(ap); return t; }
int three(int a, int b, int c, ...) { va_list ap; int t; va_start(ap,c); t = a*100+b*10+c; while (c > 0) { t = t*10 + va_arg(ap,int); c = c - 1; } va_end(ap); return t; }
int main(){ putint(sum(3, 1, 2, 3)); putint(sum(5, 1, 2, 3, 4, 5)); putint(sum(0)); putint(sum(1, 7));
putint(two(0, 5)); putint(two(1, 2, 34)); putint(two(2, 3, 45, 67));
putint(three(1, 2, 0)); putint(three(1, 2, 1, 9)); putint(three(1, 2, 3, 4, 5, 6)); return 0; }' \
	'123\n12345\n0\n7\n5\n1234\n234567\n120\n1219\n123456'

# mixed "..." arguments: int, pointer and double read by a format string, the format itself the
# only named parameter (printf style); a double travels boxed inside QCC (step 2 report).
run_modes varmix 'int mix(char *fmt, ...) { va_list ap; int t; char *s; double d; va_start(ap, fmt); t = 0;
while (*fmt) { if (*fmt == 105) t = t + va_arg(ap, int); else if (*fmt == 112) { s = va_arg(ap, char *); while (*s) { t = t + *s - 48; s = s + 1; } } else if (*fmt == 100) { d = va_arg(ap, double); t = t + (int)(d * 10.0); } fmt = fmt + 1; }
va_end(ap); return t; }
double dmean(int n, ...) { va_list ap; double s; int i; va_start(ap, n); s = 0.0; for (i = 0; i < n; i = i + 1) s = s + va_arg(ap, double); va_end(ap); return s / n; }
int main(){ putint(mix("i", 5)); putint(mix("pid", "123", 40, 2.5)); putint(mix("dpd", 0.5, "99", 1.25)); putint((int)(dmean(4, 1.0, 2.0, 3.0, 6.0) * 100.0)); return 0; }' \
	'5\n71\n35\n300'

# several passes over the same arguments (va_start twice, two va_lists at once) and nested
# variadic calls: a variadic call as an argument of another, a variadic function calling a
# variadic function with values read from its own "..." part.
run_modes varnest 'int sum(int n, ...) { va_list ap; int i; int t; va_start(ap,n); t=0; for(i=0;i<n;i=i+1) t=t+va_arg(ap,int); va_end(ap); return t; }
int twice(int n, ...) { va_list a; va_list b; int i; int s; int p; va_start(a,n); s=0; for(i=0;i<n;i=i+1) s=s+va_arg(a,int); va_end(a);
va_start(a,n); va_start(b,n); p=0; for(i=0;i<n;i=i+1) { p = p + va_arg(a,int) * va_arg(b,int); } va_end(b); va_end(a); return s * 1000 + p; }
int fwd(int k, int n, ...) { va_list ap; int x; int y; int z; va_start(ap,n); x=va_arg(ap,int); y=va_arg(ap,int); z=va_arg(ap,int); va_end(ap); return k * sum(n, x, y, z); }
int main(){ putint(twice(3, 1, 2, 3)); putint(sum(3, sum(2, 1, 2), sum(1, 10), sum(4, 100, 200, 300, 400)));
putint(fwd(2, 3, 4, 5, 6)); putint(sum(2, fwd(1, 3, 1, 1, 1), twice(2, 2, 2))); return 0; }' \
	'6014\n1013\n30\n4011'

# A hand-written caller in the style of reference-compiled code: it calls the QCC function
# work5 with d0/d1 and three stack arguments, with marker values in d2-d7 and a0-a6, and checks
# them after the return (-1 = a register was not kept). The QCC function in turn calls further
# functions, so their saves are checked as well.
probe='
; caller in the reference convention: probe(x) = work5(x, x+1, x+2, x+3, x+4)
probe:	movem.l	d2-d7/a2-a6,-(a7)
	move.l	d0,d2
	addq.l	#4,d2
	move.l	d2,-(a7)
	subq.l	#1,d2
	move.l	d2,-(a7)
	subq.l	#1,d2
	move.l	d2,-(a7)
	move.l	d0,d1
	addq.l	#1,d1
	move.l	#$D2D2D2D2,d2
	move.l	#$D3D3D3D3,d3
	move.l	#$D4D4D4D4,d4
	move.l	#$D5D5D5D5,d5
	move.l	#$D6D6D6D6,d6
	move.l	#$D7D7D7D7,d7
	movea.l	#$A0A0A0A0,a0
	movea.l	#$A1A1A1A1,a1
	movea.l	#$A2A2A2A2,a2
	movea.l	#$A3A3A3A3,a3
	movea.l	#$A4A4A4A4,a4
	movea.l	#$A5A5A5A5,a5
	movea.l	#$A6A6A6A6,a6
	bsr	work5
	lea	12(a7),a7
	cmp.l	#$D2D2D2D2,d2
	bne	probe_bad
	cmp.l	#$D3D3D3D3,d3
	bne	probe_bad
	cmp.l	#$D4D4D4D4,d4
	bne	probe_bad
	cmp.l	#$D5D5D5D5,d5
	bne	probe_bad
	cmp.l	#$D6D6D6D6,d6
	bne	probe_bad
	cmp.l	#$D7D7D7D7,d7
	bne	probe_bad
	cmpa.l	#$A0A0A0A0,a0
	bne	probe_bad
	cmpa.l	#$A1A1A1A1,a1
	bne	probe_bad
	cmpa.l	#$A2A2A2A2,a2
	bne	probe_bad
	cmpa.l	#$A3A3A3A3,a3
	bne	probe_bad
	cmpa.l	#$A4A4A4A4,a4
	bne	probe_bad
	cmpa.l	#$A5A5A5A5,a5
	bne	probe_bad
	cmpa.l	#$A6A6A6A6,a6
	bne	probe_bad
	movem.l	(a7)+,d2-d7/a2-a6
	rts
probe_bad:	moveq	#-1,d0
	movem.l	(a7)+,d2-d7/a2-a6
	rts'
probesrc='extern int probe(int x);
int sq(int a){ return a * a; }
double dsq(double a){ return a * a; }
int work5(int a, int b, int c, int d, int e){ int t[3]; t[0] = sq(a); t[1] = (int)dsq(b * 1.0); t[2] = c * d % 7; return t[0] + t[1] + t[2] + e; }
int main(){ putint(probe(2)); putint(probe(10)); return 0; }'
# work5(2,3,4,5,6) = 4 + 9 + 20%7=6 + 6 = 25;  work5(10,11,12,13,14) = 100 + 121 + 156%7=2 + 14 = 237
for m in "" "-largedata" "-peephole"; do
	run_case calleesave "$m" "$probesrc" '25\n237' "$probe"
done

# The same caller with fp0/fp1 markers around a QCC function that computes with doubles: the
# callee saves fp0/fp1 only when its body uses the FPU, then they must survive.
fprobe='
; fprobe(x): fp0 = 7.0, fp1 = 11.0, call fwork(x), result + 100 * fp0 + 1000 * fp1 (as int)
fprobe:	movem.l	d2-d7/a2-a6,-(a7)
	fmove.l	#7,fp0
	fmove.l	#11,fp1
	bsr	fwork
	fmove.l	fp0,d2
	mulu.w	#100,d2
	add.l	d2,d0
	fmove.l	fp1,d2
	mulu.w	#1000,d2
	add.l	d2,d0
	movem.l	(a7)+,d2-d7/a2-a6
	rts'
fprobesrc='extern int fprobe(int x);
int fwork(int x){ double a; a = x * 2.5; return (int)(a * a); }
int main(){ putint(fprobe(2)); return 0; }'
# fwork(2) = 25; result 25 + 700 + 11000 = 11725
for m in "" "-largedata"; do
	run_case fpsave "$m" "$fprobesrc" '11725' "$fprobe"
done

# Hand-written callers of variadic QCC functions in the reference style (step 3).
# vprobe(x) = vsum(3, x, x+1, x+2): the named n in d0, all three "..." arguments on the stack,
# d1 holds only a marker. vsum reads each value as t = t*10 + v, so a "..." argument taken from
# d1 shows in the result; afterwards every register except d0 must be kept, d1 included.
# vprobe3(x) = vthree(x, x+1, x+2, x+3, x+4): a, b in d0/d1, c and the "..." part on the stack.
markers='	move.l	#$D2D2D2D2,d2
	move.l	#$D3D3D3D3,d3
	move.l	#$D4D4D4D4,d4
	move.l	#$D5D5D5D5,d5
	move.l	#$D6D6D6D6,d6
	move.l	#$D7D7D7D7,d7
	movea.l	#$A0A0A0A0,a0
	movea.l	#$A1A1A1A1,a1
	movea.l	#$A2A2A2A2,a2
	movea.l	#$A3A3A3A3,a3
	movea.l	#$A4A4A4A4,a4
	movea.l	#$A5A5A5A5,a5
	movea.l	#$A6A6A6A6,a6'
checks='	cmp.l	#$D2D2D2D2,d2
	bne	vp_bad
	cmp.l	#$D3D3D3D3,d3
	bne	vp_bad
	cmp.l	#$D4D4D4D4,d4
	bne	vp_bad
	cmp.l	#$D5D5D5D5,d5
	bne	vp_bad
	cmp.l	#$D6D6D6D6,d6
	bne	vp_bad
	cmp.l	#$D7D7D7D7,d7
	bne	vp_bad
	cmpa.l	#$A0A0A0A0,a0
	bne	vp_bad
	cmpa.l	#$A1A1A1A1,a1
	bne	vp_bad
	cmpa.l	#$A2A2A2A2,a2
	bne	vp_bad
	cmpa.l	#$A3A3A3A3,a3
	bne	vp_bad
	cmpa.l	#$A4A4A4A4,a4
	bne	vp_bad
	cmpa.l	#$A5A5A5A5,a5
	bne	vp_bad
	cmpa.l	#$A6A6A6A6,a6
	bne	vp_bad'
vprobe="
; vprobe(x): vsum(3, x, x+1, x+2) with n in d0, the three \"...\" arguments on the stack
vprobe:	movem.l	d2-d7/a2-a6,-(a7)
	move.l	d0,d2
	addq.l	#2,d2
	move.l	d2,-(a7)
	subq.l	#1,d2
	move.l	d2,-(a7)
	move.l	d0,-(a7)
	moveq	#3,d0
	move.l	#\$D1D1D1D1,d1
$markers
	bsr	vsum
	lea	12(a7),a7
	cmp.l	#\$D1D1D1D1,d1
	bne	vp_bad
$checks
	movem.l	(a7)+,d2-d7/a2-a6
	rts
; vprobe3(x): vthree(x, x+1, x+2, x+3, x+4) with a, b in d0/d1, c and the rest on the stack
vprobe3:	movem.l	d2-d7/a2-a6,-(a7)
	move.l	d0,d2
	addq.l	#4,d2
	move.l	d2,-(a7)
	subq.l	#1,d2
	move.l	d2,-(a7)
	subq.l	#1,d2
	move.l	d2,-(a7)
	move.l	d0,d1
	addq.l	#1,d1
$markers
	bsr	vthree
	lea	12(a7),a7
$checks
	movem.l	(a7)+,d2-d7/a2-a6
	rts
vp_bad:	moveq	#-1,d0
	movem.l	(a7)+,d2-d7/a2-a6
	rts"
vprobesrc='extern int vprobe(int x);
extern int vprobe3(int x);
int vsum(int n, ...) { va_list ap; int i; int t; va_start(ap,n); t=0; for(i=0;i<n;i=i+1) t=t*10+va_arg(ap,int); va_end(ap); return t; }
int vthree(int a, int b, int c, ...) { va_list ap; int t; va_start(ap,c); t = a*10000 + b*1000 + c*100; t = t + va_arg(ap,int)*10; t = t + va_arg(ap,int); va_end(ap); return t; }
int main(){ putint(vprobe(1)); putint(vprobe(4)); putint(vprobe3(1)); putint(vprobe3(5)); return 0; }'
# vsum(3,1,2,3) = 123, vsum(3,4,5,6) = 456; vthree(1..5) = 12345, vthree(5..9) = 50000+6000+700+80+9
for m in "" "-largedata" "-peephole"; do
	run_case varprobe "$m" "$vprobesrc" '123\n456\n12345\n56789' "$vprobe"
done

# CALLEXT of variadic externals (step 5): hand-written callees in the style of the variadic
# library functions (printf with one named parameter, sprintf/sscanf with two). Only the named
# parameters may come in d0/d1; every "..." argument must be on the stack, from 4(a7) up, a
# double as 8 bytes (high long first). A "..." argument passed in d1 would shift the stack
# values and show in the result.
# xv(n, ...)       = n*100 + s1*10 + s2
# xv2(a, b, ...)   = a*1000 + b*100 + s1*10 + s2
# xvd(n, ...)      = n + 10 (high long of 2.5 at 4(a7)) + 100 (low long 0 at 8(a7)) + s3*1000
xvsrc='extern int xv(int n, ...);
extern int xv2(int a, int b, ...);
extern int xvd(int n, ...);
int main(){ putint(xv(1, 2, 3)); putint(xv2(1, 2, 3, 4)); putint(xvd(5, 2.5, 7)); return 0; }'
xvasm='
xv:	move.l	d2,-(a7)
	mulu.w	#100,d0
	move.l	8(a7),d2
	mulu.w	#10,d2
	add.l	d2,d0
	add.l	12(a7),d0
	move.l	(a7)+,d2
	rts
xv2:	movem.l	d1-d2,-(a7)
	mulu.w	#1000,d0
	mulu.w	#100,d1
	add.l	d1,d0
	move.l	12(a7),d2
	mulu.w	#10,d2
	add.l	d2,d0
	add.l	16(a7),d0
	movem.l	(a7)+,d1-d2
	rts
xvd:	cmpi.l	#$40040000,4(a7)
	bne.s	xvd1
	add.l	#10,d0
xvd1:	tst.l	8(a7)
	bne.s	xvd2
	add.l	#100,d0
xvd2:	move.l	d2,-(a7)
	move.l	16(a7),d2
	mulu.w	#1000,d2
	add.l	d2,d0
	move.l	(a7)+,d2
	rts'
for m in "" "-largedata"; do
	run_case callext_variadic "$m" "$xvsrc" '123\n1234\n7115' "$xvasm"
done

# Function labels carry no tc_ prefix, so a function named like a register must be rejected in every
# spelling: the assembler reads register names without regard to case. Ordinary names that only
# start like a register stay allowed.
for rn in sp Sp sP SP Pc pC Ccr cCR Usp Vbr Sfc D3 a7 A0 Fp0 fP7 FPCR; do
	count=$((count + 1))
	if ! "$QCC_P" "int $rn(int x){ return x; } int main(){ return $rn(1); }" > "$tmp/r.ir" 2>/dev/null ||
	   ! tail -1 "$tmp/r.ir" | grep -q '^OK'; then
		echo "FAIL  regabi regname $rn: frontend"; fail=1; continue
	fi
	if "$tmp/qir68k" "$tmp/r.ir" "$tmp/r.s68" 2>"$tmp/r.err" ||
	   ! grep -q "register name" "$tmp/r.err"; then
		echo "FAIL  regabi regname $rn: not rejected"; fail=1
	fi
done
for ok in spx pcb d8 a10 fp8 usps Ccrx; do
	count=$((count + 1))
	if ! "$QCC_P" "int $ok(int x){ return x; } int main(){ return $ok(1); }" > "$tmp/r.ir" 2>/dev/null ||
	   ! "$tmp/qir68k" "$tmp/r.ir" "$tmp/r.s68" 2>"$tmp/r.err"; then
		echo "FAIL  regabi regname $ok: wrongly rejected $(head -1 "$tmp/r.err")"; fail=1
	fi
done

if [ $fail -eq 0 ]; then
	echo "ok    regabi: $count runs on the emulated 68040 (register convention)"
	exit 0
fi
exit 1
