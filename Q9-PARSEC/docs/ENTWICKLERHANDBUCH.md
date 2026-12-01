# Developer Guide

## Data flow

```text
EBNF source
  → src/parsec.cpp (generator)
  → data/qcc_p.c (parser with user actions)
  → stack IR
  → tools/qccvm.py or a target backend
```

The stack IR is the central boundary. Frontend actions must not contain
68000/ARM64 details. CPU-specific registers, frames and address widths belong
exclusively in the backends.

## Type model

`TCType` consists of a base type and a pointer depth. This makes `int`,
`int *` and `int **` the same model family. Arrays stay objects with a fixed
byte size and decay to a pointer to the first element in expressions.

Addresses and values are separate: `ADDRL`/`ADDRG` form addresses, `LOADIND`
and `STOREIND` dereference them. Pointer operations carry their element type
(`c`, `i` or `p`) in the IR, so that every backend scales correctly.

## Backend contracts

- QCCVM uses abstract block/byte addresses and is the fastest semantic oracle.
- The 68000 backend produces 32-bit pointer code.
- The ARM64 backend produces 64-bit pointer code and links against
  `runtime/arm64_darwin`.
- `tc_putint` and `tc_exit` are runtime symbols; they do not belong in the IR.

## Rules for changes

For every new language feature the grammar, the semantic actions, the IR,
QCCVM, both backends and at least one regression test must be considered
together. The semantics are secured in the VM first, then the machine
backends are adapted. Overlapping operators need longest-match handling in
the generator.

**Trap: `type` must never match a BARE identifier without checking the order
in `statement`.** Since `typedef` there is an alternative `typedefRef = ident`
in `type` (every identifier is structurally a possible type name). A rule
matches purely structurally, without knowing whether the identifier really
is a registered typedef. (Since 2026-12-01 a `CHECK AFTER` line can reject a
structural match at parse time, see PARSEC_ARCHITECTURE.md section 5.7; it
is used only where C itself needs the meaning of a name, the cast.) As long as
`varDecl` stands BEFORE `returnStmt`/`breakStmt`/`continueStmt` in the
alternative list of `statement`, `return p;` for example is wrongly parsed as
the variable declaration `<identifier-as-type> p;` (both have the form
"identifier identifier ;"; no backtracking failure happens, because the
declaration really fits structurally). Fix (2026-07-23): `varDecl` stands
deliberately LAST in `statement`, after all alternatives with a fixed
keyword. Check this order again with every future extension that admits
`ident` as a new alternative starting a `type` or a statement.

**Trap: reusing an existing rule drags its ACTION along.** Every rule has
EXACTLY ONE action, globally, regardless of the context from which it is
reached. For `switch`/`case`, `caseValue` was first defined as
`ident | caseNeg | number` -- but `number` is already used for normal number
literals in expressions and has `ACTION AFTER number CALL tc_number` there
(it prints a `PUSH` of its own). Every number in a `case` label thus also
triggered this foreign action (a surplus `PUSH` in the IR). Fix: a rule of its
own `caseNumber = digit { digit }` without an action instead of reusing
`number`. Before reusing an existing rule in a NEW context, check whether
that rule (or one of its child rules) already carries an ACTION.

**Trap: the same "type must not match a bare identifier" danger also INSIDE a
new alternative next to `type`.** For `typedef struct { ... } Name;`
(anonymous struct inline, 2026-07-24) `typedefType = type pointerDecl |
anonStructType` was tried first. With the input `struct {` the own
`"struct" structTypeRef` alternative of `type` does fail cleanly (no `ident`
after `struct`) -- BUT the LAST alternative of `type`, `typedefRef = ident`,
then matches the word `struct` ITSELF as a supposed identifier (structurally
it consists only of letters)! `type` thus wrongly returns SUCCESSFULLY, and
the failure moves to `typedefTargetName` (where it fails at `{` instead of
the expected name) -- too late for backtracking to `anonStructType`, because
the sequence `type pointerDecl` has already run through "successfully" as a
whole. Fix: swapped the order of the alternatives --
`typedefType = anonStructType | type pointerDecl` (`data/qcc.ebnf`).
`anonStructType` fails cleanly and locally for a real `struct Tag` at
`anonStructOpen = "{"` (no `ident` fallback possible in this alternative);
the backtracking to `type pointerDecl` then works reliably. Rule: if a NEW
alternative is introduced NEXT TO `type` that starts with the same terminal
as one of the own alternatives of `type` (here: `"struct"`), preferably try
this new alternative FIRST if it is itself free of an `ident` fallback --
otherwise the `typedefRef` fallback of `type` can swallow the failure that
is actually needed.

## Diagnosis

After changes always run `./runtests.sh`. This document describes the
interfaces and working rules that remain valid.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
