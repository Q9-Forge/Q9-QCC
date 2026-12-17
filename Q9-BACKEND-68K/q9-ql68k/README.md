# q9-ql68k – ROF linker for 68k modules

[Deutsch](README_de.md)

`ql68k` (source `src/ql68.c`, program name `ql68`) is the linker of the Q9
tool chain. It reads ROF object files and libraries and produces a loadable
68k module, or a raw binary image.

```
QCC / qcpp  ->  .a  ->  qr68  ->  .r (ROF)  ->  ql68  ->  68k module
```

The source is written in the C subset that QCC accepts, so the linker builds
and runs on the host as well as on the target system.

## Usage

```
ql68 [options] <root.r> [<more.r> ...] -O=<module>
```

The command line is compatible with the native linker. Input files are
linked in command-line order; a file may contain several ROFs.

| Option | Effect |
|---|---|
| `-O=<file>`, `-o=<file>` | Output module. |
| `-n=<name>` | Module name. Default: the output file name without directories (not the psect name). |
| `-l=<file>` | Library: a plain sequence of ROFs. Up to 16 libraries. |
| `-gu=<group>.<user>` | Module owner (`M$Owner`), default `1.0` (`$00010000`). |
| `-p=<hex>` | Access permissions in the module header, default `$0555`. |
| `-e=<n>` | Edition number; overrides the psect value. |
| `-r[=<hex>]` | Raw binary output at this base address (default 0). |
| `-z=<file>` | Read file names and options from a file, exactly one per line. |
| `-M=<n>[K]` | Stack increment. The number always counts in KiB: `-M=1` and `-M=1K` both add 1024. |
| `-b=<n>` | Align the code of each psect and each data block to `n` (2, 4, 8, 16). |
| `-x=<n>` | Align only the code start to `n` (2, 4, 8, 16). |
| `-a` | Jump table for calls that are too far for a 16-bit displacement. |
| `-g` | Write the Flux source line map `<module>.lines`. |
| `-s=<file>` | Write the link map (see below). |
| `-S` | Sticky module: adds `$4000` to the attribute word. |
| `-R=<n>` | Revision number (below 256), low byte of the attribute word. |
| `-t=os9_68k` | Target name; only this value is accepted, anything else aborts. |

Options that do not change the module are accepted and ignored so that
existing makefiles keep working: `-m[=]`, `-s` (without `=`), `-w`, `-j`, `-v`, `-c`,
`-i`, `-q`, `-f=`, `-mt<x>`. Single letters may be bundled (`-swam` is
`-s -w -a -m`); an `a` inside such a bundle enables the jump table.

In a `-z=` file each line is one argument: `od.r -M=8K` on one line is a
single file name. File names and options may be mixed in any order, and
nested `-z=` files are expanded. `-z` without `=` (standard input) is not
supported.

## Module layout

### Common header

| Offset | Field | Value |
|---|---|---|
| `$00` | `M$ID` | `$4afc` |
| `$02` | `M$SysRev` | `1` |
| `$04` | `M$Size` | total size including header and CRC |
| `$08` | `M$Owner` | `-gu=` |
| `$0c` | `M$Name` | offset of the name string |
| `$10` | `M$Accs` | `-p=` |
| `$12` | `M$TyLan` | from the root psect |
| `$14` | `M$AttRev` | from the root psect, `-S` / `-R=` applied |
| `$16` | `M$Edit` | from the root psect or `-e=` |
| `$18`..`$2d` | usage, symbol, ident, reserved, extension | 0 |
| `$2e` | `M$Parity` | see below |

For programs (`mod_exec`) the header continues with `M$Exec`, `M$Excpt`,
`M$Data`, `M$Stack`, `M$IData` and `M$IRefs` (`$30`..`$47`). Then follow
the name (NUL-terminated, padded to an even offset), the code of all psects,
the IData section, the jump table, the IRefs section, an optional pad byte
so the total size is even, and the 3-byte CRC.

