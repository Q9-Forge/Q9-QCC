# Q9-PARSEC architecture

Q9-PARSEC (`parsec`) reads an EBNF grammar plus a workfile (`.lextab`) and generates
parsers from it. This document describes how code generation works and which design
decisions the generated parsers rely on. The source code refers to the numbered sections
below.

Related documents: [BENUTZERHANDBUCH.md](BENUTZERHANDBUCH.md) (user manual),
[ENTWICKLERHANDBUCH.md](ENTWICKLERHANDBUCH.md) (developer manual) and
[../../docs/IR_OPCODES.md](../../docs/IR_OPCODES.md) (stack IR reference).

## 1. The parser table and its limits

`parsec` builds a jump table (PARSER TABLE) and runs it with a stack machine
(`execFrom()`); the `[TESTS]` blocks of a workfile are checked against it. The table has
an inherent limit: restore points for the input position exist only at rule call
boundaries, not per alternative inside a rule.

- A failure without consumed input (STAT_FALSE) and a committed failure (STAT_ERROR) are
  wired depending on the position.
- If a skippable group consumes input and a following factor fails, the table continues
  without resetting (`s = [ "-" ] "a" | "b" .` accepts "-b"). The generator warns about
  this case.
- The table is "PEG-committed": after the first consumed character of an alternative no
  other alternative is tried (`"a" "b" | "a" "c"` does not accept "ac").

The table therefore stays a work and debugging artifact and the reference for the
`[TESTS]` blocks. Code generation takes its own, more precise path (section 2).

## 2. Generated recursive-descent parsers

### 2.1 AST as a second data source

While parsing the grammar, `parsec` additionally builds an AST (node kinds SEQ, ALT, OPT
`[..]`, REP `{..}`, terminal literal, character range, rule reference; `(..)` is just its
content). The table generation is unchanged; the AST hooks into the existing parser
functions with a few calls (`astPush*`/`astGroup*`). Each rule becomes a function or
subroutine, each alternative a "save position, try, restore on failure" block.

### 2.2 Semantics of the generated code

Backtracking recursive descent with ordered choice:

- **Sequence**: factors in order; if one fails, the sequence fails.
- **Alternative `a | b`**: save the position, try `a`; on failure restore and try `b`.
  `"a" "b" | "a" "c"` accepts "ac", `[ "-" ] "a" | "b"` rejects "-b".
- **Option `[x]`**: save, try; on failure restore and continue.
- **Repetition `{x}`**: greedy; each iteration saves the position, the first failing
  iteration is reset and ends the loop. No backtracking into earlier iterations.
- **Rule**: a function; on failure it restores the input position of its call.
- Left-recursive grammars are rejected beforehand; a repetition body that can match the
  empty input is rejected before output (it would loop forever).

This is ordered choice with local backtracking (PEG-like), the usual behaviour of
hand-written recursive-descent parsers for Wirth-style grammars.

Code is generated only when a real `.ebnf` file was parsed without errors and the
grammar is not left-recursive.

## 3. Backends: 68k assembly and C twin

The same AST walker drives two backends:

1. **68k assembly** (`<base>.s68`), Motorola syntax, 68000 instruction set.
2. **C** (`<base>_p.c`), the semantic twin: same walker and structure, compiled and run
   on the host. `runtests.sh` runs the same `[TESTS]` blocks through the generated C
   parser and through `tools/s68sim.py`, a simulator for the emitted 68k subset.

### 3.1 Register convention of the 68k parser

- `a0` = input pointer (NUL-terminated input), advanced on success
- `d0.b` = 1 success / 0 failure; on failure `a0` is unchanged
- `d1` = scratch for character and range compares; restore points on the stack `-(a7)`
- one subroutine `p_<name>` per rule; entry `parse` calls the start rule
- a literal compares all its characters first (with offsets) and then consumes them in
  one step, so a literal never consumes partially

### 3.2 Code templates

Each AST node is generated with a failure label as parameter (`genNode(node,
failLabel)`); success falls through. Alternative, option and repetition save `a0` on the
stack and remove it again on every path:

