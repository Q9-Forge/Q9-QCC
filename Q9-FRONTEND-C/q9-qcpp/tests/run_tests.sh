#!/usr/bin/env bash
#-------------------------------------------------------------------------------------------------
# File:        run_tests.sh
#
# Description: Regression suite of qcpp: macros, #if evaluation, predefinitions, #include, #asm,
#              comments, pragmas, Q9 directives, line fidelity, line ends and error cases.
# Owner:       afoe / cla
# Version:     0.21
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-08-30| 0.10| Initial version                                                          | afoe
# 26-09-02| 0.11| CR line end cases                                                        | afoe
# 26-09-22| 0.12| Q9 directives #defos/#defmodul/#org/#section                             | afoe
# 26-11-29| 0.20| Header layout as in all files, comments, test names and test data in     | cla
#         |     | English                                                                  |
# 26-12-07| 0.21| C99 cases: -std=c99, empty macro arguments, placemarkers, _Pragma        | ada
#---------+-----+--------------------------------------------------------------------------+------
# The cases live IN this script on purpose instead of in file pairs next to
# it: seeing input and expected output right below each other is half the
# diagnosis for a preprocessor.
#
# Output is compared normalized (white space and line breaks collapsed) --
# except for the t_exact cases, which check line fidelity exactly.
set -uo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."
QCPP=${QCPP:-build/qcpp}
[ -x "$QCPP" ] || { echo "ERROR: $QCPP missing -- run 'make' first"; exit 2; }

TMP="$(mktemp -d /tmp/qcpp-test.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

ok=0
fail=0
failed_names=""

t_src() { cat > "$TMP/in.c"; }
# Line ends of the target and of DOS: on Q9 EVERY text line ends with CR.
t_src_cr() { tr '\n' '\r' > "$TMP/in.c"; }
t_src_crlf() { sed 's/$/\r/' > "$TMP/in.c"; }
t_exp() { cat > "$TMP/exp.txt"; }
t_file() { cat > "$TMP/$1"; }

norm() { tr '\t\n' '  ' < "$1" | tr -s ' ' | sed 's/^ //; s/ $//'; }

t_report() {
	local name="$1" verdict="$2"
	if [ "$verdict" = ok ]; then
		ok=$((ok + 1))
		printf '  ok    %s\n' "$name"
	else
		fail=$((fail + 1))
		failed_names="$failed_names
    $name"
		printf 'FAIL    %s\n' "$name"
	fi
}

# t_run <name> [options...]    -- normalized comparison
t_run() {
	local name="$1"; shift
	if ! "$QCPP" "$@" "$TMP/in.c" "$TMP/out.i" > "$TMP/msg.txt" 2>&1; then
		t_report "$name" fail
		printf '        qcpp aborted: %s\n' "$(cat "$TMP/msg.txt")"
		return
	fi
	if [ "$(norm "$TMP/out.i")" = "$(norm "$TMP/exp.txt")" ]; then
		t_report "$name" ok
	else
		t_report "$name" fail
		printf '        expected: %s\n' "$(norm "$TMP/exp.txt")"
		printf '        actual:   %s\n' "$(norm "$TMP/out.i")"
	fi
}

# t_exact <name> [options...]  -- byte-wise comparison
t_exact() {
	local name="$1"; shift
	if ! "$QCPP" "$@" "$TMP/in.c" "$TMP/out.i" > "$TMP/msg.txt" 2>&1; then
		t_report "$name" fail
		printf '        qcpp aborted: %s\n' "$(cat "$TMP/msg.txt")"
		return
	fi
	if cmp -s "$TMP/out.i" "$TMP/exp.txt"; then
		t_report "$name" ok
	else
		t_report "$name" fail
		diff -u "$TMP/exp.txt" "$TMP/out.i" | sed 's/^/        /' | head -20
	fi
}

# t_fail <name> <expected-text-fragment> [options...]
t_fail() {
	local name="$1" want="$2"; shift 2
	if "$QCPP" "$@" "$TMP/in.c" "$TMP/out.i" > "$TMP/msg.txt" 2>&1; then
		t_report "$name" fail
		printf '        qcpp succeeded, an abort was expected\n'
		return
	fi
	if grep -qF "$want" "$TMP/msg.txt"; then
		t_report "$name" ok
	else
		t_report "$name" fail
		printf '        expected: %s\n' "$want"
		printf '        reported: %s\n' "$(cat "$TMP/msg.txt")"
	fi
}