`M$Excpt` is code base + `utrap`; if the psect has no trap entry (the ROF
records `-1`), the field stays 0.

### Layout depends on the language, not the type

| | Extension | Name | IData/IRefs |
|---|---|---|---|
| language 0 (descriptors, init modules) | none, ROF code is the extension at `$30` | after the code | no |
| language != 0, type != 1 (drivers, system modules) | `_mexec`/`_mexcpt`/`_mdata`, 12 bytes, code at `$3c` | after the code | no |
| type 1 (programs) | `mod_exec`, 24 bytes | before the code | yes |

Type 12 occurs with both language 0 and language 1, so a rule based on the
type alone would be wrong. These modules have no IData section, so
initialized data in them is rejected.

### Header parity and CRC

- Parity: one's complement of the XOR of all header words `$00`..`$2d`.
- CRC: 24 bits, polynomial `$800063`, initial value `$FFFFFF`, computed over
  the module without the last three bytes; the complement is stored. Over
  the complete module including the CRC the residue is `$800FE3`.

### Data area, IData and IRefs

The data area holds, in this order: the uninitialized (`ds`) data of all
psects, the initialized (`dc`) data of all psects, then remote data. Within
each group the psects follow the command-line order. `M$Data` is the sum of
all three.

IData section:

```
<offset into the data area: 4 bytes>  <byte count: 4 bytes>  <bytes>
```

The jump table (if any) sits at the end of the initialized data, also when
remote data is present.

The IRefs section contains two pointer lists: first the data longwords the
loader adjusts by the code base, then those adjusted by the data base. Each
list is a sequence of groups terminated by a group with count 0:

```
<msw: 2 bytes>  <count: 2 bytes>  <lsw: 2 bytes x count>
```

Entries are in reverse encounter order: each new entry is prepended. The
ROF delivers local references in descending offset order, so a single psect
looks sorted; with two psects the order becomes visible (`$18, $10`).

### Data bias

A program addresses its data via `a6`, which points `$8000` beyond the
start of the data area, so a 16-bit displacement covers offsets 0..65535.
The linker therefore biases every code-to-data reference (16 and 32 bit,
local and external) by `-$8000`: data offset `$000c` becomes displacement
`$800c`, and `$250` in a 32-bit field becomes `$ffff8250`. Pointers stored
in data are not biased. Drivers and descriptors get their static storage
directly and have no bias; raw output has no bias either.

### Limits

- Non-remote data (uninitialized + initialized, including the jump table)
  may be at most 65536 bytes; larger amounts abort, because `d16(a6)` cannot
  reach them. The limit also applies to `-r=` and is independent of `-M=`.
- Remote data (`vsect remote`) is exempt; it is placed after all other data.
- Capacities: 256 ROFs, 2048 library modules, 32768 symbols with 1 MiB of
  names, 16384 pointers per list, 1024 jump-table entries, 1024 arguments.
  Input and output use lazy 4 KiB blocks, with a 32 MiB virtual limit on
  both host and target. Only touched blocks consume heap memory. The block
  pointer tables are static; input and output payloads are not part of the
  module data area.

## ROF format facts

- Header of 56 bytes with 32-bit counts (edition 9.1; 9.0 with 16-bit
  counts is not supported); sync `$DEADFACE`.
- A ROF is: header, name, globals, code, initialized data, external
  references, local references, four trailing longwords, optional debug
  section (STABS line records from QCC).
- Global type words: 0 uninitialized data, 1 initialized data, 2 remote
  data, 4 code, 6 equ.
- Reference type word: bit 5 = located in code, bits 3..4 = size (1, 2 or 4
  bytes), bit 2 = target is code, bits 0..1 select the data section, bit 6 =
  subtract, bit 7 = relative to the reference site.
- Several references may hit the same field (`A-B+C(a1)` yields three). They
  are added one after another modulo the field width; only the final value
  matters, so no range check is made on intermediate values.
- Exactly one input psect has a non-zero type/language value. It is the
  root psect and supplies the module header; it need not be the first input.
