#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:         test_int64.sh
#
# Description:  Run C test programs with long long and unsigned long long (C99) through qir68k on
#               an emulated 68040: unsigned division, remainder, right shift and comparison
#               (also with a divisor of 2^63 or more), zero extension of unsigned int, unsigned
#               conversions to and from double, and the signed operations as a regression. Uses
#               the scaffolding and the CPU runner of test_regabi.sh.
#               Needs the frontend (QCC_P, default Q9-FRONTEND-C/q9-qcir/build/qcir), vasm and
#               the Musashi sources of Q9-Flux; without them the test reports SKIP (77).
#               Overrides: QCC_P, VASM, MUSASHI_DIR.
# Owner:        cla / afoe
# Version:      0.10
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-12-08| 0.10| Initial version (package 2 of the C99 work: unsigned long long)          | ada
#---------+-----+--------------------------------------------------------------------------+------
set -u
here=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
repo=$(CDPATH= cd -- "$here/../.." && pwd)
QCC_P=${QCC_P:-$repo/Q9-FRONTEND-C/q9-qcir/build/qcir}
VASM=${VASM:-$repo/Q9-PARSEC/tools/vasmm68k_mot}
MUSASHI_DIR=${MUSASHI_DIR:-$repo/../Q9-Flux/Q9-Flux-68k/third_party/musashi}
CC=${CC:-cc}
SKIP=77

for need in "$QCC_P" "$VASM"; do
	if [ ! -x "$need" ]; then echo "SKIP  int64: $need missing"; exit $SKIP; fi
done
if [ ! -f "$MUSASHI_DIR/m68kcpu.c" ]; then echo "SKIP  int64: Musashi sources missing ($MUSASHI_DIR)"; exit $SKIP; fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/qir68k-int64.XXXXXX")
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
		echo "FAIL  int64 $name [$opts]: frontend"; fail=1; return
	fi
	# shellcheck disable=SC2086
	if ! "$tmp/qir68k" "$tmp/t.ir" "$tmp/t.s68" $opts 2>"$tmp/t.err"; then
		echo "FAIL  int64 $name [$opts]: backend: $(head -1 "$tmp/t.err")"; fail=1; return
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
	case "$first" in tc_start:*) ;; *) echo "FAIL  int64 $name [$opts]: tc_start is not the entry"; fail=1; return ;; esac
	if ! "$VASM" -Fbin -quiet -m68000 -m68881 -o "$tmp/run.bin" "$tmp/run.s68" >"$tmp/vasm.log" 2>&1; then
		echo "FAIL  int64 $name [$opts]: vasm"; head -5 "$tmp/vasm.log"; fail=1; return
	fi
	got=$("$emu/regabi_cpu" "$tmp/run.bin" 2>"$tmp/cpu.err")
	rc=$?
	if [ $rc -ne 0 ] || [ "$got" != "$exp" ]; then
		echo "FAIL  int64 $name [$opts]: got [$got] expected [$exp] $(cat "$tmp/cpu.err")"; fail=1
	fi
}

# run_modes <name> <C source> <expected output>: small and large data model and the peephole
# pass.
run_modes() {
	for m in "" "-largedata" "-peephole"; do
		run_case "$1" "$m" "$2" "$3"
	done
}

# unsigned long long: division (also by a divisor of 2^63 or more), remainder, comparison,
# right shift, multiplication, compound assignments; unsigned int widened with zero extension.
# Every 64-bit value is printed as two unsigned halves.
run_modes ullong 'unsigned long long a; unsigned long long b; unsigned long long x; unsigned long long y;
void ph(unsigned long long v){ putuint((unsigned int)(v >> 32)); putuint((unsigned int)v); }
int main(){ unsigned int u; long long s;
a = 18446744073709551615ULL; b = 3; ph(a / b); ph(a % 10); putint(a > 5);
b = 0x8000000000000001ULL; ph(a / b); ph(a % b); ph(a >> 4);
u = 4000000000U; s = u; putint(s > 0); ph(s);
x = 0xFFFFFFFFFFFFFF00ULL; putint(x > 0x7FFFFFFFFFFFFFFFULL); ph(x * 3);
y = x; y /= 7; ph(y); y = x; y %= 7; ph(y); y = x; y >>= 8; ph(y);
return 0; }' \
	'1431655765\n1431655765\n0\n5\n1\n0\n1\n2147483647\n4294967294\n268435455\n4294967295\n1\n0\n4000000000\n1\n4294967295\n4294966528\n613566756\n2454266989\n0\n5\n16777215\n4294967295'

# long long keeps its signed operations: truncating division, remainder with the sign of the
# dividend, arithmetic right shift, signed comparison.
run_modes sllong 'void ph(long long v){ putuint((unsigned int)(v >> 32)); putuint((unsigned int)v); }
int main(){ long long p; p = -7000000000LL; ph(p / 3); ph(p % 3); ph(p >> 3); putint(p < -5); return 0; }' \
	'4294967295\n1961633963\n4294967295\n4294967295\n4294967295\n3419967296\n1'

# Conversions with double: unsigned long long above 2^63 to double and back, a value with both
# halves at 2^31 or more, and the signed conversions (D2Q now covers the full 64-bit range).
run_modes ulldouble 'void ph(unsigned long long v){ putuint((unsigned int)(v >> 32)); putuint((unsigned int)v); }
int main(){ unsigned long long a; double d; long long s;
a = 0xC000000000000000ULL; d = (double)a; putint((int)(d / 1e18)); a = (unsigned long long)d; ph(a);
d = 9223372036854775808.0 * 1.5; a = (unsigned long long)d; ph(a);
d = 4294967295.0 * 4294967296.0 + 2147483648.0; a = (unsigned long long)d; ph(a);
s = -5; d = (double)s; putint((int)d);
d = -7000000000.5; s = (long long)d; ph(s); d = 123.9; s = (long long)d; putint((int)s); return 0; }' \
	'13\n3221225472\n0\n3221225472\n0\n4294967295\n2147483648\n-5\n4294967294\n1589934592\n123'

echo
if [ $fail -eq 0 ]; then
	echo "ok    int64: $count runs on the emulated 68040 (long long, unsigned long long)"
	exit 0
fi
exit 1