echo "=== qcpp regression suite ==="

# --------------------------------------------------------------- Macros ----
t_src <<'EOF'
#define LOG(...) __VA_ARGS__
LOG()
LOG(one)
LOG(1, 2, 3)
LOG((1, 2), 3)
EOF
t_exp <<'EOF'
one
1, 2, 3
(1, 2), 3
EOF
t_run "01a variadic-only arguments"

t_src <<'EOF'
#define DBG(fmt, ...) fmt, __VA_ARGS__
DBG("x", 1, 2)
DBG("x", )
EOF
t_exp <<'EOF'
"x", 1, 2
"x",
EOF
t_run "01b fixed and variadic arguments"

t_src <<'EOF'
#define STR(...) #__VA_ARGS__
STR(a, b + 1)
EOF
t_exp <<'EOF'
"a, b + 1"
EOF
t_run "01c stringize variadic arguments"

t_src <<'EOF'
#define INC(x) ((x) + 1)
#define APPLY(...) INC(__VA_ARGS__)
APPLY(4)
EOF
t_exp <<'EOF'
((4) + 1)
EOF
t_run "01d prescan and nested variadic expansion"

t_src <<'EOF'
#define DBG(fmt, ...) printf(fmt, ##__VA_ARGS__)
DBG("x")
DBG("x", 1, 2)
EOF
t_exp <<'EOF'
printf("x")
printf("x", 1, 2)
EOF
t_run "01e GNU comma elision"

t_src <<'EOF'
#define CAT(...) pre##__VA_ARGS__
CAT(fix)
EOF
t_exp <<'EOF'
prefix
EOF
t_run "01e1 token paste with variadic arguments"

t_src <<'EOF'
#define BAD(..., x) x
EOF
t_fail "01f ellipsis must be last" "... must be the final parameter"

t_src <<'EOF'
#define DBG(a, b, ...) a
DBG(1)
EOF
t_fail "01g too few fixed variadic parameters" "too few arguments"

t_src <<'EOF'
#define M(...) 1
#define M(x) 2
EOF
t_fail "01h variadic redefinition mismatch" "incompatible macro redefinition"

t_src <<'EOF'
#define N 42
int x = N;
EOF
t_exp <<'EOF'
int x = 42;
EOF
t_run "01 object-like macro"

t_src <<'EOF'
#define ADD(a,b) ((a)+(b))
int x = ADD(1,2);
EOF
t_exp <<'EOF'
int x = ((1)+(2));
EOF
t_run "02 function-like macro"

t_src <<'EOF'
#define A B
#define B C
#define C 7
int x = A;
EOF
t_exp <<'EOF'
int x = 7;
EOF
t_run "03 chain of macros"

t_src <<'EOF'
#define f(x) x + f(x)
int y = f(1);
EOF
t_exp <<'EOF'
int y = 1 + f(1);
EOF
t_run "04 self reference stays (blue paint)"

t_src <<'EOF'
#define STR(x) #x
char *a = STR(hello world);
char *b = STR("with \" inside");
EOF
t_exp <<'EOF'
char *a = "hello world";
char *b = "\"with \\\" inside\"";
EOF
t_run "05 # makes a string literal"

t_src <<'EOF'
#define CAT(a,b) a##b
#define N 4
int CAT(foo,bar) = CAT(N,2);
EOF
t_exp <<'EOF'
int foobar = N2;
EOF
t_run "06 ## pastes raw: CAT(N,2) is N2, not 42"

t_src <<'EOF'
#define STR(x) #x
#define XSTR(x) STR(x)
#define VAL 42
char *a = STR(VAL);
char *b = XSTR(VAL);
EOF
t_exp <<'EOF'
char *a = "VAL";
char *b = "42";
EOF
t_run "07 double expansion before #"

t_src <<'EOF'
#define EMPTY
#define P(x) [x]
int a = P();
int b = P(EMPTY);
EOF
t_exp <<'EOF'
int a = [];
int b = [];
EOF
t_run "08 empty argument"