```
; literal "ab":                     ; range "a"~"z":          ; rule reference:
    cmpi.b  #'a',(a0)                   move.b  (a0),d1           bsr     p_ref
    bne     Lfail                       cmpi.b  #'a',d1           tst.b   d0
    cmpi.b  #'b',1(a0)                  blo     Lfail             beq     Lfail
    bne     Lfail                       cmpi.b  #'z',d1
    addq.l  #2,a0                       bhi     Lfail
                                        addq.l  #1,a0

; alternative (a|b):                ; option [x]:             ; repetition {x}:
    move.l  a0,-(a7)                    move.l  a0,-(a7)      Lrep:
    <a, fail->L1>                       <x, fail->L1>             move.l  a0,-(a7)
    bra     Lok                         addq.l  #4,a7             <x, fail->L1>
L1: move.l  (a7),a0                     bra     L2                addq.l  #4,a7
    <b, fail->L2>                   L1: move.l  (a7)+,a0          bra     Lrep
    bra     Lok                     L2:                       L1: move.l  (a7)+,a0
L2: addq.l  #4,a7
    bra     Lfail
Lok:addq.l  #4,a7
```

### 3.3 Native psect output

A `[CODEGEN]` block with `M68K NATIVE` (optionally `M68K PSECT = name`) additionally
writes `<base>_native.a` with a `nam`/`psect`/`ends` frame and `*` comment lines, the
input format of the native 68k assembler (and of `qr68k`).

## 4. Lexer configuration

### 4.1 The `[LEXER]` block (scannerless)

Lexical rules cannot be told apart from small syntactic rules by their structure
(`ident = letter { letter | digit }` and `IdentList = ident { "," ident }` look alike).
The workfile therefore names them explicitly:

```
[LEXER]
WHITESPACE = " \t\r\n"
TOKEN ident
TOKEN integer
COMMENT LINE = "//"
COMMENT BLOCK = "(*" "*)"
[END]
```

There is no separate scanner pass. The generator adds three mechanisms to the parser,
identical in C and 68k:

1. `ws()` skips white space and comments. It is called before every literal, before every
   call of a lexical rule from a syntactic context, and once at the end.
2. The transitive closure of the `TOKEN` rules is lexical: inside these rules nothing is
   skipped, token characters must be adjacent.
3. Word-like literals (`"MODULE"`, `"IF"`) get a word-boundary check `idch()` in a
   syntactic context (`MODULEX` is not `MODULE` + `X`).

No keyword list is needed: keyword versus identifier is resolved by backtracking (an
`assignment` that takes `IF` as identifier fails at `:=`, the next alternative
`ifStatement` takes over). Longer operators must come before shorter ones in the grammar
(`"<="` before `"<"`).

`COMMENT BLOCK NESTED = ...` declares a nesting block comment (Oberon, Modula-2); the 68k
code then keeps the depth in `d2`. An unterminated comment runs to the end of the input.

### 4.2 Several comment markers

`lexParseConfig()` accepts up to `LEX_MARKERS_MAX` (4) `COMMENT LINE` and `COMMENT BLOCK`
lines at the same time (for example `#` and `//`, `/* */` and `(* *)`). `ws()` tries all
markers in order: in C as several branches of one loop, in 68k as a chain of checks; line
comments share one "to end of line" body, block comments each have their own loop
because each has its own end sequence. Test: `tests/multicomment` (`runtests.sh` 5c).

## 5. User code and actions

### 5.1 Format

The `[USER-CODE]` block of the workfile connects grammar rules with code:

```
ACTION AFTER <rule> CALL <name>
CHECK AFTER <rule> CALL <name>

ROUTINE C <name>
void <name>(const char* start, const char* end) { /* ... */ }
END

ROUTINE M68K <name>
<name>:		; a0 = end of the recognized text, must be preserved; d0/d1/d2 free
	rts
END
```

