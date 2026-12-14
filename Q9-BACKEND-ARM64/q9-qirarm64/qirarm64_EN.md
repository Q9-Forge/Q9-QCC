# qirarm64

Compile Q9 stack intermediate representation (IR) into ARM64 assembly.

## Usage

```text
qirarm64 <input.ir> <output.s> [options]
qirarm64 -?
```

## Options

| Option | Description |
| --- | --- |
| `-part` | Compile a partial translation unit (no `main` function required) |
| `-target=darwin\|q9` | Select output ABI (`darwin` or `q9`, default: `darwin`) |
| `-mcpu=<cpu>`, `--cpu=<cpu>` | Select target CPU profile (`cortex-a72`, `apple-silicon`, `apple-m1`..`apple-m6`) |
| `--stats` | Print arena memory usage and IR statistics to stderr |
| `-?`, `-h`, `--help` | Show usage summary |

## Description

`qirarm64` is the ARM64 code generator of the Q9 compiler toolchain. It translates Q9 stack IR produced by `qcir` into AArch64 assembly source suitable for `qoarm64` and `qrarm64`.

When `-target=q9` is selected, `qirarm64` emits position-independent Q9-OS ARM64 ABI code with `x28`-relative private data addressing and module metadata directives. Without `-mcpu`, the default CPU profile is `cortex-a72` for `-target=q9` and `apple-silicon` for `-target=darwin`.

## Examples

```text
qirarm64 main.ir main.s -target=q9 -mcpu=cortex-a72
qirarm64 util.ir util.s -target=q9 -part
qirarm64 main.ir main.s -target=q9 --stats
```
