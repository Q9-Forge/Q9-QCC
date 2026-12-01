# Q9-Run

Q9-Run is an interpreter for Q9 stack IR. It reads a textual instruction file,
loads its functions and data, and executes the supported instructions on a
stack-based virtual machine.

Build and run the host version from this directory:

```sh
make
build/qrun path/to/program.ir
make test
```

The optional `--arch=FILE` argument loads architecture settings such as pointer
size. Example settings for 68k and ARM64 are in `arch/`.

The interpreter implements a subset of the IR instruction set; it is not a
complete replacement for every target runtime. In particular, the current
implementation handles unsigned comparisons as signed comparisons. The test
suite includes a regression check for oversized local arrays.

For the native compiler path, define `QRUN_NATIVE` and compile `src/qrun_all.c`
as a single translation unit. `tools/build_native.sh` builds the 68k module
`qrun` with the Q9-QCC chain only (qcpp, qcir, qir68k, qr68k, ql68k with qclib)
and checks its module header. Running it on the target still needs to be
verified.

`qrun_vm_run` keeps the array and pointer opcodes in `qrun_exec_memory`: in one
function the run loop exceeds the 32 KB branch range of the 68000.

## Files

| Path | Content |
|---|---|
| `src/qrun_main.c` | command line, `--arch=` file, start of the VM |
| `src/qrun_ir.c`, `qrun_ir.h` | IR reader (lines, tokens) and string pool |
| `src/qrun_vm.c`, `qrun_vm.h` | virtual machine: loading the program and executing it |
| `src/qrun_native.h` | declarations for the native build (`QRUN_NATIVE`) |
| `src/qrun_all.c` | all sources as one translation unit for the native build |
| `tools/qccvm.py` | IR interpreter in Python used by the compiler and optimizer tests |
| `tools/qcc_merge.py` | merges several IR files into one program, checking what a linker would check |
| `tools/build_native.sh` | builds the 68k module with the Q9-QCC chain |
| `tests/` | regression checks run by `make test` |
| `examples/` | C examples with their IR |
| `arch/` | architecture settings for `--arch=` |
| `docs/` | [architecture globals](docs/ARCH_GLOBALS.md) |

## IR semantics

The IR instructions are described in [../docs/IR_OPCODES.md](../docs/IR_OPCODES.md).
`tools/qccvm.py` is the interpreter the compiler and optimizer tests use; it defines how the IR
behaves. Q9-Run follows it: where the two differ, `qccvm.py` is right and Q9-Run is fixed.
