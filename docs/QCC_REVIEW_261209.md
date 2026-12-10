# QCC C89/C99 Review

*German version: [QCC_REVIEW_261209_de.md](QCC_REVIEW_261209_de.md)*

**Review date:** 2026-12-09

**Reviewer:** GitHub Copilot

**Repository:** Q9-Forge/Q9-QCC

**Review scope:** C implementation in `Q9-FRONTEND-C/q9-qcir/`, with the C
preprocessor in `Q9-FRONTEND-C/q9-qcpp/`, the documented language limits,
existing regression suites and selected implementation evidence.

> **Annotations (Q9-Forge, 2026-12-09).** The review text below is unchanged. Each claim was
> checked against `qcir` at Q9-QCC 4bdfc38. **Q9 note** marks a correction or an update;
> **Work package** names the task in the chapter "C conformance" of `WORKPLAN.md` in Q9SDK
> (`QCC-n`, `C89-n`, `C99-n`). Bug numbers refer to [KNOWN_BUGS.md](KNOWN_BUGS.md).

## 1. Summary

Q9-QCC has a substantial C89 core and an expanding C99 subset. The
implementation is not a complete ANSI C89 or ISO C99 compiler.

The C89 implementation is useful and includes functions, declarations,
structures, unions, pointers, arrays, expressions and control flow. C99 support
is implemented incrementally and already covers several important features,
including `_Bool`, `inline`, `restrict`, for-loop declarations, designated
initializers, compound literals, flexible array members, `long long`,
variadic macros and `va_copy`.

The largest remaining gaps are variable-length arrays, complex and imaginary
types, hexadecimal floating-point literals, wide and Unicode literals,
Universal Character Names, `_Generic`, complete library conformance and
several edge cases in nested declarations, member access and initializer
handling.

> **Q9 note:** `_Generic` is C11, not C99 (section 4.2 says so itself). Plain member chains such as
> `p->n->v` and `a.b.c` work; only indexed forms fail (bug 29).
>
> **Work package:** VLA `C99-1`, complex `C99-12`, hex floats `C99-8`, wide literals `C89-8`/`C99-11`, UCN
> `C99-9`, member access `C89-3`, initializers `C89-2`/`C99-2`, library `C89-10`/`C89-11`/`C99-7`.

No complete ISO-conformance test suite was used. This document reports the
language features demonstrated or evident in the repository and should not be
read as an ISO certification.

## 2. Review Method

The review used the following sources:

- `Q9-FRONTEND-C/q9-qcir/data/qcc.ebnf`
- `Q9-FRONTEND-C/q9-qcir/data/qcc.lextab`
- `Q9-FRONTEND-C/q9-qcir/data/qcc_p.c`
- `Q9-FRONTEND-C/q9-qcpp/src/qcpp.c`
- `docs/KNOWN_BUGS.md`
- `docs/IR_OPCODES.md`
- QCC, preprocessor and frontend regression suites

The following tests were executed:

| Test | Result |
|---|---|
| QCC driver smoke test | Passed |
| C preprocessor regression suite | 87 passed, 0 failed |
| C frontend smoke test | Passed |
| C frontend Makefile test target | Passed |
| 68k linker golden test | 60 passed, 0 failed |

The C frontend test emitted known parser warnings for generated `qcc_p.c`,
including an incompatible `realloc` declaration and pointer-plus-string
warnings.

> **Work package:** `QCC-7`.

## 3. ANSI C89/C90 Coverage

### 3.1 Implemented or substantially implemented features

#### Types and declarations

- `char`, `signed char`, `unsigned char`
- `short`, `signed short`, `unsigned short`
- `int`, `signed int`, `unsigned int`
- `long`, `signed long`, `unsigned long`
- `float`
- `double`
- `enum`
- `struct`
- `union`
- `void`
- Arrays and pointers
- Multiple declarators
- Typedef declarations
- `extern`
- `static`
- `register`
- `const`
- `volatile`
- Function prototypes and function definitions
- K&R-style function definitions
- Variadic function declarations and definitions
- Function-pointer declarations, variables, fields and typedefs

#### Expressions

