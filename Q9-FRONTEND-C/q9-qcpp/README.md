# q9-qcpp – C preprocessor of the Q9 tool chain

[Deutsche Version](README_de.md)

Executable: **`qcpp`**

```
qcpp [options] <input.c> <output.i>
```

QCC itself has no preprocessor stage. `qcpp` provides it with the project's
own tools only, so that a Q9 image needs no external tool to build the
compiler chain. qcpp runs on the development hosts and natively on Q9/68k and
produces byte-identical output on both.

## Language scope

ISO C89 (ANSI X3.159-1989) section 3.8 plus the C99 preprocessor additions
(variadic macros, empty macro arguments, `_Pragma`, `__STDC_VERSION__`): `#define`
(object-like, function-like and variadic), `#undef`, `#include` (`"…"` and `<…>`), `#if` / `#ifdef` /
`#ifndef` / `#elif` / `#else` / `#endif`, `#line`, `#error`, `#pragma`, the
operators `#` and `##`, `defined`, `__FILE__` / `__LINE__` / `__DATE__` /
`__TIME__` / `__STDC__` / `__STDC_VERSION__`.

In addition:

- **`#asm` / `#endasm`** – inline assembler blocks. Macros are expanded inside
  the block, C comments are removed, `*` assembler comments stay. The markers
  are kept in the output so that later stages recognize assembler text;
  `-asm-strip` removes them.
- **Q9 directives** `#defos`, `#defmodul`, `#org` and `#section` (upper or
  lower case) are passed through in lower case to the frontend.
- **`//` line comments** – not part of C89, but used by SDK sources. The
  comment ends at the line end, does not swallow a directive on the next line,
  is no comment inside a string literal and is not part of a macro body.
- **`#pragma once`** is honored and not passed through. The path under which
  the file was loaded identifies it; the same header reached through two
  different paths is not detected.
- **`_Pragma("…")`** (C99 6.10.9), also as the result of a macro expansion: the
  string is destringized and emitted as a `#pragma` line of its own;
  `_Pragma("once")` acts like `#pragma once`.
- **Empty macro arguments** (C99 6.10.3) such as `F(1, , 3)` or `F()`; an empty
  operand of `##` is a placemarker, so `CAT(, y)` gives `y` and `CAT(,)` gives
  nothing.
- `#warning`, `#ident` / `#sccs` (ignored) and `# <number> "file"` line markers
  of other preprocessors, so that tools can be chained.
- **All three line-end forms**: LF (host), CR+LF (DOS/Windows) and CR (Q9,
  every text file there). They are normalized in the character reader; the
  rest of the lexer only knows LF.

## Predefined macros

`_Q9` ("compiled with the Q9 tools") and `_Q9OS` ("the target is Q9") are the
tool chain's own identifiers. `_OSK` and `_UCC` are predefined as compatibility
macros for existing target sources. `__STDC__` is set only with `-ansi`, `-std=c89`/`-std=c90` or `-std=c99`;
`-std=c99` also sets `__STDC_VERSION__` to `199901L`. System
headers switch between K&R and prototype declarations on it, and QCC needs the
prototype branch. `-nopredef` removes all four target macros.

## Options

| Option | Effect |
|---|---|
| `-D<name>[=<value>]` | predefine a macro |
| `-U<name>` | remove a macro |
| `-I<directory>` | search path for `#include` |
| `-ansi`, `-std=c89`, `-std=c90` | set `__STDC__` to 1 |
| `-std=c99` | set `__STDC__` to 1 and `__STDC_VERSION__` to `199901L` |
| `-nopredef` | do not predefine the target macros |
| `-lines` | emit `#line` markers |
| `-min` | do not fill skipped lines with line breaks |
| `-asm-strip` | omit the `#asm`/`#endasm` markers |
| `-v` | report the number of bytes read and written |
| `-fdate=<text>`, `-ftime=<text>` | values of `__DATE__` / `__TIME__` |

## Design decisions

- **Written in the QCC subset.** No unions, no `->`, no `float`, block comments
  only, array sizes as literals, fixed-capacity metadata tables, and dynamically
  allocated storage blocks for source text and interned strings. QCC therefore
  compiles qcpp itself. There is deliberately no second version in full C or C++.
- **Source and string storage grows on demand.** Source text and interned
  strings use separately allocated 8 KiB blocks. The virtual limits are 16 MiB
  for source text and 4 MiB for strings; only blocks that are used occupy heap
  memory. Interned strings stay inside one block, so pointers returned by the
  pool remain contiguous and stable.
- **Output into a file, diagnostics on standard output**, in the format
  `qcpp: <file>:<line>: <text>`, like the other QCC stages.
- **Abort at model limits instead of guessing.** A full table, an unknown
  directive or a `##` result that is not a single token ends with a
  diagnostic. Array sizes are written twice (literal in the declaration,
  variable for the range check, because QCC's `constSize` accepts only
  numbers); `selfCheck()` compares both through `sizeof` at start-up.
- **Line fidelity instead of compact output.** Skipped lines (directives,
  disabled `#if` branches) are replaced by the same number of line breaks, so
  the diagnostics of the next stage point to the source line. `-min` turns
  this off.
- **`__DATE__`/`__TIME__` are fixed** (`-fdate=`/`-ftime=` set them), because
  bootstrap results are compared byte by byte.

## Known limits

- **`#if` computes in 32 bits** – the target width: Q9/68k has a 32-bit
  `long`. `(1 << 31) > 0` is therefore false here, while a 64-bit host
  preprocessor says true. Unsignedness is carried as C89 3.8.1 requires
  (`0xFFFFFFFF > 0`, `0x80000000 / 2 == 0x40000000`); without an unsigned
  operand the arithmetic stays signed (`-7 / 2 == -3`, `-8 >> 1 == -4`).
- **C99 variadic macros** – `...`/`__VA_ARGS__`, argument stringification and
  token pasting are supported. GNU-style `, ##__VA_ARGS__` also removes the
  comma when the variadic argument is empty.
- **`-Dx=a+b` is taken as one token.** Numbers and names work; a composite
  value would need a second lexer pass over the command line.
- **The prescan of an argument ends at the argument boundary.** A macro call
  whose `(` would only follow beyond it is undefined in C89; qcpp aborts.
- **No trigraphs** (`??=` → `#`).
- **Deep nesting aborts with a diagnostic, not a crash.** With `F(F(F(…)))`
  the argument buffer fills first; for tiny arguments a depth limit applies.
- With `#include`, the output is line-faithful within one file; after an
  include the counting of the including text shifts. `-lines` gives the exact
  mapping.

## Testing

```
make test        # regression suite; input and expected output are written below each other
tools/bootstrap.sh   # qcpp + QCC translate the generated frontend qcc_p.c
```
