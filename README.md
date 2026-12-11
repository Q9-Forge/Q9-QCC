# Q9-QCC

<p align="center">
  <img width="300" height="300" alt="Q9-QCC" src="https://github.com/user-attachments/assets/0f469c58-eebb-429b-91bd-9fc9ef6df503" />
</p>

Q9-QCC is the modular compiler toolchain for Q9. It combines a C frontend,
an intermediate representation (IR), architecture-specific backends and an
IR interpreter.

German version: [README_de.md](README_de.md)

## News

**2026-11-30 – Repository reworked**

The repository has been revised and prepared for the first release, which will
include a ready-to-run system image.

- Sources cleaned up: English throughout, uniform file and function headers.
- The 68k tool chain is complete and built from Q9 components only:
  qcpp → qcir → qir68k → qo68k → qr68k → ql68k, with the qclib C library and
  startup code.
- The `qcc` driver runs the whole chain in one call, from C source to a loadable
  module (`qcc -o prog prog.c`).
- Self-hosting: qcpp, qcir, qir68k, qr68k and ql68k compile themselves with the chain.
- Modules stay interchangeable: names that other startup modules and libraries
  expect are kept.
- New golden-file regression tests for assembler, linker and C library (`make test`).
- qcir now accepts `++` in for-initializers, `* const` pointers and initialized
  static local arrays.
- x86, ARM64 and RISC-V are unfinished and not running yet.
- Fresh start of the history; the previous repository has been archived.

## Toolchain components

```text
Q9-QCC/
├── Q9-QCC/                 universal driver: qcc
├── Q9-PARSEC/              parser generator: qparsec
├── Q9-RUN/                 IR interpreter: qrun
├── Q9-FRONTEND-C/
│   ├── q9-qcpp/            C preprocessor: qcpp
│   └── q9-qcir/            C frontend and IR generator: qcir
├── Q9-OPTIMIZER/           backend-neutral Stack-IR optimizer: qost
├── Q9-BACKEND-68K/         68k compiler toolchain
├── Q9-BACKEND-x86/         x86 toolchain area
├── Q9-BACKEND-ARM64/       ARM64 toolchain area
├── Q9-BACKEND-riscv/       RISC-V toolchain area
├── Q9-MOD/                module converter: qmod (linked ELF file -> Q9 module)
└── Q9-QCLIB/               C libraries: common/ shared C code, 68k/, x86/, arm64/
```

The 68k path is currently the most complete. The x86 and ARM64 areas are
under development.

The initial Stack-IR optimizer is `Q9-OPTIMIZER/q9-qost/`. It is built and
tested independently; the `qcc` driver does not invoke it yet.

## Parser generation

The C frontend keeps its generated parser source in the repository so that
the compiler can be built without regenerating it. The grammar and lexer
table are maintained beside it:

```text
qcc.ebnf + qcc.lextab  --[qparsec]-->  qcc_p.c
```

When the grammar changes, regenerate `qcc_p.c` with the in-tree `qparsec`
tool and commit the resulting source together with the grammar change.

## Building

Each component documents its own build and test commands. Local build output
belongs in `build/` and should not be committed. The top-level driver and the
individual tools can be developed and tested independently.

## Status

**Updated 2026-09-28:** the `main` branch includes the `QCC-DEFMODUL` work.
The C frontend and 68k backend now carry variadic and calling-convention
attributes through the numeric `FUNC` IR field; the 68k interrupt path has a
regression test. The standalone `qost` Stack-IR optimizer builds and passes
its tests, but is not yet part of the `qcc` driver pipeline. Native Q9
module-header and dispatch-table handling is still incomplete; x86, ARM64 and
RISC-V remain development targets.

See [STATUS.md](STATUS.md) for the current project snapshot,
[Q9 module status](Q9-FRONTEND-C/q9-qcpp/docs/STATUS_DEFMODUL.md) for the
module roadmap, and [detailed compiler history](docs/STATUS.md) for prior
bootstrap findings and verification records.

## License and contributions

See the repository files for licensing details. Issues and pull requests are
welcome, especially for portable C improvements, backend work and test cases.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