- Arithmetic operators
- Bitwise operators
- Shift operators
- Relational and equality operators
- Logical operators
- Assignment and compound assignment operators
- Unary operators
- Address and dereference operators
- Array indexing
- Structure and union member access
- Function calls
- Indirect function calls
- Conditional expressions
- Parenthesized expressions
- Cast expressions
- `sizeof`
- Increment and decrement expressions
- Character and string literals
- Integer literals
- Floating-point literals
- Constant expressions

#### Statements

- Compound statements
- `if` and `else`
- `while`
- `do`
- `for`
- `switch`, `case` and `default`
- `break`
- `continue`
- `goto`
- Labels
- `return`
- Empty statements
- Expression statements

#### Preprocessor

- `#include`
- `#define`
- `#undef`
- `#if`
- `#ifdef`
- `#ifndef`
- `#elif`
- `#else`
- `#endif`
- `#error`
- `#line`
- `#pragma`
- `defined`
- `#` stringification
- `##` token pasting
- `__FILE__`
- `__LINE__`
- `__DATE__`
- `__TIME__`
- Macro parameter prescan and rescan

### 3.2 Missing or incomplete C89 features

- **Trigraphs are not implemented.** The preprocessor documentation explicitly
  lists this as a known limit.

> **Q9 note:** Confirmed: `??>` is a syntax error.
>
> **Work package:** `C89-9`.
- **Bit-fields are not implemented.** The grammar reads the field width and
  produces a diagnostic, but storage layout and masked field access are absent.

> **Q9 note:** **Wrong.** Bit-fields are implemented: `struct S { unsigned a:3; unsigned b:5; }` with
> `s.a = 5; s.b = 9;` produces `BFSTORE 0 3` / `BFSTORE 3 5` and `BFLOAD` in the IR, without a
> diagnostic.
>
> **Work package:** `C89-7` (verify layout, signed fields and initializers on all three back ends).
- **Nested chained member access is incomplete.** Forms such as
  `p->n->v` and `a.b->c` can be recognized, but are not fully generated.

> **Q9 note:** **Wrong.** `p->n->v`, `a.b->c` and `a.b.c` (also as an assignment target) produce correct
> IR. Only the indexed forms below fail.
- **Complex indexed-member combinations are incomplete.** The known-bug list
  records failures for forms such as:
  - `o->syms[i].name`
  - `strcmp(o->syms[i].name, n)`
  - `&objs[i].syms[k]`
  - `&a[i].m[k]`

> **Q9 note:** Confirmed (bug 29): `o->syms[i].name = x` reports "indexed member address must end after
> its subscript"; `&a[i].m[k]` ends with `FAIL`.
>
> **Work package:** `C89-3`.
- **Static-local name collisions are not handled.** A static local is translated
  into a global-style name. Two functions with the same static-local name can
  create a duplicate global.

> **Q9 note:** Confirmed (bug 8, message "duplicate global 'c'").
>
> **Work package:** `C89-2`.
- **A complete `void *` implementation is not present everywhere.**
  `malloc`, `calloc`, `realloc` and `free` have reported inconsistencies in
  which pointer-to-`char` is used instead of pointer-to-`void`.

> **Q9 note:** Confirmed (bug 26).
>
> **Work package:** `C89-4`.
- **Pointer-to-`long long` casts are incomplete on 68k and x86.** ARM64 LP64
  has a more complete implementation.

> **Q9 note:** `long long` is a C99 type, so this is not a C89 gap. Confirmed as bug 31.
>
> **Work package:** `QCC-4`.
- **Some array and member combinations are deliberately unsupported.**
  Examples include two-dimensional real accesses in some structured contexts
  and chained indexing after a structure member.

> **Q9 note:** **Outdated.** Since Q9-QCC #95 (bug 19) pointers to arrays and partial indexes work, and
> `s->m[i][j]` on a two-dimensional member array produces correct IR. What remains is bug 29
> (indexing inside a member chain).
>
> **Work package:** `C89-3`.
- **Static locals of structures are not fully implemented.**

