# qrarm64

Assemble ARM64 assembly source into a Q9 ROF64 relocatable object file.

## Usage

```text
qrarm64 <input.s> <output.r> [-mcpu=<cpu>] [--stats]
qrarm64 -?
```

## Options

| Option | Description |
| --- | --- |
| `-mcpu=<cpu>`, `--cpu=<cpu>` | Record target CPU profile in the ROF64 header (`cortex-a72`, `apple-silicon`, `apple-m1`..`apple-m6`) |
| `--stats` | Print line, instruction, section, symbol, and memory statistics to stderr |
| `-?`, `-h`, `--help` | Show usage summary |

## Description

`qrarm64` is the two-pass AArch64 assembler of the Q9 compiler toolchain. It encodes ARM64 assembly instructions, resolves local labels, collects symbols and relocations, and writes a ROF64 relocatable object file (`<output.r>`) for `qlarm64`.

## Examples

```text
qrarm64 main.s main.r
qrarm64 main.s main.r -mcpu=cortex-a72
qrarm64 util.s util.r --stats
```
