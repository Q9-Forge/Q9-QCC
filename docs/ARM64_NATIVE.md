# QCC on Q9 ARM64

*German version: [ARM64_NATIVE_de.md](ARM64_NATIVE_de.md)*

The compiler runs on Q9 ARM64 itself. `qcc -o hello hello.c` in the Q9 shell builds a program
that starts right away. Its module, object file (`-c`) and assembly (`-S`) are byte-identical to
what the host `qcc --target Q9-ARM64` produces from the same source.

`-o=hello` works like `-o hello`. Without `-o` the module is `output.mod` next to the C file.
qcc prints the path of the module. Errors name the source file and line, for example
`dir_arm64.h:33: syntax error near '...'` or `hello.c:4:8: unknown variable 'x'`.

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
| `/dd/CMDS` | `qcc qcpp qcir qirarm64 qoarm64 qrarm64 qlarm64 qmake`. `qcir` is the generated parser `qcc_p.c` |
| `/dd/DEFS/Q9` | `Q9-DEFS/include` |
| `/dd/LIBS/Q9` | `q9_start.r`, `qclib.l` from `Q9-QCLIB/arm64/build` |
| `/dd/SYS/qcc.conf` | target `Q9-ARM64`, its tool names and `datamodel=LP64` |
| `/dd/SYS/qmake.conf` | `Q9-Make/toolchains/qmake.conf` |
| `/dd/CMDS_QCC` | empty; output directory of `qmake -P MQM` |

The driver also starts `del` and `makdir` from the system tools (Q9-Tools). Its temporary files
go to `build/qcc-tmp` below the current data directory.

`tools/test_native_arm64.py` checks the whole path under QEMU: it builds the kernel of
`$Q9_FORGE_ROOT/Q9-OS`, installs the compiler with this script into a temporary `/dd`, compiles a
hello program inside Q9 (`qcc -o /dd/CMDS/nativehello /dd/nativehello.c`) and runs it.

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

## qmake

`qmake` (Q9-Make with `src/platform_arm64.c`) runs on Q9 ARM64. It reads `./q9makefile`, and its
configuration directory is `/dd/SYS`. The configuration for Q9 ARM64 is `[MQM]` (system letter M,
output to `/dd/CMDS_QCC`); `[AQM]`, `[LQM]` and `[RQM]` build for Q9 ARM64 from macOS and Linux.
On Q9, qmake also compares `HOST_ARCH` with the CPU it was built for, so a Q9/68k section is
skipped on Q9 ARM64. A recipe line may contain commands joined by `&&`, but no
pipes, redirection or shell variables. The project files of the SDK are still written for a host
shell (`PATH=...`, `mkdir -p`), so they need Q9 sections before they run on Q9.

qmake takes modification times from the file descriptor (I$GetStt SS_FD, to the minute), also on
the DHF host filesystem. There is no output capture yet (no `tmpfile`), so commands run visibly.

## Known limits

- Stages need `--stack 64K` (the parser and the backend recurse deeply).
- Data model LP64 (since 2026-12-05): `long`, `size_t` and pointers have 64 bits, structures and
  calls follow AAPCS64, so QCC code and clang code call each other (test:
  `Q9-BACKEND-ARM64/tests/abi_mixed`). Still different from clang: `unsigned long` is
  computed as signed (KNOWN_BUGS 20).
- A program can hold at most 64 allocations at a time, because each `malloc` is a kernel
  memory block.
- File permissions: programs use the attribute byte of `modes.h`, as on 68k; `stat` reads it from
  the file descriptor. The kernel takes a permission word with a group class. The library gives
  the group the public rights, because the attribute byte has no group.
- The kernel has no rename service. `rename` copies the file within its directory (attributes
  kept, change and creation dates set anew) and deletes the old one; directories cannot be renamed.