# The replacement carries the line of the CALL (line 2), but the ";" is on
# line 3 in the source -- and it stays there, so that line numbers are
# preserved. The line break in between is intended.
t_src <<'EOF'
#define ADD(a,b) a+b
int x = ADD(1,
            2);
EOF
printf '\nint x = 1+2\n;\n' > "$TMP/exp.txt"
t_exact "09 call across a line break"

t_src <<'EOF'
#define LONG 1 + \
             2
int x = LONG;
EOF
t_exp <<'EOF'
int x = 1 + 2;
EOF
t_run "10 line continuation in the body"

t_src <<'EOF'
#define X 1
#undef X
#ifdef X
wrong
#endif
int x = 2;
EOF
t_exp <<'EOF'
int x = 2;
EOF
t_run "11 #undef"

t_src <<'EOF'
#define M(x) x
int a = M
;
EOF
t_exp <<'EOF'
int a = M ;
EOF
t_run "12 function-like macro without ( stays a name"

# ---------------------------------------------------------------- #if -----
t_src <<'EOF'
#if 1 + 2 * 3 == 7
yes
#endif
#if (1 + 2) * 3 == 7
no
#endif
#if 8 >> 2 == 2 && !0
also_yes
#endif
EOF
t_exp <<'EOF'
yes
also_yes
EOF
t_run "13 #if honors precedence"

t_src <<'EOF'
#define A 1
#if defined A && defined(A) && !defined B
yes
#endif
#if defined(B)
no
#endif
EOF
t_exp <<'EOF'
yes
EOF
t_run "14 defined in both spellings"

t_src <<'EOF'
#if 0
#if 1
deep_no
#endif
no
#elif 1
yes
#else
also_no
#endif
EOF
t_exp <<'EOF'
yes
EOF
t_run "15 #elif after nested #if"

t_src <<'EOF'
#if 0
this is "not valid C and not a closed string literal either
#nonsense
#endif
int x = 1;
EOF
t_exp <<'EOF'
int x = 1;
EOF
t_run "16 skipped branch is not evaluated"

t_src <<'EOF'
#if UNKNOWN
no
#endif
#if UNKNOWN == 0
yes
#endif
EOF
t_exp <<'EOF'
yes
EOF
t_run "17 unknown name is 0 (C89 3.8.1)"

t_src <<'EOF'
#if 'A' == 65 && '\n' == 10
yes
#endif
EOF
t_exp <<'EOF'
yes
EOF
t_run "18 character constants in #if"

t_src <<'EOF'
#if 0x10 == 16 && 010 == 8 && 1u == 1 && 2L == 2
yes
#endif
EOF
t_exp <<'EOF'
yes
EOF
t_run "19 number formats and suffixes in #if"

t_src <<'EOF'
#if 1 ? 2 : (1/0)
yes
#endif
EOF
t_exp <<'EOF'
yes
EOF
t_run "20 conditional operator"

# Unsigned arithmetic in #if. C89 3.8.1 requires evaluation in long/unsigned
# long with the usual arithmetic conversions -- signed arithmetic throughout
# decides ALL of these cases wrongly. "1 << 31" is not an exotic expression
# but a bit mask test.
t_src <<'EOF'
#if 0xFFFFFFFF > 0
a
#endif
#if 0xFFFFFFFFu > 0
b
#endif
#if 4294967295 > 0
c
#endif
#if 0x80000000 / 2 == 0x40000000
e
#endif
#if 0x80000000 >> 4 == 0x08000000
f
#endif
EOF
t_exp <<'EOF'
a
b
c
e
f
EOF
t_run "20a #if computes unsigned where C89 requires it"

# Counter check: WITHOUT an unsigned operand everything stays signed.
t_src <<'EOF'
#if -1 < 0
signed_ok
#endif
#if -1 > 0u
gemischt_unsigned
#endif
#if (-8 >> 1) == -4
arith_shift
#endif
#if -7 / 2 == -3
signed_div
#endif
EOF
t_exp <<'EOF'
signed_ok
gemischt_unsigned
arith_shift
signed_div
EOF
t_run "20b signed stays signed"

