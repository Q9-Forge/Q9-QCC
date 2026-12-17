# q9-qr68k – 68k assembler with ROF object output

[Deutsch](README_de.md)

`qr68k` is the assembler stage of the Q9 tool chain. It reads 68k assembly
source in the native assembler syntax of the target system and writes a
relocatable object file in the ROF format, which the linker turns into a
module. The preprocessor (`qcpp`) and the compiler (QCC) produce its input.

```sh
make -C Q9-BACKEND-68K/q9-qr68k
qr68k [options] input.a output.r
qr68k [options] -o=output.r input.a
```

The source is a single C file, `src/qr68.c`, written in the C subset that
QCC accepts, so `qr68k` can assemble its own compiled source on the target.

## Options

| Option | Meaning |
|---|---|
| `-o=<file>`, `-O=<file>` | Output file, instead of the second positional argument. Both spellings and any position relative to the input are accepted. There is no default output name. |
| `-u=<dir>` | Search directory for `use <file>`; may be given several times. |
| `-a<sym>[=<value>]`, `-a=<sym>[=<value>]` | Define a symbol before every pass; without a value it is 1. |
| `-b` | Choose branch sizes automatically (see below). `-qb` and `-bq` are the same. |
| `-m<n>` | Target CPU: 0 = 68000, 1 = 68010, 2 = 68020/CPU32, 3 = 68030, 4 = 68040, 6 = 68060. Changes the output: padding word, scaled index, long branches and `(expr,pc)` (see below). |
| `-fdate=Y,M,D,H,Mi,S` | Timestamp in the ROF header; `Y` is year-1900. The default is a fixed timestamp, so the output is reproducible. |
| `-v` | Report source paths, output sizes and the statistics of every pass. |
| `-q` | Accepted and ignored (only errors are reported anyway); appended text is ignored as well. |
| `-l`, `-g`, `-e`, `-s`, `-n`, `-x`, `-c`, `-f`, `-r`, `-d<n>` | Listing and diagnostic switches; accepted and ignored. |
| `-bt`, `-y`, `-j`, `-p...` | Not implemented; rejected because they would change the output. |
| `-h`, `-?` | Print the usage text. |

## Source syntax

- Label in column 1, indented mnemonic, operands, comment. `*` in column 1
  starts a comment line. Behind an instruction without operands the third
  field is already a comment.
- A label with `:` is global, but only inside the psect; labels before the
  psect line or after `ends` stay local. The label field ends at a colon even
  when the mnemonic follows without a separator (`lab:nop`).
- The mnemonic ends at white space or directly before `(`, `#`, `*` or `-`
  (`move.l(a0),d0`). `$` does not end it.
- Instruction and register names are case-insensitive; symbol and macro
  names are case-sensitive.
- Line endings LF, CR+LF and CR are all accepted.

### Expressions

`$hex`, `%binary`, `@octal`, decimal, `0x100`, character constants (`'a'`,
`'abcd'` are numbers), operators `+ - * / & ! | << >>`, unary `- + ^` (`^` is
NOT, not XOR), parentheses. `*` is the location of the current statement
(the same value for every operand of the line), `.` is the org counter.

A difference of two module-local symbols is absolute, also across sections.
Every other relocatable term becomes a reference of its own; several terms of
one expression produce several references at the same offset (a subtracted
one with `$40` in the type word). Multiplication, division, shifts and
bitwise operators on a relocatable term are rejected.

### Directives