- `ACTION AFTER <rule> CALL <name>` calls `<name>` after `<rule>` succeeded, in both
  backends. If one of the two ROUTINEs is missing, only a warning is printed, so one
  backend can be developed first. An ACTION for an unknown rule is ignored with a warning.
- `CHECK AFTER <rule> CALL <name>` is a semantic check, see 5.7.
- ROUTINE bodies are copied verbatim into the generated file; no linker is needed.

### 5.2 Calling conventions

- C: `start`/`end` = begin and end of the recognized text.
- 68k: only `a0` = end is passed; the restore point is on `(a7)` but not loaded into a
  register.
- Actions have no value return channel; they communicate through global state in the
  ROUTINE bodies (for example a value stack).

### 5.3 Action log and rollback on backtracking

A backtracking parser can discard a rule that already succeeded. Therefore the C backend
does not call actions directly: each one is pushed to a log (`actionLogPush(fn, start,
end)`) and the log is replayed only after the whole input was accepted
(`actionLogReplay()`). A stack `svLog[]` parallel to the position stack `sv[]` saves and
restores the log length at every point where the position is saved or restored
(alternative, option, repetition, and the failure path of a rule via `entryLog`). A
discarded path thus leaves no actions behind, also through recursion.

Tests: `tests/actionrollback` (`stmt = tag "1" | tag "2".`, the action fires once for
"T2", `runtests.sh` 7d) and `tests/actionrollback2` (recursive, 7e).

The 68k backend still calls actions immediately (`bsr <name>`), so this rollback is
missing there. The QCC frontend uses only ROUTINE C, so it is not affected.

### 5.4 Action start after leading white space

For every non-lexical rule the C backend calls `ws()` before it records `entry` (the
`start` of an ACTION) when a `[LEXER]` block is active. Without this, white space before
the rule content would be part of `start`..`end` (a blank before `+` turned `2+3` into a
subtraction). `ws()` is idempotent, so the extra call does not change what is accepted.
Lexical rules are unchanged. Test: `tests/miniOberon` (`runtests.sh` 7f).

### 5.5 Role wrapper rules

The mechanism knows one action per rule name, not the calling context. A rule like
`ident` is used in many roles (declaration, assignment target, value reference, call
target). Each role gets a trivial wrapper rule that recognizes the same text, for example
`target = ident.`, `varRef = ident.`, `declName = ident.`, `funcName = ident.` Keyword
wrappers such as `whileKw = "while".` give a hook *before* a construct, because their
AFTER action fires right after the keyword. An ACTION BEFORE is therefore not needed.

### 5.6 Live evaluation versus code emission

Straight-line code can be evaluated while the log is replayed (tests `calcexpr`:
`2+3*4` = 14, `10-2-3` = 5; `miniOberon`: variables and assignments). Control flow cannot:
a rule is visited once while parsing but would have to run 0, 1 or n times. Actions for
control flow therefore emit code (jumps and labels) instead of computing values; this is
what the QCC frontend does (section 6).

### 5.7 Semantic checks (CHECK AFTER)

A rule matches purely structurally. Where the structure alone does not decide, as with
`(x) * y` in C (a cast if `x` names a type, a product if it names a variable), a check
can reject a structural match:

```
CHECK AFTER castType CALL tc_castcheck

ROUTINE C tc_castcheck
int tc_castcheck(const char* start, const char* end) { /* 1 = accept, 0 = reject */ }
END
```

Unlike an ACTION, the check runs at PARSE time, right after the rule matched and before
its own ACTION is logged. A return value of 0 lets the rule fail like any other failed
rule: position and action log are restored and the ordered choice tries the next
alternative. Rules for a check:

- It must not change semantic state. It can run for a match that backtracking discards
  later, and the actions have not run yet, so it cannot use what they collect (the QCC
  frontend scans the source text for typedef names itself, see `tc_castcheck`).
- C backend: `if (!<name>(entry, p)) goto <fail>;`. 68k backend: `bsr <name>`, then
  `tst.l d0` and `beq <fail>`, only if a ROUTINE M68K exists (as for actions).