> **Q9 note:** Confirmed (bug 6, reported with a message).
>
> **Work package:** `C89-2`.
- **The complete C89 library is not a conformance-tested implementation.**
  This review covers the language frontend and project library behavior, not
  an independently verified C89 library conformance suite.

> **Work package:** `C89-10`.
>
> **Q9 note:** **Missing from the review:**
> - `<float.h>` and `<setjmp.h>` do not exist, although C89 requires them (`setjmp`/`longjmp` are in
>   the 68k library): `C89-11`.
> - Wide literals `L'a'` and `L"..."` are C89, not C99, and end with a syntax error: `C89-8`.
> - Bytes outside ASCII in literals: `char *s = "ä";` ends with a silent `FAIL`: `C89-1`.
> - Structure tags: `typedef struct V V;` before the definition (bug 9) and the self-reference
>   `typedef struct N { struct N *next; } N;` (bug 23): `C89-5`.
> - `++`/`--` on an indexed element of other scalar types (bug 7), `sizeof(p[i++])` (bug 11): `C89-6`.

## 4. C99 Coverage

### 4.1 Implemented C99 features

- `_Bool`
- `inline`
- `restrict` in declarations and pointer declarations
- Declaration of variables at the start of `for` initialization
- Loop-local scope for declarations in `for`
- Mixed declarations and statements in blocks
- Array designated initializers
- Structure and union designated initializers
- Compound literals
- Address-of compound literals
- Flexible array members
- `long long`
- `unsigned long long`
- 64-bit integer arithmetic
- C99 variadic macros
- `...` and `__VA_ARGS__`
- `_Pragma`
- `__func__`
- `va_copy`
- Trailing commas in enum declarations
- Nameless enum declarations
- `enum` constant expressions
- Integer constant expressions in initializers and array sizes
- Address constants in pointer initializers
- Array and structure initializers
- `LL`, `ULL` and mixed integer suffixes
- Floating-point suffixes `f`, `F`, `l`, `L`
- Leading-dot floating-point literals
- `stdbool.h`
- `stdint.h`
- Parts of `stdarg.h`
- C99-style integer limits and constant macros

The frontend grammar contains C99 features in the rules for function
specifiers, for-loop declarations, initialization, compound literals and
integer suffixes.

### 4.2 Missing or incomplete C99 features

#### Variable-length arrays

Variable-length arrays are not implemented. Array bounds must be fixed or
derivable as compile-time sizes for the supported declaration paths.

There is no general support for:

- runtime array sizes in local declarations
- `[*]` parameters
- `sizeof(array)` with runtime array size
- `typedef` names involving a runtime array size

> **Q9 note:** Confirmed. `int a[n];` produces four follow-up messages ("array size: not a constant",
> "array size must be positive", ...) instead of one.
>
> **Work package:** `C99-1`.

#### Complex and imaginary types

- `_Complex` is not implemented.
- `_Imaginary` is not implemented.
- `<complex.h>` is not implemented.

> **Q9 note:** Confirmed (`double _Complex z;` is a syntax error).
>
> **Work package:** `C99-12`.

#### Wide and Unicode literals

- `L"..."` wide string literals are not fully implemented by the frontend.
- `L'...'` wide character literals are not fully implemented.
- C99 `u""` and `U""` literals are not implemented.
- Universal Character Names such as `\uXXXX` and `\UNNNNNNNN` are not
  implemented.
- `<wchar.h>` and `<wctype.h>` support is not complete.

> **Q9 note:** Corrections: `L"..."` and `L'...'` are already C89 (`C89-8`). `u""` and `U""` are C11, not
> C99 (deferred). `<wchar.h>` and `<wctype.h>` do not exist at all. UCNs confirmed: `"\u00e4"` is a
> syntax error.
>
> **Work package:** `C89-8`, `C99-9`, `C99-11`.

#### Hexadecimal floating-point literals

Hexadecimal floating-point literals such as `0x1p-2` are not implemented.

> **Q9 note:** Confirmed.
>
> **Work package:** `C99-8`.

#### `_Generic`

The C99 standard itself does not include `_Generic`; it was added in C11.
It is not implemented in QCC.