| Directive | Notes |
|---|---|
| `psect name,ty_lan,att_rev,edition,stack,entry[,trap]` | Values go unchanged into the ROF header; without the seventh value `utrap` is -1. One psect per source. |
| `vsect` / `vsect remote` / `ends` / `endsect` | `dc` data and `ds` data each have their own address space starting at 0; `vsect remote` opens a third one for reserved remote data. |
| `dc.b/.w/.l`, `dcb` | Constants and strings in double quotes. Objects of word size or more are aligned to an even address. |
| `ds.b/.w/.l` | Reserve storage. |
| `equ`, `set` | `set` may be redefined. A `set` symbol is never global; a new `set` symbol with a colon is rejected. An `equ` with exactly one external name on the right side makes every use a reference to that name. |
| `org`, `do.b/.w/.l` | `org` sets a separate counter that `do` advances and `.` reads; the section location does not move. `do.w`/`do.l` align to an even value. |
| `align [n]` | Default 2. Code is padded with the no-op word, data with zero. |
| `use file`, `use "file"`, `use <file>` | Bare: relative to the working directory. Quoted: first the directory of the including file, then the working directory. Angled: the `-u=` directories. |
| `macro` / `endm` | Name in the label field. `\1`..`\9` arguments (textual, also inside quotes; surrounding quotes of an argument are removed), `\#` argument count (two digits), `\Ln` length of argument n (two digits), `\@` serial number (five digits). Arguments are split at every comma outside quotes; parentheses do not group. |
| `rept n` / `endr` | All repetitions are expanded at once. |
| `ifeq`, `ifne`, `ifgt`, `ifge`, `iflt`, `ifle`, `ifdef`, `ifndef`, `else`, `endc` | Nested; a skipped block is not examined. An extra `endc` is ignored. |
| `fail`, `end` | |
| `nam`, `ttl`, `page`, `pag`, `opt`, `spc` | Descriptive only. |
| `os9 <code>` | System call: `trap #0` followed by the call code word; the code may be an external name. |

### Instructions

The complete integer instruction set of the 68000, 68010, 68020, 68030,
68040 and 68060 including `movec`/`moves`, bit fields, `cas`, `chk2`/`cmp2`,
`pack`/`unpk`, `callm`/`rtm`, `trapcc`, `move16`, cache instructions
(`cinv`/`cpush`) and the PMMU instructions `pmove`, `pflush`, `ptest`,
`psave`, `prestore` and `lpstop`. The floating-point subset of the
68881/68882 that a C compiler needs: `fmove` in all seven formats, `fmovem.x`
with `-(an)` and `(an)+`, `fadd`, `fsub`, `fmul`, `fdiv`, `fcmp`, `fneg`,
`fabs`, `fint`, `fintrz`, `fsqrt`, `ftst`, twelve `FBcc` conditions and
`fmovecr`.

Implicit forms, as the native syntax defines them:

- `add`/`sub` with an immediate value 1..8 become ADDQ/SUBQ, also when the
  value is defined only later; explicit `addi`/`subi` are shortened too.
- An address register as destination selects the A-form (`adda`, `cmpa`,
  `movea`); `and`/`or`/`eor`/`cmp` with an immediate select the I-form.
- `move.l #7,d0` stays MOVE (no MOVEQ); `lea 0(a5),a0` stays the
  displacement form; a bare address expression is always absolute long
  unless the operand ends in `.w`.
- `move` without a size is a word, `movea` without a size a long word.

### Branch sizes

Without `-b` a branch without size letter is always the word form. With
`-b` the size letter is ignored and the shortest fitting form is chosen; a
target outside the module stays the word form.

A `bsr` to a local target beyond the word range becomes a position-independent
26-byte call sequence on the 68000/68010 (no register changed). From `-m2` on
every branch to a local target beyond the word range becomes the long form
instead (`bra.l`, `bsr.l`, `Bcc.l`, opcode `$60FF | cond << 8` and a 32-bit
distance); the long forms can also be written explicitly, also to an external
name (reference type `$00B8`, resolved by `ql68k`). Below `-m2` they are
rejected.

### `-m<n>`

Without `-m` and with `-m0`/`-m1`, code is padded with NOP (`$4E71`); from
`-m2` on with TRAPF (`$51FC`). With `-m0`/`-m1` the code size is not padded to
a multiple of four at all. The scaled index (`d0.l*4`) is accepted only from
`-m2` on.

From `-m2` on, the operand `(expr,pc)` is PC-relative with a 32-bit distance:
mode 7/3 with the full extension word `$0170` (index suppressed, base
displacement long) and the distance behind it, measured from the extension
word. It reaches any distance and works with every instruction that takes a
PC-relative source (`lea`, `pea`, `jsr`, `jmp`, `move`, ...), also with an
external name. `expr(pc)` keeps the 16-bit form. Both forms are byte-identical
with the reference assembler (`tests/longbr.a`).