t_src <<'EOF'
#if 1 ? 0xFFFFFFFF : 0
yes
#endif
EOF
t_exp <<'EOF'
yes
EOF
t_run "20c conditional operator propagates unsignedness"

# WIDTH, not sign: qcpp computes in 32 bits because the target (Q9/68k) has a
# 32-bit long. "1 << 31" is negative there, so NO is the correct C89 answer.
# cc -E on the host differs here -- not because it computes better, but
# because macOS has a 64-bit long. This is a target decision and therefore
# fixed here.
t_src <<'EOF'
#if (1 << 31) > 0
host_64bit
#else
target_32bit
#endif
#if (1 << 30) > 0
thirty_positive
#endif
EOF
t_exp <<'EOF'
target_32bit
thirty_positive
EOF
t_run "20d #if computes in 32 bits (target width)"

# ------------------------------------------------------ Predefinitions ----
t_src <<'EOF'
#ifdef _OSK
compat_a
#endif
#ifdef _UCC
compat_b
#endif
#ifdef __STDC__
stdc
#endif
EOF
t_exp <<'EOF'
compat_a
compat_b
EOF
t_run "21 compatibility predefinitions"

# The Q9 tool chain's own identifiers: _Q9 = compiled with qcpp/QCC,
# _Q9OS = the target is Q9.
t_src <<'EOF'
#if defined(_Q9) && defined(_Q9OS)
int q9 = _Q9 + _Q9OS;
#endif
EOF
t_exp <<'EOF'
int q9 = 1 + 1;
EOF
t_run "21a _Q9 and _Q9OS are predefined"

t_src <<'EOF'
#ifdef _Q9
wrong
#endif
#ifdef _Q9OS
also_wrong
#endif
none
EOF
t_exp <<'EOF'
none
EOF
t_run "21b -nopredef also removes _Q9/_Q9OS" -nopredef

t_src <<'EOF'
#ifdef __STDC__
stdc
#endif
#ifdef _OSK
compat_a
#endif
EOF
t_exp <<'EOF'
stdc
compat_a
EOF
t_run "22 -ansi sets __STDC__" -ansi

t_src <<'EOF'
#ifdef _OSK
compat_a
#endif
otherwise
EOF
t_exp <<'EOF'
otherwise
EOF
t_run "23 -nopredef removes the compatibility macros" -nopredef

t_src <<'EOF'
#ifdef OWN
int a = OWN;
#endif
#ifdef GONE
wrong
#endif
EOF
t_exp <<'EOF'
int a = 5;
EOF
t_run "24 -D and -U" -DOWN=5 -DGONE -UGONE

# ----------------------------------------------------------- #include -----
t_file "head.h" <<'EOF'
#ifndef HEAD_H
#define HEAD_H
int from_head(void);
#endif
EOF
t_src <<'EOF'
#include "head.h"
#include "head.h"
int main(void) { return from_head(); }
EOF
t_exp <<'EOF'
int from_head(void);
int main(void) { return from_head(); }
EOF
t_run "25 #include with include guard" "-I$TMP"

t_file "angle.h" <<'EOF'
int angle;
EOF
t_src <<'EOF'
#include <angle.h>
int x;
EOF
t_exp <<'EOF'
int angle;
int x;
EOF
t_run "26 #include <...> through -I" "-I$TMP"

t_src <<'EOF'
#ifdef NEVER
#include "does-not-exist.h"
#endif
int x;
EOF
t_exp <<'EOF'
int x;
EOF
t_run "27 #include in a disabled branch is not opened"

t_file "with_if.h" <<'EOF'
#ifdef HERE
int in_head;
#endif
EOF
t_src <<'EOF'
#ifdef HERE
#include "with_if.h"
#endif
int x;
EOF
t_exp <<'EOF'
int in_head;
int x;
EOF
t_run "28 #include inside an #if branch" -DHERE "-I$TMP"

# ---------------------------------------------------------------- #asm ----
t_src <<'EOF'
#define ASMVAL 42
#asm
 move.l  #ASMVAL,d0     /* C comment is removed */
 nop                    * asm comment stays