- Linker-defined symbols: `bname`/`_bname`, `btext`/`_btext`,
  `etext`/`_etext`, `end`/`_enddata`. They are added after libraries and
  globals and override definitions with the same name. `end` is a data
  symbol (end of the whole data area including remote data) and receives the
  data bias.

## Libraries

A library is a plain sequence of ROFs, not an indexed archive. All
libraries are read into the input buffer and indexed; their `equ` symbols
are registered immediately. Modules are then included on demand: the open
references are processed in order (input ROFs first, then references within
each ROF), and for each one the first library module defining it is linked.
Example: for a library ordered `qprintf, printf_p, qiob, qsys`, a program
links `qiob, qsys, qprintf, printf_p`. Library order decides which module is
found, not the order in which the found modules are laid out.

## Jump table (`-a`)

A PC-relative 16-bit reference whose final value does not fit is an error
without `-a`. With `-a` it is redirected through a 6-byte table entry
`jmp $xxxxxxxx` (`$4ef9`) in the initialized data:

| Original | Becomes | Displacement |
|---|---|---|
| `bsr.w target` (`$6100`) | `jsr d16(a6)` (`$4eae`) | entry start, executes the `jmp` |
| `lea d16(pc),An` (`$41fa`) | `movea.l d16(a6),An` (`$206e`) | entry + 2, loads the address |

Both forms share one entry per symbol. The displacement includes the
`$8000` bias. The target address is registered in the code or data pointer
list, depending on the symbol type. ql68 creates only the entries actually
needed: a counting pass sizes the table, and because the table lies in data
and does not move code, a second pass writes the final module.

## Raw output (`-r=<base>`)

No header, name or CRC: code starts at the beginning of the file, followed
by IData and IRefs. The base is added only to code references in code; a
pointer to code stored in data stays relative and is adjusted by the startup
code through the pointer list. The data bias is omitted; the startup code
sets up the data pointer itself. If exactly one of the two pointer lists is
empty, four zero bytes follow.

## Link map (`-s=<file>`)

The map has the layout of the reference linker, so its readers work unchanged (Q9-Flux
`Q9_SYMBOL_DIR/<module>.map`, `kernel_68k/tools/q9rof_lines.py`, `kernel_68k/build.sh`): a title
line, then per psect `'<psect>' psect from file: <input>`, a line `C:<code> M:<ds data> D:<dc data>
RM:<remote> RD:<remote>` with its bases, and its globals three per line as `<name> COD|MEM|DAT
<offset> |` (COD module offset; MEM uninitialized, DAT initialized or remote data, offset in the
data area; equ symbols are left out). The root psect also lists the linker symbols this module
layout defines (`_btext`, `etext`, `bname`, `end` …). For the 68k kernel all 805 globals and every
psect base match the map of the reference linker; only `etext`, `bdata` and `end` of a system
module differ (the reference linker defines them there as well).

## Source line map (`-g`)

ROFs from QCC may carry STABS records (type 2: source name, type 1: code
offset and line/column). The linker writes `<module>.lines` (module name in
lower case) next to the output module, one line per record with the final
code offset, for use with `Q9_LINE_DIR`. The map is written whenever line
records are present; `-g` additionally creates an empty map when there are
none.

## Limitations

- Remote initialized data (`remoteidatsiz`) is rejected.
- Relative local references are rejected.
- Initialized data in drivers and descriptors, and descriptors with data
  pointers, are rejected.
- `-a` handles only `bsr.w` and `lea d16(pc),An`.
- `-z` without a file name (standard input) is not supported.
- Only `-t=os9_68k` is accepted.
- Indexed library archives are not supported; libraries must be plain ROF
  sequences.

## Build and test

```sh
make            # host build: build/ql68k (cc -std=c89)
make clean
make test       # golden-file regression tests
```

`q9makefile` describes the host and target builds of the Q9 build system.
The tests in `tests/` are assembler sources; they are assembled with `qr68`,
linked with `ql68`, and the resulting modules are compared byte by byte with
stored golden files.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
