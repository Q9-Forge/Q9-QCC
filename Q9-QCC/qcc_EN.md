# qcc

Compile C source files into Q9 executable modules, object files, assembly, or IR.

## Usage

```text
qcc [options] <input>...
qcc -?
```

## Options

| Option | Description |
| --- | --- |
| `--target <name>` | Select the target profile from `qcc.conf` |
| `--frontend <name>` | Select the frontend (default: `c`) |
| `--cpu <type>` | Pass the CPU profile to backend and assembler. 68k: `68000` (default), `68010`, `68020`, `68030`, `68040`, `68060`, `cpu32`; becomes `qir68k -cpu=<type>` and `qr68k -m<n>`, from the 68020 on calls to functions of other files are `bsr.l` (any program size) |
| `-mcpu=<type>` | Alias for `--cpu <type>` (e.g. `cortex-a72`, `apple-silicon`) |
| `-o <file>`, `-o=<file>` | Set the output path (default: `output.mod` next to the C file) |
| `-I<dir>` | Add a header search directory for the preprocessor |
| `-D<name>[=<val>]` | Predefine a preprocessor macro |
| `-U<name>` | Undefine a preprocessor macro |
| `-ansi`, `-std=c89`, `-std=c90` | Define `__STDC__` in the preprocessor |
| `-std=c99` | Define `__STDC__` and `__STDC_VERSION__=199901L` |
| `-E` | Stop after preprocessing (`.i`) |
| `--emit-ir` | Stop after generating Q9 stack IR (`.ir`) |
| `-S` | Stop after generating assembly (`.s`) |
| `-c` | Stop after assembling into an object file (`.r`) |
| `-g` | Emit source file and line information |
| `--no-optimizer` | Skip the assembly optimizer stage |
| `--stack <size>` | Set module stack size (default: `8K`, e.g. `64K`, `512K`) |
| `--largedata` | Enable the large data model for large modules |
| `--tmpdir <dir>` | Set directory for intermediate files |
| `--keep` | Keep intermediate files after compilation |
| `--dry-run` | Print the configured pipeline without running it |
| `--print-config` | Print the effective driver configuration |
| `--version` | Print the compiler driver version |
| `-?`, `-h`, `--help` | Show usage summary |

## Description

`qcc` is the compiler driver of the Q9 toolchain. It reads target settings from `qcc.conf` and orchestrates the full compilation pipeline: preprocessor (`qcpp`), C frontend (`qcir`), target backend, optional peephole optimizer, assembler, and linker.

Multiple C source files or precompiled object files can be passed on the command line. Stage-stop options (`-E`, `--emit-ir`, `-S`, `-c`) terminate the pipeline after the selected stage.

## Examples

```text
qcc hello.c -o hello
qcc --target Q9-ARM64 -mcpu=cortex-a72 --stack 64K -o app main.c util.c
qcc -c -I/dd/DEFS/Q9 util.c -o util.r
qcc --print-config
```