- The table-driven test machine ([TESTS]) does not call checks.

### 5.8 Open points

- Value return channel for actions
- Action log and rollback in the 68k backend
- ACTION lines whose rule was renamed are dropped with a warning; they should be kept and
  marked as orphaned until they are renamed or removed

## 6. QCC frontend: actions emit stack IR

The QCC C frontend (`Q9-FRONTEND-C/q9-qcir`) is a grammar (`qcc.ebnf`) plus a workfile
(`qcc.lextab`) whose ROUTINE C bodies emit stack IR. `parsec` turns both into
`qcc_p.c`, the frontend `qcir`.

### 6.1 Why an IR

Section 5.6 shows that control flow needs emitted code. The frontend therefore writes a
text IR for a stack machine. It maps directly to 68k (`a7` plus `d0`..`d2`), and the host
interpreter `tools/qccvm.py` executes the same IR as a test oracle: every test program
must give the same output in `qccvm.py` and as generated target code. The opcode set and
the stack effect of each opcode are documented in [IR_OPCODES.md](../../docs/IR_OPCODES.md).

```
qcc.ebnf + [LEXER] + [USER-CODE]
        |  parsec generates the frontend parser qcc_p.c (qcir)
        v
qcir -- actions emit --> stack IR (text) --+--> tools/qccvm.py (interpreter, oracle)
                                           +--> qir68k / qirx86 / ... (backends)
```

### 6.2 Wrapper rules in the grammar

- Role wrappers (section 5.5): `target`, `varRef`, `declName`, `funcName`.
- Keyword wrappers: `whileKw`, `ifKw`, `elseKw`.
- Position wrappers: `funcHead` (before the body), `varInit`, `retVal`, `arg`,
  `thenPart`, `elsePart`, `whileBody`, `ifCond`, `whileCond`.

Ordered choice resolves `call` versus `varRef` and assignment versus call statement (the
longer alternative first). The lexer word-boundary check resolves keyword versus
identifier.

### 6.3 Emission patterns

The log is replayed once, in parse order, only after success (section 5.3), so every
discarded path takes its actions back. A global IR buffer, a label counter, a
control-frame stack and a call-frame stack live in the ROUTINE C bodies.

Straight-line code (post-order):
- `number` → `PUSH <value>`; `varRef` → `LOADL <slot>`; `negFactor` → `NEG`
- `addop`/`mulop` remember a pending operator; `term`/`addExpr` emit `ADD`/`SUB` or
  `MUL`/`DIV` if one is pending (none on the first iteration)
- `relop` pending, `expr` → `CMPxx`
- `target` remembers the slot; `assignStmt` → `STOREL <slot>`
- `declName` allocates a slot; `varInit` → `STOREL <slot>`
- `callStmt` → `DROP`; `returnStmt` → `PUSH 0` if there is no value, then `RET`

Functions and calls:
- `funcHead` → new scope, `FUNC <name> <nargs>`; `funcdef` → `RET` + `ENDFUNC`
- `funcName` pushes a call frame, `arg` counts, `call` → `CALL <name> <count>` and pops

Control flow (keyword wrapper = hook before the construct):
- `whileKw` → labels Ltop/Lend, `LABEL Ltop`; `whileCond` → `JZ Lend`;
  `whileStmt` → `JMP Ltop`, `LABEL Lend`
- `ifKw` → labels Lelse/Lend; `ifCond` → `JZ Lelse`; `thenPart` → `JMP Lend`,
  `LABEL Lelse`; `ifStmt` → `LABEL Lend`

When `call` is tried before `varRef` and fails, the log rollback also removes the call
frame pushed by `funcName`.

### 6.4 Slots and calls

Parameters occupy slots 0..nargs-1 of a function, local variables the following slots.
`CALL name n` takes n values from the operand stack (pushed left to right) as slots
0..n-1 of the new activation; `RET` returns the top value to the caller. The backends
derive the frame size from the highest slot of the function.
