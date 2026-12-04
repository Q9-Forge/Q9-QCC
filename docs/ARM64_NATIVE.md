# QCC on Q9 ARM64

*German version: [ARM64_NATIVE_de.md](ARM64_NATIVE_de.md)*

The compiler runs on Q9 ARM64 itself. `qcc -o hello hello.c` in the Q9 shell builds a program
that starts right away. Its module, object file (`-c`) and assembly (`-S`) are byte-identical to
what the host `qcc --target Q9-ARM64` produces from the same source.

## Installing into an image

```sh
tools/install_arm64_image.sh [DD directory] [CPU]
```

- The default DD directory is `$Q9SDK/DIST/ARM64/Pi400/DD`, and the default CPU is `cortex-a72`.
- Stop the emulator first. The script refuses to install while an emulator uses the directory as
  its `/dd`.
- Prerequisites are the host tools (`make` in `Q9-QCC` and the frontends and backends) and the
  ARM64 C library (`make` in `Q9-QCLIB/arm64`).

The script compiles every tool with `qcc --target Q9-ARM64 --stack 64K` and installs:

| Path | Content |
|---|---|
| `/dd/CMDS` | `qcc qcpp qcir qirarm64 qoarm64 qrarm64 qlarm64`. `qcir` is the generated parser `qcc_p.c` |
| `/dd/DEFS/Q9` | `Q9-DEFS/include` |
| `/dd/LIBS/Q9` | `q9_start.r`, `qclib.l` from `Q9-QCLIB/arm64/build` |
| `/dd/SYS/qcc.conf` | target `Q9-ARM64` and its tool names |

The driver also starts `del` and `makdir` from the system tools (Q9-Tools). Its temporary files
go to `build/qcc-tmp` below the current data directory.

## Kernel requirements

The Q9-OS ARM64 kernel needs these changes:
- Q9-OS #70: 16 MiB allocator and module data up to 16 MiB. The preprocessor alone has 4.1 MiB
  of static data.
- Q9-OS #71: module files up to 2 MiB. The parser module is 1.2 MB.
- Q9-OS #72: FP/SIMD enabled for EL0 and saved per process (`double` in `printf`, the stages).

## How it works

- `Q9-QCC/src/qcc_arm64.c` builds the driver with `qcc_native_bridge_arm64.c`. The bridge starts
  each stage with `Q$Fork` and waits for it with `Q$Wait`. It redirects standard output with
  `I$Create`/`I$Dup`, copies files with stdio and makes the linked module executable.
- Every ARM64 program reads its arguments from one parameter line (`start_c.c`).
- The tool sources stay plain C, with workarounds for QCC gaps. Each workaround is marked in the
  source with its number in [KNOWN_BUGS.md](KNOWN_BUGS.md); remove it once the entry is fixed.

## Known limits

- Stages need `--stack 64K` (the parser and the backend recurse deeply).
- `long` is 4 bytes, and `long long`/`double` arguments do not follow AAPCS64. QCC code and clang
  code therefore do not interoperate for these types (KNOWN_BUGS 24, 27, 33).
- A program can hold at most 64 allocations at a time, because each `malloc` is a kernel
  memory block.