#endasm
int c = 1;
EOF
t_exp <<'EOF'
#asm
move.l #42,d0
nop * asm comment stays
#endasm
int c = 1;
EOF
t_run "29 #asm: macro expands, move.l stays together"

t_src <<'EOF'
#ASM
 move.w #0x2700,sr
#ENDASM
int c = 1;
EOF
t_exp <<'EOF'
#asm
move.w #0x2700,sr
#endasm
int c = 1;
EOF
t_run "29a #ASM/#ENDASM upper case"

t_src <<'EOF'
#asm
 nop
#endasm
int c = 1;
EOF
t_exp <<'EOF'
nop
int c = 1;
EOF
t_run "30 -asm-strip" -asm-strip

t_src <<'EOF'
#asm
 dc.l $0515B007
#endasm
EOF
t_exp <<'EOF'
#asm
dc.l $0515B007
#endasm
EOF
t_run "31 #asm: assembler number stays one piece"

# --------------------------------------------------------- Miscellaneous ---
t_src <<'EOF'
int a/**/b;
int c/* multi-line
   continued */d;
EOF
t_exp <<'EOF'
int a b; int c d;
EOF
t_run "32 comment separates tokens"

# // is NOT part of C89 but is supported here because SDK files use it. It
# ends at the line end, does not swallow a directive on the next line, and
# is no comment inside a string literal.
t_src <<'EOF'
int a = 1;   // line comment
#define N 2  // also after a directive
int b = N;
char *s = "no // comment";
int c = 4;   // last line without a line break after it
EOF
t_exp <<'EOF'
int a = 1;
int b = 2;
char *s = "no // comment";
int c = 4;
EOF
t_run "32a line comment //"

t_src <<'EOF'
#define M 1 // comment is NOT part of the body
int x = M;
EOF
t_exp <<'EOF'
int x = 1;
EOF
t_run "32b // in a macro body"

# "#pragma once" is HONORED and therefore not passed through (cc -E does the
# same). Everything else passes through unchanged, including spacing.
t_src <<'EOF'
#pragma once
#pragma warning ( disable : 4114)
int x;
EOF
t_exp <<'EOF'
#pragma warning ( disable : 4114)
int x;
EOF
t_run "33 #pragma passes through unchanged (except once)"

# The case the difference test structurally could NOT see: it includes every
# header exactly once. That is why this test is here.
t_file "once_only.h" <<'EOF'
#pragma once
int once_only;
EOF
t_src <<'EOF'
#include "once_only.h"
#include "once_only.h"
#include <once_only.h>
int end_mark;
EOF
t_exp <<'EOF'
int once_only;
int end_mark;
EOF
t_run "33a #pragma once prevents double inclusion" "-I$TMP"

t_file "twice.h" <<'EOF'
int twice;
EOF
t_src <<'EOF'
#include "twice.h"
#include "twice.h"
EOF
t_exp <<'EOF'
int twice;
int twice;
EOF
t_run "33b without once a header is included twice" "-I$TMP"

t_src <<'EOF'
#DEFMODUL TYPE DRIVER rbf
#DEFMODUL NAME cfide
#DEFMODUL ORG 0xFFF80000
#ORG 0xFFF81000
#SECTION fast_ram 0x00001000
int main(void) { return 0; }
EOF
t_exp <<'EOF'
#defmodul TYPE DRIVER rbf
#defmodul NAME cfide
#defmodul ORG 0xFFF80000
#org 0xFFF81000
#section fast_ram 0x00001000
int main(void) { return 0; }
EOF
t_run "33c #DEFMODUL/#ORG/#SECTION directives"

t_src <<'EOF'
#DEFOS Q9
#DEFMODUL TYPE DRIVER rbf
int main(void) { return 0; }
EOF
t_exp <<'EOF'
#defos Q9
#defmodul TYPE DRIVER rbf
int main(void) { return 0; }
EOF
t_run "33d #DEFOS directive (lower case, before #DEFMODUL)"

t_src <<'EOF'
int a = __LINE__;
#define L __LINE__
int b = L;
EOF
t_exp <<'EOF'
int a = 1;
int b = 3;
EOF
t_run "34 __LINE__ refers to the use"

