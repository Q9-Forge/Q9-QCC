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
