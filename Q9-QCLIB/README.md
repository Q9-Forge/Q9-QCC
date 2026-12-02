# Q9-QCLIB – C libraries of the Q9 tool chain

German version: [README_de.md](README_de.md)

The C libraries for all target CPUs live here. Code that is the same on every CPU is written
once; each CPU keeps only what really differs.

| Directory | Content |
|---|---|
| `common/` | C code shared by all CPUs, with ordinary prototypes and without CPU switches |
| `68k/` | 68k library `qclib.l`: system call wrappers and fast string routines in assembler, start code `q9_start.r`, CPU-specific C, build and tests |
| `x86/` | x86 library: system service layer and CPU-specific C (not buildable yet, see its README) |
| `arm64/` | placeholder for the ARM64 library |

The public headers stay in `Q9-DEFS/include`.

## Status

- The 68k library moved here unchanged from `Q9-BACKEND-68K/q9-qclib`; its build, golden
  files and target tests are the same.
- `common/` is still empty. Functions move there group by group (first `qsort`/`bsearch` and
  `ctype`), each checked on 68k against the golden files and the host C library.
- On 68k, programs call the library through the register ABI (arguments in `d0`, `d1`, then
  on the stack). A C function of `common/` is therefore reached through a small assembler
  adapter; these adapters are to be generated from a list of names and argument counts.

## Build

```sh
make -C 68k          # build/qclib.l and build/q9_start.r
make -C 68k test     # golden files
```

With `qmake`, the top-level `q9makefile` walks `Q9-QCLIB` after the 68k back end.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