t_src <<'EOF'
char *d = __DATE__;
char *t = __TIME__;
EOF
t_exp <<'EOF'
char *d = "Jan  1 1970";
char *t = "00:00:00";
EOF
t_run "35 __DATE__/__TIME__ are fixed (reproducibility)"

t_src <<'EOF'
char *d = __DATE__;
EOF
t_exp <<'EOF'
char *d = "Sep  2 2026";
EOF
t_run "36 -fdate sets __DATE__" "-fdate=Sep  2 2026"

# Line fidelity: the output must carry the same line number as the source, so
# that the diagnostics of the next stage point to the right line.
t_src <<'EOF'
#define N 1
#if 0
gone
gone
#endif
int x = N;
EOF
printf '\n\n\n\n\nint x = 1;\n' > "$TMP/exp.txt"
t_exact "37 line fidelity: token is on line 6"

t_src <<'EOF'
#define N 1
#if 0
gone
#endif
int x = N;
EOF
printf '\nint x = 1;\n' > "$TMP/exp.txt"
t_exact "38 -min folds the gap" -min

t_src <<'EOF'
int x = 1;
EOF
t_exp <<'EOF'
#line 1 "IN"
int x = 1;
EOF
sed -i.bak "s|IN|$TMP/in.c|" "$TMP/exp.txt"
t_run "39 -lines emits a line marker" -lines

# ------------------------------------------------------------ Line ends ----
# The case that never occurs on the host and breaks EVERYTHING on the target:
# Q9 ends text lines with CR. Without CR handling the whole file is one line
# and the first #define swallows the rest as macro body -- this happened in
# the emulator on 2026-09-02 (input read, output empty).
t_src_cr <<'EOF'
#define N 40
#define ADD(a,b) ((a)+(b))
int x = ADD(N,2);
#if N == 40
int y = 1;
#endif
EOF
t_exp <<'EOF'
int x = ((40)+(2));
int y = 1;
EOF
t_run "39a Q9 line ends (CR)"

t_src_crlf <<'EOF'
#define N 7
int x = N;
EOF
t_exp <<'EOF'
int x = 7;
EOF
t_run "39b DOS line ends (CR+LF)"

# Line continuation with CR: the "\" precedes the CR, not an LF.
t_src_cr <<'EOF'
#define L 1 + \
2
int x = L;
EOF
t_exp <<'EOF'
int x = 1 + 2;
EOF
t_run "39c line continuation with CR line ends"

# ------------------------------------------------------------------ C99 ----
t_src <<'EOF2'
#ifdef __STDC__
stdc=__STDC__
#endif
#ifdef __STDC_VERSION__
version=__STDC_VERSION__
#endif
#if __STDC_VERSION__ >= 199901L
c99
#endif
EOF2
t_exp <<'EOF2'
stdc=1 version=199901L c99
EOF2
t_run "52 -std=c99 sets __STDC__ and __STDC_VERSION__" -std=c99

t_exp <<'EOF2'
stdc=1
EOF2
t_run "52a -std=c89 sets only __STDC__" -std=c89
t_run "52b -ansi sets only __STDC__" -ansi

t_exp <<'EOF2'
EOF2
t_run "52c without option neither is set"

t_src <<'EOF2'
#define F3(a, b, c) [a;b;c]
#define F2(a, b) [a;b]
#define F1(a) [a]
#define F0() [x]
#define V(a, ...) <a;__VA_ARGS__>
#define VO(...) <__VA_ARGS__>
#define S(a) #a
F3(1, , 3) F3(, , ) F2(, 2) F2(1, ) F1() F0()
V(1, ) V(, ) V(, 2, 3) VO() VO(, ) S()
EOF2
t_exp <<'EOF2'
[1;;3] [;;] [;2] [1;] [] [x]
<1;> <;> <;2, 3> <> <,> ""
EOF2
t_run "53 empty macro arguments"

t_src <<'EOF2'
#define C2(a, b) [a##b]
#define C3(a, b, c) [a##b##c]
#define PX(a) [x##a]
#define VC(a, ...) a##__VA_ARGS__
C2(, y) C2(x, ) C2(, ) C3(, , ) C3(a, , c) C3(, b, ) PX() PX(1)
VC(, z) VC(k, ) VC(k, 2)
EOF2
t_exp <<'EOF2'
[y] [x] [] [] [ac] [b] [x] [x1]
z k k2
EOF2
t_run "53a ## with empty operands (placemarkers)"

