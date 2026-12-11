# Q9-MOD

`qmod` turns a linked ELF file into a Q9 module: it checks that the file fits the module
profile of its target (sections, relocations), then sets the size field, the header parity
and the CRC. One host tool for every port whose compiler writes ELF, in place of the
per-port scripts. It runs on the development hosts and is staged into `DEVTOOLS/*/BIN` like
`qmake`.

German version: [README_de.md](README_de.md)

## Usage

```sh
qmod [-t target] [options] [-q] -o module file.elf   # convert
qmod --check [-t target] module ...                 # validate finished modules
```

The target follows from the ELF machine; `-t` names it explicitly (`x86`, `arm64`, `rv64`,
`esp32`).
`--check` takes the target from the sync word. Each converted or checked module prints one
summary line (name, size, type/language, entry, parity); `-q` keeps quiet.

### Header from options

Every header field can be given as an option for every target; an option replaces the value of
the entry source or the default of the target:

| Option | Field | Default |
|---|---|---|
| `--name NAME` | module name; appended to the code part (ESP32: before the QXR1 table) | `q9a_module_name` or the header of the source |
| `--type T` | type: `program`, `subroutine`, `multi`, `data`, `trap`, `system`, `fileman`, `driver`, `descriptor` or a number | `program` |
| `--lang L` | language: `object` or a number | `object` |
| `--attr N` | attributes, e.g. `0x80` re-entrant, `0xA0` also system state | `0x80` |
| `--rev N` | revision | 0 |
| `--edition N` | edition | 1 |
| `--data N` | static data size (ARM64/RV64: at least `.data`+`.bss`) | x86/ESP32 256, ARM64/RV64 computed |
| `-s`, `--stack N` | stack size | x86 8192, ESP32 4096, ARM64 16384, RV64 32768 |
| `--entry SYMBOL` | execution entry | ELF entry (reserved head), else source or `0x58` |
| `--tylan N` | type/language as a word, e.g. `0x0E01` (driver), `0x0D01` (file manager) | `0x0101` |
| `--attrev N` | attributes/revision as a word, e.g. `0xA000` | `0x8000` |
| `--data-bias N` | RV64 only: bias of the data window instead of the computed one | computed |
| `--resident` | ESP32 only: resident module linked for its flash address, no QXR1 | loadable with QXR1 |

Numbers in decimal, octal (`0…`) or hexadecimal (`0x…`). `--tylan`/`--attrev` apply before
`--type`/`--lang`/`--attr`/`--rev`.

**Reserved head (x86, ESP32):** when `.text` starts with 88 zero bytes instead of a module
header, qmod writes the whole header: sync of the target, revision 2, access `$555`, the
defaults above, the name from `--name` or the symbol `q9a_module_name`, the entry from `--entry`
or the ELF entry (it must lie in the module after the header). For resident ESP32 modules the
data-bus address (`0x48`) comes from `.rodata`. An entry source then needs only `.space 88`
instead of the header macros; with the same values the module is byte-identical. ARM64 and RV64
write the header themselves anyway.

## Targets

| Target | Status | Module profile |
|---|---|---|
| x86 | done | see below |
| ARM64 | done | see below |
| RV64 | done | see below |
| ESP32 | done | see below |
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

### Common to ARM64 and RV64

The common 88-byte header (sync ARM64 `$FF79`, RV64 `$5652`, format revision 2, entry right
after the header) and initialised data the OS-9 way:

- `idata`: `u32 0`, `u32 size`, then the initial contents of `.data`. Initialised pointers
  (`ABS64`/`R_RISCV_64`, 8-byte aligned) become offsets: pointers to code relative to the
  module start, pointers to data relative to the data base.
- `idref`: two reference lists (code pointers, then data pointers). Each list is a series of
  groups (`u16` high half of the offset, `u16` count, count × `u16` low halves, at most 65535
  per group) closed by four zero bytes. At start the kernel adds the module or data address.
- The static data size is `.data` plus `.bss` (at most 16 MiB); the module including the
  trailer is padded to a multiple of 16 bytes.
- The module name is the symbol `q9a_module_name` (defined exactly once).

The writers of buffer, offset lists, `idata`/`idref` and header live in `src/idata.c`; ESP32
and x86 with initialised data are meant to share them.

### ARM64

Replaces `kernel_arm64/shared_module.py` (programs, Q9-Tools, Pi 400 drivers):

- ELF64 AArch64, linked with `programs/shared_program.ld` and `--emit-relocs`: `.image`
  (from `0x58`) and `.code` at their link addresses after the header, `.data`/`.bss` from
  `0x10000000`. Other allocated sections are refused, `.data` is required.