> **Q9 note:** Correct, but section 1 still counts `_Generic` among the C99 gaps.
>
> **Work package:** deferred (C11 row).

#### `_Alignas`, `_Alignof`, atomics and C11 features

The C11 features below are not implemented:

- `_Alignas`
- `_Alignof`
- `_Atomic`
- `_Noreturn`
- `_Static_assert`
- `thread_local`
- `_Generic`

> **Q9 note:** Confirmed (`_Static_assert(1, "x");` is a syntax error).
>
> **Work package:** deferred (C11 row).

#### `restrict`

`restrict` is syntactically recognized. The implementation reads the qualifier
and avoids setting the pointee-const state accidentally, but it does not
implement alias-analysis or optimization semantics equivalent to C99
`restrict`.

> **Q9 note:** Not a conformance gap: `restrict` only gives the compiler permission to optimize, and a
> conforming implementation may ignore it.
>
> **Work package:** `C99-10` (document as syntax only).

#### `inline`

`inline` is recognized for external declarations, static inline declarations
and ordering with `static`. Full C99 inline linkage rules, cross-TU external
inline definitions and complete symbol/one-definition behavior are not
documented or conformance-tested.

> **Work package:** `C99-5`.

#### Designated initializers

The implementation supports array and structure designators and trailing
commas.

Incomplete or unresolved cases include:

- deeper nested structure/array initializers
- combination of nested braces with repeated designators
- initializer expressions with all C99 constant-expression forms
- static-local expressions that contain backtracking-sensitive forms
- consistent handling of overlong or excessive initialization lists

The known-bug file documents an open static-local initializer case involving
constant expressions, for example `static int x = 5 + 3;`.

> **Q9 note:** Bug 12 is a C89 problem (static initializer), not a C99 one; confirmed as a silent `FAIL`.
> "Overlong initialization lists": the 256-value limit was removed in Q9-QCC #98.
>
> **Work package:** `C89-2` (bug 12), `C99-2` (nested designators).

#### Compound literals

Compound literals with simple values, array types, structure types and
run-time expression items are supported.

Incomplete cases include:

- deeply nested compound literals
- some cast operands and pointer combinations
- lifetime and scope edge cases
- address-of compound literals in every permitted expression context

> **Work package:** `C99-3`.

#### Flexible array members

Flexible array members are recognized and basic layout support exists.

Not implemented or not complete:

- flexible array members in unions
- flexible array members before a named member
- `sizeof` on a flexible array member
- all initialization and allocation edge cases for a flexible-array structure

> **Q9 note:** **Mostly wrong.** A flexible array member in a union is rejected ("not allowed in a union"),
> one before another member too ("must be the last field"), and `sizeof(struct F)` gives the size
> without the array. `sizeof` on the member itself is not valid C (incomplete type). Only the
> initialization cases remain.
>
> **Work package:** `C99-4`.

#### 64-bit values

`long long` and `unsigned long long` are supported, including 64-bit arithmetic
and target-specific calling conventions.

Remaining limitations include:

- long-long and wide-value support differs across 68k, x86 and ARM64
- ILP32 68k/x86 function parameters and results had historical reentrancy
  limitations that are documented as fixed for non-variadic functions
- pointer casts to 64-bit integer types are incomplete on 68k/x86
- signed and unsigned conversion edge cases still require target-specific
  verification

> **Work package:** `QCC-3`, `QCC-4`.

#### Library support

Partial C99 library support exists in the project headers and source.

Missing or incomplete areas include:

- complete `<inttypes.h>` conformance
- complete `<iso646.h>` support
- `<complex.h>`
- `<tgmath.h>`
- complete wide-character headers
- complete exact-width, minimum-width and fastest-width type coverage
- all C99 standard-library boundary behavior
- complete errno and target-specific error semantics
- independent conformance tests for all standard library functions

> **Q9 note:** `<iso646.h>`, `<complex.h>`, `<tgmath.h>`, `<wchar.h>` and `<wctype.h>` do not exist at all;
> `<inttypes.h>` has no `strtoimax`/`imaxabs`.
>
> **Work package:** `C99-7`, `C99-11`, `C99-12`, `C89-10`.