t_src <<'EOF2'
#define DO_PRAGMA(x) _Pragma(#x)
#define PACK1 DO_PRAGMA(pack(push, 1))
_Pragma("message(\"a \\\\ b\")")
PACK1
_Pragma ( "once" )
_Pragma(L"weak sym")
int x;
EOF2
t_exp <<'EOF2'
#pragma message("a \\ b")
#pragma pack(push, 1)
#pragma weak sym
int x;
EOF2
t_run "54 _Pragma direct, from a macro and wide"

t_src <<'EOF2'
#define P(x) _Pragma(#x)
int a;
P(one) int b;
_Pragma("two")
int c;
EOF2
printf '\nint a;\n#pragma one\nint b;\n#pragma two\nint c;\n' > "$TMP/exp.txt"
t_exact "54a _Pragma keeps the line count"

t_file once.h <<'EOF2'
_Pragma("once")
int h;
EOF2
t_src <<'EOF2'
#include "once.h"
#include "once.h"
EOF2
t_exp <<'EOF2'
int h;
EOF2
t_run "54b _Pragma(\"once\") prevents double inclusion" "-I$TMP"

t_src <<'EOF2'
#define X 1
X
Y
EOF2
printf '\n1\nY\n' > "$TMP/exp.txt"
t_exact "55 macro at the end of a line adds no empty line"

t_src <<'EOF2'
_Pragma(once)
EOF2
t_fail "56 _Pragma without a string literal" "_Pragma requires"

# --------------------------------------------------------------- Aborts ---
t_src <<'EOF'
#error Not like this
EOF
t_fail "40 #error aborts" "qcpp:"

t_src <<'EOF'
#if 1
int x;
EOF
t_fail "41 missing #endif" "not closed"

t_src <<'EOF'
#endif
EOF
t_fail "42 #endif without #if" "#endif without #if"

t_src <<'EOF'
#nonsense
EOF
t_fail "43 unknown directive" "unknown directive"

t_src <<'EOF'
#define P(a,b) a+b
int x = P(1);
EOF
t_fail "44 too few arguments" "too few arguments"

t_src <<'EOF'
#define P(a) a
int x = P(1,2);
EOF
t_fail "45 too many arguments" "too many arguments"

t_src <<'EOF'
#define CAT(a,b) a##b
int x = CAT(+,-);
EOF
t_fail "46 ## yields no token" "does not yield a single token"

t_src <<'EOF'
#if 1 +
x
#endif
EOF
t_fail "47 truncated #if expression" "#if"

t_src <<'EOF'
#if 1/0
x
#endif
EOF
t_fail "48 division by zero in #if" "division by zero"

t_src <<'EOF'
#asm
 nop
EOF
t_fail "49 #asm without #endasm" "#asm without #endasm"

t_src <<'EOF'
#include "really-does-not-exist.h"
EOF
t_fail "50 missing header" "not found"

# Deeply nested arguments: the prescan really recurses, and without its own
# limit the C stack would be the limit -- a crash instead of a diagnostic.
{
	printf '#define F(x) x\n'
	printf 'int y = '
	i=0; while [ $i -lt 400 ]; do printf 'F('; i=$((i + 1)); done
	printf '1'
	i=0; while [ $i -lt 400 ]; do printf ')'; i=$((i + 1)); done
	printf ';\n'
} > "$TMP/in.c"
# A DIAGNOSTIC is expected, not a specific one: with this form the argument
# buffer fills first (the raw argument is stored again on every level, i.e.
# quadratically); with tiny arguments the depth limit applies. Both matter
# equally: a clean abort instead of a crash.
t_fail "51 deep nesting aborts with a diagnostic" "qcpp: "

echo
echo "=== Summary ==="
echo "  $ok ok, $fail FAIL"
if [ "$fail" -gt 0 ]; then
	echo "  failed:$failed_names"
	exit 1
fi
exit 0
