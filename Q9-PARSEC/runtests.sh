#!/bin/sh
#-------------------------------------------------------------------------------------------------
# File:        runtests.sh
#
# Description: Build the parser generator and run the regression suite: parser tables, generated
#              C and 68k parsers, lexer mode, actions, the QCC frontend through qccvm, the 68k
#              and ARM64 backends, multi-file translation, the self-hosted QCC port of the
#              generator and #DEFMODUL.
# Owner:       afoe / cla
# Version:     0.61
#
# This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
#
# Edition History
#---------+-----+--------------------------------------------------------------------------+------
# Date    | Ver.| Description                                                              | By
#---------+-----+--------------------------------------------------------------------------+------
# 26-09-11| 0.10| English source header                                                    | afoe
# 26-11-25| 0.20| Strict warning diagnostics for test builds                               | afoe
# 26-11-29| 0.30| Header layout as in all files; comments and messages in English; English | cla
#         |     | work-file section names; checks with the external vendor assembler and   |
#         |     | linker removed                                                           |
# 26-12-01| 0.40| Kernel constructs (Q1-Q7), unsigned constants, extern arrays             | ada
# 26-12-02| 0.41| Review cases: 0U null pointer, static pointer init, one-row 2D sizeof,   | cla
#         |     | unsigned and lazy array-size evaluation                                  |
# 26-12-02| 0.42| Struct pointer arithmetic scaled by the struct size                      | cla
# 26-12-02| 0.43| Library path Q9-QCLIB/68k (moved from Q9-BACKEND-68K/q9-qclib)           | cla
# 26-12-03| 0.44| Extern wrapper under -largedata keeps the return address out of d7 (bug 14)| ada
# 26-12-03| 0.45| Struct field read as a value (s.a, p->a, g.a, s.t[i]) stays its address  | ada
# 26-12-03| 0.46| A declared putchar calls the library, only an undeclared one is built in | ada
# 26-12-05| 0.47| KNOWN_BUGS 15: short signed in the old cases, new cases for signed char, | cla
#         |     | unsigned short, globals, parameters, casts and returns                   |
# 26-12-05| 0.48| float is a 4-byte type: sizeof, layout, rounding of stores, casts and    | cla
#         |     | returns, initialized globals                                             |
# 26-12-05| 0.49| Structure assignment through a pointer or an index (KNOWN_BUGS 22)       | cla
# 26-12-06| 0.50| qir68k -regabi on an emulated 68040 (tests/test_regabi.sh of the backend) | ada
# 26-12-06| 0.51| Register convention is the only mode of qir68k (step 8): M4a, FUNC       | cla
#         |     | attributes and 17q check the names without tc_ and the register entry    |
# 26-12-07| 0.52| C99 inline/restrict frontend and inttypes.h preprocessing coverage       | isa
# 26-12-07| 0.53| C99 __func__ name, size, indexing, call and const tests                  | lucy
# 26-12-07| 0.54| C99 _Bool normalization, storage and stdbool integration                  | lucy
# 26-12-07| 0.55| C99 _Bool cast disambiguation after minus, dereference and address       | lucy
# 26-12-07| 0.56| C99 for-init declaration syntax and loop scope                          | lucy
# 26-12-07| 0.57| C99 flexible array member layout, access and diagnostics                | lucy
# 26-12-08| 0.58| unsigned long long and optional int after short/long through qccvm       | ada
# 26-12-08| 0.59| package 3: enums, constant-expression and address initializers, arrays of| ada
#         |     | structures; string literal in a global struct initializer now accepted   |
# 26-12-08| 0.60| ARM64 CALLEXT check: expects the call (no longer a rejection) and runs   | ada
#         |     | after the backend is built, no longer depending on an earlier run        |
# 26-12-08| 0.61| Pointers to arrays: global declaration, partial index, rows of           | ada
#         |     | structures, KNOWN_BUGS 19                                                |
# 26-12-30| 0.62| UTF-8 text in string literals, local arrays without a size                | cla
#---------+-----+--------------------------------------------------------------------------+------
cd "$(dirname "$0")" || exit 1
mkdir -p build
# The test suite builds the production backend source directly.
# Keeping one source avoids divergence between test and production builds.
QIR68K_SRC="${QIR68K_SRC:-../Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp}"
QIRARM64_SRC="${QIRARM64_SRC:-../Q9-BACKEND-ARM64/q9-qirarm64/src/qcc_arm64_backend_c.cpp}"

clang++ -std=c++17 -Wall -Wextra -Werror -o build/parsec src/parsec.cpp src/codegen.cpp || exit 1
cc -std=c11 -Wall -Wextra -Werror -x c -o build/qcc_backend "$QIR68K_SRC" || exit 1
tests/workfile_header_test.sh "$PWD/build/parsec" "$PWD/tests" || exit 1

fail=0

# 1) Test grammars with TESTS blocks (stack machine against the expected result)
for g in seqtest alttest blocktest opttest reptest numtest rangetest optalt multalt actiontest calcexpr actionrollback; do
	out=$(build/parsec "tests/$g" 2>&1)
	mm=$(echo "$out" | grep -c MISMATCH)
	pass=$(echo "$out" | grep "PASS ===")
	if [ "$mm" -ne 0 ]; then echo "FAIL  $g:"; echo "$out" | grep MISMATCH; fail=1
	else echo "ok    $g: $pass"; fi
done

# 2) Left-recursion detection (must trigger)
for g in leftrec leftrec2 opt_leftrec; do
	if build/parsec "tests/$g" 2>&1 | grep -q 'LEFT RECURSION'; then echo "ok    $g: left recursion detected"
	else echo "FAIL  $g: left recursion NOT detected"; fail=1; fi
done

# 3) Large example grammars (must not report left recursion; the known counts of
#    "undefined rule" messages come from commented-out low-level rules: oberon0 and
#    oberon07 are completely defined -> 0, modula2 36, java 33, ebnf 28).
for gc in ebnf:28 java:33 modula2:36 oberon0:0 oberon07:0; do
	g=${gc%:*}; expect=${gc#*:}
	out=$(build/parsec "data/$g" 2>&1)
	errs=$(echo "$out" | grep -c 'ERROR:')
	lr=$(echo "$out" | grep -c 'LEFT RECURSION')
	if [ "$lr" -ne 0 ]; then echo "FAIL  $g: wrong left-recursion report"; fail=1
	elif [ "$errs" -ne "$expect" ]; then echo "FAIL  $g: $errs ERRORS (expected $expect)"; fail=1
	else echo "ok    $g: $errs known messages"; fi
done

# 4) Code generation: compile the generated C parser and run the TESTS blocks of the
#    work file AGAINST THE GENERATED PARSER (the semantic twin of the 68k code -- same
#    AST walker, same structure). actiontest is deliberately not included: its
#    ROUTINE C writes additional output before OK/FAIL (see 7b).
for g in seqtest alttest blocktest opttest reptest numtest rangetest optalt multalt; do
	if [ ! -f "tests/${g}_p.c" ]; then echo "FAIL  codegen $g: tests/${g}_p.c missing"; fail=1; continue; fi
	if ! cc -w -o "build/${g}_p" "tests/${g}_p.c"; then echo "FAIL  codegen $g: C parser does not compile"; fail=1; continue; fi
	mm=0; n=0
	while IFS= read -r line; do
		t=${line#TEST \"}
		exp=${line##* }
		inp=${t%\" *}
		got=$("build/${g}_p" "$inp")
		n=$((n+1))
		if [ "$got" != "$exp" ]; then
			echo "FAIL  codegen $g: input \"$inp\" expected $exp, generated parser says $got"
			mm=1; fail=1
		fi
	done <<EOT
$(grep '^TEST ' "tests/$g.lextab")
EOT
	[ $mm -eq 0 ] && echo "ok    codegen $g: $n tests against the generated C parser"
done

# 5) Semantic advantage of the code generation path: for
#    s = [ "-" ] "a" | "b" .  the table wrongly accepts "-b" (a warned limit) --
#    the GENERATED parser must reject it (real backtracking per alternative).
build/parsec "tests/ambig" >/dev/null 2>&1
if cc -w -o build/ambig_p tests/ambig_p.c 2>/dev/null; then
	if [ "$(build/ambig_p -b)" = "FAIL" ] && [ "$(build/ambig_p -a)" = "OK" ]; then
		echo "ok    codegen ambig: '-b' correctly rejected, '-a' recognized"
	else
		echo "FAIL  codegen ambig: backtracking semantics violated"; fail=1
	fi
else
	echo "FAIL  codegen ambig: C parser missing or does not compile"; fail=1
fi

# 5b) LEXER mode: WHITESPACE + COMMENT LINE must work identically in the generated C
#     parser AND in the simulated 68k code (tests/lexcomment: num = digit {digit}
#     with TOKEN digit, comment "//").
build/parsec "tests/lexcomment" >/dev/null 2>&1
if cc -w -o build/lexcomment_p tests/lexcomment_p.c 2>/dev/null; then
	lcfail=0
	for r in "build/lexcomment_p" "python3 tools/s68sim.py tests/lexcomment.s68"; do
		[ "$($r '1 2 3' 2>&1)" = "OK" ] || { echo "FAIL  lexer ($r): '1 2 3'"; lcfail=1; }
		[ "$($r "$(printf '1 // foo\n2 3')" 2>&1)" = "OK" ] || { echo "FAIL  lexer ($r): comment line"; lcfail=1; }
		[ "$($r '1 x 3' 2>&1)" = "FAIL" ] || { echo "FAIL  lexer ($r): '1 x 3' wrongly OK"; lcfail=1; }
	done
	if [ $lcfail -eq 0 ]; then echo "ok    lexer lexcomment: WHITESPACE+COMMENT identical in C and 68k"
	else fail=1; fi
else
	echo "FAIL  lexer lexcomment: C parser missing or does not compile"; fail=1
fi

# 5c) LEXER mode: SEVERAL comment markers at the same time (docs/PARSEC_ARCHITECTURE.md section 4.2):
#     tests/multicomment configures "#" AND "//" as line comments and "/* */" AND
#     "(* *)" as block comments -- all four must work in C AND in the simulated 68k
#     code; an unquoted "x" stays an error.
build/parsec "tests/multicomment" >/dev/null 2>&1
if cc -w -o build/multicomment_p tests/multicomment_p.c 2>/dev/null; then
	mcfail=0
	for r in "build/multicomment_p" "python3 tools/s68sim.py tests/multicomment.s68"; do
		[ "$($r '1 2 3' 2>&1)" = "OK" ] || { echo "FAIL  multicomment ($r): '1 2 3'"; mcfail=1; }
		[ "$($r "$(printf '1 # hash\n2 3')" 2>&1)" = "OK" ] || { echo "FAIL  multicomment ($r): '#' comment"; mcfail=1; }
		[ "$($r "$(printf '1 // slash\n2 3')" 2>&1)" = "OK" ] || { echo "FAIL  multicomment ($r): '//' comment"; mcfail=1; }
		[ "$($r '1 /* C-Block */ 2 3' 2>&1)" = "OK" ] || { echo "FAIL  multicomment ($r): '/* */'-Block"; mcfail=1; }
		[ "$($r '1 (* Wirth-Block *) 2 3' 2>&1)" = "OK" ] || { echo "FAIL  multicomment ($r): '(* *)'-Block"; mcfail=1; }
		[ "$($r '1 x 3' 2>&1)" = "FAIL" ] || { echo "FAIL  multicomment ($r): '1 x 3' wrongly OK"; mcfail=1; }
	done
	if [ $mcfail -eq 0 ]; then echo "ok    lexer multicomment: 4 simultaneous comment markers identical in C and 68k"
	else fail=1; fi
else
	echo "FAIL  lexer multicomment: C parser missing or does not compile"; fail=1
fi

# 5d) Parsec's OWN source comment filter (comment(), src/parsec.cpp) -- not the
#     generated lexer of 5b/5c but the filtering of the .ebnf input itself. Two
#     opposite errors found on 2026-09-14:
#       host: a block comment in the MIDDLE of a line left exactly one character of
#             the rest of the line, the rest of the rule disappeared;
#       port: closing a MULTI-LINE comment moved the rest of the line to "index"
#             instead of the buffer start, so the comment text before the end marker
#             stayed.
#     A block comment followed only by the line end worked on both sides, so both
#     errors were invisible together. The test checks BOTH forms and compares the host
#     AND the QCC port against the same grammar. The port is compiled NATIVELY as C
#     for this (it is valid C89; only "putchar" and "true" are missing without
#     headers), so the equivalence can be checked without an emulator.
cmtdir=build/cmttest
cmtroot=$(pwd)
rm -rf "$cmtdir"; mkdir -p "$cmtdir"
{
	printf 'num = digit { digit } .\n'
	printf 'digit /* in the middle of the line */ = "0"~"9" .\n'
	printf '/* comment start\n   second line\n   end */ letter = "a"~"z" .\n'
} > "$cmtdir/cmt.ebnf"
cp "$cmtdir/cmt.ebnf" "$cmtdir/qcc.ebnf"
cmtfail=0
( cd "$cmtdir" && "$cmtroot/build/parsec" cmt ) >"$cmtdir/host.out" 2>&1
if [ ! -f "$cmtdir/cmt.lextab" ] || grep -q "grammar has errors" "$cmtdir/host.out"; then
	echo "FAIL  parsec comment filter (host): grammar with block comments not translated"; cmtfail=1
fi
{ printf 'int putchar(int c);\n#define true 1\n'; cat src-qcc/ebnf.tc; } > "$cmtdir/ebnf_native.c"
{ printf 'int putchar(int c);\n#define true 1\n'; cat src-qcc/codegen.tc; } > "$cmtdir/codegen_native.c"
if cc -w -o "$cmtdir/ebnfport" "$cmtdir/ebnf_native.c" "$cmtdir/codegen_native.c" 2>/dev/null; then
	( cd "$cmtdir" && ./ebnfport ) >"$cmtdir/port.out" 2>&1
	if [ ! -f "$cmtdir/qcc.lextab" ] || grep -q "grammar has errors" "$cmtdir/port.out"; then
		echo "FAIL  parsec comment filter (QCC port): grammar with block comments not translated"; cmtfail=1
	else
		# The only permitted difference is the generator name in line 2.
		for f in "$cmtdir/cmt.lextab" "$cmtdir/qcc.lextab"; do
			sed -e 's/generated by .*/generated by X/' "$f" > "$f.norm"
		done
		if ! cmp -s "$cmtdir/cmt.lextab.norm" "$cmtdir/qcc.lextab.norm"; then
			echo "FAIL  parsec comment filter: host and QCC port write different work files"; cmtfail=1
		fi
	fi
else
	echo "FAIL  parsec comment filter: QCC port (src-qcc/ebnf.tc+codegen.tc) does not compile natively"; cmtfail=1
fi
if [ $cmtfail -eq 0 ]; then
	echo "ok    parsec comment filter: block comment in the middle of a line and across lines, host and QCC port equal"
else
	fail=1
fi

# 6) Protection against an endless loop in the generated parser: the body of a
# repetition must not succeed without consuming input. The generator must refuse
# the output instead of generating a hanging C/68k parser.
out=$(build/parsec "tests/nullable_repeat" 2>&1)
if echo "$out" | grep -q "repetition has an empty body"; then
	echo "ok    codegen nullable_repeat: empty repetition rejected"
else
	echo "FAIL  codegen nullable_repeat: empty repetition not detected"; fail=1
fi

# 7) User text for semantic actions is part of the work file and must neither be
# lost on regeneration nor be interpreted by the EBNF parser.
build/parsec "tests/usercode" >/dev/null 2>&1
if grep -Fq 'ACTION C after s { frontend_emit_literal("a"); }' "tests/usercode.lextab" \
	&& grep -Fq 'ACTION M68K after s { bsr frontend_emit_literal_a }' "tests/usercode.lextab"; then
	echo "ok    workfile usercode: USER-CODE preserved unchanged"
else
	echo "FAIL  workfile usercode: USER-CODE lost/corrupted"; fail=1
fi

# 7b) ACTION/ROUTINE mechanism (docs/PARSEC_ARCHITECTURE.md section 5): tests/actiontest defines
#     "ACTION AFTER number CALL got_number" + ROUTINE C/M68K got_number in the
#     [USER-CODE] block. The generated C twin must REALLY call the routine when the
#     rule succeeds (start/end = recognized text); the 68k code must assemble the same
#     bsr without errors (checked separately by the assembler check below).
if cc -w -o build/actiontest_p tests/actiontest_p.c 2>/dev/null; then
	got=$(build/actiontest_p 123)
	if [ "$got" = "$(printf 'ACTION got_number: 123\nOK')" ]; then
		echo "ok    action actiontest: ROUTINE C is called with the correct text"
	else
		echo "FAIL  action actiontest: unexpected output: $got"; fail=1
	fi
else
	echo "FAIL  action actiontest: tests/actiontest_p.c missing or does not compile"; fail=1
fi

# 7c) ACTION/ROUTINE with REAL value computation: tests/calcexpr is an operator
#     precedence expression (expr = term {addop term}. term = factor {mulop factor}.);
#     the actions keep a global value stack in the ROUTINE C bodies (the mechanism has
#     no value return channel, see PARSEC_ARCHITECTURE.md section 5.6). Confirms precedence
#     (2+3*4=14) AND left associativity (10-2-3=5, not 11).
if cc -w -o build/calcexpr_p tests/calcexpr_p.c 2>/dev/null; then
	cefail=0
	[ "$(build/calcexpr_p '2+3*4')" = "$(printf 'RESULT: 14\nOK')" ] || { echo "FAIL  action calcexpr: 2+3*4 should give 14"; cefail=1; }
	[ "$(build/calcexpr_p '10-2-3')" = "$(printf 'RESULT: 5\nOK')" ] || { echo "FAIL  action calcexpr: 10-2-3 should give 5 (left-associative)"; cefail=1; }
	[ "$(build/calcexpr_p '6/3+1')" = "$(printf 'RESULT: 3\nOK')" ] || { echo "FAIL  action calcexpr: 6/3+1 should give 3"; cefail=1; }
	if [ $cefail -eq 0 ]; then echo "ok    action calcexpr: precedence and left associativity correct through the ACTION value stack"
	else fail=1; fi
else
	echo "FAIL  action calcexpr: tests/calcexpr_p.c missing or does not compile"; fail=1
fi

# 7d) Action rollback on backtracking (docs/PARSEC_ARCHITECTURE.md section 5.3): tests/actionrollback
#     (stmt = tag "1" | tag "2". tag = "T".) matches "tag" for "T2" first inside the
#     first alternative, which is discarded later, then again in the winning second
#     one -- WITHOUT rollback of the action log note_tag would fire twice instead of once.
if cc -w -o build/actionrollback_p tests/actionrollback_p.c 2>/dev/null; then
	got=$(build/actionrollback_p T2)
	if [ "$got" = "$(printf 'TAG#1\nOK')" ]; then
		echo "ok    action actionrollback: a discarded alternative does NOT fire its action permanently"
	else
		echo "FAIL  action actionrollback: TAG counter wrong (rollback missing): $got"; fail=1
	fi
else
	echo "FAIL  action actionrollback: tests/actionrollback_p.c missing or does not compile"; fail=1
fi

# 7e) Action rollback THROUGH RECURSION (docs/PARSEC_ARCHITECTURE.md section 5.3): tests/actionrollback2
#     (expr2 = "(" expr2 ")" "A" | "(" expr2 ")" "B" | leaf.) matches "leaf" inside a
#     NESTED expr2 call first in the discarded first alternative, then again in the
#     winning second one. Only the generated parser is checked here (the TABLE is
#     "PEG-committed" for this common prefix and rejects "(x)B" for a known, independent
#     reason, see tests/actionrollback2.lextab).
build/parsec "tests/actionrollback2" >/dev/null 2>&1
if cc -w -o build/actionrollback2_p tests/actionrollback2_p.c 2>/dev/null; then
	got=$(build/actionrollback2_p "(x)B")
	if [ "$got" = "$(printf 'LEAF#1\nOK')" ]; then
		echo "ok    action actionrollback2: rollback also works through recursion"
	else
		echo "FAIL  action actionrollback2: LEAF counter wrong: $got"; fail=1
	fi
else
	echo "FAIL  action actionrollback2: tests/actionrollback2_p.c missing or does not compile"; fail=1
fi
if command -v python3 >/dev/null; then
	got=$(python3 tools/s68sim.py tests/actionrollback2.s68 "(x)B" 2>&1)
	if [ "$got" = "OK" ]; then
		echo "ok    s68sim actionrollback2: backtracking with a common prefix correct in 68k code"
	else
		echo "FAIL  s68sim actionrollback2: '(x)B' expected OK, got $got"; fail=1
	fi
fi

# 7f) First interpreter test towards oberon0 (docs/PARSEC_ARCHITECTURE.md section 5.6): tests/miniOberon
#     (VAR declarations, assignment, expressions WITH variable references, a real symbol
#     table in the ROUTINE C bodies). It exposed the "entry before leading ws()" bug
#     (see PARSEC_ARCHITECTURE.md section 5.4): without the fix start/end of an ACTION would have been
#     shifted by the leading blank (visible only with an active [LEXER] block).
build/parsec "tests/miniOberon" >/dev/null 2>&1
if cc -w -o build/miniOberon_p tests/miniOberon_p.c 2>/dev/null; then
	got=$(build/miniOberon_p 'VAR x; y; z; BEGIN x := 2 + 3 * 4; y := x - 1; z := x * y END')
	exp=$(printf 'x = 14\ny = 13\nz = 182\n--- final state ---\nx = 14\ny = 13\nz = 182\nOK')
	if [ "$got" = "$exp" ]; then
		echo "ok    action miniOberon: declaration, assignment and variable references computed correctly"
	else
		echo "FAIL  action miniOberon: unexpected output:"; echo "$got"; fail=1
	fi
else
	echo "FAIL  action miniOberon: tests/miniOberon_p.c missing or does not compile"; fail=1
fi

# 8) Real language grammar: generated Oberon-0 parser (data/oberon0_p.c) WITH a
#    [LEXER] block (WHITESPACE + TOKEN ident/integer): correct programs with blanks,
#    word-boundary check (MODULEX is not MODULE + X). The cases with IF/WHILE/VAR work
#    ONLY on the code generation path (backtracking per alternative) -- the flat table
#    stays committed.
oberon0_cases() {
	runner=$1; name=$2; o0fail=0
	while IFS='|' read -r inp exp; do
		[ -z "$inp" ] && continue
		got=$($runner "$inp" 2>&1)
		if [ "$got" != "$exp" ]; then
			echo "FAIL  $name oberon0: \"$inp\" expected $exp, got $got"; o0fail=1; fail=1
		fi
	done <<'EOT'
MODULE m; END m|OK
MODULE t; VAR x : INTEGER; BEGIN x := 1 END t|OK
MODULE t; BEGIN x := y + 2 * z END t|OK
MODULE t; BEGIN IF x <= 1 THEN x := 2 END END t|OK
MODULE t; BEGIN WHILE x # 0 DO x := x - 1 END END t|OK
MODULE m; (* kommentar *) END m|OK
MODULE t; BEGIN (* setze x *) x := 1 END t|OK
MODULE m; (* unterminiert END m|FAIL
MODULE m; (* a (* geschachtelt *) c *) END m|OK
MODULE m; (* a (* b *) END m|FAIL
MODULEX m; END m|FAIL
MODULE m END m|FAIL
MODULE t; BEGIN x := END t|FAIL
EOT
	[ $o0fail -eq 0 ] && echo "ok    $name oberon0: 13 program tests (LEXER block incl. nested block comments)"
}
if cc -w -o build/oberon0_p data/oberon0_p.c 2>/dev/null; then
	oberon0_cases build/oberon0_p codegen
else
	echo "FAIL  codegen oberon0: C parser missing or does not compile"; fail=1
fi

# 9) 68k backend end to end: the generated assembly TEXT (.s68) is really executed by
#    tools/s68sim.py (typed a7 stack: return address vs. saved position -- stack leaks
#    in the generated code are a hard simulator error). Same TESTS blocks as for the C
#    twin, plus the Oberon-0 programs.
if command -v python3 >/dev/null; then
	# actionrollback/actionrollback2 are deliberately not here: empty TESTS blocks (the
	# table is "PEG-committed" for their common alternative prefix, see their .lextab) --
	# checked with dedicated checks further below instead.
	for g in seqtest alttest blocktest opttest reptest numtest rangetest optalt multalt actiontest calcexpr; do
		mm=0; n=0
		while IFS= read -r line; do
			t=${line#TEST \"}
			exp=${line##* }
			inp=${t%\" *}
			got=$(python3 tools/s68sim.py "tests/$g.s68" "$inp" 2>&1)
			n=$((n+1))
			if [ "$got" != "$exp" ]; then
				echo "FAIL  s68sim $g: input \"$inp\" expected $exp, 68k code says: $got"
				mm=1; fail=1
			fi
		done <<EOT
$(grep '^TEST ' "tests/$g.lextab")
EOT
		[ $mm -eq 0 ] && echo "ok    s68sim $g: $n tests against simulated 68k code"
	done
	oberon0_cases "python3 tools/s68sim.py data/oberon0.s68" s68sim
else
	echo "warn  s68sim: python3 not found -- 68k simulation skipped"
fi

# 10) Real assembler: all generated .s68 must assemble with vasm (Motorola syntax,
#     68000) without errors. tools/vasmm68k_mot is built locally from the vasm sources
#     and is not in the repository; when it is missing the check is skipped.
if [ -x tools/vasmm68k_mot ]; then
	vfail=0; vcnt=0
	for f in data/oberon0.s68 tests/*.s68; do
		[ -f "$f" ] || continue
		out=$(tools/vasmm68k_mot -Fbin -quiet -o /dev/null -m68000 "$f" 2>&1)
		vcnt=$((vcnt+1))
		if [ -n "$out" ]; then
			echo "FAIL  vasm $f:"; echo "$out" | head -5; vfail=1; fail=1
		fi
	done
	[ $vfail -eq 0 ] && echo "ok    vasm: $vcnt .s68 files assemble without errors (68000)"
else
	echo "warn  vasm: tools/vasmm68k_mot missing -- assembler check skipped"
fi

# 11) QCC: a language of its own -> stack IR -> qccvm (docs/PARSEC_ARCHITECTURE.md section 6).
#     Grammar qcc.ebnf + [USER-CODE] (Q9-FRONTEND-C/q9-qcir/data, the only copy) emit
#     stack IR; tools/qccvm executes the IR
#     (interpreter and reference oracle).
if command -v python3 >/dev/null 2>&1; then
	# build/parsec has a fixed internal buffer limit for the [USER-CODE] block
	# (USER_CODE_LEN in src/parsec.cpp). Excess text used to be truncated SILENTLY
	# (only a warning line on stdout, swallowed here), which once deleted three
	# ROUTINE C blocks from qcc.lextab without any build step failing.
	# USER_CODE_LEN was raised generously (128 KB -> 1 MB), AND the output is now
	# checked for "WARNING" instead of being swallowed.
	# The grammar lives only in the frontend; its parser is generated in build/qcc so that
	# parsec never writes into the source files.
	mkdir -p build/qcc
	cp ../Q9-FRONTEND-C/q9-qcir/data/qcc.ebnf ../Q9-FRONTEND-C/q9-qcir/data/qcc.lextab build/qcc/
	ebnfout=$(build/parsec build/qcc/qcc 2>&1)
	if echo "$ebnfout" | grep -q 'WARNING'; then
		echo "FAIL  qcc: build/parsec reports a truncation warning (see above) -- qcc.lextab was probably cut off!"
		echo "$ebnfout" | grep 'WARNING'
		fail=1
	fi
	if cc -w -o build/qcc_p build/qcc/qcc_p.c 2>/dev/null; then
		tcfail=0
		# The number of checked programs is COUNTED, not typed in: a fixed number
		# in the success message once drifted 39 programs away from reality.
		tccount=0
		tc_check() {
			tccount=$((tccount + 1))
			got=$(build/qcc_p "$1" 2>/dev/null | python3 tools/qccvm.py 2>/dev/null)
			exp=$(printf '%b' "$2")
			if [ "$got" != "$exp" ]; then
				echo "FAIL  qcc: [$1]"
				echo "        got: [$got]  expected: [$exp]"
				tcfail=1; fail=1
			fi
		}
		tc_check68() {
			tccount=$((tccount + 1))
			if build/qcc_p "$1" > /tmp/tc68_$$.ir 2>/dev/null && \
			   build/qcc_backend /tmp/tc68_$$.ir /tmp/tc68_$$.s68 >/dev/null 2>&1; then
				got=$(python3 tools/qcc68sim.py /tmp/tc68_$$.s68 2>/dev/null)
			else
				got="<translation error>"
			fi
			rm -f /tmp/tc68_$$.ir /tmp/tc68_$$.s68
			exp=$(printf '%b' "$2")
			if [ "$got" != "$exp" ]; then
				echo "FAIL  qcc(68k-Sim): [$1]"
				echo "        got: [$got]  expected: [$exp]"
				tcfail=1; fail=1
			fi
		}
		tc_check 'int helper(){ return sizeof(__func__); } int main(){ putint(sizeof(__func__)); putint(helper()); }' '5\n7'
		tc_check 'int len(const char *s){ int n=0; while(s[n]) n++; return n; } int main(){ const char *s=__func__; putint(__func__[0]); putint(s[3]); putint(len(__func__)); }' '109\n110\n4'
		tc_check 'int bar(){ putint(__func__[0]); return sizeof(__func__); } int foo(){ putint(__func__[0]); return bar(); } int main(){ putint(foo()); }' '102\n98\n4'
		tc_check '_Bool g=256; _Bool ret(int x){ return x; } int arg(_Bool b){ return b+1; } struct S{ _Bool flag; }; int main(){ int x=4; double d=0.5; _Bool a=256; _Bool p=&x; _Bool f=d; _Bool z=0.0; _Bool ar[4]; struct S s; _Bool m=2; _Bool n=3; s.flag=512; ar[1]=256; a=256; putint(sizeof(_Bool)); putint(g); putint(a); putint((_Bool)256); putint((_Bool)2); putint((_Bool)(-5)); putint((_Bool)0); putint(p); putint(f); putint(z); putint(arg(256)); putint(ret(256)); putint(s.flag); putint(ar[1]); putint(m+n); }' '1\n1\n1\n1\n1\n1\n0\n1\n1\n0\n2\n1\n1\n1\n2'
		tc_check 'int main(){ int sum=0; for(int i=0;i<5;i++) sum+=i; putint(sum); }' '10'
		tc_check 'int main(){ int sum=0; for(int i=0,j=10;i<3;i++,j--) sum+=i+j; putint(sum); }' '30'
		tc_check 'int main(){ int sum=0; for(int i=0;i<2;i++) sum+=i; for(int i=10;i<12;i++) sum+=i; putint(sum); }' '22'
		tc_check 'int main(){ int sum=0; for(int i=0;i<3;i++) for(int j=0;j<2;j++) sum+=i*10+j; putint(sum); }' '63'
		tc_check 'int main(){ int i=99; int sum=0; for(int i=0;i<3;i++) sum+=i; putint(sum); putint(i); }' '3\n99'
		tc_check 'int main(){ int sum=0; for(const char *p="abc";*p;p++) sum+=*p; putint(sum); }' '294'
		tc_check 'typedef int Idx; int main(){ int sum=0; for(Idx i=0;i<3;i++) sum+=i; putint(sum); }' '3'
		tc_check 'struct Packet{int len; char data[];}; int main(){ putint(sizeof(struct Packet)); }' '4'
		tc_check 'struct A{char tag; int vals[];}; int main(){ putint(sizeof(struct A)); }' '4'
		tc_check 'struct C{int n; char tag; char data[];}; int main(){ putint(sizeof(struct C)); }' '8'
		tc_check '#defmodel LP64
struct P{void *hdr; int vals[];}; int main(){ putint(sizeof(struct P)); }' '8'
		tc_check 'struct Packet{int len; char data[];}; int main(){ char mem[32]; struct Packet *p; char *q; p=(struct Packet*)mem; p->data[2]=65; q=p->data; q[2]=66; putint(p->data[2]); putint(q[2]); putint(*(&p->data[2])); }' '66
66
66'
		tc_check 'struct IV{int n; int items[];}; int main(){ char mem[32]; struct IV *p; p=(struct IV*)mem; p->items[1]=77; putint(p->items[1]); }' '77'
		tc_check 'struct SV{short n; short items[];}; int main(){ char mem[32]; struct SV *p; p=(struct SV*)mem; p->items[1]=55; putint(p->items[1]); }' '55'
		tc_check 'typedef struct{int n; char buf[];} Msg; int main(){ char mem[32]; Msg *p; p=(Msg*)mem; p->buf[1]=67; putint(p->buf[1]); }' '67'
		for bad in 'struct Bad1{char a[]; int x;}; int main(){ return 0; }' 'struct Bad2{char a[];}; int main(){ return 0; }' 'union Bad3{int x; char a[];}; int main(){ return 0; }' 'struct P{int n; char data[];}; int main(){ struct P *p; putint(sizeof(p->data)); }'; do
			if build/qcc_p "$bad" 2>&1 | grep -q '^SEMERR$'; then :
			else echo "FAIL  qcc: flexible array constraint not diagnosed [$bad]"; tcfail=1; fail=1; fi
		done
		echo 'ok    qcc: flexible array constraints rejected (not-last, alone, union, sizeof-member)'
		if build/qcc_p 'int main(){ for(int k=0;k<2;k++) {} return k; }' 2>&1 | grep -q '^SEMERR$'; then
			echo 'ok    qcc: for declaration ends after the loop'
		else
			echo 'FAIL  qcc: for declaration is visible after the loop'; tcfail=1; fail=1
		fi
		tc_check 'int main(){ int x=5; int *p=&x; putint((_Bool)-5); putint((_Bool)*p); putint((_Bool)&x); }' '1\n1\n1'
		tc_check 'int main(){ _Bool b=0; putint(b++); putint(b); putint(++b); putint(b); }' '0\n1\n1\n1'
		if build/qcc_p 'int main(){ __func__ = "x"; }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo 'ok    qcc: __func__ array binding is const'
		else
			echo 'FAIL  qcc: assignment to __func__ is not rejected'; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ __func__[0] = 97; }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo 'ok    qcc: __func__ elements are const'
		else
			echo 'FAIL  qcc: writing a __func__ element is not rejected'; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ const char *s=__func__; s[0]=97; }' 2>&1 | grep -q 'cannot assign through pointer to const'; then
			echo 'ok    qcc: __func__ decay preserves const element type'
		else
			echo 'FAIL  qcc: __func__ pointer decay loses const'; tcfail=1; fail=1
		fi
		if build/qcc_p 'int __func__; int main(){ return 0; }' 2>/dev/null | grep -q '^OK$'; then
			echo 'ok    qcc: __func__ is not predefined at file scope'
		else
			echo 'FAIL  qcc: file-scope __func__ handling'; tcfail=1; fail=1
		fi
		if cc -std=c89 -Wall -Wextra -Werror -o build/qcpp ../Q9-FRONTEND-C/q9-qcpp/src/qcpp.c && \
		   printf '#include <inttypes.h>\nint main(){ return sizeof(PRId8); }\n' > build/inttypes.c && \
		   build/qcpp -I../Q9-DEFS/include build/inttypes.c build/inttypes.i && \
		   build/qcc_p "$(cat build/inttypes.i)" > build/inttypes.ir && \
		   grep -q '^PUSH 2$' build/inttypes.ir && grep -q '^OK$' build/inttypes.ir; then
			echo 'ok    qcc: qcpp expands <inttypes.h> and qcir accepts the result'
		else
			echo 'FAIL  qcc: <inttypes.h> qcpp/qcir integration'; tcfail=1; fail=1
		fi
		printf '#include <stdbool.h>\nint main(){ bool ok=true; bool no=false; return ok+no; }\n' > build/stdbool.c
		if build/qcpp -I../Q9-DEFS/include build/stdbool.c build/stdbool.i 2>/dev/null && \
		   build/qcc_p "$(cat build/stdbool.i)" > build/stdbool.ir && grep -q '^OK$' build/stdbool.ir; then
			echo 'ok    qcc: qcpp expands <stdbool.h> and qcir accepts bool'
		else
			echo 'FAIL  qcc: <stdbool.h> qcpp/qcir integration'; tcfail=1; fail=1
		fi
		tc_check 'inline int f(int x){ return x; } static inline int g(int x){ return f(x); } inline static int h(int x){ return g(x); } extern inline int e(int x); int main(){ putint(h(4)); }' '4'
		tc_check 'struct S{ int * restrict p; }; typedef int * restrict P; extern int f(int * restrict p); int use(int * restrict p){ return *p; } int main(){ int x=4; int * restrict p; int * const restrict q=&x; p=&x; *p=*q; putint(use(p)); }' '4'
		tc_check 'int main(){ putint(2 + 3 * 4); }'                        '14'
		tc_check 'int main(){ putint(10 - 2 - 3); }'                       '5'
		tc_check 'int main(){ putint((2 + 3) * 4); }'                      '20'
		tc_check 'int main(){ putint(-5 + 8); }'                           '3'
		tc_check 'int main(){ putint(20 / 3); }'                           '6'
		tc_check 'int main(){ int x; x = 2 + 3 * 4; putint(x); int y = x - 1; putint(y); }' '14\n13'
		tc_check 'int main(){ int a; int b; a = 7; b = a * a; putint(b); }' '49'
		tc_check 'int main(){ int x = 40; /* comment */ putint(x + 2); }' '42'
		tc_check 'int main(){ putint(2 <= 3); putint(3 <= 3); putint(4 <= 3); }' '1\n1\n0'
		tc_check 'int main(){ int x = 3; if(x > 2) putint(11); else putint(22); }' '11'
		tc_check 'int main(){ int x = 1; if(x > 2) putint(11); else putint(22); }' '22'
		tc_check 'int main(){ int n = 5; int sum = 0; while(n > 0) { sum = sum + n; n = n - 1; } putint(sum); }' '15'
		tc_check 'int main(){ int n = 4; int sum = 0; while(n > 0) { if(n > 2) sum = sum + n; else sum = sum + 1; n = n - 1; } putint(sum); }' '9'
		tc_check 'int main(){ int sum=0; int i; for(i=0; i<5; i+=1) { sum += i; } putint(sum); }' '10'
		tc_check 'int main(){ int i=0; for(;;) { if(i>=3) break; putint(i); i+=1; } }' '0\n1\n2'
		tc_check 'int main(){ int i; int sum=0; for(i=0; i<10; i+=1) { if(i==5) break; if(i==2) continue; sum += i; } putint(sum); }' '8'
		tc_check 'int main(){ int n=0; int sum=0; do { sum += n; n += 1; } while(n<5); putint(sum); }' '10'
		tc_check 'int main(){ int i; int j; int count=0; for(i=0;i<3;i+=1){ j=0; while(j<10){ if(j==2) break; count += 1; j+=1; } } putint(count); }' '6'
		# Block scopes (2026-08-20): tcNames[] used to be FLAT per function -- a
		# declaration of the same name in a LATER block got a new slot, but every
		# access still hit the old one from the closed block (in the bootstrap
		# compiler this produced a null pointer in tcGlobalOne). The four cases check
		# both directions: hiding AND reappearance of the outer variable.
		tc_check 'int main(){ { int t = 5; putint(t); } { int t = 9; putint(t); } }' '5\n9'
		tc_check 'int main(){ int x = 1; { int x = 2; putint(x); } putint(x); }' '2\n1'
		tc_check 'int main(){ int a=1; putint(a); { int a=2; putint(a); { int a=3; putint(a); } putint(a); } putint(a); }' '1\n2\n3\n2\n1'
		tc_check 'int main(){ char buf[4]; buf[0]=65; buf[1]=32; buf[2]=66; buf[3]=0; { char* q = buf; while (*q == 65) q++; } { char* q = buf + 2; putchar(*q); } }' 'B'
		tc_check 'struct Point { int x; int y; }; int main(){ struct Point p; p.x = 3; p.y = 4; putint(p.x + p.y); }' '7'
		# SELF-REFERENTIAL STRUCTS (2026-09-16): "struct N { struct N *next; }"
		# reported "unknown struct or union 'N'" because the name was registered only
		# AFTER the body, so linked lists, trees and graphs could not be built.
		# tcStructPredeclare now enters the name BEFORE the body; the entry is
		# incomplete at first (no fields), which is enough because a POINTER to it
		# only needs the pointer size. A field of type "struct N" itself stays
		# rejected, so no infinite layout can arise.
		tc_check68 'struct N{int v; struct N *next;}; int main(){ struct N a; a.v=7; a.next=0; putint(a.v); }' '7'
		# the core idiom that self-reference is needed for
		tc_check68 'struct N{int v; struct N *n;}; int summe(struct N *p){ int s; s=0; while(p){ s=s+p->v; p=p->n; } return s; } int main(){ struct N a; struct N b; a.v=1;b.v=2; a.n=&b; b.n=0; putint(summe(&a)); }' '3'
		# an intermediate variable instead of a chained access: "a.n->v" does not
		# work, but that is a GENERAL limit that exists without self-reference too
		tc_check68 'struct N{int v; struct N *n;}; int main(){ struct N a; struct N b; struct N *p; a.v=1;b.v=2; a.n=&b; p=a.n; putint(p->v); }' '2'
		# CHAINED MEMBER ACCESS (2026-09-16): "p->n->v" failed SILENTLY -- the grammar
		# allowed only ONE member and the parser aborted with a bare "FAIL". The rule
		# now reads the chain so that tc_varref can see it. The grammar extension
		# ALONE would be a silent error (the branches of tc_varref would deliver the
		# ADDRESS instead of the value), hence the count and the diagnostic naming the
		# working form. The regression below ensures that the supported combinations
		# stay untouched -- especially "t[s.i]", where the dot is in the INDEX and does
		# not belong to the chain (bracket depth).
		tc_check 'struct S{int a;}; int main(){ struct S t[2]; int i; i=1; t[1].a=7; putint(t[i].a); }' '7'
		tc_check 'struct S{int a;}; int main(){ struct S t[2]; struct S *p; t[1].a=7; p=t; putint(p[1].a); }' '7'
		# KNOWN_BUGS 22 (2026-12-05): structure assignment through a pointer, an index on a pointer
		# and a pointer to an embedded structure copies the whole structure. Before, one 4-byte
		# store wrote the source ADDRESS (results like 104854000). 68k simulator only: qccvm keeps
		# typed cells and cannot model the byte copy.
		tc_check68 'struct S{int a; int c; int b;}; int main(){ struct S s; struct S t; struct S *p; s.a=1; s.c=2; s.b=3; t.a=0; t.c=0; t.b=0; p=&t; *p = s; putint(t.a*100+t.c*10+t.b); }' '123'
		tc_check68 'struct S{int a; int b;}; int main(){ struct S arr[3]; struct S s; struct S *q; int i; s.a=4; s.b=5; arr[2].a=0; arr[2].b=0; arr[1].a=9; q=arr; i=2; q[i] = s; putint(arr[2].a*10+arr[2].b+arr[1].a*100); }' '945'
		tc_check68 'struct I{int x; int y;}; struct O{int k; struct I in;}; int main(){ struct O o; struct O *p; struct I v; v.x=6; v.y=7; o.k=1; p=&o; p->in = v; putint(p->in.x*10+p->in.y+o.k*100); }' '167'
		tc_check 'struct S{int t[3];}; int main(){ struct S s; struct S *p; s.t[1]=7; p=&s; putint(p->t[1]); }' '7'
		tc_check 'struct S{int i;}; int main(){ int t[3]; struct S s; s.i=1; t[1]=7; putint(t[s.i]); }' '7'
		# POINTER TO ARRAY (2026-12-08): "T (*p)[N]" local and global. "p[i]" with fewer indexes
		# than dimensions is the ADDRESS of row i (before: a load of one element, type "char"
		# instead of "char *", which is also KNOWN_BUGS 19 for a two-dimensional parameter), all
		# indexes give the element, "p[i] + 1" steps by the row that is left, and "p[i][j].a"
		# reaches a member. The tables of qcir grow with exactly this form.
		tc_check 'int buf[12]; int main(){ int (*p)[4]; int i; for(i=0;i<12;i++) buf[i]=i; p=buf; putint(p[2][1]); putint(*(p[1]+3)); }' '9\n7'
		tc_check 'int buf[12]; int (*g)[4]; int f(int *r){ return r[3]; } int main(){ int i; for(i=0;i<12;i++) buf[i]=i; g=buf; g[2][0]=50; putint(g[2][0]); putint(f(g[1])); putint(buf[8]); }' '50\n7\n50'
		tc_check 'int buf[24]; int main(){ int (*c)[2][3]; int (*r)[3]; int i; for(i=0;i<24;i++) buf[i]=i; c=buf; r=c[1]; r=r+1; putint(r[0][2]); putint(c[3][1][2]); }' '11\n23'
		tc_check 'char t[4][8]; int g(char *s){ return s[1]; } int f(char b[4][8], int i){ return g(b[i]); } int main(){ t[2][1]=65; putint(f(t,2)); }' '65'
		tc_check 'struct S{int a; int b;}; struct S buf[6]; struct S (*g)[3]; int main(){ g=buf; g[1][2].b=7; buf[4].a=3; putint(buf[5].b); putint(g[1][2].b); putint(g[1][1].a); }' '7\n7\n3'
		tc_check68 'char buf[32]; char (*g)[8]; int main(){ char *s; g=buf; g[2][1]=66; g[3][0]=67; s=g[2]; putint(s[1]); putint(g[3][0]); putint(buf[24]); }' '66\n67\n67'
		if build/qcc_p 'int buf[8]; int (*g)[4]; int main(){ g=buf; g[1] = 0; }' 2>&1 | grep -q 'cannot assign to an array'; then
			echo 'ok    qcc: a row of a pointer to array is not assignable'
		else
			echo 'FAIL  qcc: assignment to a row of a pointer to array is not rejected'; tcfail=1; fail=1
		fi
		if build/qcc_p 'int buf[8]; int (*g)[4]; int main(){ g=buf; putint(g[1][2][3]); }' 2>&1 | grep -q 'dimension(s), but 3 index'; then
			echo 'ok    qcc: too many indexes on a pointer to array are reported'
		else
			echo 'FAIL  qcc: too many indexes on a pointer to array are not reported'; tcfail=1; fail=1
		fi
		# CHAINED MEMBER ACCESS, now EMITTED (2026-09-16). "p->n->v" is the idiom
		# linked lists are built with. The chain is generated in a function of its
		# own (tcEmitMemberChain) instead of hooking into the branches of tc_varref.
		# Pattern per step: PUSH offset / base / IPADD c, then LOADIND p for every
		# intermediate step and finally LOADIND <tag>. IPADD wants the counter below,
		# PADD the pointer -- hence the switch after the first step.
		tc_check68 'struct N{int v; struct N *n;}; int main(){ struct N a; struct N b; struct N *p; a.v=1;b.v=7; a.n=&b; p=&a; putint(p->n->v); }' '7'
		tc_check68 'struct N{int v; struct N *n;}; int main(){ struct N a; struct N b; struct N c; struct N *p; a.v=1;b.v=2;c.v=7; a.n=&b; b.n=&c; p=&a; putint(p->n->n->v); }' '7'
		tc_check 'struct A{int v;}; struct B{struct A *a;}; int main(){ struct A x; struct B b; x.v=7; b.a=&x; putint(b.a->v); }' '7'
		tc_check68 'struct N{int v; struct N *n;}; struct N g; int main(){ struct N b; b.v=7; g.n=&b; putint(g.n->v); }' '7'
		# and the TARGET side: the address stays and the store goes through
		# tcTargetIndirect -- otherwise "reading works, writing does not" would be a
		# confusing half state
		tc_check68 'struct N{int v; struct N *n;}; int main(){ struct N a; struct N b; struct N *p; a.n=&b; p=&a; p->n->v=7; putint(b.v); }' '7'
		tc_check68 'struct N{int v; struct N *n;}; int main(){ struct N a; struct N b; a.n=&b; a.n->v=7; putint(b.v); }' '7'
		tc_check 'union U{int i; union U *p;}; int main(){ union U u; u.i=7; putint(u.i); }' '7'
		# SEPARATE FORWARD DECLARATION (2026-09-16): "struct N;" without body is
		# valid C89 and failed SILENTLY. It only registers the NAME, which
		# tc_structbegin does anyway (tcStructPredeclare). An entry WITHOUT fields
		# counts as incomplete and may be COMPLETED by the later definition; only an
		# entry WITH fields is a second definition and an error.
		tc_check 'struct N; int main(){ putint(1); }' '1'
		tc_check 'struct N; int main(){ struct N *p; p=0; putint(1); }' '1'
		tc_check 'struct N; struct N{int v;}; int main(){ struct N a; a.v=7; putint(a.v); }' '7'
		# mutual reference -- the idiom the separate forward declaration is needed
		# for
		tc_check 'struct A; struct B{int n; struct A *a;}; struct A{int v;}; int main(){ struct B b; b.n=7; putint(b.n); }' '7'
		tc_check 'struct A; struct B{struct A *a;}; struct A{int v;}; int main(){ struct A x; struct B b; struct A *p; x.v=9; b.a=&x; p=b.a; putint(p->v); }' '9'
		tc_check 'union U; union U{int i;}; int main(){ union U u; u.i=7; putint(u.i); }' '7'
		# STRUCT WITH INITIALIZER LIST (2026-09-16): "struct S s = {1,2};". Before,
		# "scalar cannot use array initializer" was reported. Implemented as a
		# sequence of field stores, exactly like "s.a=1; s.b=2;". C89 3.5.7: fewer
		# values than fields are allowed, more are an error.
		tc_check 'struct S{int a; int b;}; int main(){ struct S s = {1,2}; putint(s.a*10+s.b); }' '12'
		tc_check 'struct S{int a; int b;}; int main(){ struct S s = {7}; putint(s.a); }' '7'
		tc_check68 'struct S{char a; int b;}; int main(){ struct S s = {65,300}; putint(s.a*1000+s.b); }' '65300'
		tc_check 'struct S{int a; int b;}; int main(){ struct S s = {1,2}; struct S t; t=s; putint(t.b); }' '2'
		tc_check 'struct S{int a;}; int f(struct S s){ return s.a; } int main(){ struct S s = {9}; putint(f(s)); }' '9'
		# STRUCT FIELD AS A VALUE (2026-12-03): a field that is itself a struct (s.a, p->a, g.a,
		# s.t[i]) was loaded with LOADIND, so its first word was taken as the address to copy
		# from (inet_ntoa(sa.sin_addr) printed 0.0.0.0 or ended with a bus error). A struct
		# value is its address. Wrong code gives 0 here; checked on the 68k simulator because
		# qccvm does not follow a copy from an address inside a local struct.
		P='struct A{int v;}; struct B{int k; struct A a;}; int f(struct A x){ return x.v; }'
		tc_check68 "$P int main(){ struct B b; b.k=1; b.a.v=7; putint(f(b.a)); }" '7'
		tc_check68 "$P int main(){ struct B b; struct B *p; p=&b; b.a.v=7; putint(f(p->a)); }" '7'
		tc_check68 "$P struct B g; int main(){ g.a.v=7; putint(f(g.a)); }" '7'
		tc_check68 "$P int main(){ struct B b; struct A x; b.a.v=7; x = b.a; putint(x.v); }" '7'
		tc_check68 "$P struct C{struct A t[2];}; int main(){ struct C c; struct A *q; q = c.t; q[1].v = 7; putint(f(c.t[1])); }" '7'
		# GLOBAL STRUCT INITIALIZER (2026-09-16): "struct S g = {1,2};". The block is
		# a char array, an int field occupies FOUR bytes in it -- and only the BACKEND
		# knows their order (68k big-endian, ARM64 little-endian). Hence the opcode
		# GINITAT (byte offset + type tag + value) instead of four GINIT from the
		# frontend.
		tc_check 'struct S{int a; int b;}; struct S g={1,2}; int main(){ putint(g.a*10+g.b); }' '12'
		tc_check 'struct S{int a; int b;}; struct S g={7}; int main(){ putint(g.a); }' '7'
		# tc_check68 (qcc68sim.py) cannot check this case: qcc68sim maps global
		# dc.b data as SINGLE byte entries, and "move.l (a0),d0" at a NOT 4-byte
		# aligned offset (here 2) reads only ONE of them instead of combining four
		# bytes -- the same kind of model limit as in qccvm.py. Confirmed correct on
		# real 68030 hardware (65300, 2026-09-17); regression protection is in
		# tools/test_struct_68k.c.
		tc_check 'struct S{int a;}; static struct S g={9}; int main(){ putint(g.a); }' '9'
		tc_check 'struct S{int a; int b;}; struct S g={1,2}; int main(){ struct S t; t=g; putint(t.b); }' '2'
		tc_check 'struct Point { int x; int y; }; int main(){ struct Point p; p.x = 10; p.y = p.x * 2; putint(p.y); }' '20'
		tc_check 'struct Pair { char a; char b; }; int main(){ struct Pair pr; pr.a = 65; pr.b = 66; putchar(pr.a); putchar(pr.b); }' 'AB'
		tc_check68 'struct Mixed { char a; int b; char c; }; int main(){ struct Mixed m; m.a = 1; m.b = 1000; m.c = 2; putint(m.b); putchar(m.a + 64); putchar(m.c + 64); }' '1000\nAB'
		tc_check68 'struct Mixed { char a; int b; }; int main(){ struct Mixed m; m.a = 1; m.b = 100; m.b += 5; m.a += 1; putint(m.b); putchar(m.a + 64); }' '105\nB'
		tc_check 'typedef int MyInt; int main(){ MyInt a = 5; MyInt b = 7; putint(a + b); }' '12'
		tc_check 'typedef int* IntPtr; int main(){ int x = 42; IntPtr p = &x; putint(*p); }' '42'
		tc_check68 'typedef struct { char a; int b; } Mixed; int main(){ Mixed m; m.a = 1; m.b = 1000; putint(m.b + m.a); }' '1001'
		tc_check68 'typedef struct { char a; int b; } Mixed; int main(){ putint(sizeof(struct Mixed)); }' '6'
		tc_check 'enum Color { RED, GREEN, BLUE }; int main(){ putint(RED); putint(GREEN); putint(BLUE); }' '0\n1\n2'
		tc_check 'enum Color { RED, GREEN, BLUE }; int main(){ int c = GREEN; if (c == GREEN) putint(1); else putint(0); putint(BLUE - RED); }' '1\n2'
		if build/qcc_p 'enum A { X, Y }; enum B { X, Z }; int main(){ putint(X); }' 2>&1 | grep -q 'duplicate enum constant'; then
			echo "ok    qcc: duplicate enum constant is diagnosed"
		else
			echo "FAIL  qcc: enum diagnostic missing"; tcfail=1; fail=1
		fi
		tc_check 'int main(){ putint(sizeof(int)); putint(sizeof(char)); putint(sizeof(bool)); putint(sizeof(unsigned int)); }' '4\n1\n1\n4'
		tc_check 'struct Point { int x; int y; }; int main(){ putint(sizeof(struct Point)); }' '8'
		tc_check 'int main(){ int i=5; putint(i++); putint(i); }' '5\n6'
		tc_check 'int main(){ int i=5; putint(++i); putint(i); }' '6\n6'
		tc_check 'int main(){ int i=5; putint(i--); putint(i); putint(--i); putint(i); }' '5\n4\n3\n3'
		tc_check 'int main(){ int sum=0; int i; for(i=0;i<5;i++){ sum += i; } putint(sum); }' '10'
		tc_check 'int main(){ int x=5; putint(- -x); putint(-(-x)); putint(x - -1); }' '5\n5\n6'
		tc_check 'int counter=0; int main(){ counter++; counter++; putint(counter); }' '2'
		tc_check 'int main(){ char c=65; c++; putchar(c); }' 'B'
		tc_check 'int main(){ int i=0; i++; i++; i++; putint(i); }' '3'
		tc_check 'int main(){ int x=2; switch(x){ case 1: putint(11); break; case 2: putint(22); break; default: putint(99); } }' '22'
		tc_check 'int main(){ int x=5; switch(x){ case 1: putint(11); break; case 2: putint(22); break; default: putint(99); } }' '99'
		tc_check 'int main(){ int x=5; switch(x){ case 1: putint(11); break; case 2: putint(22); } putint(1); }' '1'
		tc_check 'int main(){ int x=2; switch(x){ case 1: case 2: putint(12); break; case 3: putint(3); } }' '12'
		tc_check 'enum Color { RED, GREEN, BLUE }; int main(){ int c=GREEN; switch(c){ case RED: putint(0); break; case GREEN: putint(1); break; case BLUE: putint(2); } }' '1'
		tc_check 'int main(){ int x=-1; switch(x){ case -1: putint(99); break; case 0: putint(0); } }' '99'
		tc_check 'int main(){ int i=0; int n=0; while(i<3){ switch(i){ case 1: break; default: n+=1; } i+=1; } putint(n); }' '2'
		tc_check 'int main(){ int i=0; int sum=0; while(i<5){ i+=1; switch(i){ case 3: continue; } sum+=i; } putint(sum); }' '12'
		# COMMA OPERATOR in the for header and in a statement (2026-09-15). It worked
		# in a parenthesized expression already; exactly these two places were
		# missing and caused a SILENT parse abort. The first case runs exactly three
		# times (0/5 -> 1/4 -> 2/3 -> end) and is right only when BOTH step
		# expressions take effect.
		tc_check 'int main(){ int i; int j; int n; n=0; for(i=0,j=5;i<j;i++,j--){ n=n+1; } putint(n); }' '3'
		tc_check 'int main(){ int i; int j; j=0; for(i=0,j=5;i<1;i++){ ; } putint(j); }' '5'
		tc_check 'int main(){ int i; int j; j=0; for(i=0;i<3;i++,j++){ ; } putint(j); }' '3'
		# IN A STATEMENT ("i = 1, j = 2;") IT STAYS OPEN on purpose: the grammar
		# change for it (an action on assignItem instead of assignStmt) kept the
		# suite and the host run green but broke the SELF-HOSTED compiler on the
		# 68030 (it produced a garbage label number and dropped a STOREP; on the host
		# fresh memory happens to be zero). The for header below carries the benefit,
		# the statement form hardly -- so it was withdrawn instead of building in a
		# hard-to-find error. See docs/KNOWN_BUGS.md in the repository root.
		# What worked before must keep working: the classic for, chained assignment
		# and a comma in an ARGUMENT LIST (that is not an operator).
		tc_check 'int main(){ int i; int n; n=0; for(i=0;i<10;i++){ n=n+1; } putint(n); }' '10'
		tc_check 'int main(){ int i; int j; i=j=5; putint(i); }' '5'
		tc_check 'int f(int a,int b){ return a+b; } int main(){ putint(f(2,3)); }' '5'
		# FALL-THROUGH (C89 3.6.4.2), fixed 2026-09-15. Before, it ran SILENTLY
		# wrong: the body jumped unconditionally to the switch end, the result was
		# simply too small. The expected values discriminate: 7 is 1+2+4 and only
		# comes out with fall-through OVER THREE steps; 6 is 2+4, i.e. entry in the
		# middle of the chain.
		tc_check 'int main(){ int r=0; switch(1){ case 1: r=1; case 2: r=r+2; break; default: r=9; } putint(r); }' '3'
		tc_check 'int main(){ int r=0; switch(1){ case 1: r=r+1; case 2: r=r+2; case 3: r=r+4; break; } putint(r); }' '7'
		tc_check 'int main(){ int r=0; switch(2){ case 1: r=r+1; case 2: r=r+2; case 3: r=r+4; break; } putint(r); }' '6'
		# break must still prevent the fall-through -- otherwise the fix would only
		# be a different kind of error.
		tc_check 'int main(){ int r=0; switch(1){ case 1: r=1; break; case 2: r=r+2; break; } putint(r); }' '1'
		tc_check 'int main(){ int r=0; switch(1){ case 1: r=5; break; default: r=99; } putint(r); }' '5'
		# fall-through into the default body, and the last case without break
		tc_check 'int main(){ int r=0; switch(1){ case 1: r=1; default: r=r+8; } putint(r); }' '9'
		tc_check 'int main(){ int r=0; switch(2){ case 1: r=1; case 2: r=3; } putint(r); }' '3'
		tc_check 'int main(){ int r=0; switch(7){ case 1: r=1; default: r=9; } putint(r); }' '9'
		tc_check 'int main(){ int x=321; putint((char)x); }' '65'
		tc_check 'int main(){ char c=65; putint((int)c); }' '65'
		tc_check 'int main(){ int x=5; int y=0; putint((bool)x); putint((bool)y); }' '1\n0'
		tc_check 'int main(){ int x=5; putint((x)); putint((x)+1); }' '5\n6'
		tc_check 'int main(){ int a=2; int b=3; putint((a+b)*2); }' '10'
		tc_check 'int main(){ putint((int)sizeof(char)); }' '1'
		# bool is an arithmetic and therefore scalar type and is valid as a cast
		# operand (C89 3.3.4). Rejected until 2026-09-01 because tcIsInteger()
		# excludes 'b' -- regression test:
		tc_check 'int main(){ bool b = true; putint((int)b); }' '1'
		# C89 3.3.4 requires only a SCALAR operand type, and pointers are scalar, so
		# (int)p must not be rejected (the bootstrap parser needs pointer casts such
		# as (char*)actionLog). The test therefore checks an operand that is REALLY
		# not scalar and requires a diagnostic: a void expression.
		if build/qcc_p 'void f(){} int main(){ putint((int)f()); }' 2>&1 | grep -q 'cast expects scalar'; then
			echo "ok    qcc: non-scalar cast operand (void) is diagnosed"
		else
			echo "FAIL  qcc: cast diagnostic missing"; tcfail=1; fail=1
		fi
		tc_check 'int main(){ char line[80]; putint(sizeof(line)); }' '80'
		tc_check 'int main(){ int x; putint(sizeof(x)); }' '4'
		tc_check 'int g[10]; int main(){ putint(sizeof(g)); }' '40'
		# double AS A TYPE (2026-09-16, first step of floating point): declaration,
		# sizeof and struct layout. No arithmetic yet. A double is aligned to 2 bytes
		# (68k word alignment), not to 8 -- otherwise "struct { char c; double d; }"
		# would be 16 instead of 10 bytes and would not match the target ABI.
		tc_check 'int main(){ putint(sizeof(double)); }' '8'
		# HEX AND SUFFIXES IN GLOBAL INITIALIZERS (2026-09-16): initNumber read only
		# decimal digits, so "unsigned long t[] = {0x7FF00000UL};" failed SILENTLY.
		# The expected values exclude the decimal reading: 0x10 read as decimal
		# would be 10.
		tc_check 'int t[] = { 0x10, 0x20 }; int main(){ putint(t[0]); }' '16'
		tc_check 'int t[] = { 0x10, 0x20 }; int main(){ putint(t[1]); }' '32'
		tc_check 'int t[] = { 1U, 2L, 3UL }; int main(){ putint(t[2]); }' '3'
		tc_check 'unsigned long t[] = { 0x7FF00000UL }; int main(){ putint((int)(t[0] >> 20)); }' '2047'
		tc_check 'int t[] = { -0x10, 5 }; int main(){ putint(t[0]); }' '-16'
		# lower-case hex digits and mixed spelling
		tc_check 'int t[] = { 0xabc }; int main(){ putint(t[0]); }' '2748'
		tc_check 'int t[] = { 0XAB }; int main(){ putint(t[0]); }' '171'
		# decimal initializers must be unchanged
		tc_check 'int t[] = { 10, -20 }; int main(){ putint(t[1]); }' '-20'
		# ARRAY AS STATIC LOCAL (2026-09-16): "static int a[4];" inside a function
		# matched no grammar rule and failed SILENTLY. Internally such an array is the
		# same as an invisible global: block storage through GARRAY.
		tc_check 'int f(void){ static int a[4]; a[0]=7; return a[0]; } int main(){ putint(f()); }' '7'
		# the actual purpose of static: the content survives the call
		tc_check 'int f(void){ static int a[2]; a[0]=a[0]+1; return a[0]; } int main(){ f(); f(); putint(f()); }' '3'
		tc_check 'int f(void){ static int a[3]; return a[2]; } int main(){ putint(f()); }' '0'
		tc_check 'int f(void){ static char b[8]; b[3]=65; return b[3]; } int main(){ putint(f()); }' '65'
		tc_check 'int f(int i){ static int a[4]; a[i]=i*10; return a[i]; } int main(){ putint(f(3)); }' '30'
		# two arrays must not overlap
		tc_check 'int f(void){ static int a[2]; static int b[2]; a[0]=1; b[0]=2; return a[0]+b[0]; } int main(){ putint(f()); }' '3'
		tc_check 'int f(void){ static int a[0x10]; a[15]=9; return a[15]; } int main(){ putint(f()); }' '9'
		tc_check 'int f(void){ static int a[4]; return (int)sizeof(a); } int main(){ putint(f()); }' '16'
		# an initializer on it is REPORTED, not swallowed as a scalar value
		if build/qcc_p 'int f(void){ static int a[3] = 0; return a[0]; } int main(){ putint(f()); }' 2>&1 | grep -qF 'static local array initializers are not supported'; then
			echo "ok    qcc: initializer on a static local array is reported"
		else
			echo "FAIL  qcc: initializer on a static local array fails silently"; tcfail=1; fail=1
		fi
		# a static local struct is still not implemented -- but REPORTED
		if build/qcc_p 'struct S { int n; }; int f(void){ static struct S s; return s.n; } int main(){ putint(f()); }' 2>&1 | grep -qF 'static struct locals not yet supported'; then
			echo "ok    qcc: local static struct is reported"
		else
			echo "FAIL  qcc: local static struct fails silently"; tcfail=1; fail=1
		fi
		tc_check 'struct A { double d; int i; }; int main(){ putint(sizeof(struct A)); }' '12'
		tc_check 'struct B { int i; double d; }; int main(){ putint(sizeof(struct B)); }' '12'
		# the other base types must not shift because of this
		tc_check 'int main(){ putint(sizeof(int)); }' '4'
		tc_check 'int main(){ putint(sizeof(short)); }' '2'
		tc_check 'struct R { char a; short s; }; int main(){ putint(sizeof(struct R)); }' '4'
		# FLOATING POINT (2026-09-16): literals are converted to IEEE 754 with integer
		# arithmetic, because QCC compiles itself and has no floating point while doing
		# so. The converter is identical in qcc.lextab and tools/dec2ieee.c; the bit
		# patterns below were computed independently, not by the converter itself.
		if build/qcc_p 'int main(){ double x; x = 1.5; return 0; }' 2>/dev/null | grep -qF 'PUSHD 1073217536 0'; then
			echo "ok    qcc: 1.5 becomes the correct bit pattern"
		else
			echo "FAIL  qcc: 1.5 does not give 0x3FF8000000000000"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ double x; x = 0.1; return 0; }' 2>/dev/null | grep -qF 'PUSHD 1069128089 2576980378'; then
			echo "ok    qcc: 0.1 becomes the correct bit pattern (both halves)"
		else
			echo "FAIL  qcc: 0.1 does not give 0x3FB999999999999A"; tcfail=1; fail=1
		fi
		if cc -w -DQCC_BUFFERED_OUTPUT -o build/qcc_p_buffered build/qcc/qcc_p.c 2>/dev/null && \
		   build/qcc_p_buffered 'double f(){ return 1.5; } int main(){ return 0; }' 2>/dev/null | grep -qF 'PUSHD 1073217536 0'; then
			echo "ok    qcc: buffered parser output formats %lu values correctly"
		else
			echo "FAIL  qcc: buffered parser output loses %lu operands"; tcfail=1; fail=1
		fi
		# arithmetic, variables, comparisons -- checked through the VM oracle
		tc_check 'int main(){ double x; x = 1.5; putint((int)x); }' '1'
		tc_check 'int main(){ putint((int)(1.5+2.0)); }' '3'
		tc_check 'int main(){ putint((int)(10.0/4.0)); }' '2'
		tc_check 'int main(){ putint((int)(1.5*2.0)); }' '3'
		tc_check 'int main(){ putint((int)(3.0-5.0)); }' '-2'
		# D2I truncates towards zero and does NOT round -- otherwise -3 would result
		tc_check 'int main(){ putint((int)-2.5); }' '-2'
		tc_check 'int main(){ putint((int)3.99); }' '3'
		# I2D and back
		tc_check 'int main(){ putint((int)(double)7); }' '7'
		# two local doubles must not overlap (block storage!)
		tc_check 'int main(){ double a; double b; a=1.5; b=9.5; putint((int)(a+b)); }' '11'
		# ... nor with an int in the same frame
		tc_check 'int main(){ int i; double d; i=7; d=2.5; putint(i+(int)d); }' '9'
		# NOT defined for double and therefore still reported: the remainder operator
		# and the bit/shift operators require integer operands in C (C89 3.3.5 and
		# 3.3.7 ff) -- not a missing feature but the correct diagnostic.
		for prog_msg2 in \
			'int main(){ double a; a=5.0; a%=2.0; putint(1); }|requires integer operands' \
			'int main(){ double a; a=5.0; a&=2.0; putint(1); }|requires integer operands' \
			'int main(){ double a; a=5.0; a<<=2.0; putint(1); }|requires integer operands'
		do
			prog="${prog_msg2%%|*}"; msg="${prog_msg2##*|}"
			if build/qcc_p "$prog" 2>&1 | grep -qF "$msg"; then
				echo "ok    qcc: reported -- $msg"
			else
				echo "FAIL  qcc: not reported -- $msg"; tcfail=1; fail=1
			fi
		done
		tc_check 'double g; int main(){ g = 3.75; putint((int)g); }' '3'
		tc_check 'int main(){ double s; int i; s=0.0; i=0; while(i<4){ s = s + 1.5; i=i+1; } putint((int)s); }' '6'
		# fractional digits survive a computation: 0.1+0.2 is slightly ABOVE 0.3
		tc_check 'int main(){ double a; a = 0.1 + 0.2; putint((int)(a*10.0)); }' '3'
		# comparisons, all six forms
		tc_check 'int main(){ double a; double b; a=1.5; b=2.5; if (a<b) putint(1); else putint(0); }' '1'
		tc_check 'int main(){ double a; double b; a=3.5; b=2.5; if (a>b) putint(1); else putint(0); }' '1'
		tc_check 'int main(){ double a; a=2.0; if (a==2.0) putint(1); else putint(0); }' '1'
		tc_check 'int main(){ double a; a=2.0; if (a!=2.0) putint(1); else putint(0); }' '0'
		tc_check 'int main(){ double a; a=2.0; if (a<=2.0) putint(1); else putint(0); }' '1'
		tc_check 'int main(){ double a; a=2.0; if (a>=3.0) putint(1); else putint(0); }' '0'
		# the dot of a member access must not be affected by floatLit
		tc_check 'struct S { int a; }; int main(){ struct S s; s.a=1; putint(s.a); }' '1'
		# what does NOT work yet is REPORTED instead of silently doing the wrong thing:
		for prog_msg in \
			'int i = 1.5; int main(){ putint(1); }|floating point initializer requires a double' \
			'int i = 1e2; int main(){ putint(1); }|floating point initializer requires a double' \
			'int main(){ double a; double b; a=1.0; b=2.0; putint((int)(a%b)); }|remainder operator requires integer' \
			'struct S{int a;}; int main(){ struct S s = {1,2,3}; putint(1); }|too many values in struct initializer' \
			'struct S{int a;}; struct S{int b;}; int main(){ putint(1); }|duplicate struct' \
			'struct S{int a;}; struct S g={1,2}; int main(){ putint(1); }|too many values in struct initializer' \
			'double t[2]={{1.0},{2.0}}; int main(){ putint(1); }|nested initializer list' \
			'double t[2]={1.0,2.0,3.0}; int main(){ putint(1); }|bad or oversized array initializer'
		do
			prog="${prog_msg%%|*}"; msg="${prog_msg##*|}"
			if build/qcc_p "$prog" 2>&1 | grep -qF "$msg"; then
				echo "ok    qcc: reported -- $msg"
			else
				echo "FAIL  qcc: not reported -- $msg"; tcfail=1; fail=1
			fi
		done
		# HEX AND SUFFIXES IN A SCALAR GLOBAL INITIALIZER (2026-09-16): "int g = 0x10;"
		# failed SILENTLY -- the same root cause as with initializer lists.
		tc_check 'int g = 0x10; int main(){ putint(g); }' '16'
		tc_check 'int g = 5U; int main(){ putint(g); }' '5'
		tc_check 'int g = -0x20; int main(){ putint(g); }' '-32'
		tc_check 'int g = 5; int main(){ putint(g); }' '5'
		# USUAL ARITHMETIC CONVERSIONS (2026-09-16, C89 3.2.1.5): if one operand is
		# double, the other is promoted. Which opcode does that depends on the stack
		# position -- the LEFT operand is already BELOW the right one when emitted,
		# hence I2DUNDER next to I2D. Both positions are checked here, otherwise one
		# of them would go unnoticed.
		tc_check 'int main(){ double a; a=1.5; putint((int)(a+1)); }' '2'
		tc_check 'int main(){ double a; a=1.5; putint((int)(1+a)); }' '2'
		tc_check 'int main(){ double a; a=1.5; putint((int)(a*4)); }' '6'
		tc_check 'int main(){ double a; a=8.0; putint((int)(a/4)); }' '2'
		# not commutative -- a swapped conversion would show up here:
		tc_check 'int main(){ double a; a=8.0; putint((int)(32/a)); }' '4'
		tc_check 'int main(){ double a; a=8.0; putint((int)(a-10)); }' '-2'
		tc_check 'int main(){ double a; a=8.0; putint((int)(10-a)); }' '2'
		tc_check 'int main(){ int i; i=3; putint((int)(i*1.5)); }' '4'
		tc_check 'int main(){ double a; a=1.5; if (a<2) putint(1); else putint(0); }' '1'
		tc_check 'int main(){ double a; a=1.5; if (2>a) putint(1); else putint(0); }' '1'
		# IMPLIZITE KONVERSION BEI ZUWEISUNG (C89 3.1.2.5)
		tc_check 'int main(){ double a; a = 5; putint((int)a); }' '5'
		tc_check 'int main(){ int i; i = 1.5; putint(i); }' '1'
		tc_check 'int main(){ double a; int i; i=3; a = i; putint((int)a); }' '3'
		tc_check 'int main(){ double a = 7; putint((int)a); }' '7'
		tc_check 'int main(){ int i = 2.9; putint(i); }' '2'
		# narrowing to the target after the conversion: char stays char
		tc_check 'int main(){ char c; c = 66.9; putint(c); }' '66'
		# ++/-- ON double (2026-09-16). Before, 'd' fell into the char fallback of
		# tcIncDecEmit (LOADC/STOREC) -- the increment had NO EFFECT and reported
		# nothing. The expected values DISCRIMINATE: *10.0 makes the fractional digit
		# visible; otherwise (int)a could match by chance with a wrong result.
		tc_check 'int main(){ double a; a=1.5; a++; putint((int)(a*10.0)); }' '25'
		tc_check 'int main(){ double a; a=1.5; ++a; putint((int)(a*10.0)); }' '25'
		tc_check 'int main(){ double a; a=5.5; a--; putint((int)(a*10.0)); }' '45'
		tc_check 'int main(){ double a; a=5.5; --a; putint((int)(a*10.0)); }' '45'
		# prefix and postfix differ ONLY in the value of the expression -- without
		# these four cases the sequence is unchecked.
		tc_check 'int main(){ double a; double b; a=1.5; b=a++; putint((int)(b*10.0)); }' '15'
		tc_check 'int main(){ double a; double b; a=1.5; b=++a; putint((int)(b*10.0)); }' '25'
		tc_check 'int main(){ double a; double b; a=5.5; b=a--; putint((int)(b*10.0)); }' '55'
		tc_check 'int main(){ double a; double b; a=5.5; b=--a; putint((int)(b*10.0)); }' '45'
		# global (LOADGD/STOREGD instead of LOADD/STORED -- an emission place of its own)
		tc_check 'double g; int main(){ g=1.5; g++; putint((int)(g*10.0)); }' '25'
		tc_check 'double g; int main(){ g=5.5; g--; putint((int)(g*10.0)); }' '45'
		tc_check 'double g; int main(){ double b; g=1.5; b=g++; putint((int)(b*10.0)); }' '15'
		# when the result is discarded as a STATEMENT, DDROP must remove eight bytes
		# and not DROP one slot -- otherwise the stack gets out of step. That shows up
		# only when more computation follows.
		tc_check 'int main(){ double a; double b; a=1.5; a++; a++; a++; b=a+4.5; putint((int)(b*10.0)); }' '90'
		# the same discard place in the for step (tc_forstep)
		tc_check 'int main(){ double a; int i; a=1.5; for(i=0;i<3;i++){ a++; } putint((int)(a*10.0)); }' '45'
		# an int next to it must not be affected
		tc_check 'int main(){ double a; int i; a=1.5; i=7; a++; i++; putint(i*100+(int)(a*10.0)); }' '825'
		# DOUBLE AT FUNCTION BOUNDARIES (implemented 2026-09-16). Eight bytes do not
		# fit into a parameter slot (four bytes wide in the frame), so the value goes
		# -- like a struct argument -- through a global buffer whose ADDRESS is
		# passed. The callee unpacks it into a real local block on entry; THAT is why
		# recursion works, which the last cases check.
		tc_check 'int f(double x){ return (int)(x*10.0); } int main(){ putint(f(3.5)); }' '35'
		tc_check 'int f(double a, double b){ return (int)((a+b)*10.0); } int main(){ putint(f(1.5,2.5)); }' '40'
		tc_check 'int f(double a, int b){ return (int)(a*10.0)+b; } int main(){ putint(f(1.5,7)); }' '22'
		# C89 3.3.2.2: the argument is converted to the parameter type
		tc_check 'int f(double x){ return (int)(x*10.0); } int main(){ putint(f(3)); }' '30'
		# the parameter is a normal lvalue, not a read-only value
		tc_check 'int f(double x){ x = x + 1.0; return (int)(x*10.0); } int main(){ putint(f(3.5)); }' '45'
		tc_check 'int f(double x){ x++; return (int)(x*10.0); } int main(){ putint(f(3.5)); }' '45'
		# return: the function returns the address of its buffer and the caller
		# loads IMMEDIATELY afterwards -- therefore one buffer is enough.
		tc_check 'double f(void){ return 3.5; } int main(){ putint((int)(f()*10.0)); }' '35'
		tc_check 'double f(void){ return 3; } int main(){ putint((int)(f()*10.0)); }' '30'
		tc_check 'double f(void){ return 3.5; } int main(){ putint((int)((f()+1.5)*10.0)); }' '50'
		tc_check 'double f(double x){ return x*2.0; } int main(){ putint((int)(f(1.25)*10.0)); }' '25'
		tc_check 'double f(double x){ return x*2.0; } int main(){ putint((int)(f(f(1.25))*10.0)); }' '50'
		# one buffer per CALL SITE, not per position: otherwise evaluating g(2.0)
		# would overwrite the first argument already stored.
		tc_check 'double g(double x){ return x*2.0; } double f(double a, double b){ return a+b; } int main(){ putint((int)(f(1.0,g(2.0))*10.0)); }' '50'
		# recursion over four levels -- 4*3*2*1
		tc_check 'double f(double x){ if (x < 1.5) return 1.0; return x * f(x-1.0); } int main(){ putint((int)(f(4.0))); }' '24'
		# COMPOUND ASSIGNMENT (C89 3.3.16.2: "E1 op= E2" acts like "E1 = E1 op E2",
		# i.e. with the usual conversions).
		tc_check 'int main(){ double a; a=1.5; a+=2.0; putint((int)(a*10.0)); }' '35'
		tc_check 'int main(){ double a; a=5.5; a-=2.0; putint((int)(a*10.0)); }' '35'
		tc_check 'int main(){ double a; a=1.5; a*=3.0; putint((int)(a*10.0)); }' '45'
		tc_check 'int main(){ double a; a=9.0; a/=2.0; putint((int)(a*10.0)); }' '45'
		tc_check 'int main(){ double a; a=1.5; a+=2; putint((int)(a*10.0)); }' '35'
		# reverse direction: integer target, double on the right -- the left operand
		# is already BELOW the right one when emitted (I2DUNDER)
		tc_check 'int main(){ int i; i=7; i+=1.5; putint(i); }' '8'
		tc_check 'int main(){ int i; i=7; i*=1.5; putint(i); }' '10'
		tc_check 'int main(){ char c; c=60; c+=2.9; putint(c); }' '62'
		tc_check 'double g; int main(){ g=1.5; g+=2.0; putint((int)(g*10.0)); }' '35'
		# INITIALIZERS OF GLOBAL double (implemented 2026-09-16). The value goes into
		# the data as a BIT PATTERN -- opcode GINITD with both 32-bit halves, high
		# first. WHICH half lands first in memory is decided by the backend: 68k
		# big-endian high first, ARM64 little-endian the other way round. The
		# frontend must not fix the order.
		tc_check 'double g = 4.5; int main(){ putint((int)(g*10.0)); }' '45'
		tc_check 'double g = 3.14159; int main(){ putint((int)(g*100.0)); }' '314'
		tc_check 'double g = -2.5; int main(){ putint((int)(g*10.0)); }' '-25'
		# C89 3.5.7: an integer is a valid initializer
		tc_check 'double g = 5; int main(){ putint((int)(g*10.0)); }' '50'
		tc_check 'static double g = 4.5; int main(){ putint((int)(g*10.0)); }' '45'
		tc_check 'double a = 1.5; double b = 2.5; int main(){ putint((int)((a+b)*10.0)); }' '40'
		tc_check 'double g = 4.5; int main(){ g = g + 1.0; putint((int)(g*10.0)); }' '55'
		tc_check 'double g = 2.0; double f(double x){ return x*g; } int main(){ putint((int)(f(1.5)*10.0)); }' '30'
		# THE SAME converter as for a literal in an expression -- otherwise
		# "double g = 0.1;" would get a different bit pattern than "a = 0.1;", which
		# shows with 0.1 because it is not exact in binary.
		tc_check 'double g = 0.1; int main(){ double a; a = 0.1; if (g == a) putint(1); else putint(0); }' '1'
		# EXPONENT NOTATION (2026-09-16). The converter supported it long ago; it
		# failed in the LEXER: without "TOKEN floatLit", "1e2" became a number token
		# "1" and an ident token "e2". "1e-2" always worked because the minus
		# separates the tokens. Both forms therefore belong in the test.
		tc_check 'int main(){ double a; a=1e2; putint((int)a); }' '100'
		tc_check 'int main(){ double a; a=2e1; putint((int)a); }' '20'
		tc_check 'int main(){ double a; a=1E2; putint((int)a); }' '100'
		tc_check 'int main(){ double a; a=1.5e3; putint((int)a); }' '1500'
		tc_check 'int main(){ double a; a=5e-1; putint((int)(a*10.0)); }' '5'
		tc_check 'int main(){ double a; a=5e+1; putint((int)a); }' '50'
		tc_check 'int main(){ double a; a=2.5E-2; putint((int)(a*1000.0)); }' '25'
		# POINTER TO A LOCAL double (2026-09-16). "&a" emitted ADDRL, which yields the
		# SLOT address -- but a double is stored as a BLOCK (LARRAY) and addressed
		# through arrayOffset. "*p" read garbage and "*p = x" wrote elsewhere, both
		# WITHOUT a diagnostic. The rule now lives in tcLocalIsBlock.
		tc_check 'int main(){ double a; double *p; a=1.5; p=&a; putint((int)((*p)*10.0)); }' '15'
		tc_check 'int main(){ double a; double *p; p=&a; *p=2.5; putint((int)(a*10.0)); }' '25'
		tc_check 'int f(double *p){ return (int)((*p)*10.0); } int main(){ double a; a=1.5; putint(f(&a)); }' '15'
		# the callee writes back through the pointer -- the core idiom a double* is
		# needed for
		tc_check 'void f(double *p){ *p = 9.5; } int main(){ double a; a=1.0; f(&a); putint((int)(a*10.0)); }' '95'
		tc_check 'int main(){ double a; double b; double *p; double *q; double t; a=1.0; b=2.0; p=&a; q=&b; t=*p; *p=*q; *q=t; putint((int)(a*10.0+b)); }' '21'
		# global was already correct (ADDRG is the object address for globals)
		tc_check 'double g; int main(){ double *p; g=1.5; p=&g; putint((int)((*p)*10.0)); }' '15'
		tc_check 'int main(){ double t[3]; double *p; t[1]=2.5; p=&t[1]; putint((int)((*p)*10.0)); }' '25'
		tc_check 'int main(){ double t[3]; double *p; double s; int i; t[0]=1.0;t[1]=2.0;t[2]=3.0; p=t; s=0.0; for(i=0;i<3;i++){ s=s+(*p); p++; } putint((int)s); }' '6'
		# ARRAYS OF double (2026-09-16): "double a[3]; a[1]=2.5;" aborted on BOTH
		# targets with "unknown array type" -- LOADIDX/STOREIDX knew only i/p/h/c/b.
		# The scaling was already right (tagShift 8 -> 3); type admission and the
		# 8-byte instructions were missing.
		tc_check 'int main(){ double a[3]; a[1]=2.5; putint((int)(a[1]*10.0)); }' '25'
		tc_check 'int main(){ double a[3]; int i; double s; for(i=0;i<3;i++) a[i]=i*1.5; s=0.0; for(i=0;i<3;i++) s=s+a[i]; putint((int)(s*10.0)); }' '45'
		tc_check 'double g[3]; int main(){ g[2]=4.5; putint((int)(g[2]*10.0)); }' '45'
		# INITIALIZER LISTS OF double ARRAYS (2026-09-16). tcInitList reads integers
		# and fails on "1.0"; the values have to go into the data as BIT PATTERNS
		# anyway (GINITD per element). Hence a short list parser of its own; the
		# existing one stays untouched.
		tc_check 'double t[3]={1.0,2.0,3.0}; int main(){ putint((int)((t[0]+t[1]+t[2])*10.0)); }' '60'
		tc_check 'double t[3]={1.5,-2.5,0.25}; int main(){ putint((int)((t[0]+t[1]+t[2])*100.0)); }' '-75'
		# size left open -- derived from the list, as for int
		tc_check 'double t[]={1.0,2.0}; int main(){ putint((int)((t[0]+t[1])*10.0)); }' '30'
		# fewer values than elements: the rest is zero (C89 3.5.7)
		tc_check 'double t[4]={1.0,2.0}; int main(){ putint((int)((t[0]+t[1]+t[2]+t[3])*10.0)); }' '30'
		tc_check 'double t[2]={1e2,2.5e1}; int main(){ putint((int)(t[0]+t[1])); }' '125'
		tc_check 'static double t[2]={1.5,2.5}; int main(){ putint((int)((t[0]+t[1])*10.0)); }' '40'
		# ++/-- THROUGH THE THREE ADDRESS FORMS (2026-09-16). For POSTFIX the old
		# value must stay BELOW the address as the result; SWAP cannot do that (it
		# swaps two long words and would tear the eight bytes), hence the new opcode
		# DSWAP. The prefix case does without it.
		tc_check 'struct S{double d;}; int main(){ struct S s; s.d=1.5; s.d++; putint((int)(s.d*10.0)); }' '25'
		tc_check 'struct S{double d;}; int main(){ struct S s; double b; s.d=1.5; b=s.d++; putint((int)(b*10.0)); }' '15'
		tc_check 'struct S{double d;}; int main(){ struct S s; double b; s.d=1.5; b=++s.d; putint((int)(b*10.0)); }' '25'
		tc_check 'int main(){ double a[3]; a[0]=1.5; a[0]++; putint((int)(a[0]*10.0)); }' '25'
		tc_check 'int main(){ double a[3]; double b; a[0]=1.5; b=a[0]++; putint((int)(b*10.0)); }' '15'
		tc_check 'int main(){ double a[3]; double b; a[0]=5.5; b=a[0]--; putint((int)(b*10.0)); }' '55'
		tc_check 'int main(){ double a; double *p; a=1.5; p=&a; (*p)++; putint((int)(a*10.0)); }' '25'
		tc_check 'int main(){ double a; double *p; double b; a=1.5; p=&a; b=(*p)++; putint((int)(b*10.0)); }' '15'
		tc_check 'int main(){ double a; double *p; double b; a=1.5; p=&a; b=++(*p); putint((int)(b*10.0)); }' '25'
		# double IN CONDITIONS (2026-09-16). C89 3.6.4.1/3.6.5: a condition may have
		# ANY scalar type and means "not equal to 0". That already held for integers
		# and pointers; double was rejected with "expects bool". The comparison is
		# EMITTED (PUSHD 0 0 / DCMPNE), otherwise eight bytes would be on the stack
		# where JZ expects an integer.
		tc_check 'int main(){ double a; a=1.5; if (a) putint(1); else putint(0); }' '1'
		tc_check 'int main(){ double a; a=0.0; if (a) putint(1); else putint(0); }' '0'
		tc_check 'int main(){ double a; a=0.0; if (!a) putint(1); else putint(0); }' '1'
		tc_check 'int main(){ double a; a=1.5; if (!a) putint(1); else putint(0); }' '0'
		tc_check 'int main(){ double a; int n; a=3.0; n=0; while(a){ a=a-1.0; n=n+1; } putint(n); }' '3'
		# UNARY PLUS (2026-09-23): implemented as a rule of its own, posFactor, ONLY in
		# the general factor alternative, NOT in castOperand (which keeps the narrower
		# list on purpose) -- otherwise "(x)+1" would be readable as a cast again
		# (castExpr comes before parenOpen). This regression check therefore stays.
		tc_check 'int main(){ int x; x=5; putint((x)+1); }' '6'
		tc_check 'int main(){ int i; i = +5; putint(i); }' '5'
		tc_check 'int main(){ putint(+3 * 4); }' '12'
		tc_check 'int main(){ int x; x=-7; putint(+x); }' '-7'
		tc_check 'int main(){ putint(+ +5); }' '5'
		tc_check 'int f(int a){ return a; } int main(){ putint(f(+9)); }' '9'
		# cast workaround, see posFactor in qcc.ebnf: a real type name as cast target
		# with unary plus as operand now needs a second pair of parentheses.
		tc_check 'int main(){ putint((int)(+5)); }' '5'
		# pointers are not an arithmetic type -- unary plus must reject them like
		# unary minus does, not silently let them pass.
		if build/qcc_p 'int main(){ int x; int *p; p=&x; p=+p; }' 2>&1 | grep -q 'unary plus expects int'; then
			echo "ok    qcc: unary plus on a pointer is diagnosed"
		else
			echo "FAIL  qcc: unary plus on a pointer fails silently"; tcfail=1; fail=1
		fi
		# OWN VARIADIC FUNCTION DEFINITIONS (2026-09-23): "int f(int a, ...) { ... }".
		# The extern declaration supported this long ago, a real body did not. Core
		# problem: the calling convention pushes arguments in source order, so the
		# position of the LAST named parameter depends on the total number of
		# arguments of each call -- va_start would need a runtime size it never gets.
		# VAREVERSE (in the 68k backend a reversal of the top n stack slots unrolled at
		# compile time, in the VM a no-op because it maps CALL arguments by index) plus
		# an ASCENDING parameter offset formula for variadic functions (see
		# slotAddress() in the 68k backend) solve that without touching the addressing
		# of ordinary functions. va_list/va_start/va_arg/va_end are special forms (like
		# sizeof), not generic function calls -- otherwise "va_arg(ap,int)" would be an
		# ordinary call syntactically (call comes before them in factor).
		tc_check 'void putint(int n); int sum(int n, ...) { va_list ap; int i; int t; va_start(ap,n); t=0; i=0; while(i<n){ t=t+va_arg(ap,int); i=i+1; } va_end(ap); putint(t); } int main(){ sum(3,10,20,30); }' '60'
		tc_check 'void putint(int n); int f(int a, int b, ...) { va_list ap; int r; va_start(ap,b); r=a*1000+b*100+va_arg(ap,int); va_end(ap); putint(r); } int main(){ f(1,2,3); }' '1203'
		tc_check 'void putint(int n); int f(int a, ...) { putint(a); } int main(){ f(42); }' '42'
		tc_check 'void putint(int n); int deref(int fmt, ...) { va_list ap; int *p; va_start(ap,fmt); p=va_arg(ap,int*); putint(*p); } int main(){ int x; x=99; deref(0,&x); }' '99'
		tc_check 'void putint(int n); int f(int fmt, ...) { va_list ap; double d; va_start(ap,fmt); d=va_arg(ap,double); putint((int)(d*10.0)); } int main(){ f(0,2.5); }' '25'
		tc_check 'void putint(int n); int f(int fmt, ...) { va_list ap; int i; double d; va_start(ap,fmt); i=va_arg(ap,int); d=va_arg(ap,double); putint(i+(int)(d*10.0)); } int main(){ f(0,7,2.5); }' '32'
		# too few arguments (fewer than the named parameters) -- the same error as
		# for an ordinary function, not silently accepted.
		if build/qcc_p 'int f(int a, int b, ...) { return a; } int main(){ return f(1); }' 2>&1 | grep -q 'wrong argument count'; then
			echo "ok    qcc: variadic call with too few arguments is diagnosed"
		else
			echo "FAIL  qcc: variadic call with too few arguments fails silently"; tcfail=1; fail=1
		fi
		# va_start MUST name the last named parameter -- another parameter would
		# give the wrong address; one of the few places this compiler actually CHECKS
		# instead of only documenting.
		if build/qcc_p 'int f(int a, int b, ...) { va_list ap; va_start(ap, a); return a; } int main(){ return f(1,2,3); }' 2>&1 | grep -q 'va_start expects the last named parameter'; then
			echo "ok    qcc: va_start on a wrong parameter is diagnosed"
		else
			echo "FAIL  qcc: va_start on a wrong parameter fails silently"; tcfail=1; fail=1
		fi
		# STRUCT WITH A double FIELD (2026-09-16). The crash in the oracle was a MODEL
		# LIMIT, not a compiler error: the VM keeps a block as a list of typed cells
		# while the struct copy is byte-wise; on the 68k it is really byte-wise and
		# correct. The MIXED case ("{int n; double d;}", d at offset 4) cannot be
		# represented here and is therefore checked only on real hardware
		# (double68k.sh) -- the VM now says so instead of "unaligned".
		tc_check 'struct S{double d;}; int main(){ struct S a; struct S b; a.d=1.5; b=a; putint((int)(b.d*10.0)); }' '15'
		tc_check 'struct S{double d;}; int f(struct S s){ return (int)(s.d*10.0); } int main(){ struct S s; s.d=1.5; putint(f(s)); }' '15'
		tc_check 'struct S{double d;}; struct S f(void){ struct S s; s.d=1.5; return s; } int main(){ struct S r; r=f(); putint((int)(r.d*10.0)); }' '15'
		tc_check 'struct S{double d;}; int main(){ struct S t[2]; t[0].d=1.5; t[1].d=2.5; putint((int)((t[0].d+t[1].d)*10.0)); }' '40'
		# layout: both arrangements are 12 bytes (see docs/FLOAT_PLAN_de.md)
		tc_check 'struct S{int i; double d;}; int main(){ putint(sizeof(struct S)); }' '12'
		tc_check 'struct S{double d; int i;}; int main(){ putint(sizeof(struct S)); }' '12'
		# ... and in the global initializer, where tcGlobalOne delimits the number
		# text ITSELF: the exponent was silently cut off there at first
		# ("double g = 1e2;" gave 1 instead of 100). The expected values reveal a
		# cut-off exponent.
		tc_check 'double g = 1e2; int main(){ putint((int)(g*100.0)); }' '10000'
		tc_check 'double g = 1.5e3; int main(){ putint((int)(g*100.0)); }' '150000'
		tc_check 'double g = -1.5e2; int main(){ putint((int)(g*100.0)); }' '-15000'
		tc_check 'double g = 2.5E-2; int main(){ putint((int)(g*1000.0)); }' '25'
		# hex numbers end in E without having an exponent
		tc_check 'int g = 0x1E; int main(){ putint(g); }' '30'
		tc_check 'int main(){ int x; x = 0x1E; putint(x); }' '30'
		# and the diagnostic names the type instead of "?"
		if build/qcc_p 'struct S { int a; }; int main(){ struct S s; double d; d = s; putint(1); }' 2>&1 | grep -qF 'double'; then
			echo "ok    qcc: diagnostic names double"
		else
			echo "FAIL  qcc: diagnostic writes '?' instead of double"; tcfail=1; fail=1
		fi
		tc_check 'struct S { int a; }; int main(){ struct S s; s.a=1; putint(s.a); }' '1'
		tc_check 'int main(){ int x; x = 0x10; putint(x); }' '16'
		# C89 KEYWORDS that failed SILENTLY (2026-09-16). "signed" shares unsignedInt
		# with "unsigned" -- the rule describes the following words, not the sign;
		# only the action differs. The type text is read in THREE places (tc_type for
		# locals, twice in the global path) -- changing only one builds in the next
		# silent deviation.
		tc_check 'int main(){ signed char c; c=65; putint(c); }' '65'
		tc_check 'int main(){ signed int i; i=7; putint(i); }' '7'
		tc_check 'int main(){ signed short h; h=9; putint(h); }' '9'
		tc_check 'int main(){ signed x; x=5; putint(x); }' '5'
		tc_check 'signed char g; int main(){ g=65; putint(g); }' '65'
		tc_check 'struct S{signed char c;}; int main(){ struct S s; s.c=65; putint(s.c); }' '65'
		# C89 allows long double to have the same precision as double. The check
		# must come BEFORE the plain "long", otherwise that swallows the type and the
		# double part ends up in the declarator text.
		tc_check 'int main(){ long double d; d=2.5; putint((int)(d*10.0)); }' '25'
		tc_check 'long double g; int main(){ g=2.5; putint((int)(g*10.0)); }' '25'
		tc_check 'int main(){ long l; l=7; putint((int)l); }' '7'
		# "register" is only a hint in C89 and is ignored without effect
		tc_check 'int main(){ register int i; i=7; putint(i); }' '7'
		tc_check 'int f(register int a){ return a; } int main(){ putint(f(7)); }' '7'
		# "sizeof x" without parentheses -- valid C89
		tc_check 'int main(){ int x; x=1; putint(sizeof x); }' '4'
		tc_check 'int main(){ double d; putint(sizeof d); }' '8'
		tc_check 'int main(){ int x; putint(sizeof(x)); }' '4'
		# PROTOTYPES WITHOUT PARAMETER NAMES (2026-09-16). "int f(int);" is the usual
		# form in header files and failed SILENTLY: the action hangs on paramDecl, i.e.
		# on the NAME, so without it the parameter was missing from the signature.
		# tc_paramend now adds an unnamed parameter with an EMPTY name, which
		# tcLookupLocal never finds -- exactly right, since it cannot be referenced.
		tc_check 'int f(int); int main(){ putint(f(1)); } int f(int a){ return a; }' '1'
		tc_check 'int f(int,int); int main(){ putint(f(1,2)); } int f(int a,int b){ return a+b; }' '3'
		tc_check 'int f(char*); int main(){ putint(1); } int f(char *s){ return 1; }' '1'
		tc_check 'void f(void); int main(){ f(); putint(1); } void f(void){ }' '1'
		# mutual recursion needs exactly this form
		tc_check 'int g(int); int f(int n){ return n<1?0:g(n-1); } int g(int n){ return n<1?7:f(n-1); } int main(){ putint(f(3)); }' '7'
		# and the named form must work unchanged
		tc_check 'int f(int a); int main(){ putint(f(1)); } int f(int a){ return a; }' '1'
		tc_check 'int f(int t[]); int main(){ int x[2]; x[0]=7; putint(f(x)); } int f(int t[]){ return t[0]; }' '7'
		# "long long" (2026-09-23): a real 64-bit type. Literals above the 32-bit
		# limit are deliberately truncated by tcNum/tcNarrowTo32 (a documented limit),
		# so the tests build large values by multiplying small literals at run time,
		# never with a large literal. putint((int)x) shows the LOWER 32 bits, x>>32 the
		# upper ones -- every value stays easy to verify.
		tc_check 'int main(){ long long a,b,r; a=1000000000; b=5; r=a*b; putint((int)(r>>32)); putint((int)r); }' '1
5000000000'
		tc_check 'int main(){ long long a,b,r; a=2000000000; b=2000000000; r=a+b; putint((int)(r>>32)); putint((int)r); }' '0
4000000000'
		tc_check 'int main(){ long long a,b,r; a=1000000000; b=7; r=a*b; b=3; r=r/b; putint((int)r); }' '2333333333'
		tc_check 'int main(){ long long a,b,r; a=1000000000; b=7; r=a*b; r=-r; b=3; r=r/b; putint((int)r); r=r%b; putint((int)r); }' '-2333333333
-2'
		tc_check 'int main(){ long long a; int sh; a=1000000000; sh=3; putint((int)((a<<sh)>>32)); putint((int)(a>>sh)); }' '1
125000000'
		tc_check 'int main(){ long long a,r; a=1000000000; r=a&7; putint((int)r); r=a|7; putint((int)r); r=~a; putint((int)(r>>32)); }' '0
1000000007
-1'
		tc_check 'int main(){ long long a; a=5; if(a<10) putint(1); else putint(0); if(a>10) putint(1); else putint(0); a=-5; if(a<0) putint(1); else putint(0); }' '1
0
1'
		tc_check 'long long square(long long x){ return x*x; } int main(){ long long r; r=square(100000); putint((int)(r>>32)); putint((int)r); }' '2
10000000000'
		tc_check 'long long g; int main(){ g=1000000000; g=g*7; putint((int)(g>>32)); putint((int)g); }' '1
7000000000'
		tc_check 'struct Rec { long long value; int tag; }; int main(){ struct Rec s; long long r; r=1000000000; r=r*7; s.value=r; s.tag=9; putint(s.tag); putint((int)(s.value>>32)); putint((int)s.value); }' '9
1
7000000000'
		tc_check 'long long arr[3]; int main(){ long long r; r=1000000000; r=r*7; arr[1]=r; putint((int)(arr[1]>>32)); putint((int)arr[1]); }' '1
7000000000'
		tc_check 'int main(){ int x; x=sizeof(long long); putint(x); }' '8'
		tc_check 'int main(){ int x; x=(int)(long long)12345; putint(x); }' '12345'
		# unsigned long long (C99, 2026-12-08): unsigned comparison, division, remainder and
		# right shift; unsigned int widens with zero extension (KNOWN_BUGS 39).
		tc_check 'unsigned long long x; int main(){ x = 0; x = x - 1; putint(x > 5); x = x / 3; putint((int)(x >> 60)); x = 18446744073709551615ULL; putint((int)(x % 10)); putint(x >= 18446744073709551614ULL); return 0; }' '1
5
5
1'
		tc_check 'int main(){ unsigned int u; long long s; unsigned long long q; u = 4000000000U; s = u; putint(s > 0); q = u; q >>= 31; putint((int)q); s = -8; s >>= 1; putint((int)s); return 0; }' '1
1
-4'
		tc_check 'int main(){ unsigned long long int a; long int b; short int c; signed long long d; a = 7; b = 3; c = 2; d = -1; putint((int)(a / b) + c); putint(d < 0); putint(sizeof(unsigned long long int)); return 0; }' '4
1
8'
		# deliberate gap: ++/-- through pointer/index/field stays rejected for long
		# long (the fallback would only hit the lower half with a 32-bit ADD/SUB, see
		# tcDerefIncDec/tcIndexIncDec/tcMemberIncDec).
		for q in 'long long g; int main(){ long long *p; p=&g; (*p)++; return 0; }|is only supported for int/unsigned/char/double' \
		         'long long a[2]; int main(){ a[0]++; return 0; }|is only supported for int/unsigned/char/double' \
		         'struct S { long long v; }; struct S s; int main(){ s.v++; return 0; }|is only supported for int/unsigned/char/double'; do
			src="${q%%|*}"; want="${q#*|}"
			if build/qcc_p "$src" 2>&1 | grep -qF "$want"; then
				echo "ok    qcc: long long ++/-- through an address form is rejected ($want)"
			else
				echo "FAIL  qcc: long long ++/-- through an address form wrongly accepted ($want)"; tcfail=1; fail=1
			fi
		done
		# BIT FIELDS (2026-09-17): layout from the MSB of the storage unit (1/2/4
		# bytes, depending on the accumulated bits) downwards, in declaration order,
		# see docs/FLOAT_PLAN_de.md; BFLOAD/BFSTORE map to the native 68020 bit-field
		# instructions.
		tc_check 'struct S { unsigned int a:3; unsigned int b:5; int c:24; }; struct S g; int main(){ g.a=1; g.b=2; g.c=-1; putint(g.a); putint(g.b); putint(g.c); }' '1
2
-1'
		tc_check 'struct S { unsigned int a:3; unsigned int b:5; }; struct S g; struct S *p; int main(){ g.a=1; g.b=2; p=&g; putint(p->a); putint(p->b); }' '1
2'
		tc_check 'struct S { unsigned int a:3; int b:24; }; int main(){ putint(sizeof(struct S)); }' '4'
		# char/short as base type (2026-09-18): the same growth as int, even mixed in
		# the same run.
		tc_check 'struct S { unsigned char a:3; unsigned char b:5; }; int main(){ putint(sizeof(struct S)); }' '1'
		tc_check 'struct S { unsigned char a:3; unsigned char b:6; }; int main(){ putint(sizeof(struct S)); }' '2'
		tc_check 'struct S { unsigned short a:3; unsigned short b:14; }; int main(){ putint(sizeof(struct S)); }' '4'
		tc_check 'struct S { unsigned char a:3; unsigned int b:5; }; struct S g; int main(){ g.a=5; g.b=17; putint(g.a); putint(g.b); }' '5
17'
		# indexed and chained access (2026-09-18): the field address was already
		# computed at these places, only BFLOAD/BFSTORE were missing -- now through
		# the same helper as the plain access.
		tc_check 'struct S { unsigned int a:3; }; struct S arr[2]; int main(){ int i; i=1; arr[i].a=5; putint(arr[i].a); }' '5'
		tc_check 'struct S { unsigned int a:3; }; struct S buf[2]; struct S *p; int main(){ int i; p=buf; i=1; p[i].a=6; putint(p[i].a); }' '6'
		tc_check 'struct N { struct N *n; unsigned int a:3; }; int main(){ struct N x; struct N y; x.n=&y; x.n->a=6; putint(y.a); }' '6'
		tc_check 'struct N { struct N *n; unsigned int a:3; }; int main(){ struct N x; struct N y; struct N z; x.n=&y; y.n=&z; z.a=7; putint(x.n->n->a); }' '7'
		# remaining deliberate limits: no array size on a bit field, no pointer or
		# void as base type.
		for q in 'struct S { void *p:3; }; int main(){ return 0; }|bit fields are only supported on int/unsigned int/char/short'; do
			src="${q%%|*}"; want="${q#*|}"
			if build/qcc_p "$src" 2>&1 | grep -qF "$want"; then
				echo "ok    qcc: bit-field limit is reported ($want)"
			else
				echo "FAIL  qcc: bit-field limit not reported: $want"; tcfail=1; fail=1
			fi
		done
		# what lies next to it must work unchanged
		tc_check 'int main(){ long x; x=1; putint(x); }' '1'
		# UTF-8 text and local arrays without a size (2026-12-30)
		tc_check 'int main(){ char a[] = "ä€"; putint(sizeof(a)); putint((a[1] & 255) + a[5]); }' '6\n164'
		tc_check 'int main(){ int n[] = {3,4,5}; int k; k = 7; putint(sizeof(n)/sizeof(n[0])); putint(n[2]+k); }' '3\n12'
		tc_check 'struct S { unsigned a; int b; }; int main(){ struct S s; s.b=7; putint(s.b); }' '7'
		# DIAGNOSTIC TEXTS (2026-09-15): the local initializer path reported three
		# different causes with the same sentence ("bad or oversized array
		# initializer"), which named none of them. Each case now names its own cause.
		# The TEXT is checked, not only that something is reported -- a diagnostic
		# pointing in the wrong direction costs more than none.
		for q in 'int main(){ char *t[2]={"ab","cd"}; return 0; }|string literal in an initializer list' \
		         'int main(){ int m[4]={{1,2},{3,4}}; return 0; }|nested initializer list' \
		         'int main(){ int a[2]={1,2,3}; return 0; }|too many values in array initializer' \
		         'int main(){ int x={1,2}; return 0; }|scalar cannot use array initializer'; do
			src="${q%%|*}"; want="${q#*|}"
			if build/qcc_p "$src" 2>&1 | grep -qF "$want"; then
				echo "ok    qcc: diagnostic names the cause ($want)"
			else
				echo "FAIL  qcc: diagnostic misses the cause, expected: $want"; tcfail=1; fail=1
			fi
		done
		# FUNCTION POINTER AS LOCAL VARIABLE (2026-09-15): "int (*fp)(int);" without
		# a typedef. Before: silent parse abort. The signature is registered as for a
		# typedef; the variable itself is created like any other local.
		tc_check 'int g(int x){return x;} int main(){ int (*fp)(int); fp=g; putint(fp(5)); }' '5'
		tc_check 'int g(int x){return x;} int h(int x){return x+2;} int main(){ int (*fp)(int); fp=h; putint(fp(5)); }' '7'
		# void return and more than one parameter
		tc_check 'void g(void){ putint(9); } int main(){ void (*fp)(void); fp=g; fp(); }' '9'
		tc_check 'int g(int a,int b){return a+b;} int main(){ int (*fp)(int,int); fp=g; putint(fp(2,3)); }' '5'
		# the typedef way and ordinary declarations stay untouched
		tc_check 'typedef int (*FP)(int); int g(int x){return x;} int main(){ FP p; p=g; putint(p(5)); }' '5'
		# ... and AS A PARAMETER (2026-09-15). The two parameter lists nest here;
		# that works because the outer one collects through tc_param in tcLocalTypes
		# and the inner one through tc_externparam in tcExternBuildParamTypes -- two
		# separate buffers. The mixed case checks exactly that: if they were shared,
		# the second (normal) parameter would lose its type.
		tc_check 'int f(int (*fp)(int)){ return fp(5); } int g(int x){return x;} int main(){ putint(f(g)); }' '5'
		tc_check 'int f(int (*fp)(int), int n){ return fp(n)+4; } int g(int x){return x;} int main(){ putint(f(g,5)); }' '9'
		tc_check 'typedef int (*FP)(int); int f(FP p){ return p(5); } int g(int x){return x;} int main(){ putint(f(g)); }' '5'
		tc_check 'int f(int a,int b){return a+b;} int main(){ putint(f(3,4)); }' '7'
		tc_check 'int main(){ int x; x=3; putint(x); }' '3'
		# STRING CONCATENATION (C89 3.1.4), 2026-09-15. Before: a SILENT parse abort
		# ("FAIL, 0 diagnostics"). stringLit is in the TOKEN list, and TOKEN rules skip
		# NO white space: without the explicit stringSep only "ab""cd" without a gap
		# worked, and exactly the multi-line case did not.
		tc_check 'int main(){ char *s = "ab" "cd"; putint(s[2]); }' '99'
		tc_check 'int main(){ char *s = "ab""cd"; putint(s[2]); }' '99'
		tc_check 'int main(){ char *s = "a" "b" "c"; putint(s[2]); }' '99'
		# across a LINE BREAK -- the actual use case
		tc_check 'int main(){ char *s = "ab"
	    "cd"; putint(s[3]); }' '100'
		# escapes must not get lost at the seam
		tc_check 'int main(){ char *s = "a\n" "b"; putint(s[1]); }' '10'
		# the total length must be right: "ab"+"cd" fills b[0..3], b[4] stays 0
		tc_check 'int main(){ char b[5] = "ab" "cd"; putint(b[4]); }' '0'
		tc_check 'int main(){ char b[5] = "ab" "cd"; putint(b[3]); }' '100'
		# a single literal stays unchanged
		tc_check 'int main(){ char *s = "abcd"; putint(s[2]); }' '99'
		# volatile (2026-09-15): accepted in the same places as const. It has no
		# effect of its own, and that is verified, not assumed -- see the test
		# "volatile: every access stays" below, which counts in the generated
		# assembly.
		tc_check 'int main(){ volatile int x; x=5; putint(x); }' '5'
		tc_check 'volatile int g; int main(){ g=1; putint(g); }' '1'
		tc_check 'static volatile int g; int main(){ g=2; putint(g); }' '2'
		tc_check 'int main(){ const volatile int x=3; putint(x); }' '3'
		tc_check 'int f(volatile int *p){ return *p; } int main(){ int v; v=4; putint(f(&v)); }' '4'
		tc_check 'struct S { volatile int a; }; int main(){ struct S s; s.a=9; putint(s.a); }' '9'
		# a GLOBAL union -- the raw-text scanner in tcGlobalOne did not know "union"
		# as a base type before
		tc_check 'union U { int a; int b; }; union U gu; int main(){ gu.a=8; putint(gu.b); }' '8'
		# UNION (2026-09-15). Internally a struct whose fields all lie at offset 0 --
		# it thereby inherits field access, "->", whole copy, parameters and return
		# without anything new. NOT ALLOWED HERE: any case that depends on BYTE ORDER.
		# This oracle computes little-endian, the 68k is big-endian ("u.i=5; u.c[0]"
		# gives 5 here and 0 on the target). That is implementation-defined in C, so
		# only what the standard guarantees is checked: the fields SHARE memory.
		tc_check 'union U { int a; int b; }; int main(){ union U u; u.a=5; putint(u.b); }' '5'
		tc_check 'union U { int a; int b; }; int main(){ union U u; u.b=9; putint(u.a); }' '9'
		tc_check 'union U { int i; char c; }; int main(){ union U u; u.c=65; putint(u.c); }' '65'
		# size = largest field, not the sum (a struct would be 12 here)
		tc_check 'union U { int i; char c[8]; }; int main(){ putint(sizeof(union U)); }' '8'
		tc_check 'union U { int i; char c; }; int main(){ putint(sizeof(union U)); }' '4'
		# pointer, parameter by value, and a struct next to it stays separate
		tc_check 'union U { int a; int b; }; int main(){ union U u; union U *p; p=&u; p->a=7; putint(p->b); }' '7'
		tc_check 'union U { int a; int b; }; int f(union U v){ return v.b; } int main(){ union U u; u.a=3; putint(f(u)); }' '3'
		tc_check 'union U { int i; }; struct S { int a; int b; }; int main(){ struct S s; s.b=0; s.a=5; putint(s.b); }' '0'
		# a struct AFTER a union must not inherit its layout
		tc_check 'union U { int a; int b; }; struct S { int a; int b; }; int main(){ struct S s; s.a=1; s.b=2; putint(s.a+s.b); }' '3'
		if build/qcc_p 'int main(){ union Nope u; }' 2>&1 | grep -q 'unknown struct or union'; then
			echo "ok    qcc: unknown union is diagnosed"
		else
			echo "FAIL  qcc: union diagnostic missing"; tcfail=1; fail=1
		fi
		# POINTER TABLE WITH STRING LITERALS (2026-09-15). Before: a SILENT parse
		# abort. The idiom carries name, opcode and message tables and had to be
		# worked around in the own tools. The value of such a table is an ADDRESS that
		# is known only at load time; on Q9 the loader relocates it through the
		# initialized-reference table of the module.
		tc_check 'char *t[2]={"ab","cd"}; int main(){ char *p; p=t[0]; putint(p[0]); }' '97'
		tc_check 'char *t[2]={"ab","cd"}; int main(){ char *p; p=t[1]; putint(p[0]); }' '99'
		# derive the size from the list -- with AND without pointer
		tc_check 'char *t[]={"ab","cd","ef"}; int main(){ char *p; p=t[2]; putint(p[0]); }' '101'
		tc_check 'int a[]={1,2,3}; int main(){ putint(a[1]); }' '2'
		tc_check 'int a[]={4,5}; int main(){ putint(sizeof(a)); }' '8'
		# mixed: a number next to a literal must not become an address
		tc_check 'char *t[2]={"ab",0}; int main(){ putint(t[1]==0); }' '1'
		# the OLD path must stay unchanged: a char array with a literal fills numbers,
		# not addresses (that is where the first attempt failed)
		tc_check 'char m[6]="hallo"; int main(){ putchar(m[0]); putint(m[5]); }' 'h0'
		# A SINGLE global pointer to a literal -- the same mechanism, a different path.
		# The initializer was SILENTLY discarded before and a null pointer resulted;
		# locally it worked long ago (runtime store).
		tc_check 'char *s="ab"; int main(){ char *p; p=s; putint(p[0]); }' '97'
		tc_check 'static char *s="xy"; int main(){ char *p; p=s; putint(p[0]); }' '120'
		# the null pointer must not become an address because of this
		tc_check 'char *s=0; int main(){ putint(s==0); }' '1'
		# NESTED INITIALIZER LISTS (2026-09-15). Before: a SILENT parse abort. The
		# array is flat internally and the braces only structure it -- BUT naive
		# flattening would be wrong as soon as a row is shorter than the row length.
		# The two {{1},{2}} cases check exactly that: the second value belongs in the
		# SECOND row and the gap after it must be 0; naive flattening would put 2
		# there.
		tc_check 'int m[2][2]={{1,2},{3,4}}; int main(){ putint(m[1][1]); }' '4'
		tc_check 'int m[2][2]={{1,2},{3,4}}; int main(){ putint(m[0][1]); }' '2'
		tc_check 'int m[2][3]={{1},{2}}; int main(){ putint(m[1][0]); }' '2'
		tc_check 'int m[2][3]={{1},{2}}; int main(){ putint(m[0][1]); }' '0'
		tc_check 'char c[2][2]={{65,66},{67,68}}; int main(){ putint(c[1][1]); }' '68'
		# two-dimensional pointer table -- both extensions work together.
		tc_check 'char *t[2][2]={{"ab","cd"},{"ce","df"}}; int main(){ char *p; p=t[1][0]; putint(p[0]); }' '99'
		# the FLAT notation for a 2D array must keep working
		tc_check 'int m[2][2]={1,2,3,4}; int main(){ putint(m[1][1]); }' '4'
		# what is not supported must be REPORTED, not fail silently
		for q in 'int m[2][2][2]={{{1,2},{3,4}},{{5,6},{7,8}}}; int main(){ putint(m[0][0][0]); }' \
		         'int a[4]={{1,2},{3,4}}; int main(){ putint(a[0]); }'; do
			if build/qcc_p "$q" 2>&1 | grep -q 'nested initializer list is not supported'; then
				echo "ok    qcc: unsupported nesting is reported"
			else
				echo "FAIL  qcc: nesting fails silently: [$q]"; tcfail=1; fail=1
			fi
		done
		if build/qcc_p 'int m[2][2]={{1,2,3},{4}}; int main(){ putint(m[0][0]); }' 2>&1 | grep -q 'bad or oversized'; then
			echo "ok    qcc: too long row in a nesting is reported"
		else
			echo "FAIL  qcc: too long row fails silently"; tcfail=1; fail=1
		fi
		tc_check 'enum Color { RED, GREEN, BLUE }; int main(){ enum Color c; c = GREEN; putint(c); }' '1'
		# EXPLICIT ENUM VALUES (C89 3.5.2.2), 2026-09-15. Before: silent abort. The
		# value RESETS the counter and the following ones count on from there -- the
		# mixed cases check exactly that, not only the single value.
		tc_check 'enum E { A = 5 }; int main(){ putint(A); }' '5'
		tc_check 'enum E { A = 5, B }; int main(){ putint(B); }' '6'
		tc_check 'enum E { A, B = 7, C }; int main(){ putint(C); }' '8'
		tc_check 'enum E { A = 1, B = 4 }; int main(){ putint(B); }' '4'
		tc_check 'enum E { A = -3 }; int main(){ putint(A); }' '-3'
		# typedef enum, anonymous and with tag (the tag is parsed and discarded as
		# for a struct; the typedef name serves as the name).
		tc_check 'typedef enum { A, B } F; int main(){ F g; g=B; putint(g); }' '1'
		tc_check 'typedef enum E { A, B } F; int main(){ F g; g=B; putint(g); }' '1'
		tc_check 'typedef enum { A = 9, B } F; int main(){ F g; g=B; putint(g); }' '10'
		# without values unchanged, and typedef struct next to it as well
		tc_check 'enum E { A, B }; int main(){ putint(B); }' '1'
		tc_check 'typedef struct { int a; } P; int main(){ P p; p.a=7; putint(p.a); }' '7'
		tc_check 'enum Color { RED, GREEN, BLUE }; enum Color pick(int i){ if(i==0) return RED; else return GREEN; } int main(){ enum Color c = pick(1); putint(c); }' '1'
		# SIZEOF ON A POINTER: rejected until 2026-09-15, now supported (the three
		# cases here used to record the rejection and were reversed). The size of a
		# pointer depends on the target -- 68k 4, ARM64 8 -- so the frontend emits it
		# as "0+1P" and every consumer substitutes its P. This oracle (qccvm.py)
		# computes with PTR_SIZE = 8, so the expected values are those of the VM.
		tc_check 'int main(){ int x; int *p=&x; putint(sizeof(p)); }' '8'
		tc_check 'int main(){ putint(sizeof(char *)); }' '8'
		tc_check 'struct S { int a; }; int main(){ putint(sizeof(struct S *)); }' '8'
		# a pointer ARRAY counts its elements
		tc_check 'int main(){ char *t[4]; putint(sizeof(t)); }' '32'
		# THE STRIDE IN A STRUCT is the real test: the offset of b is 0+3P (three
		# pointer sizes before it), not a fixed number. With P=8 the old 8-byte
		# assumption and the new computation agree, so the value does not discriminate
		# the pointer size -- but it shows that the symbolic form is resolved at all
		# (an unresolved "0+3P" gives 0).
		tc_check 'struct S { int a; char *p; char *q; int b; }; int main(){ struct S s; s.b = 77; putint(s.b); }' '77'
		tc_check68 'struct S { char c; char *p; int n; }; int main(){ struct S s; s.c = 3; s.n = 9; putint(s.c + s.n); }' '12'
		if build/qcc_p 'int main(){ enum Nope x; }' 2>&1 | grep -q 'unknown enum'; then
			echo "ok    qcc: unknown enum type is diagnosed"
		else
			echo "FAIL  qcc: enum type diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct Point { int x; int y; }; int main(){ struct Point p; p.z = 1; }' 2>&1 | grep -q 'unknown struct field'; then
			echo "ok    qcc: unknown struct field is diagnosed"
		else
			echo "FAIL  qcc: struct field diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct Mixed { int a; char b; }; int main(){ struct Mixed m; m.a = 1; putint(m.a); }' 2>&1 | grep -q 'ERROR:\|qcc: '; then
			echo "FAIL  qcc: mixed field types (int+char) wrongly rejected"; tcfail=1; fail=1
		else
			echo "ok    qcc: mixed field types (int+char) are accepted"
		fi
		# Nested structs as FIELD VALUE (2026-09-17). Rejected on purpose before
		# ("struct field type not supported"); this test recorded the rejection and was
		# replaced. Common in device headers.
		#
		# "o.in.a" is pure OFFSET ADDITION -- unlike "p->n->v", where a pointer is loaded
		# in between. The cases below check both kinds and their MIXTURE, because that
		# is where they differ: one LOADIND too many treats the first four bytes of the
		# field as an address.
		tc_check 'struct I{int a;int b;}; struct O{struct I in;int c;}; int main(){ struct O o; o.in.a=5; o.in.b=6; o.c=7; putint(o.in.a); putint(o.in.b); putint(o.c); }' '5\n6\n7'
		tc_check 'struct I{int a;}; struct O{int c; struct I in;}; int main(){ struct O o; o.c=1; o.in.a=2; putint(o.c); putint(o.in.a); }' '1\n2'
		tc_check 'struct A{int v;}; struct B{struct A a;}; struct C{struct B b;}; int main(){ struct C c; c.b.a.v=9; putint(c.b.a.v); }' '9'
		tc_check 'struct I{int a;}; struct O{struct I in;}; int main(){ struct O o; struct O *p; p=&o; p->in.a=8; putint(p->in.a); }' '8'
		tc_check 'struct A{int v;}; struct B{struct A *ap;}; struct C{struct B b;}; int main(){ struct A a; struct C c; a.v=3; c.b.ap=&a; putint(c.b.ap->v); }' '3'
		tc_check 'struct A{int v;}; struct B{struct A a;}; int main(){ struct B b; struct B *p; b.a.v=4; p=&b; putint(p->a.v); }' '4'
		tc_check 'struct I{int a;}; struct O{struct I in;int c;}; struct O g; int main(){ g.in.a=4; g.c=5; putint(g.in.a); putint(g.c); }' '4\n5'
		tc_check68 'struct I{char c; int a;}; struct O{struct I in; int z;}; int main(){ struct O o; o.in.c=65; o.in.a=7; o.z=9; putint(o.in.c); putint(o.in.a); putint(o.z); }' '65\n7\n9'
		# A struct cannot contain itself by VALUE (infinite) -- expressible at all only
		# since the name is registered BEFORE the body. A POINTER to itself stays
		# correct and allowed.
		# PUTCHAR (2026-12-03): the built-in output (PRINTC) writes the byte to path 1 as is;
		# a program that declares putchar (stdio.h) must call the library instead, which
		# turns a line end into CR LF on a terminal (dir ended its last line with a bare CR).
		if build/qcc_p 'extern int putchar(int c); int main(){ putchar(13); }' 2>/dev/null | grep -q '^CALLEXT putchar' &&
		   build/qcc_p 'int main(){ putchar(13); }' 2>/dev/null | grep -q '^PRINTC'; then
			echo "ok    qcc: declared putchar calls the library, undeclared putchar is built in"
		else
			echo "FAIL  qcc: putchar choice between library call and built-in output"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct O { struct O in; }; int main(){ putint(1); }' 2>&1 | grep -q 'cannot contain itself by value'; then
			echo "ok    qcc: struct containing itself by value is diagnosed"
		else
			echo "FAIL  qcc: struct containing itself by value is NOT reported"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct N; struct O { struct N in; }; int main(){ putint(1); }' 2>&1 | grep -q 'incomplete struct type'; then
			echo "ok    qcc: incomplete struct type as field value is diagnosed"
		else
			echo "FAIL  qcc: incomplete struct type as field value is NOT reported"; tcfail=1; fail=1
		fi
		# the operator must match what stands to its LEFT
		if build/qcc_p 'struct I{int a;}; struct O{struct I in;}; int main(){ struct O o; putint(o.in->a); }' 2>&1 | grep -q "used on a struct value"; then
			echo "ok    qcc: '->' on a struct VALUE is diagnosed"
		else
			echo "FAIL  qcc: '->' on a struct value is NOT reported"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct A{int v;}; struct B{struct A *ap;}; int main(){ struct B b; putint(b.ap.v); }' 2>&1 | grep -q "used on a pointer to struct"; then
			echo "ok    qcc: '.' on a POINTER is diagnosed"
		else
			echo "FAIL  qcc: '.' on a pointer is NOT reported"; tcfail=1; fail=1
		fi
		# 2026-07-24: array fields in a struct (e.g. char name[8]) -- byte layout
		# including the array field size (element size * count). Assigning the WHOLE
		# array field is diagnosed (not allowed in C either).
		tc_check 'struct Rec { char name[8]; int id; }; int main(){ putint(sizeof(struct Rec)); }' '12'
		tc_check 'struct Rec { char name[8]; int id; }; int main(){ struct Rec r; r.id = 42; char *p = r.name; p[0] = 65; p[1] = 66; putint(r.id); putchar(p[0]); putchar(p[1]); }' '42\nAB'
		tc_check68 'struct Rec { char tag; int value; char buf[4]; }; int main(){ struct Rec r; r.tag = 1; r.value = 1000; char *p = r.buf; p[0]=9; putint(r.tag); putint(r.value); putint(p[0]); putint(sizeof(struct Rec)); }' '1\n1000\n9\n10'
		if build/qcc_p 'struct Rec { char name[8]; }; int main(){ struct Rec r; struct Rec r2; r.name = r2.name; }' 2>&1 | grep -q 'cannot assign to array field'; then
			echo "ok    qcc: assignment to a whole array field is diagnosed"
		else
			echo "FAIL  qcc: array field assignment diagnostic missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: direct p.field[i] indexing of array fields -- member gets an
		# optional index of its own. At that point the stack already holds [index,
		# field address] -- exactly the order a second IPADD needs, hence IPADD+LOADIND
		# (read) or IPADD (write) instead of a new opcode.
		tc_check 'struct P{int x; char buf[4];}; int main(){ struct P p; p.buf[0]=65; p.buf[1]=66; putchar(p.buf[0]); putchar(p.buf[1]); }' 'AB'
		tc_check 'struct P{int a[3];}; int main(){ struct P p; int i; i = 1; p.a[0]=10; p.a[1]=20; p.a[2]=30; putint(p.a[i]); }' '20'
		tc_check 'struct P{int x; char buf[4];}; int main(){ struct P p; p.x=7; p.buf[0]=1; putint(p.x); putint(p.buf[0]); }' '7\n1'
		tc_check 'struct P{int a[3];}; int main(){ struct P p; p.a[0]=5; p.a[0] += 3; putint(p.a[0]); }' '8'
		tc_check 'struct P{int a[3];}; int main(){ struct P p; p.a[0]=10; p.a[1]=20; putint(1 + p.a[0] + p.a[1]); }' '31'
		tc_check 'struct P{char buf[4];}; int main(){ struct P p; char* q; q = p.buf; q[0]=9; putchar(p.buf[0]); }' '\t'
		if build/qcc_p 'struct P{int x;}; int main(){ struct P p; putint(p.x[0]); }' 2>&1 | grep -q 'scalar struct field cannot be indexed'; then
			echo "ok    qcc: indexing a scalar struct field is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for indexing a scalar struct field missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{char buf[4];}; int main(){ struct P p; p.buf[9]=1; }' 2>&1 | grep -q 'constant array index 9 out of range'; then
			echo "ok    qcc: constant index out of range at p.field[i] is diagnosed"
		else
			echo "FAIL  qcc: bounds check for p.field[i] missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: void as return type and void* as generic pointer (compatible in
		# both directions with every OTHER pointer of the same depth, see tcCompatible).
		# void* itself must not be dereferenced, indexed or changed arithmetically (no
		# LOADIND with a guessed size); a bare "void" stays forbidden outside the return
		# type.
		tc_check 'void greet(){ putint(1); } int main(){ greet(); putint(2); }' '1\n2'
		tc_check 'int main(){ int x = 42; void *p = &x; int *q = p; putint(*q); }' '42'
		tc_check 'int deref(void *p){ int *q = p; return *q; } int main(){ int x=7; putint(deref(&x)); }' '7'
		if build/qcc_p 'int main(){ void x; putint(1); }' 2>&1 | grep -q 'void is not a valid variable type'; then
			echo "ok    qcc: bare void as local variable is diagnosed"
		else
			echo "FAIL  qcc: bare void local diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int f(void x){ return 0; } int main(){ putint(f(1)); }' 2>&1 | grep -q 'void is not a valid parameter type'; then
			echo "ok    qcc: bare void as parameter is diagnosed"
		else
			echo "FAIL  qcc: bare void parameter diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'void g; int main(){ putint(1); }' 2>&1 | grep -q 'void is not a valid variable type'; then
			echo "ok    qcc: bare void as global variable is diagnosed"
		else
			echo "FAIL  qcc: bare void global diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ int x=1; void *p=&x; putint(*p); }' 2>&1 | grep -q 'cannot dereference void\*'; then
			echo "ok    qcc: dereferencing void* is diagnosed"
		else
			echo "FAIL  qcc: void dereference diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ int x=1; void *p=&x; putint(p[0]); }' 2>&1 | grep -q 'cannot dereference void\*'; then
			echo "ok    qcc: indexing void* is diagnosed"
		else
			echo "FAIL  qcc: void indexing diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ int x=1; void *p=&x; p = p + 1; putint(1); }' 2>&1 | grep -q 'arithmetic on void\* is not supported'; then
			echo "ok    qcc: arithmetic on void* is diagnosed"
		else
			echo "FAIL  qcc: void arithmetic diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'void f(){ return 5; } int main(){ f(); putint(1); }' 2>&1 | grep -q 'return expects void, got int'; then
			echo "ok    qcc: return with value from a void function is diagnosed"
		else
			echo "FAIL  qcc: void return diagnostic missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: two-dimensional arrays. Byte layout = dim1*dim2 (row-major, flat
		# in memory as in C); arr[i][j] is combined in the frontend into a flat index
		# i*dim2+j (tcEmit2DCombine, existing opcodes only). A flat initializer
		# {1,2,3,4,5,6} works automatically (row-major).
		tc_check 'int main(){ int m[2][3]; m[0][0]=1; m[0][1]=2; m[0][2]=3; m[1][0]=4; m[1][1]=5; m[1][2]=6; putint(m[0][0]); putint(m[0][1]); putint(m[0][2]); putint(m[1][0]); putint(m[1][1]); putint(m[1][2]); }' '1\n2\n3\n4\n5\n6'
		tc_check 'int g[2][3]; int main(){ g[0][0]=10; g[1][2]=99; putint(g[0][0]); putint(g[1][2]); putint(g[0][1]); }' '10\n99\n0'
		tc_check 'char names[3][4]; int main(){ names[0][0]=65; names[1][2]=66; putchar(names[0][0]); putchar(names[1][2]); putint(names[2][0]); }' 'AB0'
		tc_check 'int main(){ int m[3][3]; int i; int j; for(i=0;i<3;i+=1){ for(j=0;j<3;j+=1){ m[i][j]=i*10+j; } } putint(m[2][1]); putint(m[0][2]); }' '21\n2'
		tc_check 'int main(){ int m[2][3]; putint(sizeof(m)); }' '24'
		tc_check 'int m[2][3] = {1,2,3,4,5,6}; int main(){ putint(m[0][0]); putint(m[1][2]); }' '1\n6'
		tc_check 'int main(){ int b[2]; b[0]=1; int a[3]; a[0]=10; a[1]=20; putint(a[b[0]]); }' '20'
		tc_check 'int main(){ int m[2][3]; int* p=m[1]; p[2]=73; putint(m[1][2]); }' '73'
		tc_check 'static char left = 0, right = 0; int main(){ right=41; putint(right); }' '41'
		tc_check 'int main(){int a[2];int x;a[1]=x=37;putint(a[1]);putint(x);}' '37\n37'
		tc_check 'int main(){ char* p; char* e; if(p<e&&(*p=='"'"'('"'"'||*p=='"'"'*'"'"'||*p=='"'"' '"'"')) putint(1); return 0; }' ''
		if build/qcc_p 'int f(const char** pp){*pp="x";return 0;} int main(){return 0;}' 2>&1 | grep -qx 'OK'; then
			echo "ok    qcc: const char** allows assignment to the pointer slot"
		else
			echo "FAIL  qcc: const char** pointer slot wrongly treated as const"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int f(char** argv){return argv[1][0] == '"'"'@'"'"';}' 2>&1 | grep -qx 'OK'; then
			echo "ok    qcc: multiply indexed pointer (argv[1][0])"
		else
			echo "FAIL  qcc: multiply indexed pointer"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ int a[5]; putint(a[0][1]); }' 2>&1 | grep -q 'array is not two-dimensional'; then
			echo "ok    qcc: 2 indices on a 1D array are diagnosed"
		else
			echo "FAIL  qcc: 1D array double index diagnostic missing"; tcfail=1; fail=1
		fi
		# --- Function pointer through a PLAIN variable (2026-08-11) -------------
		# SILENTLY WRONG until then: "f(7)" with "Fn f;" was parsed as a direct call,
		# tc_call found no function of that name, reported "unknown function" and
		# returned WITHOUT a call opcode -- the call disappeared without a crash. Through
		# an array element and a struct field it was always correct (indirectCall
		# applies there); the last two cases check that this path is unchanged.
		tc_check 'typedef void (*Fn)(int); void g(int x){ putint(x); } int main(){ Fn f; f = g; f(7); }' '7'
		tc_check 'typedef void (*Fn)(int); void g(int x){ putint(x); } void call(Fn f){ f(9); } int main(){ call(g); }' '9'
		tc_check 'typedef int (*Fn)(int); int g(int x){ return x+1; } int main(){ Fn f; f = g; putint(f(7)); }' '8'
		tc_check 'typedef void (*Fn)(int); void g(int x){ putint(x); } Fn gf; int main(){ gf = g; gf(5); }' '5'
		tc_check 'typedef int (*Fn)(int,int); int add(int a,int b){ return a+b; } int main(){ Fn f; f = add; putint(f(10,20)); }' '30'
		tc_check 'typedef void (*Fn)(int); void g(int x){ putint(x); } int main(){ Fn t[4]; t[0] = g; t[0](7); }' '7'
		tc_check 'typedef void (*Fn)(int); struct S{ Fn f; }; void g(int x){ putint(x); } int main(){ struct S s; s.f = g; s.f(3); }' '3'

		# --- Comma operator (2026-08-11) ----------------------------------------
		# Only INSIDE parentheses, see commaExpr in qcc.ebnf: C separates
		# "expression" (with comma) from "assignment-expression" (without), and
		# argument lists and initializers use the latter. The parenthesized form is
		# unambiguous and covers the bootstrap need ("return p == e ? (*value = v, 1) :
		# 0;"). The real pitfall was the TARGET STATE: tc_target/tc_assignop write into
		# globals and an inner assignment took them from the outer one -- "x = (y = 1,
		# 2)" put 2 into y and 0 into x. The state is now saved in the bracket frame
		# (which has a depth stack); the four nested cases below pin exactly that.
		tc_check 'int main(){ int x; x = (1, 2); putint(x); }' '2'
		tc_check 'int main(){ int x; int y; x = (y = 1, 2); putint(x); putint(y); }' '2\n1'
		tc_check 'int f(int* p){ return (*p = 1, 2); } int main(){ int a; putint(f(&a)); putint(a); }' '2\n1'
		tc_check 'int f(int* v){ return 1 ? (*v = 5, 1) : 0; } int main(){ int a; putint(f(&a)); putint(a); }' '1\n5'
		tc_check 'int main(){ int x; int y; int z; x = (y = 1, z = 2, 3); putint(x); putint(y); putint(z); }' '3\n1\n2'
		tc_check 'int main(){ int r; int x; r = ((x = 1, 2), 3); putint(r); putint(x); }' '3\n1'
		tc_check 'int main(){ int x; int y; int z; x = (y = (z = 1, 2), 3); putint(x); putint(y); putint(z); }' '3\n2\n1'
		tc_check 'int g; int main(){ int y; g = (y = 4, 5); putint(g); putint(y); }' '5\n4'
		tc_check 'int main(){ int a[3]; int y; a[1] = (y = 7, 8); putint(a[1]); putint(y); }' '8\n7'
		tc_check 'int main(){ int x = 10; int y; x += (y = 1, 2); putint(x); putint(y); }' '12\n1'
		tc_check 'int n = 0; int bump(){ n = n + 1; return 7; } int main(){ int x; x = (bump(), bump(), 9); putint(x); putint(n); }' '9\n2'
		# comma expression as ARGUMENT -- the comma of the argument list must not be
		# read as operator and vice versa
		tc_check 'int add(int a,int b){ return a+b; } int main(){ int y; putint(add((y = 1, 2), 3)); putint(y); }' '5\n1'
		# counter checks: the plain parenthesis and its precedence rescue stay
		tc_check 'int main(){ int x=2; int a=3; int b=4; putint(x * (a + b)); }' '14'
		tc_check 'int main(){ putint((2 + 3) * 4); }' '20'
		# an assignment is itself a value expression, so the last comma component may
		# be an assignment -- needed for if ((p = f())) and the bootstrap parser.
		tc_check 'int main(){ int x; x = (x = 1); putint(x); }' '1'

		# --- Semantic errors are fatal (2026-08-11) -----------------------------
		# Before, qcc_p reported EVERY semantic error only on stderr but exited with
		# status 0 and wrote "OK" -- a chain "qcc_p x.c > x.ir && qcc_backend x.ir"
		# silently produced wrong code. The generated parser now counts in
		# actionErrors (declared by the generator, see src/codegen.cpp) and returns 1.
		# The tests that check the DIAGNOSTIC TEXT are unaffected.
		tc_rc_fail() {
			if build/qcc_p "$1" >/dev/null 2>&1; then
				echo "FAIL  qcc: semantic error gives exit status 0: [$1]"; tcfail=1; fail=1
			fi
		}
		tc_rc_ok() {
			if ! build/qcc_p "$1" >/dev/null 2>&1; then
				echo "FAIL  qcc: correct code gives exit status != 0: [$1]"; tcfail=1; fail=1
			fi
		}
		# The three final words must stay DISTINGUISHABLE. They report three different
		# things and at least one caller (tools/bootstrap_survey.py) depends on that: it
		# pushes PREFIXES of a file through the parser, where unresolved forward
		# references are perfectly normal. The semantic marker was first called SEMFAIL
		# -- containing "FAIL" as a substring, which fooled callers with substring
		# checks. The last test below pins exactly that.
		tc_marker() {
			got=$(build/qcc_p "$2" 2>/dev/null | grep -xE 'OK|SEMERR|FAIL' | tail -1)
			if [ "$got" != "$1" ]; then
				echo "FAIL  qcc: final word [$got] instead of [$1] for: $2"; tcfail=1; fail=1
			fi
		}
		tc_marker OK     'int main(){ putint(42); }'
		tc_marker SEMERR 'int main(){ nichtda(1); }'
		tc_marker SEMERR 'int main(){ int a; a = "text"; putint(a); }'
		tc_marker FAIL   'int main(){ '
		# Deliberately a STRUCTURAL syntax error. "a = (5, 6);" was used first, which
		# became valid with the comma operator -- a test for "parse error" must not
		# rely on a language gap, otherwise it fires when the gap is closed instead of
		# on a regression.
		tc_marker FAIL   'int main(){ int a; a = ; }'
		for m in OK SEMERR FAIL; do
			for n in OK SEMERR FAIL; do
				if [ "$m" != "$n" ] && case "$m" in *"$n"*) true;; *) false;; esac; then
					echo "FAIL  qcc: final word '$m' contains '$n' as substring -- callers with substring checks are fooled"; tcfail=1; fail=1
				fi
			done
		done

		tc_rc_fail 'int main(){ nichtda(1); }'
		tc_rc_fail 'int g(int a){ return a; } int main(){ g(1,2); }'
		tc_rc_fail 'int x; int x; int main(){ return 0; }'
		tc_rc_fail 'int main(){ int a[0]; return 0; }'
		tc_rc_fail 'int main(){ int a; a = "text"; putint(a); }'
		tc_rc_fail 'bool bad(){ return 1; } int main(){ return 0; }'
		tc_rc_fail 'int main(){ int a[5]; putint(a[0][1]); }'
		tc_rc_ok   'int main(){ putint(42); }'
		tc_rc_ok   'int add(int a,int b){ return a+b; } int main(){ putint(add(19,23)); }'
		tc_rc_ok   'struct S{int x;}; int main(){ struct S s; s.x=1; putint(s.x); }'
		tc_rc_ok   'typedef void (*Fn)(int); void g(int x){ putint(x); } int main(){ Fn f; f = g; f(7); }'

		# Two-dimensional struct FIELDS: the declaration is accepted and the field is
		# laid out FLAT with the correct size (sizeof(struct{int m[2][3];int x;}) = 28,
		# as for a flat int m[6]; following fields are at the right offsets).
		if build/qcc_p 'struct R{ int m[2][3]; int x; }; int main(){ struct R r; r.x=99; putint(sizeof(struct R)); putint(r.x); }' 2>/dev/null \
			| grep -q 'GLOBAL\|FUNC'; then
			echo "ok    qcc: 2D struct field is laid out flat correctly"
		else
			echo "FAIL  qcc: 2D struct field -- declaration behaves differently than expected"; tcfail=1; fail=1
		fi
		# 2026-09-08: the access r.m[i][j] is now implemented (second index scratch,
		# see tcEmitFieldRowColIndex).
		tc_check 'struct R{ int m[2][3]; }; int main(){ struct R r; r.m[0][0]=7; putint(r.m[0][0]); }' '7'
		# MULTI-DIMENSIONAL ARRAY AS PARAMETER (2026-09-17). Before: a SILENT parse
		# error. A first attempt was rolled back because the grammar alone did not
		# combine the indices and the access computed silently wrong. The cases are
		# therefore DISCRIMINATING: "all cells distinguishable" gives a different number
		# with a swapped or missing row computation, and "writing hits only the cell"
		# also checks the NEIGHBORS. A test that writes and reads the same cell would not
		# have found the old error -- reading and writing were off in the same way.
		tc_check 'int f(int m[2][3]){ return m[1][2]; } int main(){ int a[2][3]; a[1][2]=7; putint(f(a)); }' '7'
		tc_check 'int f(int m[2][3]){ return m[0][0]*100+m[0][2]*10+m[1][0]; } int main(){ int a[2][3]; a[0][0]=1;a[0][1]=9;a[0][2]=2;a[1][0]=3;a[1][1]=9;a[1][2]=9; putint(f(a)); }' '123'
		tc_check 'void g(int m[2][3]){ m[1][1]=42; } int main(){ int a[2][3]; int i; int j; for(i=0;i<2;i=i+1)for(j=0;j<3;j=j+1)a[i][j]=0; g(a); putint(a[1][1]); putint(a[1][0]); putint(a[0][1]); }' '42\n0\n0'
		tc_check 'int f(int m[][3]){ return m[1][0]; } int main(){ int a[2][3]; a[1][0]=5; putint(f(a)); }' '5'
		tc_check 'int s(int m[2][3]){ int i; int j; int t; t=0; for(i=0;i<2;i=i+1) for(j=0;j<3;j=j+1) t=t+m[i][j]; return t; } int main(){ int a[2][3]; int i; int j; for(i=0;i<2;i=i+1) for(j=0;j<3;j=j+1) a[i][j]=i*3+j; putint(s(a)); }' '15'
		tc_check 'int f(int m[2][3][4]){ return m[1][2][3]; } int main(){ int a[2][3][4]; a[1][2][3]=8; putint(f(a)); }' '8'
		tc_check 'int f(char m[2][3]){ return m[1][2]; } int main(){ char a[2][3]; a[1][2]=65; putint(f(a)); }' '65'
		# the two neighboring forms must NOT have changed: a one-dimensional array
		# parameter and a real double pointer
		tc_check 'int f(int m[]){ return m[2]; } int main(){ int a[3]; a[2]=6; putint(f(a)); }' '6'
		tc_check 'int main(){ int v; int *r; int **p; v=9; r=&v; p=&r; putint(p[0][0]); }' '9'
		# pointer to array (2026-09-17), "int (*p)[3];" -- before: SILENT parse error.
		# p is a pointer (ONE slot) but carries the row length through the same
		# mechanism as a multi-dimensional array parameter -- discriminating as above.
		tc_check 'int m[2][3]; int main(){ int (*p)[3]; m[0][0]=1;m[0][1]=2;m[0][2]=3;m[1][0]=4;m[1][1]=5;m[1][2]=6; p=m; putint(p[0][0]*100+p[0][2]*10+p[1][2]); }' '136'
		tc_check 'int main(){ int a[2][3]; int (*p)[3]; a[0][0]=1;a[0][1]=2;a[0][2]=3;a[1][0]=4;a[1][1]=5;a[1][2]=6; p=a; p[1][0]=99; putint(a[1][0]); putint(a[1][1]); putint(a[0][0]); }' '99\n5\n1'
		tc_check 'int main(){ int a[2][3][4]; int (*p)[3][4]; a[1][2][3]=9; p=a; putint(p[1][2][3]); }' '9'
		if build/qcc_p 'int main(){ void (*p)[3]; return 0; }' 2>&1 | grep -q "void is not a valid variable type"; then
			echo "ok    qcc: pointer to array of void is diagnosed"
		else
			echo "FAIL  qcc: pointer to array of void is NOT reported"; tcfail=1; fail=1
		fi
		# pointer to array AS PARAMETER (2026-09-17), "int f(int (*p)[3])" -- shares the
		# prefix "type ( *" with the existing fnPtrParam rule; ptrArrayParam comes
		# directly after fnPtrParam in the grammar. A parameter that fails as ONE
		# alternative but is valid as ANOTHER -- the action log must cleanly roll back
		# fnPtrParam's own action (tc_fnptrbegin).
		tc_check 'int f(int (*p)[3]){ return p[0][0]*100 + p[1][2]; } int main(){ int a[2][3]; a[0][0]=7; a[1][2]=8; putint(f(a)); }' '708'
		# the neighboring form (function pointer as parameter) must NOT have changed --
		# both share the prefix up to the name
		tc_check 'int g(int x){ return x+1; } int f(int (*fp)(int)){ return fp(5); } int main(){ putint(f(g)); }' '6'
		# both forms MIXED in the same parameter list, in both orders -- the critical
		# test of the backtracking separation
		tc_check 'int g(int x){ return x*2; } int f(int (*p)[2], int (*fp)(int)){ return p[0][1] + fp(3); } int main(){ int a[1][2]; a[0][1]=10; putint(f(a,g)); }' '16'
		tc_check 'int g(int x){ return x*2; } int f(int (*fp)(int), int (*p)[2]){ return fp(3) + p[0][1]; } int main(){ int a[1][2]; a[0][1]=10; putint(f(g,a)); }' '16'
		# SIDE FINDING (2026-09-17): two DIFFERENT functions with a structurally equal
		# function-pointer parameter type in the SAME translation unit reported the
		# SECOND call as incompatible -- tcSameType compared only the raw signature
		# index for 'F', not the structure. Fixed by tcFnSigSame (structural comparison
		# of return and parameter types).
		tc_check 'int h1(int x){ return x+1; } int h2(int x){ return x+2; } int fa(int (*fp)(int)){ return fp(10); } int fb(int (*fp)(int)){ return fp(20); } int main(){ putint(fa(h1)); putint(fb(h2)); }' '11\n22'
		# pass the same function to BOTH structurally equal parameters -- exactly the
		# originally found case
		tc_check 'int h(int x){ return x*2; } int fa(int (*fp)(int)){ return fp(3); } int fb(int (*fp)(int)){ return fp(4); } int main(){ putint(fa(h)); putint(fb(h)); }' '6\n8'
		# real differences in form must still be rejected
		if build/qcc_p 'int h(int x){ return x; } int f(void (*fp)(int)){ return 0; } int main(){ return f(h); }' 2>&1 | grep -q "expects function pointer"; then
			echo "ok    qcc: different function-pointer return types are still rejected"
		else
			echo "FAIL  qcc: different function-pointer return types are NO longer rejected"; tcfail=1; fail=1
		fi
		# from the SECOND dimension on the size is mandatory -- without it there is no
		# row length and thus no index computation
		if build/qcc_p 'int f(int m[2][]){ return 0; } int main(){ putint(1); }' 2>&1 | grep -q "needs a size"; then
			echo "ok    qcc: missing size from the 2nd array dimension on is diagnosed"
		else
			echo "FAIL  qcc: missing size from the 2nd array dimension on is NOT reported"; tcfail=1; fail=1
		fi
		# 2026-07-24: more than 2 array dimensions -- generalized to
		# tcCheckNDIndex/tcEmitNDCombine (TC_MAXDIMS=6). arr[i1]..[iN] is combined into
		# a flat row-major index with Horner's scheme over N-1 scratch globals
		# (__idxNd_2..__idxNd_N); no new opcode, no backend change.
		tc_check 'int main(){ int m[2][3][4]; int i; int j; int k; for(i=0;i<2;i+=1){ for(j=0;j<3;j+=1){ for(k=0;k<4;k+=1){ m[i][j][k]=i*100+j*10+k; } } } putint(m[1][2][3]); putint(m[0][0][0]); putint(m[1][0][2]); }' '123\n0\n102'
		tc_check 'int g[2][2][2]; int main(){ g[0][0][0]=1; g[0][0][1]=2; g[0][1][0]=3; g[1][1][1]=8; putint(g[1][1][1]); putint(g[0][1][0]); putint(g[0][0][1]); }' '8\n3\n2'
		tc_check 'int m[2][2][2] = {1,2,3,4,5,6,7,8}; int main(){ putint(m[1][1][1]); putint(m[0][1][0]); }' '8\n3'
		tc_check 'int main(){ int m[2][2][2]; m[0][0][0]=5; m[1][1][1]=10; putint(1 + m[0][0][0] + m[1][1][1]); }' '16'
		tc_check 'int main(){ int m[2][3][4]; int* p=m[1][2]; p[3]=91; putint(m[1][2][3]); }' '91'
		if build/qcc_p 'int main(){ int m[2][2][2][2][2][2][2]; putint(1); }' 2>&1 | grep -q 'too many array dimensions (max 6)'; then
			echo "ok    qcc: exceeding TC_MAXDIMS is diagnosed"
		else
			echo "FAIL  qcc: TC_MAXDIMS diagnostic missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: string literals create an anonymous global char array constant at
		# compile time (GARRAY/GINIT + terminator) and yield its address as char*
		# (ADDRG) -- the same IR opcodes as an initialized global char array.
		tc_check 'int main(){ char* s = "AB"; putchar(s[0]); putchar(s[1]); putint(s[2]); }' 'AB0'
		tc_check 'int first(char* s){ return s[0]; } int main(){ putint(first("Hi")); }' '72'
		# 2026-07-24: string literals as array initializers (char msg[6] = "hello";)
		# copy the bytes DIRECTLY into the array slots (PUSH/PUSH/STOREIDX locally, GINIT
		# globally), not just a char* address. arrayStringInit/globalStringInit are
		# wrapper rules so that tc_string fires normally for a local scalar but the
		# address is discarded with DROP for an array target. As in C an EXACTLY fitting
		# array (without room for the terminator) is allowed.
		tc_check 'int main(){ char m[5] = "hallo"; putchar(m[0]); putchar(m[4]); putint(sizeof(m)); }' 'ho5'
		tc_check 'int main(){ char m[6] = "hallo"; putchar(m[0]); putint(m[5]); }' 'h0'
		tc_check 'char msg[6] = "hallo"; int main(){ putchar(msg[0]); putint(msg[5]); }' 'h0'
		tc_check 'char msg[5] = "hallo"; int main(){ putint(sizeof(msg)); putchar(msg[4]); }' '5\no'
		if build/qcc_p 'int main(){ char m[4] = "hallo"; }' 2>&1 | grep -q 'string literal too long for array'; then
			echo "ok    qcc: too long string literal as local array initializer is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for a too long local string array literal missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'char msg[4] = "hallo"; int main(){ putint(1); }' 2>&1 | grep -q 'string literal too long for array'; then
			echo "ok    qcc: too long string literal as global array initializer is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for a too long global string array literal missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int arr[4] = "hi"; int main(){ putint(1); }' 2>&1 | grep -q 'string literal initializer requires a char array'; then
			echo "ok    qcc: string literal initializer for a non-char array is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for a string literal on an int array missing"; tcfail=1; fail=1
			fi
		# 2026-07-24: direct indexing without an intermediate variable -- "func()[i]" and
		# "text"[i] (postfixIndex wrapper around the index rule, see qcc.ebnf). The
		# runtime stack order is [pointer, index] as for "p + n", hence PADD+LOADIND.
		# Not part of this version: indexing as assignment target, chained postfix
		# indexing (f()[0][1]), indexing of "(" expr ")".
		tc_check 'int main(){ putchar("hallo"[0]); putchar("hallo"[4]); }' 'ho'
		tc_check 'char* mkstr(){ return "world"; } int main(){ putchar(mkstr()[0]); putchar(mkstr()[2]); }' 'wr'
		tc_check 'int arr[3]; int* getarr(){ return arr; } int main(){ arr[0]=10; arr[1]=20; arr[2]=30; putint(getarr()[1]); }' '20'
		tc_check 'char* mkstr(){ return "hallo"; } int main(){ int i; i = 3; putchar(mkstr()[i]); }' 'l'
		tc_check 'char* mkstr(){ return "AB"; } int main(){ putint(1 + mkstr()[0]); }' '66'
		if build/qcc_p 'int f(){ return 5; } int main(){ int x = f()[0]; }' 2>&1 | grep -q 'index expects'; then
			echo "ok    qcc: indexing a non-pointer return value is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for indexing a non-pointer missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'void* mkvoid(){ return 0; } int main(){ int x = mkvoid()[0]; }' 2>&1 | grep -q 'cannot index void'; then
			echo "ok    qcc: indexing void* is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for indexing void* missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int* getarr(); int main(){ getarr()[0] = 5; }' >/dev/null 2>&1; then
			echo "FAIL  qcc: assignment to an indexed function call wrongly accepted"; tcfail=1; fail=1
		else
			echo "ok    qcc: assignment to foo()[0] stays a parse error (separate step)"
		fi
		# 2026-07-24: extern declarations of functions NOT defined in QCC (C library
		# functions such as strcmp/printf/malloc). Only the call check (argument count
		# and types) is testable through the QCCVM frontend here -- the CALLEXT/CALLEXTP
		# code generation is 68k-specific and verified end to end further below with a
		# hand-written mock stub (QCCVM/ARM64 reject CALLEXT cleanly).
		tc_check 'extern int strcmp(const char *a, const char *b); int main(){ putint(1); }' '1'
		tc_check 'extern int getval(); int main(){ putint(1); }' '1'
		if [ "$(build/qcc_p 'extern int f(); int main(){ f(7); putint(1); }' 2>&1 | tail -1)" = OK ]; then
			echo "ok    qcc: extern int f() allows arguments without prototype"
		else
			echo "FAIL  qcc: extern int f() wrongly treats an empty parameter list as void prototype"; tcfail=1; fail=1
		fi
		# C89 allows repeated compatible declarations and a declaration followed by the
		# definition; only incompatible declarations and a second definition are errors.
		tc_check 'extern int f(int a); extern int f(int a); int main(){ putint(1); }' '1'
		tc_check 'extern int f(int a); int f(int a){ return a; } int main(){ putint(f(5)); }' '5'
		if build/qcc_p 'extern int f(int a); extern int f(int a, int b); int main(){ putint(1); }' 2>&1 | grep -q 'function prototype mismatch'; then
			echo "ok    qcc: incompatible extern redeclaration is diagnosed"
		else
			echo "FAIL  qcc: incompatible extern redeclaration diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int f(int a){ return a; } int f(int a){ return a; } int main(){ putint(1); }' 2>&1 | grep -q 'duplicate function'; then
			echo "ok    qcc: second definition of a function is diagnosed"
		else
			echo "FAIL  qcc: second function definition diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'extern int f(int a, int b); int main(){ putint(f(1)); }' 2>&1 | grep -q 'wrong argument count'; then
			echo "ok    qcc: wrong argument count in an extern call is diagnosed"
		else
			echo "FAIL  qcc: extern argument count diagnostic missing"; tcfail=1; fail=1
		fi
		# 2026-09-08: "(void)" in an extern declaration or function-pointer typedef was
		# read as ONE parameter instead of none. externParams/fnPtrParams now use the
		# same two-alternative form as funcParams (voidParams | normalParams). Only the
		# frontend call check is testable here, through the final word.
		if [ "$(build/qcc_p 'extern int f(void); int main(){ f(); putint(1); }' 2>&1 | tail -1)" = OK ]; then
			echo "ok    qcc: extern int f(void), a call without arguments is accepted"
		else
			echo "FAIL  qcc: extern int f(void) rejects the correct call f()"; tcfail=1; fail=1
		fi
		if build/qcc_p 'extern int f(void); int main(){ putint(f(1)); }' 2>&1 | grep -q 'wrong argument count'; then
			echo "ok    qcc: extern int f(void) registers zero parameters (f(1) is rejected)"
		else
			echo "FAIL  qcc: extern int f(void) still swallows an argument"; tcfail=1; fail=1
		fi
		if [ "$(build/qcc_p 'typedef int (*fp)(void); int main(){ fp p; p(); putint(1); }' 2>&1 | tail -1)" = OK ]; then
			echo "ok    qcc: function-pointer typedef (void), a call without arguments is accepted"
		else
			echo "FAIL  qcc: function-pointer typedef (void) rejects the correct call p()"; tcfail=1; fail=1
		fi
		if build/qcc_p 'typedef int (*fp)(void); int main(){ fp p; putint(p(1)); }' 2>&1 | grep -q 'wrong argument count'; then
			echo "ok    qcc: function pointer typedef (void) registers zero parameters"
		else
			echo "FAIL  qcc: function-pointer typedef (void) still swallows an argument"; tcfail=1; fail=1
		fi
		# the trap the two-alternative form must avoid: "void" as FIRST token of a real
		# parameter type ("void* p") must not be swallowed by the voidParams alternative
		if [ "$(build/qcc_p 'extern int f(void* p); int main(){ int x; f(&x); putint(1); }' 2>&1 | tail -1)" = OK ]; then
			echo "ok    qcc: extern int f(void* p) stays ONE parameter (void is not swallowed)"
		else
			echo "FAIL  qcc: extern int f(void* p) broke at the voidParams trap"; tcfail=1; fail=1
		fi
		if build/qcc_p 'extern int f(...); int main(){ putint(1); }' >/dev/null 2>&1; then
			echo "FAIL  qcc: \"...\" without a named parameter is wrongly accepted"; tcfail=1; fail=1
		else
			echo "ok    qcc: \"...\" without a preceding named parameter stays a parse error (as in ISO C)"
		fi
		# 2026-07-24: typedef struct { ... } Name; -- an anonymous struct inline in the
		# typedef. The typedef name is reused as internal struct tag; a collision with an
		# existing struct is rejected like a normal duplicate struct declaration.
		if build/qcc_p 'struct Dup { int x; }; typedef struct { int y; } Dup; int main(){ putint(1); }' 2>&1 | grep -q 'duplicate struct'; then
			echo "ok    qcc: name collision of an anonymous struct typedef is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for an anonymous struct typedef name collision missing"; tcfail=1; fail=1
		fi
		tc_check 'typedef union { int i; char c; } U; int main(){ U u; u.i=65; putint(u.i); }' '65'
		tc_check 'int main(){ char *a; char **p; a="AB"; p=&a; putchar((*p)[1]); }' 'B'
		tc_check "int main(){ putint('\\101'); putint('\\x41'); }" '65\n65'
		if build/qcc_p 'int main(){ break; }' 2>&1 | grep -q 'break outside loop' && \
		   build/qcc_p 'int main(){ continue; }' 2>&1 | grep -q 'continue outside loop'; then
			echo "ok    qcc: break/continue outside a loop are diagnosed"
		else
			echo "FAIL  qcc: break/continue diagnostic missing"; tcfail=1; fail=1
		fi
		tc_check 'int add(int a, int b){ return a + b; } int twice(int x){ return add(x, x); } int main(){ putint(twice(21)); }' '42'
		tc_check 'int fact(int n){ if(n <= 1) return 1; else return n * fact(n - 1); } int main(){ putint(fact(5)); }' '120'
		tc_check 'int counter; int bump(){ counter = counter + 1; return counter; } int main(){ putint(bump()); putint(bump()); }' '1\n2'
		tc_check 'int limit = 10; int debt = -7; int counter; int main(){ counter = limit + debt; putint(counter); }' '3'
		tc_check 'int main(){ putchar(72); putchar(105); putchar(10); putint(7); }' 'Hi\n7'
		tc_check 'char mark = 346; int main(){ char copy; copy = mark; putchar(copy); putchar(10); }' 'Z'
		tc_check 'char next(char c){ return c + 1; } int main(){ putchar(next(345)); putchar(10); }' 'Z'
		tc_check 'int g[3]; char bytes[4]; int main(){ int a[3]; char c[2]; a[1] = 40; a[2] = 2; c[0] = 300; g[0] = a[1] + a[2]; bytes[3] = c[0] + 1; putint(g[0]); putint(bytes[3]); }' '42\n45'
		tc_check 'int g[4] = {7, -2, 9}; char h[3] = {65, 322}; int main(){ int a[3] = {10, 20, 30}; char b[2] = {90, 256}; putint(g[1]); putint(a[2]); putchar(h[1]); putchar(b[0]); }' '-2\n30\nBZ'
		tc_check 'int sum(int a[], int n){ int s=0; while(n>0){ n=n-1; s=s+a[n]; } return s; } int main(){ int v[3]={10,20,30}; putint(sum(v,3)); }' '60'
		tc_check 'bool less(int a, int b){ return a < b; } int main(){ bool ok = less(2,3); if(ok) putint(1); else putint(0); }' '1'
		tc_check 'unsigned int x=-1; int main(){ putint(x > 1); putint(x / 2); }' '1\n2147483647'
		tc_check 'unsigned int x=-1; int main(){ putint(x); putuint(x); }' '-1\n4294967295'
		tc_check 'int main(){ bool a=true; bool b=false; putint(!a); putint(!b); putuint(~0); }' '0\n1\n4294967295'
		tc_check 'int counter; bool bump(){ counter = counter + 1; return true; } int main(){ putint(false && bump()); putint(counter); putint(true || bump()); putint(counter); putint(true && bump()); putint(counter); putint(false || bump()); putint(counter); }' '0\n0\n1\n0\n1\n1\n1\n2'
		tc_check 'int main(){ putint(true || false && false); putint((true || false) && false); }' '1\n0'
		tc_check 'unsigned int high = -1; int main(){ putuint(high & 255); putint(6 ^ 3); putint(6 | 3); putint(8 | 3 ^ 1 & 6); }' '255\n5\n7\n11'
		tc_check 'unsigned int high = -1; int main(){ putint(1 << 3); putint(16 >> 2); putint(32 >> 1 >> 2); putuint(high >> 30); putint(1 + 2 << 2); putint(1 << 2 + 1); }' '8\n4\n4\n3\n12\n8'
		tc_check 'unsigned int high = -1; int main(){ putint(20 % 6); putint(-20 % 6); putuint(high % 10); putint(20 / 6 % 4); }' '2\n-2\n5\n3'
		tc_check 'int counter; int bump(){ counter = counter + 1; return 77; } int main(){ bool yes=true; bool no=false; putint(yes ? 11 : bump()); putint(counter); putint(no ? bump() : 22); putint(counter); putint(false ? 1 : true ? 2 : 3); }' '11\n0\n22\n0\n2'
		tc_check 'int g[2]={7,0}; int main(){ int x=20; unsigned int high=-1; int a[2]={10,20}; x += 3; x -= 3; x *= 2; x /= 6; x %= 4; x <<= 3; x >>= 2; x |= 8; x &= 10; x ^= 3; high >>= 30; a[1] += 2; a[0] |= 4; g[0] ^= 3; putint(x); putuint(high); putint(a[0]); putint(a[1]); putint(g[0]); }' '11\n3\n14\n22\n4'
		tc_check 'int *identity(int *p){ return p; } int main(){ int x=40; int *p=&x; *p += 2; putint(*identity(p)); }' '42'
		tc_check 'int values[4]={10,20,30,40}; char bytes[4]={5,6,7,8}; int main(){ int *p=values; char *c=bytes; int **pp=&p; int *pa[2]; int **r=pa; pa[0]=&values[0]; pa[1]=&values[3]; putint(p[2]); *(p+1)=25; putint(*(1+p)); p+=3; putint(*p); putint(p-values); c+=2; putint(*c); putint(c-bytes); putint(p!=0); putint(p>values); putint(**pp); putint(*r[1]); }' '30\n25\n40\n3\n7\n2\n1\n1\n40\n40'
		if build/qcc_p 'bool id(bool b){ return b; } int main(){ int n=1; id(n); }' 2>&1 | grep -q 'argument expects bool, got int' && \
		   build/qcc_p 'bool bad(){ return 1; } int main(){ return 0; }' 2>&1 | grep -q 'return expects bool, got int'; then
			echo "ok    qcc: bool arguments and return values are type-checked"
		else
			echo "FAIL  qcc: bool type check missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ char a[2]; a[2] = 9; }' 2>&1 | grep -q 'constant array index 2 out of range (length 2)'; then
			echo "ok    qcc: constant array bound is diagnosed"
		else
			echo "FAIL  qcc: constant array bound not diagnosed"; tcfail=1; fail=1
		fi
		# 2026-07-24: const qualifier for global and local variables and parameters --
		# purely in the frontend (no IR difference); forbids assignment/++/-- on the
		# qualified variable itself.
		tc_check 'const int g = 7; int main(){ putint(g); }'                  '7'
		tc_check 'int main(){ const int x = 5; putint(x + 1); }'             '6'
		if build/qcc_p 'const int g = 7; int main(){ g = 8; putint(g); }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo "ok    qcc: assignment to a const global is diagnosed"
		else
			echo "FAIL  qcc: const global diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ const int x = 5; x = 6; putint(x); }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo "ok    qcc: assignment to a const local is diagnosed"
		else
			echo "FAIL  qcc: const local diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int bump(const int x){ x = x + 1; return x; } int main(){ putint(bump(1)); }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo "ok    qcc: assignment to a const parameter is diagnosed"
		else
			echo "FAIL  qcc: const parameter diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ const int x = 5; x++; putint(x); }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo "ok    qcc: ++/-- on a const variable is diagnosed"
		else
			echo "FAIL  qcc: const ++/-- diagnostic missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: "static" local variables persist across calls (registered as a
		# normal GLOBAL, see tc_staticlocal in qcc.lextab). "static" on functions
		# and global variables is a no-op (internal linkage has no meaning within one
		# translation unit).
		tc_check 'int bump(){ static int counter; counter = counter + 1; return counter; } int main(){ putint(bump()); putint(bump()); putint(bump()); }' '1\n2\n3'
		tc_check 'static int add(int a, int b){ return a + b; } int main(){ putint(add(2, 3)); }' '5'
		tc_check 'static int g = 7; int main(){ putint(g); }' '7'
		tc_check 'int f(){ static const int limit; return limit; } int main(){ putint(f()); }' '0'
		tc_check 'int x = 42; int f(){ static int *p; p = &x; return *p; } int main(){ putint(f()); }' '42'
		if build/qcc_p 'int f(){ static const int limit; limit = 5; return limit; } int main(){ putint(f()); }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo "ok    qcc: assignment to a static const local is diagnosed"
		else
			echo "FAIL  qcc: static const diagnostic missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{ int x; }; int f(){ static struct P p; return p.x; } int main(){ putint(f()); }' 2>&1 | grep -q 'static struct locals not yet supported'; then
			echo "ok    qcc: static struct local is rejected on purpose (separate step)"
		else
			echo "FAIL  qcc: static struct diagnostic missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: static initializers -- globalValue (number/negative/bool literal)
		# stays the fast path WITHOUT runtime code (tc_staticlocal extracts the value
		# from the raw text).
		tc_check 'int bump(){ static int counter = 10; counter = counter + 1; return counter; } int main(){ putint(bump()); putint(bump()); }' '11\n12'
		tc_check 'int f(){ static int x = -5; return x; } int main(){ putint(f()); }' '-5'
		tc_check 'int f(){ static bool b = true; return b; } int main(){ putint(f()); }' '1'
		tc_check 'int f(){ static char c = 65; return c; } int main(){ putint(f()); }' '65'
		tc_check 'int f(){ static int *p = 0; return p == 0; } int main(){ putint(f()); }' '1'
		if build/qcc_p 'int f(){ static int *p = 5; return 0; } int main(){ putint(f()); }' 2>&1 | grep -q 'static local pointer initializer must be 0'; then
			echo "ok    qcc: static pointer initializer != 0 is diagnosed"
		else
			echo "FAIL  qcc: static pointer initializer diagnostic missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: non-constant static initializer (staticRuntimeInit = expr) -- an
		# ordered alternative (globalValue first, then staticRuntimeInit). A runs-once
		# guard with a hidden bool flag global (__static_init_<name>) ensures that ONLY
		# the first call stores the value. Simplification: the expression is evaluated on
		# EVERY call (not only once as in ISO C) -- identical behavior for side-effect-free
		# expressions, the normal case.
		tc_check 'int base(){ return 10; } int f(){ static int x = base() + 5; x += 1; return x; } int main(){ putint(f()); putint(f()); putint(f()); }' '16\n17\n18'
		tc_check 'int y=1; int bump(){ static int counter = y; counter = counter + 1; return counter; } int main(){ putint(bump()); putint(bump()); }' '2\n3'
		tc_check 'int f(int n){ static int x = n * 2; return x; } int main(){ putint(f(5)); putint(f(100)); }' '10\n10'
		if build/qcc_p 'int base(){ return 3; } int f(){ static const int x = base()+1; x = 5; return x; } int main(){ putint(f()); }' 2>&1 | grep -q 'cannot assign to const variable'; then
			echo "ok    qcc: assignment to a static const local with runtime initializer is diagnosed"
		else
			echo "FAIL  qcc: static const diagnostic with runtime initializer missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'char* mk(){ return "hi"; } int f(){ static int x = mk(); return x; } int main(){ putint(f()); }' 2>&1 | grep -q 'static initializer expects int, got char\*'; then
			echo "ok    qcc: type mismatch of a runtime static initializer is diagnosed"
		else
			echo "FAIL  qcc: type check for a runtime static initializer missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: pointee constness for "const T*" -- TCType.pointeeConst travels
		# through pointer arithmetic and parameter passing. Writing THROUGH the pointer
		# (*p = .., p[i] = ..) is forbidden, the pointer itself stays assignable (covers
		# the usual "p++" idiom and const char* line parameters).
		tc_check 'int values[3] = {1,2,3}; int main(){ const int *p = values; p += 1; putint(*p); }' '2'
		tc_check 'int main(){ int x=42; const int *p = &x; putint(*p); putint(p[0]); }' '42\n42'
		tc_check 'int f(const int *p){ return *p; } int main(){ int x=42; putint(f(&x)); }' '42'
		if build/qcc_p 'int main(){ int x=1; const int *p = &x; *p = 5; putint(x); }' 2>&1 | grep -q 'cannot assign through pointer to const'; then
			echo "ok    qcc: writing through a const pointer (*p = ..) is diagnosed"
		else
			echo "FAIL  qcc: const pointer write protection (*p) missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int main(){ int a[3]; const int *p = a; p[0] = 5; putint(a[0]); }' 2>&1 | grep -q 'cannot assign through pointer to const'; then
			echo "ok    qcc: writing through a const pointer (p[i] = ..) is diagnosed"
		else
			echo "FAIL  qcc: const pointer write protection (p[i]) missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int g[3]; const int *p; int main(){ p = g; p[0] = 5; putint(g[0]); }' 2>&1 | grep -q 'cannot assign through pointer to const'; then
			echo "ok    qcc: writing through a global const pointer is diagnosed"
		else
			echo "FAIL  qcc: const pointer write protection (global) missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'int f(const int *p){ *p = 5; return *p; } int main(){ int x=1; putint(f(&x)); }' 2>&1 | grep -q 'cannot assign through pointer to const'; then
			echo "ok    qcc: writing through a const pointer parameter is diagnosed"
		else
			echo "FAIL  qcc: const pointer write protection (parameter) missing"; tcfail=1; fail=1
		fi
		# 2026-07-24: direct p.field[i] indexing of array fields -- member gets an
		# optional index of its own; IPADD+LOADIND (read) or IPADD (write) instead of a
		# new opcode.
		tc_check 'struct P{int x; char buf[4];}; int main(){ struct P p; p.buf[0]=65; p.buf[1]=66; putchar(p.buf[0]); putchar(p.buf[1]); }' 'AB'
		tc_check 'struct P{int a[3];}; int main(){ struct P p; int i; i = 1; p.a[0]=10; p.a[1]=20; p.a[2]=30; putint(p.a[i]); }' '20'
		tc_check 'struct P{int x; char buf[4];}; int main(){ struct P p; p.x=7; p.buf[0]=1; putint(p.x); putint(p.buf[0]); }' '7\n1'
		tc_check 'struct P{int a[3];}; int main(){ struct P p; p.a[0]=5; p.a[0] += 3; putint(p.a[0]); }' '8'
		tc_check 'struct P{int a[3];}; int main(){ struct P p; p.a[0]=10; p.a[1]=20; putint(1 + p.a[0] + p.a[1]); }' '31'
		tc_check 'struct P{char buf[4];}; int main(){ struct P p; char* q; q = p.buf; q[0]=9; putchar(p.buf[0]); }' '\t'
		if build/qcc_p 'struct P{int x;}; int main(){ struct P p; putint(p.x[0]); }' 2>&1 | grep -q 'scalar struct field cannot be indexed'; then
			echo "ok    qcc: indexing a scalar struct field is diagnosed"
		else
			echo "FAIL  qcc: diagnostic for indexing a scalar struct field missing"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{char buf[4];}; int main(){ struct P p; p.buf[9]=1; }' 2>&1 | grep -q 'constant array index 9 out of range'; then
			echo "ok    qcc: constant index out of range at p.field[i] is diagnosed"
		else
			echo "FAIL  qcc: bounds check for p.field[i] missing"; tcfail=1; fail=1
		fi
		# 2026-07-25: pointer fields in a struct -- ALWAYS 8 bytes size/alignment (see
		# tcRegisterStruct), so that the same frontend-computed offset stays valid for 68k
		# (4-byte pointers) AND ARM64 (8-byte pointers).
		tc_check 'struct P{char* text; int len;}; int main(){ struct P p; char msg[4]; char* t; msg[0]=72; msg[1]=105; msg[2]=0; p.text=msg; p.len=2; t=p.text; putchar(t[0]); putchar(t[1]); putint(p.len); }' 'Hi2'
		# 2026-09-07: DIRECT indexing THROUGH a pointer field now works (a test that
		# REQUIRED the diagnostic was reversed). The callers only have the ADDRESS of the
		# field on the stack and need the pointer IN it -- first LOADIND p, then the
		# index step (tcEmitPtrFieldIndex, one function for all six emission places).
		# On a real 68k tools/test_struct_68k.sh checks this in cases 29-34.
		tc_check 'struct P{char* text; int len;}; int main(){ struct P p; char msg[4]; msg[0]=72; msg[1]=105; msg[2]=0; p.text=msg; p.len=2; putchar(p.text[0]); putchar(p.text[1]); putint(p.len); }' 'Hi2'
		tc_check 'struct P{char* text;}; int main(){ struct P p; char msg[4]; p.text=msg; p.text[0]=74; p.text[1]=75; putchar(msg[0]); putchar(msg[1]); }' 'JK'
		tc_check 'struct P{int* v;}; int main(){ struct P p; int a[3]; int i; i=2; a[2]=41; p.v=a; putint(p.v[i]); p.v[i]=42; putint(a[2]); }' '41\n42'
		# 2026-09-08: CHAINED indexing of a struct field (field[i][j]) implemented with a
		# second index scratch (tcEmitFieldRowColIndex), the same technique as
		# tcEmitPointerIndexChain.
		tc_check 'struct S{char t[4][8];}; int main(){ struct S s; s.t[1][2]=9; putint(s.t[1][2]); }' '9'
		tc_check 'struct S{char t[4][8];}; static struct S g; int main(){ struct S *sp; sp=&g; sp->t[1][2]=7; putint(sp->t[1][2]); }' '7'
		# the ROW access on a 2D field works and must stay so: "sp->t[i]" yields the
		# pointer to row i
		tc_check 'struct S{char t[4][8]; int n;}; static struct S g; int main(){ struct S *sp; char *z; int i; i=2; sp=&g; z=sp->t[i]; z[3]=66; z=sp->t[2]; putchar(z[3]); }' 'B'
		# 2026-09-07: const ON A STRUCT FIELD. The qualifier used to be parsed and
		# DISCARDED (fieldConstKw was an action-less copy of constKw), so four forms
		# passed SILENTLY while the same is reported for a variable. fieldConstKw now has
		# an action with a flag of its own that affects only fields.
		if build/qcc_p 'struct P{const int n; int m;}; int main(){ struct P p; p.n=1; }' 2>&1 | grep -q 'cannot assign to const struct field'; then
			echo "ok    qcc: writing a const field is reported"
		else
			echo "FAIL  qcc: writing a const field passes silently"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{const int n; int m;}; static struct P g; int main(){ struct P *sp; sp=&g; sp->n=1; }' 2>&1 | grep -q 'cannot assign to const struct field'; then
			echo "ok    qcc: writing a const field through -> is reported"
		else
			echo "FAIL  qcc: const field through -> passes silently"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{const int a, b; int m;}; int main(){ struct P p; p.a=1; }' 2>&1 | grep -q 'cannot assign to const struct field'; then
			echo "ok    qcc: with \"const int a, b\" a is constant"
		else
			echo "FAIL  qcc: with \"const int a, b\" a stays writable"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{const int a, b; int m;}; int main(){ struct P p; p.b=1; }' 2>&1 | grep -q 'cannot assign to const struct field'; then
			echo "ok    qcc: with \"const int a, b\" b is constant too"
		else
			echo "FAIL  qcc: with \"const int a, b\" b stays writable"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{const char* cp;}; int main(){ struct P p; char b[4]; p.cp=b; p.cp[0]=65; }' 2>&1 | grep -q 'cannot assign through pointer to const'; then
			echo "ok    qcc: writing THROUGH a const pointer field is reported"
		else
			echo "FAIL  qcc: writing through a const pointer field passes silently"; tcfail=1; fail=1
		fi
		if build/qcc_p 'struct P{const char* cp;}; static struct P g; int main(){ struct P *sp; char b[4]; sp=&g; sp->cp=b; sp->cp[0]=65; }' 2>&1 | grep -q 'cannot assign through pointer to const'; then
			echo "ok    qcc: the same through -> is reported"
		else
			echo "FAIL  qcc: the same through -> passes silently"; tcfail=1; fail=1
		fi
		# and what MUST stay ALLOWED -- a too strict check would only show up when
		# self-hosting (QCC's own parser relies on "actionLog[i].start = start" with
		# "const char* start"): the POINTER itself is not constant, only the pointee;
		# reading works; the non-const neighbor field stays writable.
		tc_check 'struct P{const char* cp; int m;}; int main(){ struct P p; char b[4]; b[0]=65; p.cp=b; p.m=7; putchar(p.cp[0]); putint(p.m); }' 'A7'
		tc_check 'struct P{const int n; int m;}; int main(){ struct P p; p.m=9; putint(p.m); }' '9'
		# the next struct must not be affected:
		tc_check 'struct P{const int a;}; struct Q{int b;}; int main(){ struct Q q; q.b=5; putint(q.b); }' '5'
		# a SCALAR field without pointer type stays non-indexable -- the diagnostic is
		# above and must stay.
		# arr[i].field (2026-07-25): an ARRAY of structs addressed by a runtime index,
		# THEN field access. The opcode IPADDN scales a pointer by a RUNTIME byte size
		# (here sizeof(struct Rec)) instead of a fixed type-tag size like IPADD.
		tc_check 'struct Rec { int a; int b; }; int main(){ struct Rec arr[3]; arr[0].a=10; arr[0].b=11; arr[1].a=20; arr[1].b=21; arr[2].a=30; arr[2].b=31; putint(arr[0].a); putint(arr[0].b); putint(arr[1].a); putint(arr[1].b); putint(arr[2].a); putint(arr[2].b); }' '10\n11\n20\n21\n30\n31'
		# the case that exposed the allocation bug: a struct with a pointer field (8-byte
		# layout) in an array -- without the fix arr[1]/arr[2] would be outside the too
		# small block ("pointer outside object").
		tc_check 'struct Rec { char name[8]; char* text; }; int main(){ struct Rec arr[3]; char* n; n = arr[0].name; n[0]=65; n = arr[1].name; n[0]=66; n = arr[2].name; n[0]=67; n = arr[1].name; n[0] = 88; n = arr[0].name; putchar(n[0]); n = arr[1].name; putchar(n[0]); n = arr[2].name; putchar(n[0]); }' 'AXC'
		# 2026-09-08: arr[i].field[j] (field one-dimensional) is implemented -- the same
		# second index scratch as for field[i][j] stashes the field index j while arr[i]'s
		# own index is consumed by the address computation (tcEmitStashedFieldIndex).
		tc_check 'struct Rec { char name[8]; }; int main(){ struct Rec arr[3]; arr[0].name[3]=8; putint(arr[0].name[3]); }' '8'
		# ptr[i].field (2026-07-25): a LOCAL pointer-to-struct variable, indexed, then
		# field access -- needed for routinesC[i].name/.text in the self-hosting pilot.
		# LOADP instead of PUSHADDR, otherwise the same IPADDN idea.
		tc_check 'struct Rec { int a; int b; }; int main(){ struct Rec arr[3]; struct Rec* p; arr[0].a=10; arr[1].a=20; arr[2].a=30; p = arr; putint(p[0].a); putint(p[1].a); putint(p[2].a); p[1].a = 99; putint(arr[1].a); }' '10\n20\n30\n99'
		tc_check 'struct Rec { char name[8]; }; int main(){ struct Rec arr[2]; struct Rec* p; p = arr; p[1].name[2]=6; putint(p[1].name[2]); }' '6'
		# The grammar extension for arr[i].field makes every "indexed then member"
		# combination parsable. Local/global x array of structs/pointer to struct x
		# with/without field index all have code generation; everything else (here: a
		# pointer to a NON-struct type) must still be diagnosed cleanly.
		if build/qcc_p 'int main(){ int x=1; int* p=&x; putint(p[0].a); }' 2>&1 | grep -q 'indexed variable followed by a member access is only supported for a fixed array of structs, or a pointer to struct'; then
			echo "ok    qcc: an indexed pointer to a non-struct with a field suffix is still diagnosed"
		else
			echo "FAIL  qcc: diagnostic for an indexed non-struct pointer with a field suffix missing -- risk of silent wrong code!"; tcfail=1; fail=1
		fi
		# sizeof(structArray) must yield the WHOLE array size (count * structByteSize),
		# not the size of one element.
		tc_check 'struct Rec { int a; int b; }; int main(){ struct Rec arr[3]; putint(sizeof(arr)); putint(sizeof(struct Rec)); }' '24\n8'
		# Global structs (2026-07-25): scalar global structs, global arrays of structs AND
		# global pointer-to-struct variables -- code generation in tc_varref/tc_target is
		# structurally identical to the local case (ADDRG/PUSHADDR G instead of PUSHADDR
		# L, LOADGP instead of LOADP).
		tc_check 'struct Rec { int a; int b; }; struct Rec g; int main(){ g.a = 42; g.b = 99; putint(g.a); putint(g.b); }' '42\n99'
		tc_check 'struct Rec { int a; int b; }; struct Rec garr[3]; int main(){ garr[0].a=10; garr[1].a=20; garr[2].a=30; putint(garr[0].a); putint(garr[1].a); putint(garr[2].a); }' '10\n20\n30'
		tc_check 'struct Rec { int a; int b; }; struct Rec garr[3]; struct Rec* gp; int main(){ gp = garr; gp[0].a=100; gp[1].a=200; putint(garr[0].a); putint(garr[1].a); putint(gp[1].a); }' '100\n200\n200'
		tc_check 'struct Rec { int a; int b; }; struct Rec garr[3]; struct Rec g; int main(){ putint(sizeof(garr)); putint(sizeof(g)); putint(sizeof(struct Rec)); }' '24\n8\n8'
		# 2026-09-16: the initializer of a global struct variable is IMPLEMENTED (opcode
		# GINITAT) instead of diagnosed -- the old diagnostic test was replaced by value
		# tests.
		tc_check 'struct Rec { int a; }; struct Rec g = {1}; int main(){ putint(g.a); }' '1'
		tc_check 'struct Rec { int a; }; struct Rec g[2][2]; int main(){ g[1][1].a=88; putint(g[1][1].a); }' '88'
		# 2026-07-24: more than 2 array dimensions -- generalized to
		# tcCheckNDIndex/tcEmitNDCombine (TC_MAXDIMS=6); a flat row-major index through
		# Horner's scheme, no new opcode, no backend change.
		tc_check 'int main(){ int m[2][3][4]; int i; int j; int k; for(i=0;i<2;i+=1){ for(j=0;j<3;j+=1){ for(k=0;k<4;k+=1){ m[i][j][k]=i*100+j*10+k; } } } putint(m[1][2][3]); putint(m[0][0][0]); putint(m[1][0][2]); }' '123\n0\n102'
		tc_check 'int g[2][2][2]; int main(){ g[0][0][0]=1; g[0][0][1]=2; g[0][1][0]=3; g[1][1][1]=8; putint(g[1][1][1]); putint(g[0][1][0]); putint(g[0][0][1]); }' '8\n3\n2'
		tc_check 'int m[2][2][2] = {1,2,3,4,5,6,7,8}; int main(){ putint(m[1][1][1]); putint(m[0][1][0]); }' '8\n3'
		tc_check 'int main(){ int m[2][2][2]; m[0][0][0]=5; m[1][1][1]=10; putint(1 + m[0][0][0] + m[1][1][1]); }' '16'
		tc_check 'int main(){ int m[2][3][4]; int* p=m[1][2]; p[3]=91; putint(m[1][2][3]); }' '91'
		if build/qcc_p 'int main(){ int m[2][2][2][2][2][2][2]; putint(1); }' 2>&1 | grep -q 'too many array dimensions (max 6)'; then
			echo "ok    qcc: exceeding TC_MAXDIMS is diagnosed"
		else
			echo "FAIL  qcc: TC_MAXDIMS diagnostic missing"; tcfail=1; fail=1
		fi
		# Bug found and fixed (2026-07-25): an indexed (or call) expression as RIGHT
		# operand of a comparison ("nc != name[j]") gave wrong type errors --
		# tcRel0/tcRel1 (set by the comparison operator) were consumed by the NESTED
		# tc_expr action of the inner index expression before the outer comparison was
		# complete. Fix: the same save-and-clear pattern as for tcPendingAdd/tcPendingMul.
		tc_check 'int main(){ char a[2]; char b[2]; a[0]=65; b[0]=65; if (a[0] != b[0]) { putint(0); } else { putint(1); } b[0]=66; if (a[0] != b[0]) { putint(2); } else { putint(3); } }' '1\n2'
		# Bug found and fixed (2026-09-09): several pointer declarators in ONE statement
		# ("char *a, *b;") -- pointerDecl appeared only ONCE before the whole declarator
		# list instead of per declarator. For locals and struct fields a SILENT parse
		# error; for globals SILENTLY WRONG code ("char *a, *b;" became "char **b",
		# "char* a, b;" wrongly made "b" a pointer). One test per affected place,
		# including MIXED declarators (only a name WITH its own star is a pointer, as in
		# C).
		tc_check 'int main(){ int x=5; int y=9; int *a, *b; a=&x; b=&y; putint(*a); putint(*b); }' '5\n9'
		tc_check 'int main(){ int x=7; int *a, y=3; a=&x; putint(*a); putint(y); }' '7\n3'
		tc_check 'struct P { char *a, *b; }; int main(){ struct P p; char ca=65; char cb=66; p.a=&ca; p.b=&cb; putchar(*p.a); putchar(*p.b); }' 'AB'
		tc_check 'char ca=65; char cb=66; char *a, *b; int main(){ a=&ca; b=&cb; putchar(*a); putchar(*b); }' 'AB'
		tc_check 'int x=5; int *a, b=3; int main(){ a=&x; putint(*a); putint(b); }' '5\n3'
		# Bug found and fixed (2026-09-09): the same multiple-declarator error in
		# typedefDecl -- "typedef struct modhcom mh_com, *Mh_com;" failed silently because
		# typedefTargetName allowed only ONE name. pointerDecl moved from typedefType into
		# a new typedefDeclarator (one pointer level per declarator). Tests: named struct
		# type, scalar type, anonymous struct in the typedef (only the FIRST declarator
		# registers the structure, further ones reuse it) and three declarators of mixed
		# level.
		tc_check 'struct M { int a; }; typedef struct M mh_com, *Mh_com; int main(){ mh_com x; Mh_com p; x.a=42; p=&x; putint(p->a); }' '42'
		tc_check 'typedef int I, *IP; int main(){ I x=7; IP p; p=&x; putint(*p); putint(x); }' '7\n7'
		tc_check 'typedef struct { int a; } S, *SP; int main(){ S s; SP p; s.a=9; p=&s; putint(p->a); putint(s.a); }' '9\n9'
		tc_check 'typedef int A, *B, **C; int main(){ int x=5; A a=x; B b=&x; C c=&b; putint(a); putint(*b); putint(**c); }' '5\n5\n5'
		# Real 16-bit base type "short"/"unsigned short" (2026-09-09; system headers
		# define u_int16 as "unsigned short" and use plain short fields). Deliberate
		# simplification as for char: ALWAYS loaded zero-extended (short b=-1; comes back
		# as 65535 -- the bit pattern is right, only the interpretation is unsigned).
		# Tests: locals + sizeof, a global with arithmetic, array, pointer and a struct
		# with real field size (int BEFORE the two short fields on purpose, see the note
		# below).
		tc_check 'int main(){ short a=7, b=-1; putint(a); putint(b); putint(sizeof(short)); putint(sizeof(a)); }' '7\n-1\n2\n2'
		# KNOWN_BUGS 15 (2026-12-05): short and signed char are signed, unsigned short and char
		# (unsigned, as on ARM64) are not -- in locals, globals, arrays through a pointer,
		# parameters, casts and returns.
		tc_check 'int main(){ unsigned short u; signed char c; char d; u = 65535; c = -5; d = 200; putint(u); putint(c); putint(d); }' '65535\n-5\n200'
		tc_check 'short g; unsigned short gu; signed char gc; int main(){ g=-9; gu=65000; gc=-100; putint(g); putint(gu); putint(gc); }' '-9\n65000\n-100'
		tc_check 'int f(short a, signed char b, unsigned short c){ return a*1000+b*10+c; } int main(){ putint(f(-3, -2, 65000)); }' '61980'
		tc_check 'int main(){ short a[2]; short *p; a[1] = -7; p = a; putint(p[1]); putint((short)70000); putint((signed char)200); putint((unsigned short)-1); }' '-7\n4464\n-56\n65535'
		tc_check 'short h(void){ return 40000; } signed char k(void){ return 255; } int main(){ putint(h()); putint(k()); }' '-25536\n-1'
		# --- float (2026-09-17, a 4-byte type since 2026-12-05) ------------------
		# float is a base type of its own ('f'): stored as a 4-byte IEEE single, computed
		# as double (FLT_EVAL_METHOD 1). Stores and (float) casts round to single
		# precision; the rounding cases below would give 0 with the old 8-byte float.
		tc_check 'int main(){ float f; f=1.5; putint((int)(f*2.0)); }' '3'
		tc_check 'float g; int main(){ g=2.5; putint((int)(g*2.0)); }' '5'
		tc_check 'float g = 1.5; int main(){ putint((int)(g*2.0)); }' '3'
		tc_check 'float ga[2]; int main(){ ga[1]=3.5; putint((int)(ga[1]*2.0)); }' '7'
		tc_check 'int f(float x){ return (int)x; } int main(){ putint(f(3.5)); }' '3'
		tc_check 'float f(void){ return 1.5; } int main(){ putint((int)(f()*4.0)); }' '6'
		tc_check 'struct S{ float x; int n; }; int main(){ struct S s; s.x=1.5; s.n=3; putint((int)(s.x*2.0)+s.n); }' '6'
		tc_check 'int main(){ float a[3]; a[1]=2.5; putint((int)(a[1]*2.0)); }' '5'
		tc_check 'int main(){ float f; f=1.0; f++; putint((int)f); }' '2'
		tc_check 'int main(){ float f; float *p; f=2.5; p=&f; putint((int)(*p*2.0)); }' '5'
		tc_check 'typedef float real; int main(){ real r; r=1.5; putint((int)(r*2.0)); }' '3'
		tc_check 'int main(){ putint(sizeof(float)); putint(sizeof(double)); }' '4\n8'
		tc_check 'struct S{ float x; float y; int n; }; int main(){ float a[5]; putint(sizeof(struct S)); putint(sizeof(a)); }' '12\n20'
		tc_check 'int main(){ float f; double d; d=0.1; f=d; putint((int)((f-d)*10000000000.0)); }' '14'
		tc_check 'int main(){ double d; d=0.1; putint((int)(((float)d)*1000000000.0)); }' '100000001'
		tc_check 'float g = 0.1; float ga[2] = { 0.1, -2.5 }; int main(){ putint((int)(g*1000000000.0)); putint((int)(ga[1]*10.0)); }' '100000001\n-25'
		tc_check 'float h(float a){ return a / 3.0; } int main(){ putint((int)(h(1.0)*1000000000.0)); }' '333333343'
		tc_check 'int main(){ float x; x = 1.0; putint((int)(((float)(x/3.0))*1000000000.0)); putint((int)((x/3.0)*1000000000.0)); }' '333333343\n333333333'
		tc_check 'int main(){ float a[2]; float *p; p = a; *p = 0.1; p[1] = 0.2; putint((int)((a[0]+a[1])*1000000000.0)); }' '300000004'
		# the neighbors must not have changed
		tc_check 'int main(){ double d; d=1.5; putint((int)(d*2.0)); }' '3'
		tc_check 'int main(){ long double d; d=1.5; putint((int)(d*2.0)); }' '3'
		tc_check 'short g=300; int main(){ g=g+1; putint(g); }' '301'
		tc_check 'int main(){ short arr[3]; int i; for(i=0;i<3;i=i+1) arr[i]=i*10; putint(arr[0]); putint(arr[1]); putint(arr[2]); }' '0\n10\n20'
		tc_check 'int main(){ short x=42; short *p; p=&x; putint(*p); *p=7; putint(x); }' '42\n7'
		tc_check 'struct M { int c; short a; short b; }; int main(){ struct M m; m.c=99999; m.a=100; m.b=200; putint(m.c); putint(m.a); putint(m.b); putint(sizeof(struct M)); }' '99999\n100\n200\n8'
		# --- K&R function definitions (C89 6.7.1, 2026-09-16) ---------------------
		# The FIRST two cases are the real guards and check more than "it runs": the
		# declarations are in a DIFFERENT order than the names in parentheses or have
		# different types. An emitter that simply creates parameters in declaration
		# order would give a wrong result here instead of an error -- exactly the silent
		# kind of error that slips through without a discriminating expected value.
		tc_check 'int sub(a,b) int b; int a; { return a-b; } int main(){ putint(sub(30,7)); }' '23'
		tc_check 'int f(a,b) char *b; int a; { return a + *b; } int main(){ putint(f(2,"A")); }' '67'
		tc_check 'int add(a,b) int a; int b; { return a+b; } int main(){ putint(add(3,4)); }' '7'
		tc_check 'int add(a,b) int a, b; { return a+b; } int main(){ putint(add(20,3)); }' '23'
		tc_check 'int len(s) char *s; { int n; n=0; while(*s){ n=n+1; s=s+1; } return n; } int main(){ putint(len("hallo")); }' '5'
		tc_check 'int f(b) char b[]; { return b[1]; } int main(){ putint(f("xy")); }' '121'
		tc_check 'int f(d) double d; { return (int)(d*2.0); } int main(){ putint(f(1.5)); }' '3'
		tc_check 'int f(s) short s; { return s+1; } int main(){ putint(f(9)); }' '10'
		tc_check 'int f(u) unsigned int u; { return u+1; } int main(){ putint(f(100)); }' '101'
		# a name in parentheses WITHOUT declaration is implicitly int in C89 -- valid
		tc_check 'int f(a,b) int a; { return a+b; } int main(){ putint(f(40,2)); }' '42'
		tc_check 'int fak(n) int n; { if(n<2) return 1; return n*fak(n-1); } int main(){ putint(fak(5)); }' '120'
		tc_check 'struct P { int x; int y; }; int f(p) struct P *p; { return p->x + p->y; } int main(){ struct P s; s.x=3; s.y=4; putint(f(&s)); }' '7'
		tc_check 'int k(x) int x; { return x; } int an(int y){ return y*3; } int main(){ putint(k(2)+an(5)); }' '17'
		# K&R must NOT displace ANSI. The typedef case is the critical one: "f(myint a)"
		# looks exactly like a K&R name list inside the parentheses. It works only because
		# krParams requires AT LEAST ONE declaration between ")" and "{" -- without that
		# the same would happen as with unary plus.
		tc_check 'typedef int myint; int f(myint a){ return a+1; } int main(){ putint(f(9)); }' '10'
		tc_check 'typedef char* str; int f(str s){ return *s; } int main(){ putint(f("A")); }' '65'
		# conversely: when the same name is a typedef AND a K&R parameter, K&R wins --
		# the name is a parameter name there, not a type
		tc_check 'typedef int a; int f(a) int a; { return a+1; } int main(){ putint(f(7)); }' '8'
		tc_check 'int f(int a,int b){ return a*b; } int main(){ putint(f(2,5)); }' '10'
		tc_check 'int f(){ return 5; } int main(){ putint(f()); }' '5'
		tc_check 'int f(void){ return 6; } int main(){ putint(f()); }' '6'
		# a declaration that matches no name in parentheses is a typo and is REPORTED,
		# not swallowed
		if build/qcc_p 'int f(a) int a; int zz; { return a; }' 2>&1 | grep -q 'names no parameter'; then
			echo "ok    qcc K&R: declaration without a matching parameter name is diagnosed"
		else
			echo "FAIL  qcc K&R: declaration without a matching parameter name is NOT reported"; tcfail=1; fail=1
		fi
		# NOTE -- a real, pre-existing limit of THIS oracle (not of the compiler: on the
		# 68030 the full chain is byte-identically correct with the field order "short a;
		# short b; int c;"). qccvm models a pointer as (block, byte offset) and a struct
		# field in it as "block[offset // type size]" (pointer_index), which silently
		# assumes that fields of different size NEVER collide on the same index. "short
		# a@0 -> index 0, short b@2 -> index 1, int c@4 -> index 1": b and c land on the
		# same list slot. A real repair would be a byte-exact memory model in qccvm.py --
		# a separate project. Hence the field order "int BEFORE the shorts" above.
		# KERNEL CONSTRUCTS (2026-12-01): forms the 68k kernel sources use and qcir
		# rejected (requests Q1-Q7 from the kernel QCC probe).
		# Q6: an initializer list over several lines -- the raw-text scanners skipped
		# only blanks and tabs, so the line break ended the list early.
		tc_check 'static const unsigned short T[] = {
2,
5
}; int main(){ putint(T[0] + T[1]); }' '7'
		tc_check 'int g[3] =
{ 1,
  2, 3 }; int main(){ putint(g[2]); }' '3'
		# Q3/Q5: an array size is a full integer constant expression. The former
		# evaluator computed "2 + 3 * 4" from left to right (20), read struct field
		# sizes as decimal digits only ("[0x10]" became a scalar field) and failed on
		# parentheses, sizeof and ?:.
		tc_check 'int main(){ char a[2 + 3 * 4]; putint(sizeof(a)); }' '14'
		tc_check 'struct S { char a[(2 + 3)]; char b[0x10]; char c[8 + 8]; }; int main(){ putint(sizeof(struct S)); }' '37'
		tc_check 'enum E { N = 3 }; int g[(N << 2) | 1]; int main(){ putint(sizeof(g) / sizeof(int)); }' '13'
		tc_check 'struct S { int a; char b[10]; }; typedef char Fits[(sizeof(struct S) <= 16) ? 1 : -1]; int main(){ putint(sizeof(struct S)); }' '14'
		tc_check 'int g[sizeof(long) + sizeof(short) + sizeof(char)]; int main(){ putint(sizeof(g)); }' '28'
		tc_check 'struct S { char a[(1 ? 4 : 0)]; int b; }; int main(){ struct S s; s.b = 9; s.a[3] = 2; putint(s.b + s.a[3]); }' '11'
		# a failed compile-time check, a target-dependent size and a variable are
		# REPORTED; an array typedef name is no type (QCC has no array types)
		for src in 'typedef char Fits[(4 <= 3) ? 1 : -1]; int main(){ return 0; }' \
		           'struct P { char* p; }; typedef char Fits[sizeof(struct P) == 4 ? 1 : -1]; int main(){ return 0; }' \
		           'int n; int g[n]; int main(){ return 0; }' \
		           'typedef char Chk[4]; Chk x; int main(){ return 0; }'; do
			if build/qcc_p "$src" 2>/dev/null | tail -1 | grep -q '^SEMERR$'; then :
			else echo "FAIL  qcc: array size not reported: [$src]"; tcfail=1; fail=1; fi
		done
		# Q1: "(x) * y", "(x) - y", "(x) & y" are a product, difference and mask when x
		# is a variable and a cast when x is a type (CHECK AFTER castType, tc_castcheck).
		# The precedence must stay that of C: "x / (a) * b" is (x / a) * b.
		tc_check 'int f(int s){ return (s) * 4 - (s) - 1; } int main(){ putint(f(5)); }' '14'
		tc_check 'int main(){ int x = 6; int m = 3; int b = 10; putint((x) & m); putint((b + (x) * m)); }' '2\n28'
		tc_check 'int main(){ int x = 12; int a = 3; int b = 2; putint(x / (a) * b); }' '8'
		tc_check 'typedef int T; typedef struct { int v; } S, *PS; int main(){ int x = 3; int *p = &x; S s; PS q = &s; s.v = 4; putint((T) *p + (T) -1); putint((PS) q == q); }' '2\n1'
		tc_check68 'int f(int s){ return (s) * 4 - (s) - 1; } int main(){ putint(f(5)); }' '14'
		# Q7: a string literal on a static local array (and pointer) becomes data of the
		# hidden global, as for a global; the value persists across calls.
		tc_check 'int f(int i){ static const unsigned char m[] = "abc"; return m[i]; } int main(){ putint(f(1)); putint(sizeof("abc")); }' '98\n4'
		tc_check 'int f(int i){ static char m[8] = "hi"; m[i] = m[i] + 1; return m[i]; } int main(){ putint(f(0)); putint(f(0)); putint(f(5)); }' '105\n106\n1'
		# (the 68k simulator knows no "#symbol" operand, so the pointer form is checked
		# through qccvm only, as for a global char* with a string)
		tc_check68 'int f(int i){ static const unsigned char m[] = "abc"; return m[i]; } int main(){ putint(f(2)); }' '99'
		tc_check 'int f(int i){ static const char *p = "xyz"; return p[i]; } int main(){ putint(f(2)); }' '122'
		# Q2: sizeof of a member or element, without evaluating the operand
		tc_check 'struct S { char n[8]; int x; }; int f(struct S *p){ return sizeof(p->n) + sizeof p->x; } int main(){ struct S s; putint(f(&s)); }' '12'
		tc_check 'unsigned short c[7]; int main(){ int m[3][4]; putint(sizeof(c) / sizeof(c[0])); putint(sizeof(m[1]) + sizeof(m[1][2])); }' '7\n20'
		tc_check 'struct T { int v; char w[3]; }; struct S { struct T t[3]; char a[6][64]; }; int main(){ struct S s; putint(sizeof(s.t[1].w) + sizeof(s.a[1])); }' '67'
		tc_check68 'struct S { char n[8]; }; int main(){ struct S s; struct S *p = &s; putint(sizeof(p->n) * 2); }' '16'
		# KNOWN_BUGS #4: a "U" suffix and a constant beyond int make the constant
		# unsigned, so comparison, division and shift follow the unsigned rules of C.
		tc_check 'int main(){ putint(-1 < 0U); putint(-1 < 1U); putint(-1 < 0xFFFFFFFF); putint(-1 > 0x7FFFFFFF); putint(-1 < 5); }' '0\n0\n0\n0\n1'
		tc_check 'int main(){ int m = -8; putint((m / 2U) > 1000U); putint(m / 2); }' '1\n-4'
		tc_check68 'int main(){ int m = -1; putint(m < 0U); putint(m < 0); }' '0\n1'
		# Pointer arithmetic on struct pointers is scaled by the struct size (it moved by 4
		# bytes only): p + i, i + p, p - i, p - q, and the run-loop form v->code + v->st[k].
		tc_check 'typedef struct { int op; char *s; int x; } I; I g[6]; int main(){ I *c = g; I *p; g[3].op = 7; g[4].op = 5; p = c + 3; putint(p->op); p = 1 + p; putint(p->op); p = p - 2; putint(p == c + 2); putint((int)(c + 5 - p)); return 0; }' '7\n5\n1\n3'
		tc_check68 'typedef struct { int st[4]; int *x; } V; typedef struct { int op; int a; int b; } I; I g[4]; V v; int main(){ I *p; g[0].op = 5; g[1].op = 8; g[2].op = 63; v.st[1] = 0; while (v.st[1] < 3) { p = g + v.st[1]; putint(p->op); v.st[1]++; } return 0; }' '5\n8\n63'
		# Review of PR #1 (Codex): 0U is still a null pointer constant; a static pointer
		# keeps the expression path; sizeof of a one-row 2D field; the array-size
		# evaluator follows the unsigned rules and does not evaluate unselected operands.
		tc_check 'int main(){ int *p = 0U; int x = -1; putint(p == 0U); putint(x < 0U); }' '1\n0'
		tc_check 'int main(){ static char *p = "abc" + 1; static const char m[] = "xyz"; putint(p[0]); putint(m[2]); }' '98\n122'
		tc_check 'struct S { char a[1][64]; char c[4][1]; }; int main(){ struct S s; putint(sizeof(s.a[0])); putint(sizeof(s.c[0])); putint(sizeof(s.c)); }' '64\n1\n4'
		tc_check 'int a[(-1 < 0U) ? 1 : 2]; int b[1 ? 4 : 1 / 0]; int c[0 && 1 / 0 ? 1 : 5]; int d[(sizeof(int) > -1) ? 1 : 9]; int main(){ putint(sizeof(a) / 4); putint(sizeof(b) / 4); putint(sizeof(c) / 4); putint(sizeof(d) / 4); }' '2\n4\n5\n9'
		# extern with const/volatile failed silently; const on an extern variable
		# protects it like a defined const global
		tc_check 'const int k = 5; extern const int k2; volatile int v; extern volatile int v2; extern const char *msg(void); int main(){ putint(k); }' '5'
		if build/qcc_p 'extern const int x; void f(void){ x = 1; } int main(){ return 0; }' 2>&1 | grep -q 'cannot assign to const'; then :
		else echo "FAIL  qcc: assignment to an extern const variable not reported"; tcfail=1; fail=1; fi
		# C99 array designated initializers ([idx] = val) and trailing comma (2026-12-07)
		tc_check 'int g[5] = { [1] = 10, 20, [4] = 40, }; int main(){ putint(g[0]); putint(g[1]); putint(g[2]); putint(g[3]); putint(g[4]); }' '0\n10\n20\n0\n40'
		tc_check 'int main(){ static int s[] = { [2] = 7, [0] = 3, }; putint(sizeof(s)); putint(s[0]); putint(s[1]); putint(s[2]); }' '12\n3\n0\n7'
		tc_check 'int c[] = { [3] = 7 }; int main(){ putint(sizeof(c)); putint(c[0]); putint(c[3]); }' '16\n0\n7'
		tc_check 'int d[3] = { [1] = 5, [1] = 8 }; int main(){ putint(d[0]); putint(d[1]); putint(d[2]); }' '0\n8\n0'
		tc_check 'int e[6] = { [1 + 2] = 55 }; int main(){ putint(e[0]); putint(e[3]); putint(e[5]); }' '0\n55\n0'
		tc_check 'int a[3] = { [1] = 5 }, b = 7; int main(){ putint(a[0]); putint(a[1]); putint(b); }' '0\n5\n7'
		tc_check 'int main(){ int a[5] = { [1] = 10, 20, [4] = 40, }; putint(a[0]); putint(a[1]); putint(a[2]); putint(a[3]); putint(a[4]); }' '0\n10\n20\n0\n40'
		tc_check 'static const char *names[3] = { [2] = "hi", }; int main(){ const char *p = names[2]; putint(names[0] == 0); putint(names[1] == 0); putint(p[0]); }' '1\n1\n104'
		if build/qcc_p 'int bad[3] = { [3] = 1 }; int main(){ return 0; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: out-of-bounds array designator not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'int bad2[3] = { [-1] = 1 }; int main(){ return 0; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: negative array designator not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'int bad3[3] = { 1, , 2 }; int main(){ return 0; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: double comma in initializer list not reported"; tcfail=1; fail=1; fi
		# C99 struct designated initializers (.field = val) (2026-12-07)
		tc_check 'struct P { int x; int y; }; int main(){ struct P p = { .y = 20, .x = 10, }; putint(p.x); putint(p.y); }' '10\n20'
		tc_check 'struct S { int a; int b; int c; }; int main(){ struct S s = { .b = 7 }; putint(s.a); putint(s.b); putint(s.c); }' '0\n7\n0'
		tc_check 'struct S { int a; int b; int c; }; int main(){ struct S t = { .b = 2, 3 }; putint(t.a); putint(t.b); putint(t.c); }' '0\n2\n3'
		tc_check 'struct P { int x; int y; }; int main(){ struct P q = { .x = 1, .x = 9 }; putint(q.x); putint(q.y); }' '9\n0'
		tc_check 'struct Item { const char *name; int val; }; struct Item g = { .val = 42, }; int main(){ putint(g.name == 0); putint(g.val); }' '1\n42'
		tc_check 'struct Item { const char *name; int val; }; int main(){ struct Item it = { .val = 42, .name = "ok", }; const char *s = it.name; putint(it.val); putint(s[0]); putint(s[1]); }' '42\n111\n107'
		# A string literal in a global struct initializer becomes GINITADDRAT (2026-12-08).
		tc_check 'struct Item { const char *name; int val; }; struct Item g = { .name = "ok", .val = 42 }; int main(){ putint(g.val); putint(g.name[1]); }' '42\n107'
		# Package 3 of the C99 work (2026-12-08): enumerations with a trailing comma, without a
		# tag and with constant expressions; constant expressions and address constants as
		# initializers; arrays of structures (KNOWN_BUGS 13, 16, 17, 34).
		tc_check 'enum E { A = 1 << 3, B, C = A + 0x10, D = '"'"'x'"'"', }; enum { P0, P1, P2, }; int main(){ putint(A); putint(B); putint(C); putint(D); putint(P2); }' '8\n9\n24\n120\n2'
		tc_check 'int x = 1 << 4; int y = -3 * 2; char c = '"'"'A'"'"' + 1; int f[4] = { 0, 1 | 2, 3 * 4, sizeof(int) }; int main(){ putint(x); putint(y); putint(c); putint(f[1]); putint(f[2]); putint(f[3]); }' '16\n-6\n66\n3\n12\n4'
		tc_check 'int v; int w; int arr[3]; int *t[3] = { &v, &w, &arr[2] }; int *pe = &arr[1]; int tw(int a){ return a * 2; } typedef int (*FN)(int); FN ft[1] = { tw }; FN fs = tw; int main(){ v = 5; w = 6; arr[1] = 7; arr[2] = 8; putint(*t[0]); putint(*t[1]); putint(*t[2]); putint(*pe); putint(ft[0](3)); putint(fs(4)); }' '5\n6\n8\n7\n6\n8'
		tc_check 'struct Q { int a; int b; }; struct Q q[3] = { { 1, 2 }, [2] = { .b = 9 } }; struct Q fl[2] = { 3, 4, 5, 6 }; int main(){ putint(q[0].b); putint(q[2].a); putint(q[2].b); putint(fl[1].a); putint(fl[1].b); }' '2\n0\n9\n5\n6'
		if build/qcc_p 'struct P { int x; int y; }; int main(){ struct P p = { .nope = 1 }; return p.x; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: unknown field designator not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'int main(){ int a[2] = { .x = 1 }; return a[0]; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: field designator on array not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'struct P { int x; int y; }; int main(){ struct P p = { [0] = 1 }; return p.x; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: array designator on struct not reported"; tcfail=1; fail=1; fi
		# C99 compound literals ((type){ ... }) and &(type){ ... } (2026-12-07)
		tc_check 'struct P { int x; int y; }; int main(){ struct P p = (struct P){ .y = 20, .x = 10, }; putint(p.x); putint(p.y); p = (struct P){ .x = 5, .y = 6 }; putint(p.x); putint(p.y); }' '10\n20\n5\n6'
		tc_check 'typedef struct { int x; int y; } Point; int sum_p(Point p){ return p.x + p.y; } int read_p(Point *p){ return p->x * 10 + p->y; } Point mk_p(void){ return (Point){ .x = 7, .y = 8 }; } int main(){ putint(sum_p((Point){ .x = 3, .y = 4 })); putint(read_p(&(Point){ .x = 1, .y = 2 })); putint(mk_p().x); putint((Point){ .x = 3, .y = 4 }.y); }' '7\n12\n7\n4'
		tc_check 'int sum(int *a, int n){ int i; int s = 0; for (i = 0; i < n; i++) s += a[i]; return s; } int main(){ int *p = (int[]){ 10, 20, 30 }; int *q = (int[5]){ [2] = 7 }; putint(p[0]); putint(p[2]); putint(q[0]); putint(q[2]); putint(q[4]); putint(sum((int[]){ 1, 2, 3 }, 3)); putint((int[]){ 10, 20, 30 }[1]); }' '10\n30\n0\n7\n0\n6\n20'
		tc_check 'int main(){ const char **sp = (const char *[]){ "ab", "cd" }; const char *s1 = sp[1]; const char *hi = (const char *){ "hi" }; putint(s1[0]); putint((int){ 42 }); putint(hi[0]); }' '99\n42\n104'
		if build/qcc_p 'struct P { int x; int y; }; int main(){ struct P p = (struct P){ .nope = 1 }; return p.x; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: compound literal unknown field not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'int main(){ int *p = (int[]){ .x = 1 }; return p[0]; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: compound literal field designator on array not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'struct P { int x; int y; }; int main(){ struct P p = (struct P){ [0] = 1 }; return p.x; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: compound literal array designator on struct not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'int main(){ int *p = (int[2]){ 1, 2, 3 }; return p[0]; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: compound literal oversized array not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'struct P { int x; int y; }; int main(){ struct P p = (struct P){ 1, 2, 3 }; return p.x; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: compound literal oversized struct not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'int main(){ int x = (int){ 1, 2 }; return x; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: compound literal oversized scalar not reported"; tcfail=1; fail=1; fi
		if build/qcc_p 'int main(){ int *p = (int[]){ }; return p[0]; }' 2>&1 | grep -q '^SEMERR$'; then :
		else echo "FAIL  qcc: empty unsized array compound literal not reported"; tcfail=1; fail=1; fi
		[ $tcfail -eq 0 ] && echo "ok    qcc: $tccount programs incl. pointers, for/do-while/break/continue, structs (mixed field types, anonymous in typedef, array fields incl. direct p.field[i] indexing, pointer fields incl. direct indexing THROUGH them, arrays of structs incl. arr[i].field and ptr[i].field, global struct variables/arrays/pointers)/typedef/enum, sizeof/++/--/switch/casts/const/static (incl. non-constant runtime initializer)/pointee constness/void/void*/multi-dimensional arrays (up to TC_MAXDIMS)/extern/string literals (incl. array initializers and direct indexing) -> qccvm correct"
	else
		echo "FAIL  qcc: build/qcc/qcc_p.c does not compile"; fail=1
	fi
else
	echo "warn  qcc: python3 missing -- QCC/qccvm check skipped"
fi

# 11b) QCC multi-file translation, M1 (2026-07-25): a bare function prototype without
#     body ("int f(int x);" instead of extern -- the normal internal bsr/bl ABI, NOT
#     the CALLEXT ABI of the extern feature) and "extern <type> <name>;" for global
#     variables allow separately compiled QCC files. tools/qcc_merge.py simulates a
#     mini linker in front of QCCVM -- checks duplicate symbols, exactly one main,
#     static visibility AND (a bonus a real linker could not provide) signature
#     consistency between declaration and definition.
if command -v python3 >/dev/null 2>&1; then
	build/qcc_p 'int shared; int helper(int x); int main(){ shared = 10; putint(helper(shared)); }' > build/qcc_mf_a.ir
	build/qcc_p 'extern int shared; int helper(int x){ return x + shared; }' > build/qcc_mf_b.ir
	if [ "$(python3 tools/qcc_merge.py build/qcc_mf_a.ir build/qcc_mf_b.ir 2>/dev/null | python3 tools/qccvm.py 2>/dev/null)" = "20" ]; then
		echo "ok    qcc multi-file M1: function call + global variable across the file boundary correct"
	else
		echo "FAIL  qcc multi-file M1: function call/global across the file boundary wrong"; fail=1
	fi
	# extern ARRAY (2026-12-01, kernel request Q4): "extern int tab[];" and
	# "extern int tab[3];" index the array of the other file (address, not a loaded
	# pointer); sizeof on the open form is reported, its length is unknown here.
	build/qcc_p 'int tab[3] = {4, 5, 6}; int sum(void); int main(){ putint(sum()); }' > build/qcc_mf_a.ir
	build/qcc_p 'extern int tab[]; int sum(void){ int i; int s = 0; for (i = 0; i < 3; i++) s += tab[i]; return s * 10 + tab[1]; }' > build/qcc_mf_b.ir
	build/qcc_p 'extern int tab[3]; int sum(void){ return tab[2]; }' > build/qcc_mf_c.ir
	if [ "$(python3 tools/qcc_merge.py build/qcc_mf_a.ir build/qcc_mf_b.ir 2>/dev/null | python3 tools/qccvm.py 2>/dev/null)" = "155" ] &&
	   [ "$(python3 tools/qcc_merge.py build/qcc_mf_a.ir build/qcc_mf_c.ir 2>/dev/null | python3 tools/qccvm.py 2>/dev/null)" = "6" ] &&
	   build/qcc_p 'extern int tab[]; int f(void){ return sizeof(tab); }' 2>&1 | grep -q 'sizeof of an array of unknown size'; then
		echo "ok    qcc multi-file: extern array with open and fixed length"
	else
		echo "FAIL  qcc multi-file: extern array wrong"; fail=1
	fi
	build/qcc_p 'int secret(int x); int main(){ putint(secret(1)); }' > build/qcc_mf_c.ir
	build/qcc_p 'static int secret(int x){ return x*2; }' > build/qcc_mf_d.ir
	if python3 tools/qcc_merge.py build/qcc_mf_c.ir build/qcc_mf_d.ir > /dev/null 2>build/qcc_mf.err; then
		echo "FAIL  qcc multi-file M1: static function wrongly visible across the file boundary"; fail=1
	elif grep -q "is defined static" build/qcc_mf.err; then
		echo "ok    qcc multi-file M1: static function stays invisible to the other file"
	else
		echo "FAIL  qcc multi-file M1: static diagnostic missing or wrong"; fail=1
	fi
	build/qcc_p 'int f(){ return 1; } int main(){ putint(f()); }' > build/qcc_mf_e.ir
	build/qcc_p 'int f(){ return 2; } int main2(){ return 0; }' > build/qcc_mf_f.ir
	if python3 tools/qcc_merge.py build/qcc_mf_e.ir build/qcc_mf_f.ir > /dev/null 2>build/qcc_mf.err; then
		echo "FAIL  qcc multi-file M1: duplicate non-static definition not detected"; fail=1
	elif grep -q "duplicate definition" build/qcc_mf.err; then
		echo "ok    qcc multi-file M1: duplicate non-static definition is detected like 'duplicate symbol'"
	else
		echo "FAIL  qcc multi-file M1: duplicate diagnostic missing or wrong"; fail=1
	fi
	build/qcc_p 'int g(int a, int b); int main(){ putint(g(1,2)); }' > build/qcc_mf_g.ir
	build/qcc_p 'int g(int a){ return a; }' > build/qcc_mf_h.ir
	if python3 tools/qcc_merge.py build/qcc_mf_g.ir build/qcc_mf_h.ir > /dev/null 2>build/qcc_mf.err; then
		echo "FAIL  qcc multi-file M1: signature mismatch (parameter count) not detected"; fail=1
	elif grep -q "parameters in" build/qcc_mf.err; then
		echo "ok    qcc multi-file M1: signature mismatch (bonus check) is detected"
	else
		echo "FAIL  qcc multi-file M1: signature consistency diagnostic missing or wrong"; fail=1
	fi
	rm -f build/qcc_mf.err
else
	echo "warn  qcc multi-file M1: python3 missing -- skipped"
fi

# 12) QCC M4a: a backend of its own reads stack IR and produces position-independent
#     68000 assembly. No target runtime or execution yet; vasm checks function frames,
#     parameters, CALL/RET and all syntax details. The plain C version
#     (qcc_backend_c.cpp) is built.
cc -std=c11 -Wall -Wextra -Werror -x c -o build/qcc_backend "$QIR68K_SRC" 2>/dev/null
if [ -x tools/vasmm68k_mot ]; then
	if [ -x build/qcc_backend ] && \
		build/qcc_p 'int add(int a, int b){ return a + b; } int main(){ putint(add(19, 23)); }' > build/qcc_m4.ir && \
		build/qcc_backend build/qcc_m4.ir build/qcc_m4.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_m4.bin build/qcc_m4.s68 2>/dev/null && \
		grep -q '^add:' build/qcc_m4.s68 && grep -q $'bsr\tadd$' build/qcc_m4.s68; then
		echo "ok    qcc M4a: plain C, IR->PIC 68000 assembly assembles with vasm"
	else
		echo "FAIL  qcc M4a: IR->68k backend or vasm failed"; fail=1
	fi

	# FUNC attributes: variadicity and calling convention must be able to set the same
	# attribute value independently. VASTART/VAARG also ensure that the local va_list
	# cell is included in the backend frame size.
	if build/qcc_p 'modul interrupt int f(int n, ...){ va_list ap; va_start(ap,n); return va_arg(ap,int); } int main(){ return f(1,2); }' > build/qcc_funcattrs.ir && \
		grep -q '^FUNC f 1 0 3$' build/qcc_funcattrs.ir && \
		build/qcc_backend build/qcc_funcattrs.ir build/qcc_funcattrs.s68 && \
		grep -q '^f:.*movem.l' build/qcc_funcattrs.s68 && grep -q $'rte' build/qcc_funcattrs.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_funcattrs.bin build/qcc_funcattrs.s68 2>/dev/null; then
		echo "ok    qcc FUNC attributes: variadic|interrupt (3), VASTART frame and RTE"
	else
		echo "FAIL  qcc FUNC attributes: attribute encoding/68k prolog/VAARG frame"; fail=1
	fi

	# M4a-oob) 2026-08-11: a global array LONGER than MAX_ARRAY_LEN with at least one
	# GINIT. The output loop ran up to g->length while the initializer buffer held only
	# MAX_ARRAY_LEN elements -- from index 4096 on, memory BEHIND the buffer was written
	# out (silent wrong code, no crash). Expected: everything from index 4096 on is 0,
	# the set index 0 is kept and the neighboring array is intact.
	printf 'GARRAY big i 5000 0\nGINIT big 0 111\nGARRAY nachbar i 2 0\nGINIT nachbar 0 222\nGINIT nachbar 1 333\nFUNC main 0 0\nPUSH 0\nRET\nENDFUNC\n' > build/qcc_oob.ir
	if ! build/qcc_backend build/qcc_oob.ir build/qcc_oob.s68 -native 2>/dev/null; then
		echo "FAIL  qcc M4a-oob: backend could not generate the large array"; fail=1
	fi
	# line 1 of the block is the label, so element N is on line N+2; tabs are removed
	# before the comparison (the output is tabulated)
	oob_first=$(sed -n '/^tc_g_big:/,$p' build/qcc_oob.s68 | sed -n '2p' | tr -d ' \t')
	oob_tail=$(sed -n '/^tc_g_big:/,$p' build/qcc_oob.s68 | sed -n '4098,5001p' | tr -d ' \t' | grep -vc '^dc.l0$')
	oob_nb=$(sed -n '/^tc_g_nachbar:/,$p' build/qcc_oob.s68 | sed -n '2p' | tr -d ' \t')
	if [ -s build/qcc_oob.s68 ] && \
		[ "$oob_first" = "dc.l111" ] && [ "$oob_tail" = "0" ] && [ "$oob_nb" = "dc.l222" ]; then
		echo "ok    qcc M4a-oob: large array with initializer writes zeros beyond MAX_ARRAY_LEN (no memory behind init[])"
	else
		echo "FAIL  qcc M4a-oob: array > MAX_ARRAY_LEN with GINIT writes foreign memory"; fail=1
	fi

	# 13a-ext) extern calls (CALLEXT/CALLEXTP, 2026-07-24): the C calling convention of
	# the target library: 1st/2nd argument -> d0/d1, further arguments on the stack in
	# REVERSE order of appearance. Without access to the real library in this
	# environment, the placement is verified end to end against a HAND-WRITTEN mock
	# stub that expects the arguments at exactly the ABI places and returns a weighted
	# value -- every misplaced argument would change the expected result.
	if [ -x build/qcc_backend ]; then
		# case 1: 2 arguments, both in registers (a->d0, b->d1), nothing on the stack
		if build/qcc_p 'extern int myadd(int a, int b); int main(){ putint(myadd(3,4)); }' > build/qcc_ext2.ir && \
			build/qcc_backend build/qcc_ext2.ir build/qcc_ext2.s68; then
			cp build/qcc_ext2.s68 build/qcc_ext2_test.s68
			{
				echo ""
				echo "; mock: expects d0=a=3, d1=b=4 -- result = a*16+b = 52"
				echo "myadd:	lsl.l	#4,d0"
				echo "	add.l	d1,d0"
				echo "	rts"
			} >> build/qcc_ext2_test.s68
			if tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_ext2_test.bin build/qcc_ext2_test.s68 2>/dev/null && \
				[ "$(python3 tools/qcc68sim.py build/qcc_ext2_test.s68 2>/dev/null)" = "52" ]; then
				echo "ok    qcc extern 68000: 2 arguments correctly placed in d0/d1"
			else
				echo "FAIL  qcc extern 68000: 2-argument ABI wrong"; fail=1
			fi
		else
			echo "FAIL  qcc extern 68000: IR/backend for the 2-argument case failed"; fail=1
		fi
		# case 2: 4 arguments -- a->d0, b->d1, c/d on the stack in reverse order (c
		# closest to the return address, d further away)
		if build/qcc_p 'extern int foo(int a, int b, int c, int d); int main(){ putint(foo(1,2,3,4)); }' > build/qcc_ext4.ir && \
			build/qcc_backend build/qcc_ext4.ir build/qcc_ext4.s68; then
			cp build/qcc_ext4.s68 build/qcc_ext4_test.s68
			{
				echo ""
				echo "; mock: expects d0=a=1, d1=b=2, 4(a7)=c=3, 8(a7)=d=4 (after jsr a7 points"
				echo "; to the return address) -- result = a + b*16 + c*256 + d*4096 = 17185"
				echo "foo:	move.l	4(a7),d2"
				echo "	move.l	8(a7),d3"
				echo "	lsl.l	#4,d1"
				echo "	lsl.l	#8,d2"
				echo "	lsl.l	#8,d3"
				echo "	lsl.l	#4,d3"
				echo "	add.l	d1,d0"
				echo "	add.l	d2,d0"
				echo "	add.l	d3,d0"
				echo "	rts"
			} >> build/qcc_ext4_test.s68
			if tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_ext4_test.bin build/qcc_ext4_test.s68 2>/dev/null && \
				[ "$(python3 tools/qcc68sim.py build/qcc_ext4_test.s68 2>/dev/null)" = "17185" ]; then
				echo "ok    qcc extern 68000: 4 arguments (2 registers + 2 stack, reverse order) correctly placed"
			else
				echo "FAIL  qcc extern 68000: 4-argument ABI wrong"; fail=1
			fi
		else
			echo "FAIL  qcc extern 68000: IR/backend for the 4-argument case failed"; fail=1
		fi
		# case 3 (corrected 2026-07-27 after a real Q9 run): the FIRST TWO ARGUMENTS IN
		# TOTAL (fixed plus variadic) go to d0/d1, exactly as for a non-variadic call --
		# only from the THIRD argument on they go on the stack. The earlier assumption
		# ("only the fixed parameters go to d0/d1, the whole variadic part on the stack")
		# made printf(fmt, ...) crash on every variadic argument in the first end-to-end
		# run of the self-hosted generator, because the library printf expects its first
		# variadic argument in d1.
		if build/qcc_p 'extern int myprintf(int fmt, ...); int main(){ int x = 42; putint(myprintf(1, x, 7)); }' > build/qcc_extv.ir && \
			build/qcc_backend build/qcc_extv.ir build/qcc_extv.s68; then
			cp build/qcc_extv.s68 build/qcc_extv_test.s68
			{
				echo ""
				echo "; mock: the FIRST TWO arguments in total (fmt, x) go to d0/d1,"
				echo "; ONLY the third (7) on the stack. Expects d0=fmt=1, d1=x=42, 4(a7)=7 --"
				echo "; Ergebnis = fmt+x*16+7*256 = 1 + 42*16 + 7*256 = 2465"
				echo "myprintf:	move.l	d1,d2"
				echo "	move.l	4(a7),d3"
				echo "	lsl.l	#4,d2"
				echo "	lsl.l	#8,d3"
				echo "	add.l	d2,d0"
				echo "	add.l	d3,d0"
				echo "	rts"
			} >> build/qcc_extv_test.s68
			if tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_extv_test.bin build/qcc_extv_test.s68 2>/dev/null && \
				[ "$(python3 tools/qcc68sim.py build/qcc_extv_test.s68 2>/dev/null)" = "2465" ]; then
				echo "ok    qcc extern 68000: variadic call (first two arguments in total in d0/d1, rest on the stack) correctly placed"
			else
				echo "FAIL  qcc extern 68000: variadic ABI wrong"; fail=1
			fi
		else
			echo "FAIL  qcc extern 68000: IR/backend for the variadic case failed"; fail=1
		fi
		# case 4 (2026-07-24): a char* argument (string literal) -- the address of the
		# string constant created with GARRAY/GINIT must reach d0 unchanged; the mock
		# reads the first byte at that address back.
		if build/qcc_p 'extern int mockchr(const char* s); int main(){ putint(mockchr("Hi")); }' > build/qcc_extstr.ir && \
			build/qcc_backend build/qcc_extstr.ir build/qcc_extstr.s68; then
			cp build/qcc_extstr.s68 build/qcc_extstr_test.s68
			{
				echo ""
				echo "; mock: expects d0=address of the string -- reads the first byte back ('H'=72)"
				echo "mockchr:	move.l	d0,a0"
				echo "	moveq	#0,d0"
				echo "	move.b	(a0),d0"
				echo "	rts"
			} >> build/qcc_extstr_test.s68
			if tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_extstr_test.bin build/qcc_extstr_test.s68 2>/dev/null && \
				[ "$(python3 tools/qcc68sim.py build/qcc_extstr_test.s68 2>/dev/null)" = "72" ]; then
				echo "ok    qcc extern 68000: string literal address correctly passed to a char* parameter"
			else
				echo "FAIL  qcc extern 68000: string literal ABI wrong"; fail=1
			fi
		else
			echo "FAIL  qcc extern 68000: IR/backend for the string literal case failed"; fail=1
		fi
		# case 5 (2026-07-25): malloc/realloc/free through extern+CALLEXT. Mock: a simple
		# bump allocator. Verifies the call mechanics END TO END (argument placement
		# d0/d0+d1, return value in d0 as a usable pointer, writing and reading through
		# the returned pointer) -- NOT the copy behavior of realloc, which would need a
		# much more elaborate mock (qcc68sim models only ONE generic address register a0).
		if build/qcc_p 'extern void* malloc(int size); extern void* realloc(void* p, int size); extern void free(void* p); int main(){ int* p; int* q; p = malloc(16); p[0] = 111; p[1] = 222; q = realloc(p, 32); putint(p[0]); putint(p[1]); free(q); putint(1); }' > build/qcc_extmalloc.ir && \
			build/qcc_backend build/qcc_extmalloc.ir build/qcc_extmalloc.s68; then
			cp build/qcc_extmalloc.s68 build/qcc_extmalloc_test.s68
			{
				echo ""
				echo "; mock stubs (bump allocator) -- tests the call mechanics, not the"
				echo "; copy behavior of realloc (see the comment above)."
				echo "tc_g_heap:	dc.l	9000000"
				echo "malloc:	lea	tc_g_heap(pc),a0"
				echo "	move.l	(a0),d1"
				echo "	move.l	d1,d2"
				echo "	add.l	d0,d1"
				echo "	move.l	d1,(a0)"
				echo "	move.l	d2,d0"
				echo "	rts"
				echo "realloc:	move.l	d1,d0"
				echo "	lea	tc_g_heap(pc),a0"
				echo "	move.l	(a0),d1"
				echo "	move.l	d1,d2"
				echo "	add.l	d0,d1"
				echo "	move.l	d1,(a0)"
				echo "	move.l	d2,d0"
				echo "	rts"
				echo "free:	rts"
			} >> build/qcc_extmalloc_test.s68
			if tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_extmalloc_test.bin build/qcc_extmalloc_test.s68 2>/dev/null && \
				[ "$(python3 tools/qcc68sim.py build/qcc_extmalloc_test.s68 2>/dev/null)" = "$(printf '111\n222\n1')" ]; then
				echo "ok    qcc extern 68000: malloc/realloc/free through CALLEXT correct (call mechanics + pointer use)"
			else
				echo "FAIL  qcc extern 68000: malloc/realloc/free ABI wrong"; fail=1
			fi
		else
			echo "FAIL  qcc extern 68000: IR/backend for the malloc/realloc/free case failed"; fail=1
		fi
	else
		echo "warn  qcc extern 68000: backend missing -- skipped"
	fi

	# Self-hosting L2, milestone B (2026-07-25): pilot port of the ACTION/ROUTINE part of
	# codegen.cpp (ActionRoutine/pushRoutine/freeRoutines/routineTextC) to QCC -- tests
	# pointer struct fields, ptr[i].field AND malloc/realloc/free through extern AT THE
	# SAME TIME, in exactly the combination the real generator needs. Simplification:
	# pushRoutine RETURNS the (possibly reallocated) array pointer instead of writing it
	# through an ActionRoutine** output parameter; manual byte copy loops instead of
	# strcpy/memcpy. Verified structurally: it compiles and the backend emits native
	# assembly.
	if [ -x build/qcc_backend ]; then
		pilot_src='extern void* malloc(int size); extern void* realloc(void* p, int size); extern void free(void* p); struct ActionRoutine { char name[16]; char* text; }; struct ActionRoutine* pushRoutine(struct ActionRoutine* arr, int* cnt, int* cap, char* name, char* text, int textLen) { struct ActionRoutine* newArr; int newCap; int i; char* dst; if (*cnt >= *cap) { newCap = *cap > 0 ? *cap * 2 : 2; newArr = realloc(arr, newCap * sizeof(struct ActionRoutine)); arr = newArr; *cap = newCap; } dst = arr[*cnt].name; i = 0; while (name[i] != 0) { dst[i] = name[i]; i = i + 1; } dst[i] = 0; arr[*cnt].text = malloc(textLen + 1); dst = arr[*cnt].text; i = 0; while (i < textLen) { dst[i] = text[i]; i = i + 1; } dst[i] = 0; *cnt = *cnt + 1; return arr; } int routineIndexC(struct ActionRoutine* arr, int cnt, char* name) { int i; int j; bool match; char* n; char nc; for (i = 0; i < cnt; i = i + 1) { n = arr[i].name; match = true; j = 0; nc = n[j]; while (nc != 0) { if (nc != name[j]) { match = false; } j = j + 1; nc = n[j]; } if (name[j] != 0) { match = false; } if (match) { return i; } } return -1; } void freeRoutines(struct ActionRoutine* arr, int cnt) { int i; for (i = 0; i < cnt; i = i + 1) { free(arr[i].text); } } int main() { struct ActionRoutine* routines; int cnt; int cap; int idx; char* t; routines = 0; cnt = 0; cap = 0; routines = pushRoutine(routines, &cnt, &cap, "one", "TEXT-ONE", 8); routines = pushRoutine(routines, &cnt, &cap, "two", "TEXT-TWO", 8); routines = pushRoutine(routines, &cnt, &cap, "three", "TEXT-THREE", 10); putint(cnt); putint(cap); idx = routineIndexC(routines, cnt, "one"); t = routines[idx].text; putchar(t[0]); putchar(t[5]); idx = routineIndexC(routines, cnt, "three"); t = routines[idx].text; putchar(t[0]); putchar(t[9]); idx = routineIndexC(routines, cnt, "nope"); putint(idx); freeRoutines(routines, cnt); free(routines); return 0; }'
		if build/qcc_p "$pilot_src" > build/qcc_pilot.ir 2>build/qcc_pilot.err && [ ! -s build/qcc_pilot.err ] && \
			build/qcc_backend build/qcc_pilot.ir build/qcc_pilot.s68 -native; then
			echo "ok    qcc self-hosting L2 milestone B: ActionRoutine pilot compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 milestone B: ActionRoutine pilot does not compile cleanly (see build/qcc_pilot.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 milestone B: backend missing -- skipped"
	fi

	# Global structs (2026-07-25) make the real routinesC case possible:
	# routinesC/routinesCCnt/routinesCCap are file-scope globals in codegen.cpp -- the
	# same test as above, but with real globals instead of main() locals.
	if [ -x build/qcc_backend ]; then
		pilotg_src='extern void* malloc(int size); extern void* realloc(void* p, int size); extern void free(void* p); struct ActionRoutine { char name[16]; char* text; }; struct ActionRoutine* routinesC; int routinesCCnt; int routinesCCap; void pushRoutine(char* name, char* text, int textLen) { struct ActionRoutine* newArr; int newCap; int i; char* dst; if (routinesCCnt >= routinesCCap) { newCap = routinesCCap > 0 ? routinesCCap * 2 : 2; newArr = realloc(routinesC, newCap * sizeof(struct ActionRoutine)); routinesC = newArr; routinesCCap = newCap; } dst = routinesC[routinesCCnt].name; i = 0; while (name[i] != 0) { dst[i] = name[i]; i = i + 1; } dst[i] = 0; routinesC[routinesCCnt].text = malloc(textLen + 1); dst = routinesC[routinesCCnt].text; i = 0; while (i < textLen) { dst[i] = text[i]; i = i + 1; } dst[i] = 0; routinesCCnt = routinesCCnt + 1; } int main() { int idx; char* t; routinesC = 0; routinesCCnt = 0; routinesCCap = 0; pushRoutine("one", "TEXT-ONE", 8); pushRoutine("two", "TEXT-TWO", 8); pushRoutine("three", "TEXT-THREE", 10); putint(routinesCCnt); putint(routinesCCap); t = routinesC[0].text; putchar(t[0]); t = routinesC[2].text; putchar(t[0]); putchar(t[9]); free(routinesC); return 0; }'
		if build/qcc_p "$pilotg_src" > build/qcc_pilotg.ir 2>build/qcc_pilotg.err && [ ! -s build/qcc_pilotg.err ] && \
			build/qcc_backend build/qcc_pilotg.ir build/qcc_pilotg.s68 -native; then
			echo "ok    qcc self-hosting L2: ActionRoutine pilot WITH real global routinesC/-Cnt/-Cap (as in codegen.cpp) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2: ActionRoutine pilot (global variant) does not compile cleanly (see build/qcc_pilotg.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 (global variant): backend missing -- skipped"
	fi

	# Self-hosting L2 full port (2026-07-25): LEXER configuration parser of codegen.cpp
	# ported to src-qcc/codegen.tc (lexUnquote/lexUnquoteAt/lexParseConfig/
	# markLexicalNode/computeLexicalSet). It depends on strncmp/strchr/strrchr/strstr/
	# memcpy through CALLEXT, which QCCVM does not know (no libc simulation), so it is
	# verified structurally here: it compiles cleanly and the backend emits native
	# assembly. The algorithmic correctness (escape decoding, several comment markers,
	# NESTED detection, TOKEN registration and the TRANSITIVE lexical marking through
	# NTS references) was verified once separately with QCC-own string helpers through
	# QCCVM and natively through the ARM64 backend (19 expected values).
	if [ -x build/qcc_backend ]; then
		cgtest_main='
int main() {
	char cfg[300];
	char* srcTemplate;
	int i;
	int r;
	astReset();
	astPushTS("x"); astFinishRule("letter");
	astPushNTS("letter"); astFinishRule("ident");
	astPushTS("5"); astFinishRule("number");
	astPushTS("s"); astFinishRule("stringLit");
	astPushTS("z"); astFinishRule("other");
	srcTemplate = "WHITESPACE = ` \\t\\r\\n`\nTOKEN ident\nTOKEN number\nTOKEN stringLit\nCOMMENT LINE = `//`\nCOMMENT BLOCK = `/*` `*/`\nCOMMENT BLOCK NESTED = `(*` `*)`\n";
	i = 0;
	while (srcTemplate[i] != 0) {
		if (srcTemplate[i] == 96) { cfg[i] = 34; } else { cfg[i] = srcTemplate[i]; }
		i = i + 1;
	}
	cfg[i] = 0;
	lexParseConfig(cfg);
	computeLexicalSet();
	putint(lexActive); putint(lexWsLen); putint(lexRootCnt);
	putint(lexLineCommentCnt); putint(lexBlockCnt);
	putint(lexBlockNested[0]); putint(lexBlockNested[1]);
	r = ruleIndexByName("ident"); putint(ruleIsLexical[r]);
	r = ruleIndexByName("letter"); putint(ruleIsLexical[r]);
	r = ruleIndexByName("other"); putint(ruleIsLexical[r]);
	return 0;
}'
		if build/qcc_p "$(cat src-qcc/codegen.tc)$cgtest_main" > build/qcc_cgtest.ir 2>build/qcc_cgtest.err && \
			build/qcc_backend build/qcc_cgtest.ir build/qcc_cgtest_native.a -native -largedata; then
			echo "ok    qcc self-hosting L2 full port: LEXER configuration parser (src-qcc/codegen.tc) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 full port: src-qcc/codegen.tc does not compile cleanly (see build/qcc_cgtest.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 full port (LEXER configuration parser): backend missing -- skipped"
	fi

	# Self-hosting L2 full port (2026-07-25): CODEGEN configuration parser
	# (cgenWantNative/cgenStartRule/cgenParseConfig). Structurally almost identical to
	# lexParseConfig (extract the last word of a line); needs no quotes in the
	# configuration format, so the backtick workaround of the LEXER test is not needed.
	if [ -x build/qcc_backend ]; then
		cgentest_main='
int main() {
	char* s;
	cgenParseConfig("M68K NATIVE\nM68K PSECT = mySect\nSTART myRule\n");
	putint(cgenWantNative());
	putchar(cgenPsect[0]); putchar(cgenPsect[1]); putchar(cgenPsect[2]);
	putchar(cgenPsect[3]); putchar(cgenPsect[4]); putchar(cgenPsect[5]);
	putint(cgenPsect[6]);
	s = cgenStartRule();
	putchar(s[0]); putchar(s[1]); putchar(s[2]); putchar(s[3]); putchar(s[4]); putchar(s[5]);
	putint(s[6]);
	return 0;
}'
		if build/qcc_p "$(cat src-qcc/codegen.tc)$cgentest_main" > build/qcc_cgentest.ir 2>build/qcc_cgentest.err && \
			build/qcc_backend build/qcc_cgentest.ir build/qcc_cgentest_native.a -native -largedata; then
			echo "ok    qcc self-hosting L2 full port: CODEGEN configuration parser (src-qcc/codegen.tc) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 full port: src-qcc/codegen.tc (CODEGEN configuration parser) does not compile cleanly (see build/qcc_cgentest.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 full port (CODEGEN configuration parser): backend missing -- skipped"
	fi

	# Self-hosting L2 full port (2026-07-25): ActionRoutine management AND the ACTIONS
	# configuration parser (freeRoutines/pushRoutineC/pushRoutine68k/routineTextC/
	# routineText68k/lastWord/growLineBuf/growCollectBuf/actionsParseConfig).
	# pushRoutineC/pushRoutine68k are TWO nearly identical functions instead of ONE
	# generic one with an "ActionRoutine**" parameter. Verified structurally: compiles
	# cleanly (no semantic errors) and the backend emits native assembly. A deeper logic
	# check through QCCVM/ARM64 with own malloc/realloc replacements failed because of
	# limits of the TEST ENVIRONMENT (QCCVM's pointer model is not byte-addressable).
	if [ -x build/qcc_backend ]; then
		actiontest_main='
int main() {
	int idx;
	char* t;
	astReset();
	astPushTS("x"); astFinishRule("myRule");
	astPushTS("y"); astFinishRule("unused");
	actionsParseConfig("ACTION AFTER myRule CALL myAction\nROUTINE C myAction\nline one\nline two\nEND\nROUTINE M68K other68k\nm68k line\nEND\nACTION AFTER unused CALL nowhereAction\n");
	idx = ruleIndexByName("myRule");
	putint(idx >= 0);
	putchar(ruleActionCallFlat[idx * 64 + 0]);
	putchar(ruleActionCallFlat[idx * 64 + 1]);
	putint(ruleActionCallFlat[idx * 64 + 8]);
	t = routineTextC("myAction");
	putchar(t[0]); putchar(t[1]); putchar(t[2]); putchar(t[3]);
	putint(t[8]);
	putchar(t[9]); putchar(t[10]); putchar(t[11]); putchar(t[12]);
	t = routineText68k("other68k");
	putchar(t[0]); putchar(t[1]);
	idx = ruleIndexByName("unused");
	putchar(ruleActionCallFlat[idx * 64 + 0]);
	t = routineTextC("nowhereAction");
	putint(t == 0);
	return 0;
}'
		if build/qcc_p "$(cat src-qcc/codegen.tc)$actiontest_main" > build/qcc_actiontest.ir 2>build/qcc_actiontest.err && \
			build/qcc_backend build/qcc_actiontest.ir build/qcc_actiontest_native.a -native -largedata; then
			echo "ok    qcc self-hosting L2 full port: ActionRoutine/ACTIONS configuration parser (src-qcc/codegen.tc) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 full port: src-qcc/codegen.tc (ActionRoutine/ACTIONS configuration parser) does not compile cleanly (see build/qcc_actiontest.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 full port (ActionRoutine/ACTIONS configuration parser): backend missing -- skipped"
	fi

	# Self-hosting L2 full port (2026-07-25): AST validation (isWordLiteral/nodeNullable/
	# validateRepeatProgress/validateAstForCodegen). Checks BEFORE output: (1) a
	# repetition with a nullable body (e.g. "{ [x] }") would be an endless loop and is
	# rejected (fixed-point analysis over mutually recursive rules); (2) two rules that
	# give the same name after the "$"->"_" normalization would produce duplicate C
	# functions/68k labels and are rejected. Verified once in depth through QCCVM with
	# QCC-own stand-ins for strcmp/isalpha/isalnum: all 10 expected values matched,
	# including both diagnostic paths.
	if [ -x build/qcc_backend ]; then
		astvaltest_main='
int main() {
	putint(isWordLiteral("hello"));
	putint(isWordLiteral("_foo$bar"));
	putint(isWordLiteral("foo-bar"));
	putint(isWordLiteral("5abc"));
	astReset();
	astPushTS("x"); astWrapOpt(); astWrapRep(); astFinishRule("bad");
	putint(validateAstForCodegen());
	astReset();
	astPushTS("y"); astWrapRep(); astFinishRule("good");
	putint(validateAstForCodegen());
	astReset();
	astPushTS("a"); astFinishRule("foo$bar");
	astPushTS("b"); astFinishRule("foo_bar");
	putint(validateAstForCodegen());
	return 0;
}'
		if build/qcc_p "$(cat src-qcc/codegen.tc)$astvaltest_main" > build/qcc_astvaltest.ir 2>build/qcc_astvaltest.err && \
			build/qcc_backend build/qcc_astvaltest.ir build/qcc_astvaltest_native.a -native -largedata; then
			echo "ok    qcc self-hosting L2 full port: AST validation (src-qcc/codegen.tc) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 full port: src-qcc/codegen.tc (AST validation) does not compile cleanly (see build/qcc_astvaltest.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 full port (AST validation): backend missing -- skipped"
	fi

	# Self-hosting L2 full port (2026-07-25): C backend code generator (emitCString/
	# emitLongerLiteralRejectC/genNodeC). First contact with REAL file output
	# (fopen/fprintf/fputc/fclose) -- FILE* is kept as "void*". The target C library has
	# no snprintf, so sprintf is used without a length limit. QCC cannot define variadic
	# functions of its own at that stage, so a QCC stand-in for fprintf (for QCCVM/ARM64
	# verification) is not possible.
	if [ -x build/qcc_backend ]; then
		gennodetest_main='
int main() {
	void* fp;
	int m;
	int m2;
	astReset();
	astPushTS("x"); astFinishRule("sub");
	m = astMark();
	astPushTS("a");
	m2 = astMark();
	astPushTS("b"); astPushTS("c"); astGroupAlt(m2);
	astPushTS("d"); astWrapOpt();
	astPushTS("e"); astWrapRep();
	astPushNTS("sub");
	astGroupSeq(m);
	astFinishRule("test");
	computeLexicalSet();
	fp = fopen("/tmp/qcc_gennodetest_output.c", "w");
	if (fp == 0) { putint(-1); return 1; }
	genNodeC(fp, rules[1].root, 999, 0);
	fclose(fp);
	putint(1);
	return 0;
}'
		if build/qcc_p "$(cat src-qcc/codegen.tc)$gennodetest_main" > build/qcc_gennodetest.ir 2>build/qcc_gennodetest.err && \
			build/qcc_backend build/qcc_gennodetest.ir build/qcc_gennodetest_native.a -native -largedata; then
			echo "ok    qcc self-hosting L2 full port: C backend code generator (src-qcc/codegen.tc) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 full port: src-qcc/codegen.tc (C backend code generator) does not compile cleanly (see build/qcc_gennodetest.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 full port (C backend code generator): backend missing -- skipped"
	fi

	# Self-hosting L2 full port (2026-07-25): genParserC (file header, lexer helpers
	# ws()/idch(), action-log runtime frame, one p_<rule>() function per rule, main()).
	# SIX places of the C++ original embed a quote directly in an fprintf format string,
	# which QCC cannot do -- rewritten with fputc(34,fp). TWO of them also have a "%%"
	# self-escape, passed as a "%s" argument instead.
	#
	# Two real tool-chain bugs found on the way:
	# 1. A QCC parser bug: a string literal containing "&&" or "||" as plain TEXT
	#    triggered a false "qcc: logical-frame mismatch". Worked around with
	#    emitAndAnd/emitOrOr (fputc(38,fp)/fputc(124,fp)).
	# 2. A SCALING BUG in the 68k backend: the -largedata data model loaded every table
	#    entry through its OWN PC-relative label, which broke as soon as more than 32 KB
	#    of code lay between an early function and the table. Fixed with the same
	#    pattern as tc_functab/a4: register a3 is set ONCE at program start to the
	#    absolute address of a combined table (tc_gadata); every global access becomes
	#    "move.l <gidx*4>(a3),reg". tools/qcc68sim.py now models a3 as well.
	if [ -x build/qcc_backend ]; then
		genparsertest_main='
int main() {
	int m;
	int m2;
	int ok;
	astReset();
	astPushTS("x"); astFinishRule("sub");
	m = astMark();
	astPushTS("a");
	m2 = astMark();
	astPushTS("b"); astPushTS("c"); astGroupAlt(m2);
	astPushTS("d"); astWrapOpt();
	astPushTS("e"); astWrapRep();
	astPushNTS("sub");
	astGroupSeq(m);
	astFinishRule("test");
	ok = genParserC("/tmp/qcc_genparserc_output.c");
	putint(ok);
	return 0;
}'
		if build/qcc_p "$(cat src-qcc/codegen.tc)$genparsertest_main" > build/qcc_genparsertest.ir 2>build/qcc_genparsertest.err && \
			build/qcc_backend build/qcc_genparsertest.ir build/qcc_genparsertest_native.a -native -largedata; then
			echo "ok    qcc self-hosting L2 full port: genParserC (src-qcc/codegen.tc) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 full port: src-qcc/codegen.tc (genParserC) does not compile cleanly (see build/qcc_genparsertest.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 full port (genParserC): backend missing -- skipped"
	fi

	# Self-hosting L2 full port (2026-07-25): last part of codegen.cpp -- the 68k backend
	# (charComment/emitConsume68k/emitLongerLiteralReject68k/genNode68k/
	# emitLexHelpers68k/genParser68kTo/genParser68k/genParser68kNative). This completes
	# the port of codegen.cpp. It produces plain 68k assembly text, so neither the
	# emitAndAnd/emitOrOr nor the fputc(34,fp) workaround is needed.
	#
	# Three more findings:
	# 1. The "?" variant of the logical-frame bug: a string literal with "?" as text
	#    triggered "qcc: conditional-frame mismatch". Fixed with emitQMark(fp).
	# 2. The backend's own MAX_GLOBALS limit (256, separate from the frontend limit)
	#    blocked the scaling proof: every string literal becomes an anonymous __strN
	#    global. Raised to 1024.
	# 3. Another scaling bug: tc_extcall_tmp (the scratch buffer of extern calls with
	#    stack arguments) was always referenced PC-relative at the call site. Fixed
	#    with the same a3 pattern: tc_extcall_tmp gets an additional entry in tc_gadata,
	#    which is now always emitted.
	if [ -x build/qcc_backend ]; then
		genparser68ktest_main='
int main() {
	int m;
	int m2;
	int ok;
	astReset();
	astPushTS("x"); astFinishRule("sub");
	m = astMark();
	astPushTS("a");
	m2 = astMark();
	astPushTS("b"); astPushTS("c"); astGroupAlt(m2);
	astPushTS("d"); astWrapOpt();
	astPushTS("e"); astWrapRep();
	astPushNTS("sub");
	astGroupSeq(m);
	astFinishRule("test");
	ok = genParser68kNative("/tmp/qcc_genparser68k_output.a", "testbase");
	putint(ok);
	return 0;
}'
		if build/qcc_p "$(cat src-qcc/codegen.tc)$genparser68ktest_main" > build/qcc_genparser68ktest.ir 2>build/qcc_genparser68ktest.err && \
			build/qcc_backend build/qcc_genparser68ktest.ir build/qcc_genparser68ktest_native.a -native -largedata; then
			echo "ok    qcc self-hosting L2 full port: 68k backend (src-qcc/codegen.tc, port of codegen.cpp complete) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc self-hosting L2 full port: src-qcc/codegen.tc (68k backend) does not compile cleanly (see build/qcc_genparser68ktest.err)"; fail=1
		fi
	else
		echo "warn  qcc self-hosting L2 full port (68k backend): backend missing -- skipped"
	fi

	# -largedata (2026-07-25, memory model switch): by default the 68k backend addresses
	# globals ONLY PC-relative -- a real 68000 limit (16-bit displacement, +-32 KB) that
	# an array of a few dozen KB already exceeds. -largedata switches to an indirection
	# table with absolute, linker-resolved addresses -- tested with a struct array that
	# would certainly be too large WITHOUT -largedata.
	largedata_src='struct Big { int a; char pad[52]; }; struct Big arr[2048]; int cnt; int main(){ arr[0].a=42; arr[2047].a=99; cnt=7; putint(arr[0].a); putint(arr[2047].a); putint(cnt); }'
	if [ -x build/qcc_backend ]; then
		if build/qcc_p "$largedata_src" > build/qcc_largedata.ir && \
			build/qcc_backend build/qcc_largedata.ir build/qcc_largedata.s68 -largedata && \
			build/qcc_backend build/qcc_largedata.ir build/qcc_largedata_native.a -native -largedata; then
			echo "ok    qcc -largedata: large struct array (112 KB, far beyond the PC-relative limit) compiles cleanly and the backend emits native assembly"
		else
			echo "FAIL  qcc -largedata: IR/backend failed"; fail=1
		fi
	else
		echo "warn  qcc -largedata: backend missing -- skipped"
	fi
	# counter check: WITHOUT -largedata our backend itself must already warn (size
	# heuristic, see main() in qcc_backend_c.cpp)
	if build/qcc_p "$largedata_src" > build/qcc_largedata2.ir && \
		build/qcc_backend build/qcc_largedata2.ir build/qcc_largedata2.s68 -native 2>build/qcc_largedata2.warn; then
		if grep -q 'global data of .* bytes is rather large' build/qcc_largedata2.warn; then
			echo "ok    qcc: size heuristic warns BEFORE -largedata when global data grows large"
		else
			echo "FAIL  qcc: size heuristic warning missing"; fail=1
		fi
	else
		echo "FAIL  qcc: IR/backend for the -largedata counter check failed"; fail=1
	fi

	# -largedata for FUNCTION CALLS (2026-07-25): "bsr tc_<name>" is PC-relative
	# (16-bit displacement) just like the global addressing above. -largedata solves
	# this with a function indirection table (tc_functab, absolute linker-resolved
	# addresses) plus address register a4 set once ("lea tc_functab(pc),a4"); calls
	# become "move.l N(a4),a2 / jsr (a2)" instead of "bsr tc_target". a2 was chosen as
	# call scratch register because it is free at EVERY call site. 150 generated
	# functions give >32 KB of 68k code between tc_functab and the last function. A
	# scaling bug was found and fixed on the way: in -native mode "main" itself is the
	# entry point and executes its own "lea tc_functab(pc),a4", which broke when main is
	# not the first function in the source. Fix: with -native -largedata main is always
	# emitted first.
	largefunc_src=""
	lfi=0
	while [ $lfi -lt 150 ]; do
		largefunc_src="$largefunc_src int f$lfi(int x){ int a;int b;int c;int d; a=x;b=x;c=x;d=x; a=a+0+$lfi;b=b*2-0;c=c/2+a;d=d-b+a*2-0; a=a+1+$lfi;b=b*2-1;c=c/2+a;d=d-b+a*2-1; a=a+2+$lfi;b=b*2-2;c=c/2+a;d=d-b+a*2-2; a=a+3+$lfi;b=b*2-3;c=c/2+a;d=d-b+a*2-3; a=a+4+$lfi;b=b*2-4;c=c/2+a;d=d-b+a*2-4; a=a+5+$lfi;b=b*2-5;c=c/2+a;d=d-b+a*2-5; a=a+6+$lfi;b=b*2-6;c=c/2+a;d=d-b+a*2-6; a=a+7+$lfi;b=b*2-7;c=c/2+a;d=d-b+a*2-7; return d+a+b+c; }"
		lfi=$((lfi+1))
	done
	largefunc_src="$largefunc_src int main(){ putint(f0(1)); putint(f149(1)); putint(f75(5)); }"
	if [ -x build/qcc_backend ] && command -v python3 >/dev/null 2>&1; then
		if build/qcc_p "$largefunc_src" > build/qcc_largefunc.ir && \
			build/qcc_backend build/qcc_largefunc.ir build/qcc_largefunc.s68 -largedata && \
			[ "$(python3 tools/qcc68sim.py build/qcc_largefunc.s68 2>/dev/null)" = "$(printf '196\n14204\n6311')" ]; then
			echo "ok    qcc -largedata function calls: 150 functions (>32 KB code) through an indirection table (a4/a2) instead of bsr = qccvm"
		else
			echo "FAIL  qcc -largedata function calls: the 150-function case does not match qccvm"; fail=1
		fi
		if build/qcc_backend build/qcc_largefunc.ir build/qcc_largefunc_native.a -native -largedata; then
			echo "ok    qcc -largedata function calls: the 150-function program (>32 KB code) goes through the native backend"
		else
			echo "FAIL  qcc -largedata function calls: -native backend run failed"; fail=1
		fi
		# counter check: the same 150-function program WITHOUT -largedata must still
		# go through the backend.
		if build/qcc_backend build/qcc_largefunc.ir build/qcc_largefunc2_native.a -native; then
			echo "ok    qcc: the same 150-function program WITHOUT -largedata goes through the native backend"
		else
			echo "FAIL  qcc: -native backend run (function call counter check) failed"; fail=1
		fi
	else
		echo "warn  qcc -largedata function calls: backend or python3 missing -- skipped"
	fi

	# 13a-native) native psect output mode (2026-07-24): qcc_backend accepts an optional
	# 4th argument "-native" and switches to a nam/psect/ends frame, "*" instead of ";"
	# for full comment lines and "align 4"/"dc.l 0,.." instead of "even"/"ds.l" (the
	# native assembler does not know even/ds.l/rmb/cnop). Covers DATA/BSS/scratch
	# buffers AND a CALLEXT call at the same time.
	if [ -x build/qcc_backend ]; then
		build/qcc_p 'int counter; int limit = 10; char buf[4]; extern int myadd(int a, int b); int helper(int x){ return x+1; } int main(){ counter = myadd(3,4); limit = helper(counter); putint(limit); }' > build/qcc_nativecombo.ir
		if build/qcc_backend build/qcc_nativecombo.ir build/qcc_nativecombo.s68 -native && \
			grep -q '^	nam	qcc_nativecombo_p$' build/qcc_nativecombo.s68 && \
			grep -q '^	psect	qcc_nativecombo_p,0,0,1,0,0$' build/qcc_nativecombo.s68 && \
			grep -q '^	ends$' build/qcc_nativecombo.s68; then
			echo "ok    qcc -native: nam/psect/ends frame is generated"
		else
			echo "FAIL  qcc -native: nam/psect/ends frame missing or backend call failed"; fail=1
		fi
	else
		echo "warn  qcc -native: backend missing -- skipped"
	fi
else
	echo "warn  qcc M4a: vasm missing -- backend assembler check skipped"
fi

# KNOWN_BUGS 14 (2026-12-03): under -largedata every library call goes through an extern
# wrapper. Its return address must not wait in a register while the library runs: a callback
# that called the library again overwrote d7, and the outer call returned into the callback.
# The wrapper keeps it on its own stack tc_extret_stk. Running it needs the target
# (Q9-QCLIB/68k/tests/callback.c); here the shape of the wrapper is checked. Needs only
# qcc_p and qcc_backend, not vasm, so it stands outside the vasm block above.
extwrap_src='extern int strlen(char *s); int main(){ putint(strlen("abc")); }'
if [ -x build/qcc_backend ]; then
	if build/qcc_p "$extwrap_src" > build/qcc_extwrap.ir && \
		build/qcc_backend build/qcc_extwrap.ir build/qcc_extwrap.a -native -largedata; then
		extwrap_code=$(awk '/^tc_extwrap_strlen__/,/rts/' build/qcc_extwrap.a)
		if echo "$extwrap_code" | grep -q 'tc_extret_stk' && ! echo "$extwrap_code" | grep -q 'd7'; then
			echo "ok    qcc -largedata: extern wrapper keeps the return address on its own stack, not in d7 (KNOWN_BUGS 14)"
		else
			echo "FAIL  qcc -largedata: extern wrapper keeps the return address in a register (KNOWN_BUGS 14)"; fail=1
		fi
	else
		echo "FAIL  qcc -largedata: IR/backend for the extern wrapper check failed"; fail=1
	fi
fi

# 13a-link) QCC multi-file translation, M2 (2026-07-25): TWO files compiled
#     SEPARATELY with -part (one also with -runtime for the shared 68k core/I/O
#     anchor, see qcc_backend_c.cpp). Covers a function call AND a shared global
#     variable across the file boundary, PLUS that a static function in file A does
#     not collide with a symbol of the same name thanks to name mangling
#     (tc_<name>__<psect>).
if [ -x build/qcc_backend ]; then
	build/qcc_p 'int shared; int helper(int x); static int localHelper(int x){ return x-1; } int main(){ shared = 10; putint(helper(shared)); putint(localHelper(shared)); }' > build/qcc_mf_link_a.ir
	build/qcc_p 'extern int shared; int helper(int x){ return shared + x; }' > build/qcc_mf_link_b.ir
	if build/qcc_backend build/qcc_mf_link_a.ir build/qcc_mf_link_a.s68 -native -part -runtime && \
		build/qcc_backend build/qcc_mf_link_b.ir build/qcc_mf_link_b.s68 -native -part; then
		echo "ok    qcc multi-file M2: two separately compiled files (function call + global across the file boundary, static mangling) go through the native backend"
	else
		echo "FAIL  qcc multi-file M2: -part/-runtime backend call failed"; fail=1
	fi
	# duplicate-symbol case: TWO files define the same non-static function.
	build/qcc_p 'int f(){ return 1; } int main(){ putint(f()); }' > build/qcc_mf_dup_a.ir
	build/qcc_p 'int f(){ return 2; }' > build/qcc_mf_dup_b.ir
	if build/qcc_backend build/qcc_mf_dup_a.ir build/qcc_mf_dup_a.s68 -native -part -runtime && \
		build/qcc_backend build/qcc_mf_dup_b.ir build/qcc_mf_dup_b.s68 -native -part; then
		echo "ok    qcc multi-file M2: both files of the duplicate case go through the native backend"
	else
		echo "FAIL  qcc multi-file M2: backend call for the duplicate test failed"; fail=1
	fi
else
	echo "warn  qcc multi-file M2: backend missing -- skipped"
fi

# 13a) "static" local variables (2026-07-24): GLOBAL/GARRAY/GINIT may now appear INSIDE a
#      function in the IR stream -- a static local is emitted as GLOBAL exactly at its
#      declaration, see collectGlobals()/collectFunctions() in qcc_backend_c.cpp. The
#      test checks real persistence across several calls in REAL 68000 code.
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'int bump(){ static int counter; counter = counter + 1; return counter; } int main(){ putint(bump()); putint(bump()); putint(bump()); }' > build/qcc_static.ir && \
		build/qcc_backend build/qcc_static.ir build/qcc_static.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_static.bin build/qcc_static.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_static.s68 2>/dev/null)" = "$(printf '1\n2\n3')" ]; then
		echo "ok    qcc static 68000: local static variable persists across calls"
	else
		echo "FAIL  qcc static 68000: static persistence wrong"; fail=1
	fi
else
	echo "warn  qcc static 68000: backend, vasm or python3 missing -- skipped"
fi

# 13a-2) non-constant static initializer (2026-07-24): runs-once guard with a hidden
#        bool flag global (LOADGC/JZ/STOREG.../STOREGC, the same opcodes as if/while) in
#        REAL 68000 code.
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'int base(){ return 10; } int f(){ static int x = base() + 5; x += 1; return x; } int main(){ putint(f()); putint(f()); putint(f()); }' > build/qcc_staticrt.ir && \
		build/qcc_backend build/qcc_staticrt.ir build/qcc_staticrt.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_staticrt.bin build/qcc_staticrt.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_staticrt.s68 2>/dev/null)" = "$(printf '16\n17\n18')" ]; then
		echo "ok    qcc static runtime initializer 68000: runs-once guard correct"
	else
		echo "FAIL  qcc static runtime initializer 68000: run-once guard wrong"; fail=1
	fi
else
	echo "warn  qcc static runtime initializer 68000: backend, vasm or python3 missing -- skipped"
fi

# 13b) struct fields (2026-07-24: mixed scalar field types, real byte layout): field
#      access uses PUSHADDR/IPADD/LOADIND/STOREIND -- existing, architecture-neutral
#      opcodes; still cross-checked explicitly on 68000 and ARM64 (uniform field type as
#      regression protection plus the mixed case).
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct Point { int x; int y; }; int main(){ struct Point p; p.x=3; p.y=4; putint(p.x+p.y); }' > build/qcc_struct.ir && \
		build/qcc_backend build/qcc_struct.ir build/qcc_struct.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_struct.bin build/qcc_struct.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_struct.s68 2>/dev/null)" = "7" ]; then
		echo "ok    qcc struct 68000: field access (LOADIDX/STOREIDX) correct"
	else
		echo "FAIL  qcc struct 68000: field access wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000: backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct Mixed { char a; int b; char c; }; int main(){ struct Mixed m; m.a=1; m.b=1000; m.c=2; putint(m.b+m.a+m.c); }' > build/qcc_struct_mixed.ir && \
		build/qcc_backend build/qcc_struct_mixed.ir build/qcc_struct_mixed.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_struct_mixed.bin build/qcc_struct_mixed.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_struct_mixed.s68 2>/dev/null)" = "1003" ]; then
		echo "ok    qcc struct 68000: mixed field types (char/int/char, byte offset + padding) correct"
	else
		echo "FAIL  qcc struct 68000: mixed field types wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (mixed): backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'typedef struct { char a; int b; } Mixed; int main(){ Mixed m; m.a=1; m.b=1000; putint(m.b+m.a); }' > build/qcc_struct_anon.ir && \
		build/qcc_backend build/qcc_struct_anon.ir build/qcc_struct_anon.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_struct_anon.bin build/qcc_struct_anon.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_struct_anon.s68 2>/dev/null)" = "1001" ]; then
		echo "ok    qcc struct 68000: anonymous struct inline in a typedef correct"
	else
		echo "FAIL  qcc struct 68000: anonymous struct inline in a typedef wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (anonymous in typedef): backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct Rec { char tag; int value; char buf[4]; }; int main(){ struct Rec r; r.tag = 1; r.value = 1000; char *p = r.buf; p[0]=9; putint(r.tag); putint(r.value); putint(p[0]); putint(sizeof(struct Rec)); }' > build/qcc_struct_arrfield.ir && \
		build/qcc_backend build/qcc_struct_arrfield.ir build/qcc_struct_arrfield.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_struct_arrfield.bin build/qcc_struct_arrfield.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_struct_arrfield.s68 2>/dev/null)" = "$(printf '1\n1000\n9\n10')" ]; then
		echo "ok    qcc struct 68000: array field (char buf[4]) correct"
	else
		echo "FAIL  qcc struct 68000: array field wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (array field): backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct P{int x; char buf[4]; int a[3];}; int main(){ struct P p; int i; i = 1; p.x = 7; p.buf[0]=65; p.buf[1]=66; p.a[0]=10; p.a[1]=20; p.a[2]=30; putint(p.x); putchar(p.buf[0]); putchar(p.buf[1]); putint(p.a[i]); }' > build/qcc_structidx.ir && \
		build/qcc_backend build/qcc_structidx.ir build/qcc_structidx.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_structidx.bin build/qcc_structidx.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_structidx.s68 2>/dev/null)" = "$(printf '7\nAB20')" ]; then
		echo "ok    qcc struct 68000: direct p.field[i] indexing (int and char array field) correct"
	else
		echo "FAIL  qcc struct 68000: direct p.field[i] indexing wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (p.field[i]): backend, vasm or python3 missing -- skipped"
fi
# 2026-07-25: pointer field in a struct -- 8 bytes size/alignment REGARDLESS of the
# target architecture (see tcRegisterStruct); the 68k backend uses only the first 4
# bytes.
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct P{char* text; int len;}; int main(){ struct P p; char msg[4]; char* t; msg[0]=72; msg[1]=105; msg[2]=0; p.text=msg; p.len=2; t=p.text; putchar(t[0]); putchar(t[1]); putint(p.len); }' > build/qcc_structptr.ir && \
		build/qcc_backend build/qcc_structptr.ir build/qcc_structptr.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_structptr.bin build/qcc_structptr.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_structptr.s68 2>/dev/null)" = "$(printf 'Hi2')" ]; then
		echo "ok    qcc struct 68000: pointer field (8-byte layout, through an intermediate pointer variable) correct"
	else
		echo "FAIL  qcc struct 68000: pointer field wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (pointer field): backend, vasm or python3 missing -- skipped"
fi
# arr[i].field (2026-07-25): see the QCCVM tests above (allocation fix + IPADDN). The
# 68k IPADDN uses tc_mul_i32 (in the runtime core), because lsl.l can only scale by fixed
# powers while structByteSize is arbitrary.
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct Rec { int a; int b; }; int main(){ struct Rec arr[3]; arr[0].a=10; arr[0].b=11; arr[1].a=20; arr[1].b=21; arr[2].a=30; arr[2].b=31; putint(arr[0].a); putint(arr[0].b); putint(arr[1].a); putint(arr[1].b); putint(arr[2].a); putint(arr[2].b); }' > build/qcc_structarr.ir && \
		build/qcc_backend build/qcc_structarr.ir build/qcc_structarr.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_structarr.bin build/qcc_structarr.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_structarr.s68 2>/dev/null)" = "$(printf '10\n11\n20\n21\n30\n31')" ]; then
		echo "ok    qcc struct 68000: array of structs, arr[i].field (int fields) correct"
	else
		echo "FAIL  qcc struct 68000: arr[i].field (int fields) wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (arr[i].field): backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct Rec { char name[8]; char* text; }; int main(){ struct Rec arr[3]; char* n; n = arr[0].name; n[0]=65; n = arr[1].name; n[0]=66; n = arr[2].name; n[0]=67; n = arr[1].name; n[0] = 88; n = arr[0].name; putchar(n[0]); n = arr[1].name; putchar(n[0]); n = arr[2].name; putchar(n[0]); }' > build/qcc_structarrptr.ir && \
		build/qcc_backend build/qcc_structarrptr.ir build/qcc_structarrptr.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_structarrptr.bin build/qcc_structarrptr.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_structarrptr.s68 2>/dev/null)" = "AXC" ]; then
		echo "ok    qcc struct 68000: array of structs with a pointer field, arr[i].field through an intermediate variable correct"
	else
		echo "FAIL  qcc struct 68000: array of structs with a pointer field wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (arr[i].field, pointer field): backend, vasm or python3 missing -- skipped"
fi
# ptr[i].field (2026-07-25): local pointer-to-struct variable, indexed, then field
# access -- LOADP instead of PUSHADDR, otherwise the same IPADDN idea as arr[i].field.
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct Rec { int a; int b; }; int main(){ struct Rec arr[3]; struct Rec* p; arr[0].a=10; arr[1].a=20; arr[2].a=30; p = arr; putint(p[0].a); putint(p[1].a); putint(p[2].a); p[1].a = 99; putint(arr[1].a); }' > build/qcc_structptrarr.ir && \
		build/qcc_backend build/qcc_structptrarr.ir build/qcc_structptrarr.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_structptrarr.bin build/qcc_structptrarr.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_structptrarr.s68 2>/dev/null)" = "$(printf '10\n20\n30\n99')" ]; then
		echo "ok    qcc struct 68000: ptr[i].field (local pointer-to-struct variable) correct"
	else
		echo "FAIL  qcc struct 68000: ptr[i].field wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (ptr[i].field): backend, vasm or python3 missing -- skipped"
fi
# Global structs (2026-07-25): code generation structurally identical to the local
# case (ADDRG/PUSHADDR G/LOADGP instead of PUSHADDR L/LOADP).
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'struct Rec { int a; int b; }; struct Rec garr[3]; struct Rec* gp; int main(){ gp = garr; gp[0].a=100; gp[1].a=200; putint(garr[0].a); putint(garr[1].a); putint(gp[1].a); }' > build/qcc_gstruct.ir && \
		build/qcc_backend build/qcc_gstruct.ir build/qcc_gstruct.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_gstruct.bin build/qcc_gstruct.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_gstruct.s68 2>/dev/null)" = "$(printf '100\n200\n200')" ]; then
		echo "ok    qcc struct 68000: global struct variables/arrays/pointers correct"
	else
		echo "FAIL  qcc struct 68000: global structs wrong"; fail=1
	fi
else
	echo "warn  qcc struct 68000 (global structs): backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'void greet(int x){ putint(x); } int deref(void *p){ int *q = p; return *q; } int main(){ greet(9); int x=7; putint(deref(&x)); }' > build/qcc_void.ir && \
		build/qcc_backend build/qcc_void.ir build/qcc_void.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_void.bin build/qcc_void.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_void.s68 2>/dev/null)" = "$(printf '9\n7')" ]; then
		echo "ok    qcc void 68000: void return + void* parameter correct"
	else
		echo "FAIL  qcc void 68000: void/void* wrong"; fail=1
	fi
else
	echo "warn  qcc void 68000: backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'int main(){ int m[3][3]; int i; int j; for(i=0;i<3;i+=1){ for(j=0;j<3;j+=1){ m[i][j]=i*10+j; } } putint(m[2][1]); putint(m[0][2]); }' > build/qcc_2d.ir && \
		build/qcc_backend build/qcc_2d.ir build/qcc_2d.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_2d.bin build/qcc_2d.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_2d.s68 2>/dev/null)" = "$(printf '21\n2')" ]; then
		echo "ok    qcc 2D array 68000: row/column indexing correct"
	else
		echo "FAIL  qcc 2D array 68000: indexing wrong"; fail=1
	fi
else
	echo "warn  qcc 2D array 68000: backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'int main(){ int m[2][3][4]; int i; int j; int k; for(i=0;i<2;i+=1){ for(j=0;j<3;j+=1){ for(k=0;k<4;k+=1){ m[i][j][k]=i*100+j*10+k; } } } putint(m[1][2][3]); putint(m[0][0][0]); putint(m[1][0][2]); }' > build/qcc_3d.ir && \
		build/qcc_backend build/qcc_3d.ir build/qcc_3d.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_3d.bin build/qcc_3d.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_3d.s68 2>/dev/null)" = "$(printf '123\n0\n102')" ]; then
		echo "ok    qcc 3D array 68000: Horner combination over three dimensions correct"
	else
		echo "FAIL  qcc 3D array 68000: indexing wrong"; fail=1
	fi
else
	echo "warn  qcc 3D array 68000: backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'int main(){ char* s = "AB"; putchar(s[0]); putchar(s[1]); putint(s[2]); }' > build/qcc_string.ir && \
		build/qcc_backend build/qcc_string.ir build/qcc_string.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_string.bin build/qcc_string.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_string.s68 2>/dev/null)" = "AB0" ]; then
		echo "ok    qcc string literal 68000: GARRAY/GINIT/ADDRG addressing correct"
	else
		echo "FAIL  qcc string literal 68000: addressing wrong"; fail=1
	fi
else
	echo "warn  qcc string literal 68000: backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'char gmsg[6] = "hallo"; int main(){ char m[5] = "hallo"; putchar(m[0]); putchar(m[4]); putchar(gmsg[0]); putint(gmsg[5]); }' > build/qcc_stringinit.ir && \
		build/qcc_backend build/qcc_stringinit.ir build/qcc_stringinit.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_stringinit.bin build/qcc_stringinit.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_stringinit.s68 2>/dev/null)" = "hoh0" ]; then
		echo "ok    qcc string array initializer 68000: local (exact) + global (with terminator) correct"
	else
		echo "FAIL  qcc string array initializer 68000: wrong"; fail=1
	fi
else
	echo "warn  qcc string array initializer 68000: backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'char* mkstr(){ return "hallo"; } int main(){ putchar(mkstr()[0]); putchar(mkstr()[4]); putchar("world"[0]); putint("world"[4]); }' > build/qcc_directidx.ir && \
		build/qcc_backend build/qcc_directidx.ir build/qcc_directidx.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_directidx.bin build/qcc_directidx.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_directidx.s68 2>/dev/null)" = "how100" ]; then
		echo "ok    qcc direct indexing 68000: function return value + string literal without intermediate variable correct"
	else
		echo "FAIL  qcc direct indexing 68000: indexing wrong"; fail=1
	fi
else
	echo "warn  qcc direct indexing 68000: backend, vasm or python3 missing -- skipped"
fi
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'int main(){ int x=2; int r=0; switch(x){ case 1: r=11; break; case 2: case 3: r=23; break; default: r=99; } putint(r); }' > build/qcc_switch.ir && \
		build/qcc_backend build/qcc_switch.ir build/qcc_switch.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_switch.bin build/qcc_switch.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_switch.s68 2>/dev/null)" = "23" ]; then
		echo "ok    qcc switch 68000: stacked case labels + default correct"
	else
		echo "FAIL  qcc switch 68000: switch/case wrong"; fail=1
	fi
else
	echo "warn  qcc switch 68000: backend, vasm or python3 missing -- skipped"
fi
# 14) QCC M4b/M4c-1: the Python simulator is only a test oracle, not part of the
#     delivered tool chain. It executes the 68k template output of M4a including
#     frame/call/RET and the REAL 68k core templates for signed int32 MUL/DIV. Only
#     PRINT stays a platform hook.
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'unsigned int high=-1; int fact(int n){ if(n <= 1) return 1; else return n * fact(n - 1); } int main(){ putint(fact(5)); putint(-7 * 6); putint(20 / 3); putint(-20 / 3); putint(high > 1); putint(high / 2); putuint(high); putint(20 % 6); putint(-20 % 6); putuint(high % 10); }' > build/qcc_m4b.ir && \
		build/qcc_backend build/qcc_m4b.ir build/qcc_m4b.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_m4b.bin build/qcc_m4b.s68 2>/dev/null && \
		grep -q '^tc_mul_loop:' build/qcc_m4b.s68 && grep -q '^tc_div_loop:' build/qcc_m4b.s68 && grep -q '^tc_udiv_loop:' build/qcc_m4b.s68 && \
		[ "$(python3 tools/qcc68sim.py build/qcc_m4b.s68 2>/dev/null)" = "$(printf '120\n-42\n6\n-6\n1\n2147483647\n4294967295\n2\n-2\n5')" ]; then
		echo "ok    qcc M4c-1: real 68k int32 signed/unsigned MUL/DIV/MOD + factorial = qccvm"
	else
		echo "FAIL  qcc M4c-1: 68k core run does not match qccvm"; fail=1
	fi
else
	echo "warn  qcc M4c-1: backend, vasm or python3 missing -- execution test skipped"
fi

# 15) QCC M4c-2: global int32 variables have a permanent name table of their own in
#     the frontend and are accessed PC-relative in 68k code as LOADG/STOREG on the
#     zero-initialized data/BSS equivalent.
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p 'int limit = 10; char mark = 346; int counter; char next(char c){ return c + 1; } int bump(){ counter = counter + limit; return counter; } int main(){ char copy; copy = mark; putchar(copy); putchar(next(334)); putchar(10); putint(bump()); putint(bump()); }' > build/qcc_globals.ir && \
		build/qcc_backend build/qcc_globals.ir build/qcc_globals.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_globals.bin build/qcc_globals.s68 2>/dev/null && \
		grep -q $'tc_g_limit:\tdc.l\t10' build/qcc_globals.s68 && grep -q $'tc_g_mark:\tdc.b\t90' build/qcc_globals.s68 && grep -q 'andi.l' build/qcc_globals.s68 && \
		[ "$(python3 tools/qcc68sim.py build/qcc_globals.s68 2>/dev/null)" = "$(printf 'ZO\n10\n20')" ]; then
		echo "ok    qcc M4c-4: DATA/BSS + putchar in the 68k runtime contract = qccvm"
	else
		echo "FAIL  qcc M4c-4: global variables/putchar in the 68k path wrong"; fail=1
	fi
else
	echo "warn  qcc M4c-4: backend, vasm or python3 missing -- globals test skipped"
fi

# 15b) pointers end to end on the 68000 path: real addresses, char/int scaling, pointer
#      difference, pointer to pointer and pointer arrays.
pointer_program='int values[4]={10,20,30,40}; char bytes[4]={5,6,7,8}; int main(){ int *p=values; char *c=bytes; int **pp=&p; int *pa[2]; int **r=pa; pa[0]=&values[0]; pa[1]=&values[3]; putint(p[2]); *(p+1)=25; putint(*(1+p)); p+=3; putint(*p); putint(p-values); c+=2; putint(*c); putint(c-bytes); putint(p!=0); putint(p>values); putint(**pp); putint(*r[1]); }'
pointer_expected=$(printf '30\n25\n40\n3\n7\n2\n1\n1\n40\n40')
if command -v python3 >/dev/null 2>&1 && [ -x build/qcc_backend ] && [ -x tools/vasmm68k_mot ]; then
	if build/qcc_p "$pointer_program" > build/qcc_pointer_reg.ir && \
		build/qcc_backend build/qcc_pointer_reg.ir build/qcc_pointer_reg.s68 && \
		tools/vasmm68k_mot -Fbin -quiet -m68000 -o build/qcc_pointer_reg.bin build/qcc_pointer_reg.s68 2>/dev/null && \
		[ "$(python3 tools/qcc68sim.py build/qcc_pointer_reg.s68 2>/dev/null)" = "$pointer_expected" ]; then
		echo "ok    qcc 68000 pointer: addresses, scaling, difference and T** correct"
	else
		echo "FAIL  qcc 68000 pointer: backend or execution error"; fail=1
	fi
else
	echo "warn  qcc 68000 pointer: backend, vasm or python3 missing -- skipped"
fi

# 16) ARM64/Darwin: the first real hosted target. The backend driver produces program
#     assembly; runtime/arm64_darwin/start.s provides its own entry, putint and exit.
#     The linker binds only libSystem to load the Mach-O, no C start files
#     (-nostartfiles). The plain C version (qcc_arm64_backend_c.cpp) is built.
if [ "$(uname -m)" = "arm64" ] && command -v clang >/dev/null 2>&1; then
	if cc -std=c11 -Wall -Wextra -x c -o build/qcc_arm64_backend "$QIRARM64_SRC" 2>/dev/null && \
		build/qcc_p 'int limit = 5; int debt = -20; unsigned int high = -1; char mark = 335; int counter; char next(char c){ return c + 1; } int fact(int n){ if(n <= 1) return 1; else return n * fact(n - 1); } int main(){ char copy; copy = mark; putchar(copy); putchar(next(334)); putchar(10); counter = fact(limit); putint(counter); putint(debt / 3); putint(high > 1); putint(high / 2); putuint(high); }' > build/qcc_arm64.ir && \
		build/qcc_arm64_backend build/qcc_arm64.ir build/qcc_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_arm64 build/qcc_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		grep -q 'ldrb' build/qcc_arm64.s && grep -q 'strb' build/qcc_arm64.s && grep -q 'and.*#255' build/qcc_arm64.s && grep -q 'udiv' build/qcc_arm64.s && \
		[ "$(build/qcc_arm64)" = "$(printf 'OO\n120\n-6\n1\n2147483647\n4294967295')" ] && \
		build/qcc_p "$pointer_program" > build/qcc_pointer_arm64_reg.ir && \
		build/qcc_arm64_backend build/qcc_pointer_arm64_reg.ir build/qcc_pointer_arm64_reg.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_pointer_arm64_reg build/qcc_pointer_arm64_reg.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_pointer_arm64_reg)" = "$pointer_expected" ]; then
		echo "ok    qcc ARM64/Darwin: native char/unsigned and 64-bit pointers correct"
	else
		echo "FAIL  qcc ARM64/Darwin: native backend/runtime path wrong"; fail=1
	fi
else
	echo "warn  qcc ARM64/Darwin: tested on arm64 macOS only -- skipped"
fi
# Extern calls on ARM64 (2026-12-08): the backend translates CALLEXT into a call by the AAPCS64
# convention (it used to reject it). The check stands here, after the backend is built above:
# before, it ran only when a backend from an earlier run was left in build/ and was skipped
# otherwise, so its result changed from run to run.
if [ -x build/qcc_arm64_backend ] && [ -f build/qcc_ext2.ir ]; then
	if build/qcc_arm64_backend build/qcc_ext2.ir build/qcc_ext2_arm64.s 2>/dev/null && \
		grep -Eq 'bl[[:space:]]+_?myadd' build/qcc_ext2_arm64.s; then
		echo "ok    qcc extern ARM64: CALLEXT becomes a call of the C function"
	else
		echo "FAIL  qcc extern ARM64: CALLEXT is not translated into a call"; fail=1
	fi
fi


# 16b) short/unsigned short on the ARM64 backend (2026-09-10, see also
#     tools/test_short_68k.sh for the 68k counterpart). Covers local/global variable,
#     array, pointer, a struct with the field order "short a; short b; int c;" (not
#     checkable in the host oracle qccvm.py, but a real memory access here), value
#     parameters, return narrowing, unsigned short and an explicit cast.
if [ "$(uname -m)" = "arm64" ] && command -v clang >/dev/null 2>&1 && [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct N { short a; short b; int c; }; short g = 300; short retTooBig(void){ return 100000; } void byval(short x){ putint(x); } int main(){ short a; short arr[3]; short x; short *p; struct N n; int i; unsigned short u; a = -1; putint(a); g = g + 1; putint(g); for(i=0;i<3;i=i+1) arr[i]=i*10; putint(arr[1]); x=42; p=&x; *p=7; putint(x); n.a=11; n.b=22; n.c=99999; putint(n.a); putint(n.b); putint(n.c); putint(sizeof(struct N)); byval(-3); putint(retTooBig()); u=40000; putint(u); putint((short)100000); }' > build/qcc_short_arm64.ir && \
		build/qcc_arm64_backend build/qcc_short_arm64.ir build/qcc_short_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_short_arm64 build/qcc_short_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_short_arm64)" = "$(printf -- '-1\n301\n10\n7\n11\n22\n99999\n8\n-3\n-31072\n40000\n-31072')" ]; then
		echo "ok    qcc short ARM64: local/global/array/pointer/struct (short+short+int)/value parameter/return narrowing/unsigned/cast correct, short signed (KNOWN_BUGS 15)"
	else
		echo "FAIL  qcc short ARM64: native backend/runtime path wrong"; fail=1
	fi
else
	echo "warn  qcc short ARM64: tested on arm64 macOS only -- skipped"
fi

# 16b2) ++/-- THROUGH AN ADDRESS, natively on ARM64 (2026-09-16). Two real backend
#     errors the VM oracle could NOT show and that affected EVERY type:
#       * SWAP exchanged [sp] with [sp,#8], although a stack element is SIXTEEN bytes
#         wide here -- "a[0]++" ended in a segfault.
#       * tcMemberIncDec duplicated the ADDRESS with DUP instead of DUPP. On the 68k
#         both are the same instruction; on ARM64 DUP loads only 32 bits -- "s.n++"
#         segfaulted.
#     Both constructs are ordinary C; they were green in the oracle and failed natively.
if [ "$(uname -m)" = "arm64" ] && command -v clang >/dev/null 2>&1 && [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct S { int n; int m; }; struct D { double d; }; int main(){ struct S s; struct D q; int a[3]; double e[3]; int *p; double *dp; int x; double y; double b; s.n=5; s.m=7; a[0]=11; x=20; p=&x; q.d=1.5; e[0]=2.5; y=3.5; dp=&y; putint(s.n++); putint(s.n); putint(++s.m); putint(s.m); putint(a[0]++); putint(a[0]); putint(a[0]--); putint(a[0]); putint((*p)++); putint(x); b=q.d++; putint((int)(b*10.0)); putint((int)(q.d*10.0)); b=e[0]++; putint((int)(b*10.0)); b=(*dp)++; putint((int)(b*10.0)); putint((int)(y*10.0)); }' > build/qcc_incdec_arm64.ir && \
		build/qcc_arm64_backend build/qcc_incdec_arm64.ir build/qcc_incdec_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_incdec_arm64 build/qcc_incdec_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_incdec_arm64)" = "$(printf '5\n6\n8\n8\n11\n12\n12\n11\n20\n21\n15\n25\n25\n35\n45')" ] && \
		[ "$(build/qcc_incdec_arm64)" = "$(python3 tools/qccvm.py build/qcc_incdec_arm64.ir)" ]; then
		echo "ok    qcc ++/-- ARM64: struct field, array element and pointer target natively correct, int and double (SWAP/DUPP/DSWAP)"
	else
		echo "FAIL  qcc ++/-- ARM64: native backend/runtime path wrong"; fail=1
	fi
else
	echo "warn  qcc ++/-- ARM64: tested on arm64 macOS only -- skipped"
fi

# 16c) double on the ARM64 backend (2026-09-16; see also
#     Q9-QCLIB/68k/tests/double68k.sh for the 68k counterpart on real
#     hardware). The same program, the same twelve expected values -- one IR, two
#     targets, one result. On ARM64 a double is a 64-bit bit pattern that goes into a d
#     register only for arithmetic; on the 68030 a trap handler computes. 7.0/2.0 must
#     give 3 and not 4, because (int) truncates towards zero.
if [ "$(uname -m)" = "arm64" ] && command -v clang >/dev/null 2>&1 && [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'double g; double gi = 4.5; double gneg = -2.5; int dp(double x){ return (int)(x*10.0); } int dz(double a, double b){ return (int)((a+b)*10.0); } double dr(void){ return 3.5; } double dd(double x){ return x*2.0; } double ds(double a, double b){ return a+b; } double df(double x){ if (x < 1.5) return 1.0; return x * df(x-1.0); } int main(){ double a; double b; double s; int i; a=1.5; b=2.5; putint((int)(a*b)); putint((int)(a+b)); putint((int)(b-a)); a=7.0; b=2.0; putint((int)(a/b)); a=-2.5; putint((int)a); a=0.1; b=0.2; s=a+b; putint((int)(s*10.0)); a=1.5; b=2.5; if(a<b) putint(1); else putint(0); if(b>a) putint(1); else putint(0); if(a==1.5) putint(1); else putint(0); g=3.75; putint((int)g); s=0.0; i=0; while(i<4){ s=s+1.5; i=i+1; } putint((int)s); i=7; a=(double)i; a=a*0.5; putint((int)a); a=8.0; putint((int)(32/a)); putint((int)(10-a)); putint((int)(a+1)); putint((int)(1+a)); a=1.5; a++; putint((int)(a*10.0)); a=5.5; a--; putint((int)(a*10.0)); g=1.5; g++; putint((int)(g*10.0)); a=1.5; a+=2.0; putint((int)(a*10.0)); a=9.0; a/=2; putint((int)(a*10.0)); i=7; i+=1.5; putint(i); putint(dp(3.5)); putint(dz(1.5,2.5)); a=dr(); putint((int)(a*10.0)); a=dd(dd(1.25)); putint((int)(a*10.0)); a=ds(1.0,dd(2.0)); putint((int)(a*10.0)); a=df(4.0); putint((int)a); putint((int)(gi*10.0)); putint((int)(gneg*10.0)); }' > build/qcc_double_arm64.ir && \
		build/qcc_arm64_backend build/qcc_double_arm64.ir build/qcc_double_arm64.s && \
		grep -q 'fmul' build/qcc_double_arm64.s && grep -q 'fcvtzs' build/qcc_double_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_double_arm64 build/qcc_double_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_double_arm64)" = "$(printf '3\n4\n1\n3\n-2\n3\n1\n1\n1\n3\n6\n3\n4\n2\n9\n9\n25\n45\n25\n35\n45\n8\n35\n40\n35\n50\n50\n24\n45\n-25')" ] && \
		[ "$(build/qcc_double_arm64)" = "$(python3 tools/qccvm.py build/qcc_double_arm64.ir)" ]; then
		echo "ok    qcc double ARM64: arithmetic/comparisons/conversions incl. mixed operands natively, equal to the VM oracle"
	else
		echo "FAIL  qcc double ARM64: native backend/runtime path wrong"; fail=1
	fi
else
	echo "warn  qcc double ARM64: tested on arm64 macOS only -- skipped"
fi

# 16a) QCC multi-file translation, M3 (2026-07-25): TWO files compiled SEPARATELY with
#     -part are assembled with clang into separate .o objects and linked with the same
#     clang call into ONE program. Unlike the 68k target, static needs NO name mangling
#     here: Mach-O/ld support REAL local symbols. The second case confirms that a REAL
#     name collision (two non-static definitions) is rejected by ld as "duplicate
#     symbol".
if [ "$(uname -m)" = "arm64" ] && command -v clang >/dev/null 2>&1 && [ -x build/qcc_arm64_backend ]; then
	build/qcc_p 'int shared; int helper(int x); static int localHelper(int x){ return x-1; } int main(){ shared = 10; putint(helper(shared)); putint(localHelper(shared)); }' > build/qcc_mf_arm_a.ir
	build/qcc_p 'extern int shared; int helper(int x){ return shared + x; }' > build/qcc_mf_arm_b.ir
	if build/qcc_arm64_backend build/qcc_mf_arm_a.ir build/qcc_mf_arm_a.s -part && \
		build/qcc_arm64_backend build/qcc_mf_arm_b.ir build/qcc_mf_arm_b.s -part && \
		clang -arch arm64 -c build/qcc_mf_arm_a.s -o build/qcc_mf_arm_a.o && \
		clang -arch arm64 -c build/qcc_mf_arm_b.s -o build/qcc_mf_arm_b.o && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_mf_arm build/qcc_mf_arm_a.o build/qcc_mf_arm_b.o runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_mf_arm)" = "$(printf '20\n9')" ] && \
		[ "$(nm build/qcc_mf_arm_a.o | grep -c ' t _tc_localHelper$')" = "1" ]; then
		echo "ok    qcc multi-file M3: real separate .o objects + clang/ld link (function call + global across the file boundary, static stays local) correct"
	else
		echo "FAIL  qcc multi-file M3: separate .o compilation/link wrong"; fail=1
	fi
	# duplicate-symbol case: TWO files define the same non-static function -- ld must
	# reject that as "duplicate symbol".
	build/qcc_p 'int f(){ return 1; } int main(){ putint(f()); }' > build/qcc_mf_arm_dup_a.ir
	build/qcc_p 'int f(){ return 2; }' > build/qcc_mf_arm_dup_b.ir
	if build/qcc_arm64_backend build/qcc_mf_arm_dup_a.ir build/qcc_mf_arm_dup_a.s -part && \
		build/qcc_arm64_backend build/qcc_mf_arm_dup_b.ir build/qcc_mf_arm_dup_b.s -part && \
		clang -arch arm64 -c build/qcc_mf_arm_dup_a.s -o build/qcc_mf_arm_dup_a.o && \
		clang -arch arm64 -c build/qcc_mf_arm_dup_b.s -o build/qcc_mf_arm_dup_b.o; then
		if clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_mf_arm_dup build/qcc_mf_arm_dup_a.o build/qcc_mf_arm_dup_b.o runtime/arm64_darwin/start.s >build/qcc_mf_arm_dup.err 2>&1; then
			echo "FAIL  qcc multi-file M3: ld should have reported 'duplicate symbol'"; fail=1
		elif grep -qi "duplicate symbol" build/qcc_mf_arm_dup.err; then
			echo "ok    qcc multi-file M3: ld rejects a duplicate non-static definition as 'duplicate symbol'"
		else
			echo "FAIL  qcc multi-file M3: link did NOT fail with 'duplicate symbol'"; fail=1
		fi
		rm -f build/qcc_mf_arm_dup.err
	else
		echo "FAIL  qcc multi-file M3: backend/.o call for the duplicate test failed"; fail=1
	fi
else
	echo "warn  qcc multi-file M3: tested on arm64 macOS only -- skipped"
fi

# VOLATILE HOLDS BECAUSE THE CODE GENERATOR KEEPS NOTHING BACK -- counted, not
# assumed. Two consecutive reads of the same volatile variable must give TWO memory
# accesses, also with -peephole. If a pattern that merges variable accesses is added
# later, exactly this test fires -- and then volatile needs a real barrier.
if [ -x build/qcc_backend ]; then
	volsrc='volatile int g; int main(){ int a; int b; a = g; b = g; return a+b; }'
	if build/qcc_p "$volsrc" > build/qcc_vol.ir 2>/dev/null &&
	   build/qcc_backend build/qcc_vol.ir build/qcc_vol.s68 -native >/dev/null 2>&1 &&
	   build/qcc_backend build/qcc_vol.ir build/qcc_vol_ph.s68 -native -peephole >/dev/null 2>&1; then
		# the SOURCE side is counted, independent of the destination: -peephole
		# replaces the detour through the stack ("move.l g,-(a7)" + "move.l
		# (a7)+,-4(a5)") by a direct access ("move.l g,-4(a5)"). The MEMORY ACCESS stays
		# -- that is the difference between stack folding and optimizing an access away.
		n1=$(grep -c 'move\.l	tc_g_g(pc),' build/qcc_vol.s68)
		n2=$(grep -c 'move\.l	tc_g_g(pc),' build/qcc_vol_ph.s68)
		if [ "$n1" = "2" ] && [ "$n2" = "2" ]; then
			echo "ok    qcc volatile: every access stays (2 loads, also with -peephole)"
		else
			echo "FAIL  qcc volatile: accesses were merged ($n1 without / $n2 with -peephole, expected 2/2)"; fail=1
		fi
	else
		echo "FAIL  qcc volatile: assembly could not be generated"; fail=1
	fi
else
	echo "warn  qcc volatile: 68k backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct Point { int x; int y; }; int main(){ struct Point p; p.x=3; p.y=4; putint(p.x+p.y); }' > build/qcc_struct_arm64.ir && \
		build/qcc_arm64_backend build/qcc_struct_arm64.ir build/qcc_struct_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_struct_arm64 build/qcc_struct_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_struct_arm64)" = "7" ]; then
		echo "ok    qcc struct ARM64: field access correct"
	else
		echo "FAIL  qcc struct ARM64: field access wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct Mixed { char a; int b; char c; }; int main(){ struct Mixed m; m.a=1; m.b=1000; m.c=2; putint(m.b+m.a+m.c); }' > build/qcc_struct_mixed_arm64.ir && \
		build/qcc_arm64_backend build/qcc_struct_mixed_arm64.ir build/qcc_struct_mixed_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_struct_mixed_arm64 build/qcc_struct_mixed_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_struct_mixed_arm64)" = "1003" ]; then
		echo "ok    qcc struct ARM64: mixed field types (char/int/char, byte offset + padding) correct"
	else
		echo "FAIL  qcc struct ARM64: mixed field types wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (mixed): backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'typedef struct { char a; int b; } Mixed; int main(){ Mixed m; m.a=1; m.b=1000; putint(m.b+m.a); }' > build/qcc_struct_anon_arm64.ir && \
		build/qcc_arm64_backend build/qcc_struct_anon_arm64.ir build/qcc_struct_anon_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_struct_anon_arm64 build/qcc_struct_anon_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_struct_anon_arm64)" = "1001" ]; then
		echo "ok    qcc struct ARM64: anonymous struct inline in a typedef correct"
	else
		echo "FAIL  qcc struct ARM64: anonymous struct inline in a typedef wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (anonymous in typedef): backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct Rec { char tag; int value; char buf[4]; }; int main(){ struct Rec r; r.tag = 1; r.value = 1000; char *p = r.buf; p[0]=9; putint(r.tag); putint(r.value); putint(p[0]); putint(sizeof(struct Rec)); }' > build/qcc_struct_arrfield_arm64.ir && \
		build/qcc_arm64_backend build/qcc_struct_arrfield_arm64.ir build/qcc_struct_arrfield_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_struct_arrfield_arm64 build/qcc_struct_arrfield_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_struct_arrfield_arm64)" = "$(printf '1\n1000\n9\n10')" ]; then
		echo "ok    qcc struct ARM64: array field (char buf[4]) correct"
	else
		echo "FAIL  qcc struct ARM64: array field wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (array field): backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct P{int x; char buf[4]; int a[3];}; int main(){ struct P p; int i; i = 1; p.x = 7; p.buf[0]=65; p.buf[1]=66; p.a[0]=10; p.a[1]=20; p.a[2]=30; putint(p.x); putchar(p.buf[0]); putchar(p.buf[1]); putint(p.a[i]); }' > build/qcc_structidx_arm64.ir && \
		build/qcc_arm64_backend build/qcc_structidx_arm64.ir build/qcc_structidx_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_structidx_arm64 build/qcc_structidx_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_structidx_arm64)" = "$(printf '7\nAB20')" ]; then
		echo "ok    qcc struct ARM64: direct p.field[i] indexing (int and char array field) correct"
	else
		echo "FAIL  qcc struct ARM64: direct p.field[i] indexing wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (p.field[i]): backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct P{char* text; int len;}; int main(){ struct P p; char msg[4]; char* t; msg[0]=72; msg[1]=105; msg[2]=0; p.text=msg; p.len=2; t=p.text; putchar(t[0]); putchar(t[1]); putint(p.len); }' > build/qcc_structptr_arm64.ir && \
		build/qcc_arm64_backend build/qcc_structptr_arm64.ir build/qcc_structptr_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_structptr_arm64 build/qcc_structptr_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_structptr_arm64)" = "$(printf 'Hi2')" ]; then
		echo "ok    qcc struct ARM64: pointer field (8-byte layout, through an intermediate pointer variable) correct"
	else
		echo "FAIL  qcc struct ARM64: pointer field wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (pointer field): backend missing -- skipped"
fi

# arr[i].field (2026-07-25): see the QCCVM/68000 tests above. The ARM64 IPADDN uses a
# real 32-bit multiplication (mul) instead of scaleSuffix (only fixed shifts).
if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct Rec { int a; int b; }; int main(){ struct Rec arr[3]; arr[0].a=10; arr[0].b=11; arr[1].a=20; arr[1].b=21; arr[2].a=30; arr[2].b=31; putint(arr[0].a); putint(arr[0].b); putint(arr[1].a); putint(arr[1].b); putint(arr[2].a); putint(arr[2].b); }' > build/qcc_structarr_arm64.ir && \
		build/qcc_arm64_backend build/qcc_structarr_arm64.ir build/qcc_structarr_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_structarr_arm64 build/qcc_structarr_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_structarr_arm64)" = "$(printf '10\n11\n20\n21\n30\n31')" ]; then
		echo "ok    qcc struct ARM64: array of structs, arr[i].field (int fields) correct"
	else
		echo "FAIL  qcc struct ARM64: arr[i].field (int fields) wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (arr[i].field): backend missing -- skipped"
fi
if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct Rec { char name[8]; char* text; }; int main(){ struct Rec arr[3]; char* n; n = arr[0].name; n[0]=65; n = arr[1].name; n[0]=66; n = arr[2].name; n[0]=67; n = arr[1].name; n[0] = 88; n = arr[0].name; putchar(n[0]); n = arr[1].name; putchar(n[0]); n = arr[2].name; putchar(n[0]); }' > build/qcc_structarrptr_arm64.ir && \
		build/qcc_arm64_backend build/qcc_structarrptr_arm64.ir build/qcc_structarrptr_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_structarrptr_arm64 build/qcc_structarrptr_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_structarrptr_arm64)" = "AXC" ]; then
		echo "ok    qcc struct ARM64: array of structs with a pointer field, arr[i].field through an intermediate variable correct"
	else
		echo "FAIL  qcc struct ARM64: array of structs with a pointer field wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (arr[i].field, pointer field): backend missing -- skipped"
fi

# ptr[i].field (2026-07-25): see the 68000 test above
if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct Rec { int a; int b; }; int main(){ struct Rec arr[3]; struct Rec* p; arr[0].a=10; arr[1].a=20; arr[2].a=30; p = arr; putint(p[0].a); putint(p[1].a); putint(p[2].a); p[1].a = 99; putint(arr[1].a); }' > build/qcc_structptrarr_arm64.ir && \
		build/qcc_arm64_backend build/qcc_structptrarr_arm64.ir build/qcc_structptrarr_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_structptrarr_arm64 build/qcc_structptrarr_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_structptrarr_arm64)" = "$(printf '10\n20\n30\n99')" ]; then
		echo "ok    qcc struct ARM64: ptr[i].field (local pointer-to-struct variable) correct"
	else
		echo "FAIL  qcc struct ARM64: ptr[i].field wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (ptr[i].field): backend missing -- skipped"
fi

# global structs (2026-07-25): see the 68000 test above
if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'struct Rec { int a; int b; }; struct Rec garr[3]; struct Rec* gp; int main(){ gp = garr; gp[0].a=100; gp[1].a=200; putint(garr[0].a); putint(garr[1].a); putint(gp[1].a); }' > build/qcc_gstruct_arm64.ir && \
		build/qcc_arm64_backend build/qcc_gstruct_arm64.ir build/qcc_gstruct_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_gstruct_arm64 build/qcc_gstruct_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_gstruct_arm64)" = "$(printf '100\n200\n200')" ]; then
		echo "ok    qcc struct ARM64: global struct variables/arrays/pointers correct"
	else
		echo "FAIL  qcc struct ARM64: global structs wrong"; fail=1
	fi
else
	echo "warn  qcc struct ARM64 (global structs): backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'void greet(int x){ putint(x); } int deref(void *p){ int *q = p; return *q; } int main(){ greet(9); int x=7; putint(deref(&x)); }' > build/qcc_void_arm64.ir && \
		build/qcc_arm64_backend build/qcc_void_arm64.ir build/qcc_void_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_void_arm64 build/qcc_void_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_void_arm64)" = "$(printf '9\n7')" ]; then
		echo "ok    qcc void ARM64: void return + void* parameter correct"
	else
		echo "FAIL  qcc void ARM64: void/void* wrong"; fail=1
	fi
else
	echo "warn  qcc void ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'int main(){ int m[3][3]; int i; int j; for(i=0;i<3;i+=1){ for(j=0;j<3;j+=1){ m[i][j]=i*10+j; } } putint(m[2][1]); putint(m[0][2]); }' > build/qcc_2d_arm64.ir && \
		build/qcc_arm64_backend build/qcc_2d_arm64.ir build/qcc_2d_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_2d_arm64 build/qcc_2d_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_2d_arm64)" = "$(printf '21\n2')" ]; then
		echo "ok    qcc 2D array ARM64: row/column indexing correct"
	else
		echo "FAIL  qcc 2D array ARM64: indexing wrong"; fail=1
	fi
else
	echo "warn  qcc 2D array ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'int main(){ int m[2][3][4]; int i; int j; int k; for(i=0;i<2;i+=1){ for(j=0;j<3;j+=1){ for(k=0;k<4;k+=1){ m[i][j][k]=i*100+j*10+k; } } } putint(m[1][2][3]); putint(m[0][0][0]); putint(m[1][0][2]); }' > build/qcc_3d_arm64.ir && \
		build/qcc_arm64_backend build/qcc_3d_arm64.ir build/qcc_3d_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_3d_arm64 build/qcc_3d_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_3d_arm64)" = "$(printf '123\n0\n102')" ]; then
		echo "ok    qcc 3D array ARM64: Horner combination over three dimensions correct"
	else
		echo "FAIL  qcc 3D array ARM64: indexing wrong"; fail=1
	fi
else
	echo "warn  qcc 3D array ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'int main(){ char* s = "AB"; putchar(s[0]); putchar(s[1]); putint(s[2]); }' > build/qcc_string_arm64.ir && \
		build/qcc_arm64_backend build/qcc_string_arm64.ir build/qcc_string_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_string_arm64 build/qcc_string_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_string_arm64)" = "AB0" ]; then
		echo "ok    qcc string literal ARM64: GARRAY/GINIT/ADDRG addressing correct"
	else
		echo "FAIL  qcc string literal ARM64: addressing wrong"; fail=1
	fi
else
	echo "warn  qcc string literal ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'char gmsg[6] = "hallo"; int main(){ char m[5] = "hallo"; putchar(m[0]); putchar(m[4]); putchar(gmsg[0]); putint(gmsg[5]); }' > build/qcc_stringinit_arm64.ir && \
		build/qcc_arm64_backend build/qcc_stringinit_arm64.ir build/qcc_stringinit_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_stringinit_arm64 build/qcc_stringinit_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_stringinit_arm64)" = "hoh0" ]; then
		echo "ok    qcc string array initializer ARM64: local (exact) + global (with terminator) correct"
	else
		echo "FAIL  qcc string array initializer ARM64: wrong"; fail=1
	fi
else
	echo "warn  qcc string array initializer ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'char *names[]={"one","two"}; int main(){ char *p; p=names[1]; putchar(p[0]); p=names[0]; putchar(p[0]); }' > build/qcc_ptrtab_arm64.ir && \
		build/qcc_arm64_backend build/qcc_ptrtab_arm64.ir build/qcc_ptrtab_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_ptrtab_arm64 build/qcc_ptrtab_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_ptrtab_arm64)" = "to" ]; then
		echo "ok    qcc pointer table ARM64: char *t[]={...} natively correct"
	else
		echo "FAIL  qcc pointer table ARM64: wrong"; fail=1
	fi
else
	echo "warn  qcc pointer table ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'char* mkstr(){ return "hallo"; } int main(){ putchar(mkstr()[0]); putchar(mkstr()[4]); putchar("world"[0]); putint("world"[4]); }' > build/qcc_directidx_arm64.ir && \
		build/qcc_arm64_backend build/qcc_directidx_arm64.ir build/qcc_directidx_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_directidx_arm64 build/qcc_directidx_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_directidx_arm64)" = "how100" ]; then
		echo "ok    qcc direct indexing ARM64: function return value + string literal without intermediate variable correct"
	else
		echo "FAIL  qcc direct indexing ARM64: indexing wrong"; fail=1
	fi
else
	echo "warn  qcc direct indexing ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'int main(){ int x=2; int r=0; switch(x){ case 1: r=11; break; case 2: case 3: r=23; break; default: r=99; } putint(r); }' > build/qcc_switch_arm64.ir && \
		build/qcc_arm64_backend build/qcc_switch_arm64.ir build/qcc_switch_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_switch_arm64 build/qcc_switch_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_switch_arm64)" = "23" ]; then
		echo "ok    qcc switch ARM64: stacked case labels + default correct"
	else
		echo "FAIL  qcc switch ARM64: switch/case wrong"; fail=1
	fi
else
	echo "warn  qcc switch ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'int bump(){ static int counter; counter = counter + 1; return counter; } int main(){ putint(bump()); putint(bump()); putint(bump()); }' > build/qcc_static_arm64.ir && \
		build/qcc_arm64_backend build/qcc_static_arm64.ir build/qcc_static_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_static_arm64 build/qcc_static_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_static_arm64)" = "$(printf '1\n2\n3')" ]; then
		echo "ok    qcc static ARM64: local static variable persists across calls"
	else
		echo "FAIL  qcc static ARM64: static persistence wrong"; fail=1
	fi
else
	echo "warn  qcc static ARM64: backend missing -- skipped"
fi

if [ -x build/qcc_arm64_backend ]; then
	if build/qcc_p 'int base(){ return 10; } int f(){ static int x = base() + 5; x += 1; return x; } int main(){ putint(f()); putint(f()); putint(f()); }' > build/qcc_staticrt_arm64.ir && \
		build/qcc_arm64_backend build/qcc_staticrt_arm64.ir build/qcc_staticrt_arm64.s && \
		clang -arch arm64 -nostartfiles -Wl,-e,_start -o build/qcc_staticrt_arm64 build/qcc_staticrt_arm64.s runtime/arm64_darwin/start.s 2>/dev/null && \
		[ "$(build/qcc_staticrt_arm64)" = "$(printf '16\n17\n18')" ]; then
		echo "ok    qcc static runtime initializer ARM64: runs-once guard correct"
	else
		echo "FAIL  qcc static runtime initializer ARM64: run-once guard wrong"; fail=1
	fi
else
	echo "warn  qcc static runtime initializer ARM64: backend missing -- skipped"
fi

# Self-hosting L2 full port (2026-07-26): writeWorkfile of src-qcc/ebnf.tc (the complete
# work-file output: EBNF-SOURCE/TS-SYMBOL-TABLE/NTS-SYMBOL-TABLE/PARSER-TABLE/TESTS/
# LEXER/CODEGEN/USER-CODE blocks). Two backend bugs found live and fixed first: (1) the
# labels of LABEL/JMP/JZ/JNZ ("tc_L<n>") and of emitCompare() ("tc_cmp_yes_<n>"/
# "tc_cmp_done_<n>") came from a per-file counter starting at 0 and collided in a
# multi-file link; (2) the same collision for the "-largedata" tables
# tc_functab/tc_gadata. Both are now made unique with a psect-name suffix. This is the
# FIRST test that compiles ebnf.tc AND codegen.tc as TWO SEPARATE files (concatenating
# them violates the declarations-before-functions rule, so ebnf.tc is compiled alone;
# its bare prototypes for codegen.tc functions are enough for the frontend).
# Verified: both files compile cleanly and the backend emits native assembly.
if [ -x build/qcc_backend ]; then
	wwtest_main='
int wwtestFn() {
	void* fp;

	aktTabIndex = 3;

	lexTab[0].mode = "TS";
	tcCopyBounded(lexTab[0].ident, "", 32);
	tcCopyBounded(lexTab[0].TS, "ident", 32);
	lexTab[0].trueAction = 1;
	lexTab[0].falseAction = -2;
	lexTab[0].callAddr = -1;

	lexTab[1].mode = "RNG";
	tcCopyBounded(lexTab[1].ident, "", 32);
	tcCopyBounded(lexTab[1].TS, "digit", 32);
	lexTab[1].rangeLo = 48;
	lexTab[1].rangeHi = 57;
	lexTab[1].trueAction = 2;
	lexTab[1].falseAction = -2;
	lexTab[1].callAddr = -1;

	lexTab[2].mode = "NTS";
	tcCopyBounded(lexTab[2].ident, "rule1", 32);
	tcCopyBounded(lexTab[2].TS, "rule1", 32);
	lexTab[2].trueAction = -1;
	lexTab[2].falseAction = -2;
	lexTab[2].callAddr = 0;

	tcCopyBounded(ruleSymbols[0].name, "rule1", 32);
	ruleSymbols[0].addr = 2;
	ruleSymbolCnt = 1;

	tcCopyBounded(testCases[0].input, "abc123", 255);
	testCases[0].expectOk = 1;
	tcCopyBounded(testCases[1].input, "xyz", 255);
	testCases[1].expectOk = 0;
	testCaseCnt = 2;

	appendQuelltext("rule1 = ident ;");

	fp = fopen("/tmp/qcc_workfile_test.txt", "w");
	writeWorkfile(fp);
	fclose(fp);

	putint(1);
}'
	if build/qcc_p "$(cat src-qcc/ebnf.tc)$wwtest_main" > build/qcc_wwtest_a.ir 2>build/qcc_wwtest_a.err && \
		build/qcc_p "$(cat src-qcc/codegen.tc)" > build/qcc_wwtest_b.ir 2>build/qcc_wwtest_b.err && \
		build/qcc_backend build/qcc_wwtest_a.ir build/qcc_wwtest_a.s68 -native -largedata -part && \
		build/qcc_backend build/qcc_wwtest_b.ir build/qcc_wwtest_b.s68 -native -largedata -part; then
		echo "ok    qcc self-hosting L2 full port: writeWorkfile (src-qcc/ebnf.tc) compiles cleanly and the backend emits native assembly (ebnf.tc and codegen.tc separately)"
	else
		echo "FAIL  qcc self-hosting L2 full port: src-qcc/ebnf.tc (writeWorkfile) does not compile cleanly (see build/qcc_wwtest_a.err/build/qcc_wwtest_b.err)"; fail=1
	fi
else
	echo "warn  qcc self-hosting L2 full port (writeWorkfile): backend missing -- skipped"
fi

# Self-hosting L2 full port (2026-07-26): rebuildFirstEdgesFromTable (case B: rebuild
# the left-recursion edges from a LOADED work file). It depends on extern strcmp/strlen
# (CALLEXT), so it is verified structurally (compiles, native assembly emitted). The
# pure algorithm was cross-checked once against a native C translation with test data
# (4 lexTab lines, 2 expected edges): both give firstEdgeCnt=2/ruleNameListCnt=2.
if [ -x build/qcc_backend ]; then
	rebuildtest_main='
int rebuildtestFn() {
	aktTabIndex = 4;

	lexTab[0].mode = "NTS";
	tcCopyBounded(lexTab[0].ident, "start", 32);
	tcCopyBounded(lexTab[0].TS, "middle", 32);
	lexTab[0].falseAction = 1;

	lexTab[1].mode = "TS";
	tcCopyBounded(lexTab[1].ident, "", 32);
	tcCopyBounded(lexTab[1].TS, "ident", 32);
	lexTab[1].falseAction = 2;

	lexTab[2].mode = "NTS";
	tcCopyBounded(lexTab[2].ident, "", 32);
	tcCopyBounded(lexTab[2].TS, "other", 32);
	lexTab[2].falseAction = -2;

	lexTab[3].mode = "TS";
	tcCopyBounded(lexTab[3].ident, "middle", 32);
	tcCopyBounded(lexTab[3].TS, "digit", 32);
	lexTab[3].falseAction = -2;

	rebuildFirstEdgesFromTable();

	putint(firstEdgeCnt);
	putint(ruleNameListCnt);
	putint(1);
}'
	if build/qcc_p "$(cat src-qcc/ebnf.tc)$rebuildtest_main" > build/qcc_rebuildtest_a.ir 2>build/qcc_rebuildtest_a.err && \
		build/qcc_p "$(cat src-qcc/codegen.tc)" > build/qcc_rebuildtest_b.ir 2>build/qcc_rebuildtest_b.err && \
		build/qcc_backend build/qcc_rebuildtest_a.ir build/qcc_rebuildtest_a.s68 -native -largedata -part && \
		build/qcc_backend build/qcc_rebuildtest_b.ir build/qcc_rebuildtest_b.s68 -native -largedata -part; then
		echo "ok    qcc self-hosting L2 full port: rebuildFirstEdgesFromTable (src-qcc/ebnf.tc) compiles cleanly and the backend emits native assembly (ebnf.tc and codegen.tc separately)"
	else
		echo "FAIL  qcc self-hosting L2 full port: src-qcc/ebnf.tc (rebuildFirstEdgesFromTable) does not compile cleanly (see build/qcc_rebuildtest_a.err/build/qcc_rebuildtest_b.err)"; fail=1
	fi
else
	echo "warn  qcc self-hosting L2 full port (rebuildFirstEdgesFromTable): backend missing -- skipped"
fi

# Self-hosting L2 full port (2026-07-26): loadWorkfileAsGrammar (case B: load the
# PARSER-TABLE/EBNF-SOURCE blocks directly from a work file). The original uses ONE
# sscanf(...) with NINE output parameters, which is not possible here (CALLEXT allows at
# most 8 stack arguments; int* output parameters are unproven) -- a hand parser
# (wfParseInt/wfParseToken with the global wfParsePos) instead. Two limits found:
# "lexTab[aktTabIndex].ident[0] = 0;" (arr[i].field[j] as assignment target) is rejected
# by the frontend (replaced by tcCopyBounded(..., "", 32)), and "?" as plain text in a
# message again triggered the "conditional-frame mismatch" problem. The complete round
# trip (write a table, forget it, load it back) was cross-checked once against a native
# C translation: all values come back exactly.
if [ -x build/qcc_backend ]; then
	lwtest_main='
int lwtestFn() {
	void* fp;
	int savedCnt;

	aktTabIndex = 3;

	lexTab[0].mode = "TS";
	tcCopyBounded(lexTab[0].ident, "", 32);
	tcCopyBounded(lexTab[0].TS, "ident", 32);
	lexTab[0].trueAction = 1;
	lexTab[0].falseAction = -2;
	lexTab[0].callAddr = -1;
	lexTab[0].rangeLo = 0;
	lexTab[0].rangeHi = 0;

	lexTab[1].mode = "RNG";
	tcCopyBounded(lexTab[1].ident, "", 32);
	tcCopyBounded(lexTab[1].TS, "digit", 32);
	lexTab[1].rangeLo = 48;
	lexTab[1].rangeHi = 57;
	lexTab[1].trueAction = 2;
	lexTab[1].falseAction = -2;
	lexTab[1].callAddr = -1;

	lexTab[2].mode = "NTS";
	tcCopyBounded(lexTab[2].ident, "rule1", 32);
	tcCopyBounded(lexTab[2].TS, "rule1", 32);
	lexTab[2].trueAction = -1;
	lexTab[2].falseAction = -2;
	lexTab[2].callAddr = 0;
	lexTab[2].rangeLo = 0;
	lexTab[2].rangeHi = 0;

	appendQuelltext("rule1 = ident | digit ;");

	fp = fopen("/tmp/qcc_roundtrip_test.txt", "w");
	writeWorkfile(fp);
	fclose(fp);

	savedCnt = aktTabIndex;

	aktTabIndex = 0;
	quelltextLen = 0;

	if (loadWorkfileAsGrammar("/tmp/qcc_roundtrip_test.txt") == 0) {
		putint(-1);
		return;
	}

	putint(aktTabIndex);
	putint(savedCnt);
	putint(strcmp(lexTab[0].mode, "TS"));
	putint(strcmp(lexTab[0].TS, "ident"));
	putint(lexTab[0].trueAction);
	putint(lexTab[0].falseAction);
	putint(strcmp(lexTab[1].mode, "RNG"));
	putint(strcmp(lexTab[1].TS, "digit"));
	putint((int) lexTab[1].rangeLo);
	putint((int) lexTab[1].rangeHi);
	putint(strcmp(lexTab[2].mode, "NTS"));
	putint(strcmp(lexTab[2].ident, "rule1"));
	putint(strcmp(lexTab[2].TS, "rule1"));
	putint(quelltextLen);
	putint(1);
}'
	if build/qcc_p "$(cat src-qcc/ebnf.tc)$lwtest_main" > build/qcc_lwtest_a.ir 2>build/qcc_lwtest_a.err && \
		build/qcc_p "$(cat src-qcc/codegen.tc)" > build/qcc_lwtest_b.ir 2>build/qcc_lwtest_b.err && \
		build/qcc_backend build/qcc_lwtest_a.ir build/qcc_lwtest_a.s68 -native -largedata -part && \
		build/qcc_backend build/qcc_lwtest_b.ir build/qcc_lwtest_b.s68 -native -largedata -part; then
		echo "ok    qcc self-hosting L2 full port: loadWorkfileAsGrammar (src-qcc/ebnf.tc) compiles cleanly and the backend emits native assembly (ebnf.tc and codegen.tc separately)"
	else
		echo "FAIL  qcc self-hosting L2 full port: src-qcc/ebnf.tc (loadWorkfileAsGrammar) does not compile cleanly (see build/qcc_lwtest_a.err/build/qcc_lwtest_b.err)"; fail=1
	fi
else
	echo "warn  qcc self-hosting L2 full port (loadWorkfileAsGrammar): backend missing -- skipped"
fi

# Self-hosting L2 full port (2026-07-26): runTests (run all TEST lines through execFrom)
# AND loadPreservedTests (preserve the TESTS/USER-CODE/LEXER/CODEGEN blocks of an old
# work file). Two more limits: the arr[i].field[j] assignment target again (for
# testCases[i].input[n], detour through a local buffer plus tcCopyBounded), and boolean
# expressions cannot be assigned directly to an int (complete if/else branches instead
# of "x = (a == b);"). A full round trip was cross-checked once against a native C
# translation of all four functions: aktTabIndex=1/testCaseCnt=3/mismatches=0.
if [ -x build/qcc_backend ]; then
	rtlp_main='
int rtlpFn() {
	void* fp;
	int mismatches;

	fp = fopen("/tmp/qcc_rtlp_test.txt", "w");
	fprintf(fp, "[PARSER-TABLE]\n");
	fprintf(fp, "0     -1    -2    -1    48    57    -                RNG  digit\n");
	fprintf(fp, "[END]\n\n");
	fprintf(fp, "[TESTS]\n");
	fprintf(fp, "TEST ");
	fputc(34, fp);
	fprintf(fp, "5");
	fputc(34, fp);
	fprintf(fp, " OK\n");
	fprintf(fp, "TEST ");
	fputc(34, fp);
	fprintf(fp, "ab");
	fputc(34, fp);
	fprintf(fp, " FAIL\n");
	fprintf(fp, "TEST ");
	fputc(34, fp);
	fprintf(fp, "x");
	fputc(34, fp);
	fprintf(fp, " FAIL\n");
	fclose(fp);

	if (loadWorkfileAsGrammar("/tmp/qcc_rtlp_test.txt") == 0) {
		putint(-1);
		return;
	}
	loadPreservedTests("/tmp/qcc_rtlp_test.txt");

	putint(aktTabIndex);
	putint(testCaseCnt);

	mismatches = runTests();
	putint(mismatches);
	putint(1);
}'
	if build/qcc_p "$(cat src-qcc/ebnf.tc)$rtlp_main" > build/qcc_rtlp_a.ir 2>build/qcc_rtlp_a.err && \
		build/qcc_p "$(cat src-qcc/codegen.tc)" > build/qcc_rtlp_b.ir 2>build/qcc_rtlp_b.err && \
		build/qcc_backend build/qcc_rtlp_a.ir build/qcc_rtlp_a.s68 -native -largedata -part && \
		build/qcc_backend build/qcc_rtlp_b.ir build/qcc_rtlp_b.s68 -native -largedata -part; then
		echo "ok    qcc self-hosting L2 full port: runTests + loadPreservedTests (src-qcc/ebnf.tc) compiles cleanly and the backend emits native assembly (ebnf.tc and codegen.tc separately)"
	else
		echo "FAIL  qcc self-hosting L2 full port: src-qcc/ebnf.tc (runTests/loadPreservedTests) does not compile cleanly (see build/qcc_rtlp_a.err/build/qcc_rtlp_b.err)"; fail=1
	fi
else
	echo "warn  qcc self-hosting L2 full port (runTests/loadPreservedTests): backend missing -- skipped"
fi

# Self-hosting L2 full port (2026-07-26): the recursive-descent parser group of
# src-qcc/ebnf.tc -- literal/ident/block/repeat/option/factor/term/expression/rule PLUS
# the helpers push/pop/restart/errorMsg/test/addIdentList/patchLocalTrue/
# patchLocalFalse. All nine core functions had bare prototypes in ebnf.tc from the start
# (mutual recursion). Not executable yet at that stage (depends on the lexer);
# verification: compiles and native assembly is emitted.
if [ -x build/qcc_backend ]; then
	if build/qcc_p "$(cat src-qcc/ebnf.tc)" > build/qcc_parser1.ir 2>build/qcc_parser1.err && \
		build/qcc_p "$(cat src-qcc/codegen.tc)" > build/qcc_parser1b.ir 2>build/qcc_parser1b.err && \
		build/qcc_backend build/qcc_parser1.ir build/qcc_parser1.s68 -native -largedata -part && \
		build/qcc_backend build/qcc_parser1b.ir build/qcc_parser1b.s68 -native -largedata -part; then
		echo "ok    qcc self-hosting L2 full port: recursive-descent parser group (src-qcc/ebnf.tc) compiles cleanly and the backend emits native assembly (ebnf.tc and codegen.tc separately)"
	else
		echo "FAIL  qcc self-hosting L2 full port: src-qcc/ebnf.tc (parser group) does not compile cleanly (see build/qcc_parser1.err/build/qcc_parser1b.err)"; fail=1
	fi
else
	echo "warn  qcc self-hosting L2 full port (parser group): backend missing -- skipped"
fi

# Self-hosting L2 full port (2026-07-26): the lexer of src-qcc/ebnf.tc --
# lexikalischeAnalyse/getNext/getAktChar/comment/getAktLine/put/semantischeAnylyse.
# New: initLexer() (the C++ original initializes the lexer configuration globals such
# as startLineCommentString through global initializers before main(); QCC GLOBAL
# declarations cannot do that for string pointers). Raw pointer dereferencing (*p read
# AND *p = value written) is needed here for the first time in the port and was
# verified first with a stand-alone test against QCCVM. A real tokenizer run ("rule1 =
# \"a\" ;" -> IDENT/EQUAL/LITERAL/END) was cross-checked once against a native C
# translation of all lexer functions: identical token sequence (138/129/139/143) and
# aktName="rule1".
if [ -x build/qcc_backend ]; then
	lextest_main='
int lextestFn() {
	void* fp;
	int tokens[16];
	int tokenCnt;

	fp = fopen("/tmp/qcc_lextest_in.ebnf", "w");
	fprintf(fp, "rule1 = ");
	fputc(34, fp);
	fprintf(fp, "a");
	fputc(34, fp);
	fprintf(fp, " ;\n");
	fclose(fp);

	initLexer();
	fpIn = fopen("/tmp/qcc_lextest_in.ebnf", "r");
	tokenCnt = 0;

	getAktChar();
	lexikalischeAnalyse();
	while (aktToken != 144 && tokenCnt < 16) {		/* TOKEN_EXIT */
		tokens[tokenCnt] = aktToken;
		tokenCnt = tokenCnt + 1;
		lexikalischeAnalyse();
	}
	fclose(fpIn);

	putint(tokenCnt);
	putint(tokens[0]);
	putint(tokens[1]);
	putint(tokens[2]);
	putint(tokens[3]);
	putint(strcmp(aktName, "rule1"));
	putint(1);
}'
	if build/qcc_p "$(cat src-qcc/ebnf.tc)$lextest_main" > build/qcc_lextest_a.ir 2>build/qcc_lextest_a.err && \
		build/qcc_backend build/qcc_lextest_a.ir build/qcc_lextest_a.s68 -native -largedata -part; then
		echo "ok    qcc self-hosting L2 full port: lexer (src-qcc/ebnf.tc) compiles cleanly and the backend emits native assembly"
	else
		echo "FAIL  qcc self-hosting L2 full port: src-qcc/ebnf.tc (lexer) does not compile cleanly (see build/qcc_lextest_a.err)"; fail=1
	fi
else
	echo "warn  qcc self-hosting L2 full port (lexer): backend missing -- skipped"
fi

# Self-hosting L2 full port (2026-07-26): ebnfMain/ebnfSyntax/exitProgram -- the LAST
# part of the parsec.cpp port. A QCC main() cannot receive argc/argv, so the complete
# original main() logic lives in ebnfMain(char* baseArg) and main() is a thin wrapper
# with a fixed base name ("qcc"). Omitted on purpose: the argc<2 usage message and the
# optional <teststring> run (runTests() covers that). ebnf.tc now has a REAL main(),
# so the older tests above (which appended a "void main(){...}" of their own) were
# adapted (test function renamed; backend call reduced from "-part -runtime" to
# "-part").
#
# THIS IS THE MILESTONE TEST: the complete QCC port of src/parsec.cpp compiles as a
# separate unit next to codegen.tc. (Real execution on the Q9 emulator is checked
# separately.)
if [ -x build/qcc_backend ]; then
	if build/qcc_p "$(cat src-qcc/ebnf.tc)" > build/qcc_final1.ir 2>build/qcc_final1.err && \
		build/qcc_p "$(cat src-qcc/codegen.tc)" > build/qcc_final1b.ir 2>build/qcc_final1b.err && \
		build/qcc_backend build/qcc_final1.ir build/qcc_final1.s68 -native -largedata -part -runtime && \
		build/qcc_backend build/qcc_final1b.ir build/qcc_final1b.s68 -native -largedata -part; then
		echo "ok    qcc self-hosting L2 full port: COMPLETE -- ebnf.tc (with real main()) and codegen.tc compile cleanly and the backend emits native assembly for both"
	else
		echo "FAIL  qcc self-hosting L2 full port: src-qcc/ebnf.tc (ebnfMain/main) does not compile cleanly (see build/qcc_final1.err/build/qcc_final1b.err)"; fail=1
	fi
else
	echo "warn  qcc self-hosting L2 full port (ebnfMain/main): backend missing -- skipped"
fi


# ---------------------------------------------------------------------------
# 17) QCC-DEFMODUL (2026-09-22): #DEFOS/#DEFMODUL
#
# Turns the cases verified manually while building the grammar rules and the
# MODHEADER/ENTRY emission into real regression tests -- case 1 (regression safety
# for ALL existing programs without #DEFMODUL) is critical: an earlier version
# emitted MODHEADER unconditionally and broke several self-hosting tests of this
# suite.
# ---------------------------------------------------------------------------
dmfail=0

if cc -std=c11 -Wall -Wextra -x c -o build/qcc_p_dm build/qcc/qcc_p.c 2>/dev/null; then
	# 17a) WITHOUT any #DEFOS/#DEFMODUL line: exactly the old behavior, no MODHEADER.
	out=$(build/qcc_p_dm 'int main(void){ return 0; }' 2>&1)
	if echo "$out" | grep -q '^MODHEADER'; then
		echo "FAIL  qcc-defmodul 17a: MODHEADER emitted without any directive (regression)"; dmfail=1
	elif ! echo "$out" | tail -1 | grep -q '^OK$'; then
		echo "FAIL  qcc-defmodul 17a: a normal program is no longer OK"; dmfail=1
	else
		echo "ok    qcc-defmodul 17a: without #DEFMODUL everything stays unchanged (no MODHEADER)"
	fi

	# 17b) #DEFOS alone registers itself, no IR effect needed, must pass.
	out=$(build/qcc_p_dm '#defos Q9
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | tail -1 | grep -q '^OK$'; then
		echo "FAIL  qcc-defmodul 17b: #defos alone fails"; dmfail=1
	else
		echo "ok    qcc-defmodul 17b: #defos alone is accepted"
	fi

	# 17c) a complete #DEFMODUL set: MODHEADER with all given values, ENTRY main.
	out=$(build/qcc_p_dm '#defmodul NAME cfide
#defmodul EDITION 3
#defmodul STACK 4096
#defmodul ATTR 0x8000
#defmodul TYPE PROG main
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | grep -q '^MODHEADER name=cfide type=PROG attr=0x8000 edition=3 stack=4096$'; then
		echo "FAIL  qcc-defmodul 17c: MODHEADER line not as expected"; dmfail=1
	elif ! echo "$out" | grep -q '^ENTRY main$'; then
		echo "FAIL  qcc-defmodul 17c: ENTRY line missing"; dmfail=1
	else
		echo "ok    qcc-defmodul 17c: a complete #DEFMODUL set produces a correct MODHEADER+ENTRY"
	fi

	# 17d) #DEFOS ALONE (no #DEFMODUL at all) already signals "this is to become a
	# module" and defaults completely to TYPE PROG, ENTRY main -- the cases that
	# distinguish #DEFOS from a plain #DEFMODUL subcommand.
	out=$(build/qcc_p_dm '#defos Q9
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | grep -q '^MODHEADER type=PROG attr=0x8000 edition=1 stack=4096$'; then
		echo "FAIL  qcc-defmodul 17d: #defos alone should have defaulted to TYPE PROG/main"; dmfail=1
	elif ! echo "$out" | grep -q '^ENTRY main$'; then
		echo "FAIL  qcc-defmodul 17d: #defos alone: ENTRY main missing"; dmfail=1
	else
		echo "ok    qcc-defmodul 17d: #defos alone correctly defaults to TYPE PROG, ENTRY main"
	fi

	# 17e) TYPE PROG WITHOUT entry name must give FAIL (no silent misreading of the
	# next token as entry name).
	out=$(build/qcc_p_dm '#defmodul TYPE PROG
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | tail -1 | grep -q '^FAIL$'; then
		echo "FAIL  qcc-defmodul 17e: TYPE PROG without entry should have given FAIL"; dmfail=1
	else
		echo "ok    qcc-defmodul 17e: TYPE PROG without entry name correctly gives FAIL"
	fi

	# 17f) complete end-to-end path up to the 68k backend: MODHEADER/ENTRY must no longer
	# trigger "opcode outside a function" there.
	if cc -std=c11 -Wall -Wextra -Werror -x c -o build/qcc_backend_dm "$QIR68K_SRC" 2>/dev/null; then
		build/qcc_p_dm '#defmodul NAME cfide
#defmodul TYPE PROG main
int main(void){ return 0; }' > build/qcc_dm.ir 2>/dev/null
		if build/qcc_backend_dm build/qcc_dm.ir build/qcc_dm.s68 -native >/dev/null 2>&1; then
			echo "ok    qcc-defmodul 17f: MODHEADER/ENTRY are processed by the 68k backend without a crash"
		else
			echo "FAIL  qcc-defmodul 17f: 68k backend fails on MODHEADER/ENTRY"; dmfail=1
		fi
	else
		echo "FAIL  qcc-defmodul 17f: qcc_backend_dm does not build"; dmfail=1
	fi
	# 17g) QCCVM: ignore MODHEADER/ENTRY and execute the function body normally (the
	# existing two-pass architecture skips both opcodes in the first collection loop).
	build/qcc_p_dm '#defmodul TYPE PROG main
int main(void){ putint(42); }' > build/qcc_dm_vm.ir 2>/dev/null
	if command -v python3 >/dev/null 2>&1; then
		vmout=$(python3 tools/qccvm.py build/qcc_dm_vm.ir 2>&1)
		if [ "$vmout" = "42" ]; then
			echo "ok    qcc-defmodul 17g: QCCVM ignores MODHEADER/ENTRY and executes main() correctly"
		else
			echo "FAIL  qcc-defmodul 17g: QCCVM output expected 42, was: $vmout"; dmfail=1
		fi
	else
		echo "warn  qcc-defmodul 17g: python3 missing, skipped"
	fi

	# 17h) ARM64 backend: clear rejection instead of a crash.
	if cc -std=c11 -Wall -Wextra -x c -o build/qcc_arm64_backend_dm "$QIRARM64_SRC" 2>/dev/null; then
		if build/qcc_arm64_backend_dm build/qcc_dm_vm.ir build/qcc_dm_vm_arm64.s >/dev/null 2>&1; then
			echo "FAIL  qcc-defmodul 17h: the ARM64 backend should have rejected MODHEADER"; dmfail=1
		else
			echo "ok    qcc-defmodul 17h: the ARM64 backend clearly rejects MODHEADER/ENTRY (no crash)"
		fi
	else
		echo "warn  qcc-defmodul 17h: qcc_arm64_backend_dm does not build, skipped"
	fi

	# 17i) unknown subcommand WITHOUT argument: a clear SEMERR instead of a bare FAIL.
	# Known limit: WITH an argument the generic FAIL stays, because the rest of the text
	# stays unconsumed and the action replay (which prints the diagnostic) runs only for
	# a COMPLETELY consumed file.
	out=$(build/qcc_p_dm '#defmodul FOO
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | tail -2 | grep -q '^SEMERR$'; then
		echo "FAIL  qcc-defmodul 17i: an unknown subcommand should have given SEMERR"; dmfail=1
	elif ! echo "$out" | grep -q "unknown subcommand 'FOO'"; then
		echo "FAIL  qcc-defmodul 17i: diagnostic text missing or wrong"; dmfail=1
	else
		echo "ok    qcc-defmodul 17i: an unknown subcommand (without argument) gives a clear SEMERR"
	fi

	# 17j) a documented but not yet implemented subcommand (ORG): a distinguishable
	# diagnostic of its own instead of "unknown subcommand".
	out=$(build/qcc_p_dm '#defmodul ORG 0xFFF80000
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | tail -2 | grep -q '^SEMERR$'; then
		echo "FAIL  qcc-defmodul 17j: #defmodul ORG should have given SEMERR"; dmfail=1
	elif ! echo "$out" | grep -q "not implemented yet"; then
		echo "FAIL  qcc-defmodul 17j: diagnostic text for ORG missing or wrong"; dmfail=1
	else
		echo "ok    qcc-defmodul 17j: #defmodul ORG gives its own 'not implemented yet' diagnostic"
	fi

	# 17k) a duplicate #DEFMODUL NAME: SEMERR instead of silently overwriting.
	out=$(build/qcc_p_dm '#defmodul NAME cfide
#defmodul NAME andere
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | tail -2 | grep -q '^SEMERR$'; then
		echo "FAIL  qcc-defmodul 17k: a duplicate NAME should have given SEMERR"; dmfail=1
	elif ! echo "$out" | grep -q "NAME: duplicate specification"; then
		echo "FAIL  qcc-defmodul 17k: diagnostic text for a duplicate NAME missing"; dmfail=1
	else
		echo "ok    qcc-defmodul 17k: a duplicate #DEFMODUL NAME gives a clear SEMERR"
	fi

	# 17l) duplicate #DEFMODUL TYPE specification: SEMERR, same pattern.
	out=$(build/qcc_p_dm '#defmodul TYPE PROG main
#defmodul TYPE SYSTEM
int main(void){ return 0; }' 2>&1)
	if ! echo "$out" | tail -2 | grep -q '^SEMERR$'; then
		echo "FAIL  qcc-defmodul 17l: a duplicate TYPE should have given SEMERR"; dmfail=1
	elif ! echo "$out" | grep -q "TYPE: duplicate specification"; then
		echo "FAIL  qcc-defmodul 17l: diagnostic text for a duplicate TYPE missing"; dmfail=1
	else
		echo "ok    qcc-defmodul 17l: a duplicate #DEFMODUL TYPE gives a clear SEMERR"
	fi

	# 17m) DRIVER without explicit ENTRY lines gets the seven standard dispatch slots,
	# including the TRAP slot.
	out=$(build/qcc_p_dm '#defmodul NAME cfide
#defmodul TYPE DRIVER rbf
int drv_init(void){ return 0; }' 2>&1)
	if ! echo "$out" | grep -q '^MODHEADER name=cfide type=DRIVER subtype=rbf attr=0x8000 edition=1 stack=0$'; then
		echo "FAIL  qcc-defmodul 17m: DRIVER MODHEADER missing or wrong"; dmfail=1
	elif ! echo "$out" | grep -q '^DISPATCHTAB drv_init drv_read drv_write drv_getstat drv_setstat drv_term drv_trap$'; then
		echo "FAIL  qcc-defmodul 17m: seven DRIVER dispatch slots missing"; dmfail=1
	else
		echo "ok    qcc-defmodul 17m: DRIVER defaults the seven dispatch slots"
	fi

	# 17n) MANAGER/TRAPHANDLER use explicit ENTRY lines. Every line consumes exactly slot
	# and target, which keeps the grammar line-robust.
	out=$(build/qcc_p_dm '#defmodul NAME fscs
#defmodul TYPE MANAGER fscs
#defmodul ENTRY open mgr_open
#defmodul ENTRY read mgr_read
int mgr_open(void){ return 0; }' 2>&1)
	if ! echo "$out" | grep -q '^MODHEADER name=fscs type=MANAGER subtype=fscs attr=0x8000 edition=1 stack=4096$'; then
		echo "FAIL  qcc-defmodul 17n: MANAGER MODHEADER missing or wrong"; dmfail=1
	elif ! echo "$out" | grep -q '^DISPATCHTAB open=mgr_open read=mgr_read$'; then
		echo "FAIL  qcc-defmodul 17n: explicit MANAGER ENTRYs missing"; dmfail=1
	else
		echo "ok    qcc-defmodul 17n: MANAGER ENTRYs are taken over into DISPATCHTAB"
	fi

	# 17o) the reserved TRAP slot may explicitly point to 0.
	out=$(build/qcc_p_dm '#defmodul TYPE DRIVER rbf
#defmodul ENTRY init drv_init
#defmodul ENTRY read drv_read
#defmodul ENTRY write drv_write
#defmodul ENTRY getstat drv_getstat
#defmodul ENTRY setstat drv_setstat
#defmodul ENTRY term drv_term
#defmodul ENTRY trap 0
int drv_init(void){ return 0; }' 2>&1)
	if ! echo "$out" | grep -q '^DISPATCHTAB init=drv_init read=drv_read write=drv_write getstat=drv_getstat setstat=drv_setstat term=drv_term trap=0$'; then
		echo "FAIL  qcc-defmodul 17o: explicit trap 0 slot missing"; dmfail=1
	else
		echo "ok    qcc-defmodul 17o: an explicit DRIVER trap 0 slot is accepted"
	fi

	# 17p) phase 4: DRIVER module down to the assembler -- psect with type Drivr/Objct,
	# jump table with seven slots as entry, no main required, no I/O anchor.
	if cc -std=c11 -x c -o build/qcc_backend_dm "$QIR68K_SRC" 2>/dev/null; then
		build/qcc_p_dm '#defmodul NAME qdrv
#defmodul TYPE DRIVER rbf
#defmodul ENTRY init d_init
#defmodul ENTRY read d_read
#defmodul ENTRY write d_write
#defmodul ENTRY getstat d_getstat
#defmodul ENTRY setstat d_setstat
#defmodul ENTRY term d_term
#defmodul ENTRY trap 0
int d_init(void){ return 0; }
int d_read(void){ return 0; }
int d_write(void){ return 0; }
int d_getstat(void){ return 0; }
int d_setstat(void){ return 0; }
int d_term(void){ return 0; }' > build/qcc_dm_drv.ir 2>/dev/null
		if ! build/qcc_backend_dm build/qcc_dm_drv.ir build/qcc_dm_drv.s68 -native >/dev/null 2>&1; then
			echo "FAIL  qcc-defmodul 17p: the 68k backend fails on the DRIVER module"; dmfail=1
		elif ! grep -q 'psect	qdrv,(14<<8)!1,\$8000,1,0,tc_dispatch' build/qcc_dm_drv.s68; then
			echo "FAIL  qcc-defmodul 17p: DRIVER psect line wrong"; dmfail=1
		elif [ "$(grep -c '^	dc\.w	' build/qcc_dm_drv.s68)" -ne 7 ] || grep -q '_os_write' build/qcc_dm_drv.s68; then
			echo "FAIL  qcc-defmodul 17p: jump table (7 slots) or I/O anchor wrong"; dmfail=1
		else
			echo "ok    qcc-defmodul 17p: DRIVER module with jump table, without main and without I/O anchor"
		fi
	else
		echo "FAIL  qcc-defmodul 17p: qcc_backend_dm does not build"; dmfail=1
	fi

	# 17q) phase 4: "modul driver" -- IR attribute 8, register ABI entry (a1,a2,d0,d2 as
	# parameters 1..4, carry/d1.w as return) and the jump table to the entry. The stub calls
	# the C function with the register convention: parameters 3 and 4 (d0, d2) on the stack,
	# parameter 2 (a2) in d1, parameter 1 (a1) in d0.
	if build/qcc_p_dm '#defmodul NAME qdrv2
#defmodul TYPE DRIVER rbf
#defmodul ENTRY init d_init
#defmodul ENTRY read d_read
#defmodul ENTRY write d_read
#defmodul ENTRY getstat d_init
#defmodul ENTRY setstat d_init
#defmodul ENTRY term d_init
#defmodul ENTRY trap 0
modul driver int d_init(void *dd, void *st){ return 0; }
modul driver int d_read(void *pd, void *st, int count, int lsn){ return count - lsn; }' > build/qcc_dm_drv2.ir 2>/dev/null \
	   && build/qcc_backend_dm build/qcc_dm_drv2.ir build/qcc_dm_drv2.s68 -native >/dev/null 2>&1; then
		if ! grep -q '^FUNC d_read 4 0 8$' build/qcc_dm_drv2.ir; then
			echo "FAIL  qcc-defmodul 17q: FUNC attribute 8 (driver) missing"; dmfail=1
		elif ! grep -q 'dc\.w	tc_drv_d_read' build/qcc_dm_drv2.s68; then
			echo "FAIL  qcc-defmodul 17q: jump table does not point to the driver entry"; dmfail=1
		elif [ "$(sed -n '/^tc_drv_d_read:/,/^tc_drv_d_read_err:/p' build/qcc_dm_drv2.s68 | grep -c 'move.l	\(d2,-(a7)\|d0,-(a7)\|a2,d1\|a1,d0\)$')" -ne 4 ]; then
			echo "FAIL  qcc-defmodul 17q: register parameters a1,a2,d0,d2 are not passed"; dmfail=1
		elif ! grep -q 'ori	#1,ccr' build/qcc_dm_drv2.s68; then
			echo "FAIL  qcc-defmodul 17q: carry return missing"; dmfail=1
		else
			echo "ok    qcc-defmodul 17q: modul driver with register ABI and carry return"
		fi
	else
		echo "FAIL  qcc-defmodul 17q: modul driver does not compile"; dmfail=1
	fi

	# 17r) driver static storage: "#defmodul STACK n" is reserved as vsect ds for DRIVER
	# (ql68 derives the module memory size from the data area, not from the psect stack
	# parameter).
	if build/qcc_p_dm '#defmodul NAME qdrv3
#defmodul STACK 576
#defmodul TYPE DRIVER rbf
#defmodul ENTRY init d_init
#defmodul ENTRY read d_init
#defmodul ENTRY write d_init
#defmodul ENTRY getstat d_init
#defmodul ENTRY setstat d_init
#defmodul ENTRY term d_init
#defmodul ENTRY trap 0
modul driver int d_init(void *dd, void *st){ return 0; }' > build/qcc_dm_drv3.ir 2>/dev/null \
	   && build/qcc_backend_dm build/qcc_dm_drv3.ir build/qcc_dm_drv3.s68 -native >/dev/null 2>&1; then
		if ! grep -q 'ds\.b	576' build/qcc_dm_drv3.s68 || ! grep -q '^	vsect$' build/qcc_dm_drv3.s68; then
			echo "FAIL  qcc-defmodul 17r: static storage (vsect ds.b 576) missing"; dmfail=1
		else
			echo "ok    qcc-defmodul 17r: driver static storage reserved as vsect"
		fi
	else
		echo "FAIL  qcc-defmodul 17r: driver with STACK does not compile"; dmfail=1
	fi

	# 17s) cast with volatile/const: "(volatile unsigned char *)addr" must parse and carry the pointer type.
	out=$(build/qcc_p_dm 'int rd(unsigned long a){ volatile unsigned char *p; p = (volatile unsigned char *)a; return *p; }
int rc(unsigned long a){ const unsigned char *q = (const volatile unsigned char *)a; return *q; }' 2>&1)
	if [ "$(echo "$out" | tail -1)" != "OK" ]; then
		echo "FAIL  qcc-defmodul 17s: cast with volatile/const is not accepted: $(echo "$out" | tail -2 | tr '\n' ' ')"; dmfail=1
	else
		echo "ok    qcc-defmodul 17s: cast with volatile/const qualifier"
	fi

	# 17t) MANAGER module down to the assembler: psect with type FlMgr (13<<8)!1, variable
	# jump table (4 slots here) as entry, no main required, no I/O anchor.
	if build/qcc_p_dm '#defmodul NAME qmgr
#defmodul TYPE MANAGER fscs
#defmodul ENTRY open m_open
#defmodul ENTRY read m_read
#defmodul ENTRY write m_write
#defmodul ENTRY close m_close
int m_open(void){ return 0; }
int m_read(void){ return 0; }
int m_write(void){ return 0; }
int m_close(void){ return 0; }' > build/qcc_dm_mgr.ir 2>/dev/null \
	   && build/qcc_backend_dm build/qcc_dm_mgr.ir build/qcc_dm_mgr.s68 -native >/dev/null 2>&1; then
		if ! grep -q 'psect	qmgr,(13<<8)!1,\$8000,1,0,tc_dispatch' build/qcc_dm_mgr.s68; then
			echo "FAIL  qcc-defmodul 17t: MANAGER psect line wrong"; dmfail=1
		elif [ "$(grep -c '^	dc\.w	' build/qcc_dm_mgr.s68)" -ne 4 ] || grep -q '_os_write' build/qcc_dm_mgr.s68; then
			echo "FAIL  qcc-defmodul 17t: jump table (4 slots) or I/O anchor wrong"; dmfail=1
		else
			echo "ok    qcc-defmodul 17t: MANAGER module with jump table (type 13), without main and without I/O anchor"
		fi
	else
		echo "FAIL  qcc-defmodul 17t: MANAGER module does not compile"; dmfail=1
	fi
else
	echo "FAIL  qcc-defmodul: build/qcc_p_dm does not build"; dmfail=1
fi

[ $dmfail -eq 0 ] || fail=1
# ---------------------------------------------------------------------------
# -peephole
#
# Checks both duties of an optimizer: it must REMOVE something and must NOT change the
# result. Byte equality on real hardware is the job of the 68030 run; the simulator
# runs here.
# ---------------------------------------------------------------------------
ppfail=0
ppprog='int add(int a, int b){ return a + b; } int main(){ int i; int s; int t[8]; s = 0; i = 0; while (i < 8) { t[i] = i * 3; i = i + 1; } i = 0; while (i < 8) { s = add(s, t[i]); i = i + 1; } putint(s); }'
if [ -x build/qcc_p ] && [ -x build/qcc_backend ] &&
   build/qcc_p "$ppprog" > build/qcc_pp.ir 2>/dev/null &&
   build/qcc_backend build/qcc_pp.ir build/qcc_pp_off.s68 -runtime >/dev/null 2>&1 &&
   build/qcc_backend build/qcc_pp.ir build/qcc_pp_on.s68 -runtime -peephole >/dev/null 2>&1; then
	ppoff=$(wc -l < build/qcc_pp_off.s68 | tr -d ' ')
	ppon=$(wc -l < build/qcc_pp_on.s68 | tr -d ' ')
	ppvoff=$(python3 tools/qcc68sim.py build/qcc_pp_off.s68 2>&1)
	ppvon=$(python3 tools/qcc68sim.py build/qcc_pp_on.s68 2>&1)
	[ "$ppvoff" = "84" ] || { echo "FAIL  peephole: comparison run without -peephole gives '$ppvoff' instead of 84"; ppfail=1; }
	[ "$ppvon" = "84" ]  || { echo "FAIL  peephole: run with -peephole gives '$ppvon' instead of 84"; ppfail=1; }
	[ "$ppon" -lt "$ppoff" ] || { echo "FAIL  peephole: no line saved ($ppoff -> $ppon)"; ppfail=1; }
	if [ $ppfail -eq 0 ]; then
		echo "ok    peephole: $ppoff -> $ppon lines, result unchanged (84)"
	else
		fail=1
	fi
else
	echo "FAIL  peephole: test program does not compile"; fail=1
fi

# ---------------------------------------------------------------------------
# Duplicate files in the repository
#
# Some files exist in more than one place; they must stay byte-identical. The
# backend copies of this suite were dropped (the suite compiles QIR68K_SRC/
# QIRARM64_SRC directly, see above). What could not be resolved the same way is
# listed here.
# ---------------------------------------------------------------------------
dupfail=0
dupcount=0
check_dup() {
	dupcount=$((dupcount + 1))
	if [ ! -f "$1" ] || [ ! -f "$2" ]; then
		echo "FAIL  duplicate files: $1 or $2 missing"; dupfail=1; return
	fi
	cmp -s "$1" "$2" || { echo "FAIL  duplicate files differ: $1 != $2"; dupfail=1; }
}
# the VM and the merge tool are used from three places
check_dup tools/qccvm.py      ../tools/qccvm.py
check_dup tools/qccvm.py      ../Q9-RUN/tools/qccvm.py
check_dup tools/qcc_merge.py  ../tools/qcc_merge.py
check_dup tools/qcc_merge.py  ../Q9-RUN/tools/qcc_merge.py
check_dup tools/qcc68sim.py   ../tools/qcc68sim.py
if [ -f tools/vasmm68k_mot ] && [ -f ../tools/vasmm68k_mot ]; then
	check_dup tools/vasmm68k_mot  ../tools/vasmm68k_mot
fi
if [ $dupfail -eq 0 ]; then
	echo "ok    duplicate files: all $dupcount pairs identical"
else
	fail=1
fi

# qir68k register convention (docs/ABI_68K.md, the only mode since step 8 of
# docs/PLAN_REGISTER_ABI.md): C programs on an emulated 68040. The script needs build/qcc_p (built above), vasm and the
# Musashi sources of Q9-Flux; without them it reports SKIP (exit 77), which is not a failure.
if [ -x build/qcc_p ]; then
	QCC_P="$PWD/build/qcc_p" VASM="$PWD/tools/vasmm68k_mot" sh ../Q9-BACKEND-68K/q9-qir68k/tests/test_regabi.sh
	rarc=$?
	[ $rarc -ne 0 ] && [ $rarc -ne 77 ] && fail=1
fi

[ $fail -eq 0 ] && echo "=== ALL TESTS OK ===" || echo "=== FAILURES IN THE SUITE ==="
exit $fail