## 5. Preprocessor

The preprocessor implements substantial C89 and C99 preprocessor behavior,
including variadic macros, `_Pragma`, `##`, empty macro arguments,
placemarkers and fixed `__DATE__`/`__TIME__` reproducibility support.

Known limits include:

- no trigraphs
- `#if` arithmetic is target-32-bit-oriented
- `-Dx=a+b` does not perform a second lexer pass for the complete expression
- a macro prescan cannot consume a call parenthesis beyond the argument
  boundary
- deep macro and argument nesting stops at fixed limits
- line fidelity can shift in some include combinations
- wide literal prefixes such as `L"..."` are recognized only in limited
  special contexts

> **Work package:** trigraphs `C89-9`, `#if` in 64 bits `C99-6`, `-D`/prescan/line numbers `QCC-6`, nesting limits
> `QCC-5`, wide prefixes `C89-8`.

## 6. Known Internal Restrictions

The frontend intentionally contains target and implementation limits that do
not represent ordinary C semantics.

- fixed-size internal pools and arrays
- fixed maximum dimensions for arrays
- fixed maximum identifier and literal lengths in several parser structures
- generated rather than hand-written parser source
- generated parser source must be rebuilt after grammar changes
- parser backtracking can make unsupported constructs fail without a precise
  diagnostic
- 68k remains the most complete backend
- x86, ARM64 and RISC-V have unequal coverage
- native Q9 execution of QCC is not fully validated in the emulator

> **Q9 note:** **Partly outdated.** Since Q9-QCC #95, #97 and #98 the tools grow their tables on demand;
> fixed limits remain for 255 structures/signatures and some lengths. The whole chain was run
> on the 68030 emulator (Q9-QCC #60–#64, #93; `ql68.c` byte-identical with the host).
>
> **Work package:** `QCC-5`, `QCC-2` (diagnostics).

## 7. Priority List

The following items should be addressed first to move QCC toward an
independently verifiable C89/C99 implementation.

### High priority

1. Add a complete C89/C99 conformance and negative-test suite.
2. Improve diagnostics for silent parser failures.
3. Implement or clearly reject variable-length arrays.
4. Complete pointer/member/index combinations.
5. Replace remaining `char *` representations of `void *`.
6. Complete static-local initializer expressions.
7. Verify function-pointer, structure-return and 64-bit calling conventions
   consistently across all backends.

> **Work package:** 1 `QCC-1`, 2 `QCC-2`, 3 `C99-1`, 4 `C89-3`, 5 `C89-4`, 6 `C89-2`, 7 `QCC-3`. Added with high
> priority: `C89-1` (bytes outside ASCII in literals).

### Medium priority

1. Complete nested designated initializers.
2. Complete compound-literal lifetime and scope rules.
3. Complete flexible-array-member layout and rejection rules.
4. Improve `restrict` semantics or document it as syntactic-only.
5. Improve trigraph and wide-literal support.
6. Add more portable C library conformance tests.

> **Work package:** 1 `C99-2`, 2 `C99-3`, 3 `C99-4` (mostly done), 4 `C99-10`, 5 `C89-9`/`C89-8`, 6 `C89-10`.

### Lower priority

1. Add `_Complex` and `_Imaginary`.
2. Add hexadecimal floating-point literals.
3. Add Universal Character Names and wide literals.
4. Add `<complex.h>` and `<tgmath.h>`.
5. Consider C11 `_Generic`, `_Atomic`, `_Alignas`, `_Alignof` and
   `_Noreturn` only after C99 baseline conformance is complete.

> **Work package:** 1 `C99-12`, 2 `C99-8`, 3 `C99-9`/`C89-8`, 4 `C99-12`/`C99-11`, 5 deferred (C11 row).

## 8. Final Assessment

Q9-QCC has a production-relevant C89 core and a large, actively extended C99
subset. The implementation is credible for the 68k toolchain and for many
realistic Q9 systems and library sources.

It is not yet an ANSI C89- or ISO C99-complete compiler. Conformance should
continue to be measured against explicit feature tests and target execution,
not only by successful compilation of project sources.
