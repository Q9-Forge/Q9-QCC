# qlarm64

Link ROF64 object files and libraries into a Q9-ARM64 executable module.

## Usage

```text
qlarm64 [options] <obj.r>...
qlarm64 -?
```

## Options

| Option | Description |
| --- | --- |
| `-o <out.mod>` | Output Q9-ARM64 module path (default: `a.mod`) |
| `-n <name>` | Module name stored in the Q9 header (default: derived from output path) |
| `-s <stack>` | Override module stack size in bytes (supports `K` and `M` suffixes) |
| `-e <entry>` | Override module entry point symbol |
| `-l <lib.l>` | Search a ROF64 library/archive for unresolved symbols |
| `--stats` | Print link, section, and memory statistics to stderr |
| `-?`, `-h`, `--help` | Show usage summary |

## Description

`qlarm64` is the ARM64 linker of the Q9 compiler toolchain. It reads one or more ROF64 object files (`<obj.r>`), pulls in required members from `-l` libraries, resolves external symbols and relocations, and emits a self-contained Q9-ARM64 module with valid header and CRC.

## Examples

```text
qlarm64 -o hello -s 8K q9_start.r hello.r -l qclib.l
qlarm64 -o app -n app -s 64K q9_start.r main.r util.r -l qclib.l --stats
```
