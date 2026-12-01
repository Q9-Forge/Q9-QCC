# Architecture globals in the IR — proposal for `__ptrsize`

German version: [ARCH_GLOBALS_de.md](ARCH_GLOBALS_de.md)

**Status (2026-12-01):** implemented in Q9-Run: `--arch=FILE` sets `__ptrsize` before the start
(`src/qrun_main.c`, examples in `arch/`). Not yet implemented in the QCC frontend, in `qccvm.py`
and when several files are merged (`tools/qcc_merge.py`). This came out of a discussion of the
open `sizeof(pointer)` problem in QCC.

This document describes the planned solution so that it can be looked up here when phase 5
(pointers and arrays) is reached, instead of being reinvented.

## The problem

`qcc_p` (the frontend) does not know the target architecture: the same IR file runs through the
68k or the ARM64 backend (or through Q9-Run/QCCVM). A pointer, however, is 4 bytes on 68k and
8 bytes on ARM64. The frontend therefore cannot write `sizeof(char*)` into the IR as a fixed
number without breaking the property "one IR for every target". For this reason QCC currently
rejects `sizeof()` on pointer types with its own message ("sizeof of pointer types not supported
in this version").

## The solution: architecture-defined global symbols

No new opcode — the existing multi-file mechanism is reused (`GLOBALDECL`/`LOADG`, see
`docs/IR_OPCODES.md`).

**Declaration** (emitted by the frontend once per translation unit that uses `sizeof(pointer)`):
```
GLOBALDECL __ptrsize i
```

**Use** (in place of `sizeof(T*)`):
```
LOADG __ptrsize
```

This is exactly the IR form of an `extern int x;` from another file — except that the "other
file" is not a QCC source here but an architecture definition outside the program.

## Reserved name space

Names with a leading double underscore (`__ptrsize`, later perhaps `__intsize`, `__endian`, …)
are **architecture-defined**. Whoever checks `GLOBALDECL` — today `tools/qcc_merge.py`, in Q9-Run
likewise any multi-file or link logic of its own — must **exempt** these names: they need NO
matching `GLOBAL` definition in the program, they come from outside. Every other `GLOBALDECL`
name without a definition stays a real error as before.

So far the only name: **`__ptrsize`** (size in bytes of any pointer type, type `i`).

## Who resolves it — different per target

| Target | Who | How |
|---|---|---|
| 68k/ARM64 (real compiler) | **linker** | a tiny architecture file per target that is always linked (e.g. `runtime/arch_68k.a`: `xdef __ptrsize` / `__ptrsize dc.l 4`; `arch_arm64.s` likewise with 8) |
| **Q9-Run / QCCVM** (no separate link step) | **the interpreter itself, before `main` starts** | an option such as `--arch=arch/68k.json` that presets the matching globals BEFORE the IR runs |

Here the interpreter takes the part that the linker plays otherwise — it has no link step of its
own.

Proposed architecture definition file (deliberately simple):
```json
// arch/68k.json
{ "__ptrsize": 4 }
```
```json
// arch/arm64.json
{ "__ptrsize": 8 }
```

**For Q9-Run in particular:** when the IR is loaded (`qrun_ir.c`), look for `GLOBALDECL` with a
reserved name and enter the value from the `--arch=` file into the globals table before the VM
loop (`qrun_vm.c`) starts. If `--arch=` is missing and the program refers to such a symbol, this
should be handled like an unresolved `GLOBALDECL` without a definition — an error, not a silent
guess.

## Not part of this proposal

- Constant folding: whether a backend turns `LOADG __ptrsize` into an immediate at translation
  time (it knows its own architecture) is an optional backend optimization, not a requirement for
  correctness. Q9-Run does not need it — a normal global read is enough.
- Further symbols (`__intsize`, `__endian`, …) — they follow the same pattern when needed, but
  there is no concrete reason for them yet.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