## Passes

Instruction lengths depend on symbol values (ADDQ, branch sizes), so `qr68k`
repeats sizing passes until nothing has moved in two consecutive passes (at
most 12), then runs one output pass. `set` symbols follow single-pass
semantics: the output pass sees their values as they stood at the end of the
first pass.

## ROF object format

All values are big-endian.

| Offset | Field | Size | Content |
|---:|---|---:|---|
| 0 | sync | 4 | `$DEADFACE` |
| 4 | ty_lan | 2 | psect parameter 2 |
| 6 | att_rev | 2 | psect parameter 3 |
| 8 | valid | 2 | 0 |
| 10 | series | 2 | assembler id 249 |
| 12 | rdate | 6 | year-1900, month, day, hour, minute, second |
| 18 | edition | 2 | psect parameter 4 |
| 20 | statstorage | 4 | reserved data size |
| 24 | idatsz | 4 | initialized data size |
| 28 | codsz | 4 | code size |
| 32 | stksz | 4 | psect parameter 5 |
| 36 | code_begin | 4 | psect parameter 6 |
| 40 | utrap | 4 | psect parameter 7, otherwise -1 |
| 44 | remotestatsiz | 4 | reserved remote data size |
| 48 | remoteidatsiz | 4 | always 0 |
| 52 | debugsiz | 4 | size of the debug section |

The header is followed by the psect name (NUL-terminated), the globals
(count, then name, type word, value), the code, the initialized data, the
external names (count, then name, reference count, references), the local
references (count, then type word and offset) and the common block section.
All counts are 32-bit.

- Code is padded to a multiple of four: a zero byte for an odd length, then
  no-op words. Both data sizes are padded to a multiple of four with zeros.
- Globals and external names are sorted by the byte values of their names.
  References under one external name have increasing offsets; local
  references come in two groups (in code, then in initialized data), each
  with decreasing offsets.
- Global type words: code `$0004`, initialized data `$0001`, reserved data
  `$0000`, reserved remote data `$0002`, global `equ` value `$0006`.
- Reference type words: `$20` = located in code, `$18`/`$10`/`$08` = long
  word/word/byte, low bits = target section (code 4, initialized data 1,
  reserved data and external names 0), `$40` = subtracted, `$80` =
  PC-relative.
- A PC-relative reference to a local code location needs no reference; a
  PC-relative reference to an external name stores the constant part of the
  expression in the displacement word.
- With QCC input, `@Q9SRC` markers in comments produce a debug section that
  maps code offsets to C source lines.

## Limitations

- No listing; `-z=<file>` (argument file) is not supported.
- Macro expansion has a 32 MiB virtual limit; expansion blocks are allocated
  only as needed. Source files are read through a 4 KiB buffer on each pass.
- Code and initialized data use 4 KiB blocks, with limits of 16 MiB and
  8 MiB respectively.
- No memory-indirect 68020 addressing modes and no `(d,An,Xn)` parenthesized
  form; use `d(An,Xn)`. Of the parenthesized forms only `(expr,pc)` exists
  (from `-m2` on).
- Remote initialized data (`remoteidatsiz`) is not supported.
- Floating-point immediates, the long `FBcc` form and `FBcc` to external
  names are not supported.
- Deliberately rejected, because the native encoding would be wrong or
  unstable: `bra.l`/`bsr.l`/`Bcc.l` below `-m2`, a `-b` branch to the immediately following statement,
  an unknown name in a condition, `ptest` with an addressing mode that needs
  extension words, and the switches `-bt`, `-y`, `-j`, `-p`.
- Unsupported input always stops with a diagnostic instead of producing a
  guess.

## Build and tests

`make` builds `build/qr68k` with the host C compiler (`-std=c89`). The
source declares the few libc functions it uses itself instead of including
headers, hence `-Wno-builtin-requires-header`. `q9makefile` holds the build
configurations of the Q9 build system, including the self-hosted build with
QCC for the 68k target.

The tests are golden-file regression tests: `make test` assembles the
sources in `tests/` and compares the resulting object files byte for byte
with the stored reference files.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
