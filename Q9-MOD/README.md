# Q9-MOD

`qmod` turns a linked ELF file into a Q9 module: it checks that the file fits the module
profile of its target (sections, relocations), then sets the size field, the header parity
and the CRC. One host tool for every port whose compiler writes ELF, in place of the
per-port scripts. It runs on the development hosts and is staged into `DEVTOOLS/*/BIN` like
`qmake`.

German version: [README_de.md](README_de.md)

## Usage

```sh
qmod [-t target] [-q] -o module file.elf   # convert
qmod --check [-t target] module ...        # validate finished modules
```

The target follows from the ELF machine; `-t` names it explicitly. Each converted or checked
module prints one summary line (name, size, type/language, entry, parity); `-q` keeps quiet.

## Targets

| Target | Status | Module profile |
|---|---|---|
| x86 | done | see below |
| ARM64, RV64 | planned | initialised data with reference lists (`idata`/`idref`), data accesses rewritten to the data base register |
| ESP32 | planned | text and constants, table of absolute pointers (`QXR1`) |
| RV32 | later | like RV64, ELF32 |

68k modules are written by `ql68k` directly and stay outside qmod.

### x86

The profile of today's Q9-OS x86 modules:

- The file is linked at address 0 (`ELF EXEC`, i386) with `--emit-relocs`; the module is the
  section `.text`, which starts with the module header written by the entry source
  (sync `$4AFC`).
- Code is position-independent: only `R_386_PC32`, `R_386_PLT32`, `R_386_GOTPC` and
  `R_386_GOTOFF` are accepted. Absolute addresses and GOT/PLT entries are refused with the
  place and the reason.
- No private data section (`.data`, `.bss`): programs get their per-instance area from the
  kernel in `EBX`. The reserved head of the GOT (`.got.plt`, 12 bytes) is the only section
  allowed outside `.text`; it only supplies the base address of `GOTOFF`.
- The module is `.text` plus the four-byte trailer (zero byte, complemented CRC-24).

This replaces `llvm-objcopy`, the relocation check with `llvm-readelf` and `q9x86_modfix` of
the x86 build scripts in one step.

## Building

```sh
make            # build/qmod
make test       # tests/x86_test.sh (needs clang and ld.lld for i386)
qmake -P ACA    # into the SDK: $(HOST_OUTPUT_DIR)/qmod
```

The sources are ISO C89 without a 64-bit type: 64-bit ELF fields are accepted while they fit
into 32 bits. QCC compiles them for Q9/68k (one translation unit that includes the four
sources).

## Tests

`tests/x86_test.sh` builds a minimal module from `tests/x86_module.S` and checks:
conversion and `--check` of a valid module, module = `.text` plus trailer, and refusal of an
absolute address, a private data section, a file linked without `--emit-relocs`, an object
file, a non-ELF file and a damaged module (CRC).

Checked against the Q9-OS x86 build (2026-12-11): all 89 modules of the image and of the
Q9-Tools build (session programs, I/O manager, file managers, drivers, 39 tools) are
byte-identical to the output of the build scripts; the QEMU image test passes with qmod
modules as with the old ones.

## Next steps

1. ARM64 and RV64: the converters of Q9-OS (`kernel_arm64/shared_module.py`,
   `kernel_riscv64/shared_program.py`), byte-identical.
2. ESP32 with the pointer table `QXR1`.
3. Header from options (name, type, attributes, edition, data, stack, entry symbol) instead of
   header macros in the entry sources.
4. Q9-OS build scripts and qmake target sections use qmod.
5. x86 with initialised data: `idata`/`idref` and `EBX` as static data pointer with a data
   bias, the layout of the reference system; needs the kernel to copy `idata` at start.