- Code reaches the private data through `x28` (page-aligned data base): every `ADRP` of a data
  address becomes `ADD Xd,X28,#page,LSL #12`, the paired low-12 relocation stays. Only
  PC-relative relocations are accepted; GOT accesses are refused with a hint at
  `-fvisibility=hidden`.
- Drivers: `--tylan 0x0E01 --attrev 0xA000` (file manager `0x0D01`) instead of the patch in
  `tools_build_drivers.py`.

The system modules linked with `programs/program.ld` (`pipeman`, `platform`, `ioman`, `scf`, …)
have no `.data` and their own packing in `tools_build_modules.py`; qmod refuses them.

### RV64

Replaces `kernel_riscv64/shared_program.py` (programs, shell, Q9-Tools):

- ELF64 RISC-V, linked with `program.ld` and `--emit-relocs`: `.image` from `0x58`,
  `.data`/`.bss` from `0x10000000`.
- Two data windows of ±2 KiB: `s11` = data base + `dbias` (header `0x44`), `gp` = data base +
  second bias (header `0x48`). When all data offsets fit one window, `dbias` is their middle;
  otherwise they are split at the widest gap that leaves both halves within reach. Every
  `AUIPC`/`PCREL_LO12_I/S` pair addressing private data becomes `addi rd,base,0` plus the
  load/store/`addi` with the offset inside the window.
- Relocations in debug sections are skipped, in any other section refused; so are allocated
  sections other than `.image`, `.data`, `.bss`.
- Unlike the Python converter (which refuses these cases): an `AUIPC` shared by several
  loads/stores is rewritten once, and a window reaches −2048.

For ARM64 and RV64 a file without any relocation section (linked without `--emit-relocs`) is
refused, as its data accesses could not be rewritten. A program without a single relocation in
code and data (such as `spin`) then needs at least the debug relocations of `-g`.

The system modules of the group list in `build_modules.py` (`platform`, `tkvirt`, `ioman`,
`scf`, `sc16550`, `rfm`, `dwio`) are packed without `shared_program.py` (own `module.ld`, no
`idata`, no `--emit-relocs`) and are not part of this profile; qmod refuses them.

### ESP32

Replaces `kernel_esp32/relocations.py` and the module part of `kernel_esp32/modules.py`
(`objcopy`, QXR1, `q9x86_modfix`, `seal.py`):

- ELF32 Xtensa, linked with the script of `modules.py` and `--emit-relocs`. The module is
  `.text` (starting with the header of `header.S`, sync `$5854`) followed by `.rodata`. Other
  allocated sections (`.data`, `.bss`) are refused: state lives in the per-instance area.
- Loadable modules (default, the disk commands in `/dd/CMDS`): the table QXR1 follows the
  constants (`u32` count, then `(location, target)` pairs sorted by location); header `0x48` =
  `"QXR1"`, `0x4C` = text size, `0x50` = table offset. Every `R_XTENSA_32` into text or
  constants becomes a pair; bit 31 of the target selects instruction RAM. Instruction
  relocations (`SLOT*_OP`, `OP0`–`OP2`) must stay inside `.text`; relaxation markers
  (`ASM_EXPAND`, `ASM_SIMPLIFY`) and label differences inside one section (`DIFF*`, `PDIFF*`,
  `NDIFF*`) are skipped, `PLT` is refused; absolute linker constants (`SHN_ABS`) stay as they
  are.
- Resident modules (`--resident`, the Q9Boot modules up to `sysgo`): linked for their flash
  address and taken unchanged; the platform module also carries `.platform_iram`.

**Difference to `modules.py`:** `modules.py` appends four zero bytes, and since Q9-OS
`8217c86` (2026-12-09) `q9x86_modfix` appends the trailer once more. Its modules are therefore
four bytes longer, and `Q9E_LoadNative` refuses the QXR1 commands (`table+4+count*8` must equal
`size-4`). qmod writes the layout the loader expects.

## Building

```sh
make            # build/qmod
make test       # tests/x86_test.sh (needs clang and ld.lld for i386)
sh tests/compare_modules.sh build/qmod <q9-os-build> <work-dir>   # ARM64/RV64, see Tests
qmake -P ACA    # into the SDK: $(HOST_OUTPUT_DIR)/qmod
```

The sources are ISO C89 without a 64-bit type: 64-bit ELF fields are accepted while they fit
into 32 bits. QCC compiles them for Q9/68k (one translation unit that includes all sources;
that is why the `static` names of the targets carry the prefixes `a64_`/`rv_`). Since ARM64 and
RV64 the code is larger than 32 KiB and needs `qcc --largedata` (otherwise `branch too far` at
the call of `tc_mul_i32`).

## Tests

`tests/rv64_test.sh` builds modules from `tests/rv64_module.S` (clang for RISC-V, ld.lld) and
checks a valid module, a shared `AUIPC`, two data windows, the window end −2048 with
`--data-bias`, initialised pointers, and the refusal of a separate constant section and of a
file without `--emit-relocs`.

`tests/esp32_test.sh` builds a module from `tests/esp32_module.S` (`Q9E_CC` or
`xtensa-esp32-elf-gcc`) and checks the QXR1 table with a code and a constant pointer, a label
difference (`PDIFF32`) in the header, `--resident`, and the refusal of `.data` and of a file
without `--emit-relocs`.

`tests/x86_test.sh` builds a minimal module from `tests/x86_module.S` and checks:
conversion and `--check` of a valid module, module = `.text` plus trailer, and refusal of an
absolute address, a private data section, a file linked without `--emit-relocs`, an object
file, a non-ELF file and a damaged module (CRC). Header from options: a reserved head plus
`--entry`/`--data`/`--stack` gives the same module as the header macros; `--name` appends the
name; a reserved head without name or entry is refused; `--type`/`--lang`/`--attr`/`--rev`/
`--edition`/`--data` set their fields. `rv64_test.sh` and `esp32_test.sh` check the options and
the reserved head for their targets too.

Checked against the Q9-OS x86 build (2026-12-11): all 89 modules of the image and of the
Q9-Tools build (session programs, I/O manager, file managers, drivers, 39 tools) are
byte-identical to the output of the build scripts; the QEMU image test passes with qmod
modules as with the old ones. Since Q9-OS #89 (no second trailer) all 50 modules of the image
test are byte-identical directly (2026-12-11, qmod 0.40).

`tests/compare_modules.sh <qmod> <build> <work-dir>` converts every `<name>.elf` of a Q9-OS
build that has a `<build>/modules/<name>.mod` and compares byte for byte; stack, type/language
and attributes/revision are taken from the reference module, as the build scripts pass them
in. Status 2026-12-11 (Q9-OS `f73e6ab`, Q9-Tools `0a7096b`):

| Build | byte-identical | refused (other packing) |
|---|---|---|
| ARM64 virt (`kernel_arm64/build.sh`) | 48 of 48 | 9 system modules |
| ARM64 Pi 400 (`Q9A_BOARD=pi400`, with 6 drivers) | 58 of 58 | 9 system modules |
| RV64 (`kernel_riscv64/build_modules.py`) | 41 of 41 | 7 system modules |
| ESP32 (`kernel_esp32/build.py`, `modules.py`) | 58 of 58 (14 resident, 44 QXR1) | – |

Runtime test ESP32: at the last working state (Q9-OS `4e9c39e`, Q9-Tools `6eec234`, before the
four-byte doubling) all 58 qmod modules are directly byte-identical, the flash image packed from
them is bit-identical to the original, and `kernel_esp32/tests/system_test.py` passes in
Espressif's QEMU (`esp_develop_9.2.2_20250817`). On `main` (`f73e6ab`) `pack.py` already stops at
the doubling ("boot modules must be contiguous", the kernel is four bytes too long); without it
the kernel stops in `Q9E_BindKernel` (`Q9X_g.sched.idle` is NULL), independent of the modules.

`tests/compare_esp32.sh <qmod> <kernel_esp32/build> <work-dir>` does the same for ESP32; the
four extra zero bytes of the reference are checked, removed, and the reference is sealed
again. The toolchain is Espressif's `xtensa-esp32-elf-gcc` 14.2 (`esp-14.2.0_20241119`); the gcc
8.4 of PlatformIO does not know `-mabi=call0`.

RV64 on macOS: Homebrew's `riscv64-elf-gcc` has no newlib headers (so the kernel part of
`build.sh` does not build), and `riscv64-elf-ld` 2.47 stops with a BFD assertion when linking
`sysgo`. The modules build with
`Q9R_CC=riscv64-elf-gcc Q9R_LD=ld.lld Q9R_OBJCOPY=riscv64-elf-objcopy Q9R_NM=riscv64-elf-nm python3 kernel/kernel_riscv64/build_modules.py <build>`.

## Next steps

1. Q9-OS build scripts and qmake target sections use qmod; entry sources with a reserved head
   (`.space 88`) instead of header macros (to be agreed with Boisy).
2. x86 with initialised data: `idata`/`idref` and `EBX` as static data pointer with a data
   bias, the layout of the reference system; needs the kernel to copy `idata` at start.
