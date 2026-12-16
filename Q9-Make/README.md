# Q9-Make

Q9-Make is the planned small, portable build tool for Q9 projects. Its
executable is named `qmake`. One source base and one `q9makefile` format will
serve native development hosts and Q9 target systems; each platform receives
its own binary.

## Design decisions

- Implement the portable core in the ISO C89 subset currently accepted by
  QCC. Host compilers must build that same source without requiring a separate
  host-only implementation.
- Select platform support at compile time through platform adapter sources;
  do not scatter operating-system tests through the build engine.
- Keep host and target builds separate. A selected target/toolchain profile
  supplies CPU, ABI, compiler generation, tool paths, and output directory.
- Give each host/compiler/target combination a named configuration (for
  example `ACA`, `AQQ`, `QQQ`) with its own external
  profile and isolated makefile section.
- Use an extensionless `q9makefile` by default; `-f FILE` / `--file FILE`
  selects another project description. A directory's unrelated
  `Makefile` remains available to another Make implementation.
- Traverse only explicitly listed subdirectories. Parent builds process
  child components before their own aggregate/link steps.
- Provide `-v`, `-vv`, and `-n`/`--dry-run`; dry-run must not execute recipes
  or mutate an image.

## Initial implicit rules

Host and target tools are separate. A missing `.o` target is compiled
from its matching `.c` source by `$(HOST_CC) $(HOST_CFLAGS) -c -o target.o
source.c` (defaults `HOST_CC=cc`, `HOST_CFLAGS=-std=c89`). A missing `.r`
target first looks for matching `.c` and invokes `$(TARGET_CC)
$(TARGET_CPPFLAGS) $(TARGET_CFLAGS) -c -o target.r source.c`; if no C source exists, matching
`.a` assembler source is passed to `$(TARGET_AS) $(TARGET_ASFLAGS) source.a
target.r`. Target tools must be configured explicitly; qmake does not guess
which target compiler to use. Thus a host build and a Q9 cross-build can
coexist in one q9makefile, using separate
outputs such as `.o` and `.r`. Existing outputs are rebuilt only if the source
is newer. Linking `.r` files into a module remains explicit because module
metadata and entry settings are target/project-specific. Explicit rules always
override implicit rules.

## Toolchain profiles

The SDK separates development-host tools from Q9 target files:

```text
Q9SDK/DEVTOOLS/MACOS_ARM64/BIN/   # Apple Silicon host tools
Q9SDK/DEVTOOLS/MACOS_X86_64/BIN/  # Intel macOS host tools (Rosetta-compatible)
Q9SDK/DEVTOOLS/LINUX_X86_64/BIN/      # tools that run on Linux
Q9SDK/DEVTOOLS/WINDOWS_X86_64/BIN/    # tools that run on Windows
Q9SDK/Q9/68k/CMDS_QCC/ # Q9/68k modules built by QCC on Q9
Q9SDK/Q9/68k/CMDS_XQCC/ # Q9/68k modules cross-built by QCC on a host
```

Host tools belong below the matching host directory; target profiles and target
binaries belong below `Q9/<architecture>`. All toolchain profiles live in one
sectioned `qmake.conf`: the `[global]` section holds shared defaults and a
section named `NAME` holds that compiler/target combination. The shared file of
the Q9 SDK is `$Q9SDK/Q9/SYS/qmake.conf`, one file for every development
system; with `Q9SDK` set, qmake on macOS, Linux and Windows loads it first, and
on Q9 itself qmake loads `/dd/SYS/qmake.conf`, where the image build places the
same file. If it is absent, macOS qmake looks for the older host profile at
`$Q9SDK/macOS/ARM64/SYS/qmake.conf` or `$Q9SDK/macOS/x86_64/SYS/qmake.conf`,
selected by the architecture qmake was built for. Otherwise qmake uses
the project-local `TOOLCHAIN_FILE` when provided; simple projects need neither
an SDK nor a profile and use the built-in `cc`/`-std=c89` defaults. For Q9
target builds, qmake also searches `$Q9SDK/Q9/<TARGET_ARCH>/SYS/qmake.conf`
(falling back to `$HOME/Q9SDK/...`). `-C DIR` explicitly loads
`DIR/qmake.conf`. On Q9 there is no host-SDK discovery; the configuration
directory is `/dd/SYS`.

Use one named section per host/compiler/target combination. Shared variables
belong in `[global]`; each build configuration gets its own section and may
define the same goals independently. For example:

```text
[global]
DEFS = /dd/DEFS/Q9

[ACA]
HOST_CC = clang
all:
	clang -c src.c -o build/ACA/src.o
all_mac:
	qmake -P ACA all

[QQQ]
TARGET_CC = qcc
TARGET_CFLAGS = --no-optimizer
all:
	qcc -c -o build/QQQ/src.r src.c
all_q9:
	qmake -P QQQ all
```

With no `-P`, qmake builds the requested target in every configuration section
that defines it; thus `qmake all` builds each section's `all`, while
`qmake all_q9` only builds sections that define `all_q9`. Use `-P NAME` to run
one configuration, or `--list-configs` to list available names. Each section
is loaded with fresh variables, so compiler settings cannot leak between
configurations. Give each section
distinct output paths when the same source is built by multiple toolchains.
Set `HOST_PLATFORM` in a toolchain section (`macos`, `linux`, `windows`, or
`q9`) to restrict where that configuration runs. In a normal invocation,
incompatible sections are silently skipped; `-v` explains each skip. An
explicit incompatible `-P NAME` is an error.

The profile uses the same simple `NAME = value` syntax and is loaded before the
makefile's global and selected-section values. It can define `TARGET_CC`, `TARGET_CPPFLAGS`, `TARGET_CFLAGS`,
`TARGET_OPT`/`TARGET_OPTFLAGS`, `TARGET_AS`/`TARGET_ASFLAGS`, `TARGET_LD`,
`TARGET_LDFLAGS`, `TARGET_ARCH`, `TARGET_CPU`, `TARGET_ABI`, `DEFS`, `LIBS`,
and `STARTUP`. These values are available to explicit
recipes; the linker is intentionally still an explicit project rule because
module metadata and startup/link conventions need to be stated by the project.

Toolchains whose command-line syntax differs can override the implicit recipes
with `C_TO_R_COMMAND` and `ASM_TO_R_COMMAND`. These command templates support
`@SOURCE@` and `@TARGET@` placeholders and normal `$(VARIABLE)` expansion. For
example, a profile may define `C_TO_R_COMMAND` with its own `-o` and
preprocessor/compile flags; without a template qmake uses the portable default
shown above.
Section assignments in `q9makefile` override the matching profile section;
environment variables override both, and `-DNAME=value` has highest priority.
[`toolchains/example.conf`](toolchains/example.conf) lists the available
settings without assuming unverified compiler-specific flags.
[`toolchains/qmake.conf`](toolchains/qmake.conf) composes the configurations from blocks (see
below); the native Q9 configurations `[QQQ]`, `[PQP]`, `[QQP]` and `[MQM]` keep sections of their
own. Use `qmake macX64` to build the host tools as Intel
x86_64 Mach-O binaries into `Q9SDK/DEVTOOLS/MACOS_X86_64/BIN`; this profile
sets a macOS 10.13 deployment target. The artifacts were built and launched
under Rosetta on Apple Silicon; testing on physical Intel hardware remains
open.
Each of the eight QCC command-line components has a local `q9makefile` with
host and QCC cross-build sections.
On Q9 the shared file is `/dd/SYS/qmake.conf`; qmake loads it without further
options, so `qmake -P QQQ` selects the Q9 profile.

## Configurations composed from blocks

A toolchain file may describe a configuration by blocks instead of one section per name. The
three letters of the name select the parts: `[letters: system]` maps a letter to a system
(`A = macOS ARM64`), `[letters: compiler]` maps a letter to a compiler (`Q = QCC`). For the name
`AQQ` qmake loads, from the most general to the most specific block:

- `[host: OS CPU]`: the machine the build runs on (letter 1);
- `[target: COMPILER OS CPU]`: compiler (letter 2) and target system (letter 3).

A header may use `*` for any value (`[target: QCC * *]` for everything that depends on the
compiler only, `[target: * Q9 68K]` for the platform only). Blocks with more fixed words win; the
variable `CONFIG` holds the name. Two equally specific blocks must not set one variable
differently, and qmake reports it unless a more specific block sets the variable again. A section
named like the configuration (`[AQQ]`) takes precedence and disables the composition, so single
configurations can stay explicit. `qmake -P NAME --dump-config` prints the resulting variables.
`toolchains/qmake.conf` is written in this block form; `tests/qmake.explicit.conf` keeps the former
file with one section per configuration, and `tests/blocks_test.sh` checks that both give the same
values.

## `[target: ...]` sections in a q9makefile

A q9makefile can describe several configurations with one section `[target: COMPILER OS CPU]`,
with the words of `[letters: ...]` in `qmake.conf` and `*` for any value. For a configuration
qmake uses:

1. the section of its exact name (`[AQQ]`), if the q9makefile has one;
2. otherwise the `[target: ...]` section that matches its compiler and target system with the
   most fixed words. Two equally specific matching sections are an error.

Example: one section builds a program with QCC for Q9/68k on every workstation.

```text
[target: QCC Q9 68K]
all: $(TARGET_OUTPUT_DIR)/$(APP)
$(TARGET_OUTPUT_DIR)/$(APP): free.c $(TARGET_TOOL_DEPS)
	$(TARGET_RUN_PREFIX) $(TARGET_CC) $(TARGET_CFLAGS) -I$(DEFS) -o "$(TARGET_OUTPUT_DIR)/$(APP)" $(SOURCE)
```

What differs between workstations lives in the host blocks of `qmake.conf`:
`TARGET_RUN_PREFIX` creates the output directory and finds the tool chain (Windows: the
directory only; Q9: empty), `TARGET_TOOL_DEPS` names the files a QCC build depends on (empty on
Windows and Q9). A prerequisite variable may expand to several files or to none.

Without `-P`, qmake runs every configuration such a section covers: every combination of the
letter tables whose compiler and target system match and that `qmake.conf` defines completely (a
section of its name, or a `[host: OS CPU]` and a `[target: COMPILER OS CPU]` block without `*`).
`--list-configs` shows them. Configurations for another workstation are skipped as usual. A
q9makefile may have up to 48 configurations.

`qmake -P NAME --dump-rules` prints the rules and commands that apply to a configuration (with the
section that was chosen) without running anything.

## Initial platform scope

- Native qmake binaries: macOS, Linux, Windows.
- First Q9 target binary: Q9/68k.
- Later targets may add their own platform adapter and toolchain profile.

## First prototype

The first C89 host prototype now parses simple `target: prerequisites` rules
and indented shell recipes from `q9makefile`. It builds prerequisites first,
uses modification times for incremental decisions, detects dependency cycles,
and supports `-n`/`--dry-run`, `-v`, and `-vv`. Successful output-producing
recipes are summarized by one status line: the target name appears as the
recipe starts, followed by elapsed time and a check mark on completion. Targets
already up to date show a green circle without a duration. Recipe output is
shown on failure or with `-vv`. Recipe variables use
`NAME = value` and `$(NAME)`; environment variables override file values, and
`-DNAME=value` overrides both. `SUBDIRS = child-a child-b` explicitly lists
direct child directories; each child is built recursively before the local
target. `EXPORT = NAME OTHER` passes the named variables, expanded in the
parent, to every directory below it (for example one `TARGET_OUTPUT_DIR` for
all tools); there they override the child's own file and profile values, while
the environment and `-D` still win. An explicitly requested target is
forwarded to children; otherwise,
each directory selects its own first rule. A rule with no recipe acts as an
aggregate rule. With no command-line target, the first rule is selected; a
first `help:` rule can therefore print a target summary. Recipe output is
captured; targets listed in `INTERACTIVE = start …` instead run on the terminal
without capture or status line and can read input, for example to start an
emulator. A recipe with no
output file runs on every invocation because its target remains absent. To
cache a completed step, have the recipe create a marker (for example with
`touch .built`) and make that marker depend on the step's inputs. POSIX is
implemented; the Windows CRT adapter still needs a Windows build test.

Build and run the smoke tests with `make test` in this directory. The
repository `Makefile` is only the bootstrap makefile; Q9-Make itself reads the
extensionless `q9makefile` by default; `qmake -f build.mk target` selects a
different file.

This is deliberately an early prototype, not yet the agreed complete system:
variables expand only inside recipes; configurations are selected by named
sections and use fixed implicit format rules, not arbitrary format-transition
pipelines. There is no image deployment. `SUBDIRS` entries must
be simple direct-child names, and recursion is limited to 16 levels. qmake
reads but does not modify the process environment.

## Configuration naming scheme

Every toolchain configuration (a named section in `qmake.conf` and in each
`q9makefile`) is identified by a fixed three-letter code:
`<host system><compiler><target system>`. The first and third letters are
drawn from the same system table; host and target only differ for
cross-compiling configurations.

### System codes (1st and 3rd letter)

| Code | System                        |
|------|-------------------------------|
| `A`  | macOS arm64 (Apple Silicon)   |
| `I`  | macOS x86_64 (Intel)          |
| `Q`  | Q9 68K                        |
| `P`  | Q9 x86 (PC)                   |
| `L`  | Linux (Debian) x86_64         |
| `R`  | Linux (Raspberry OS) arm64    |
| `W`  | Windows 11 x86_64             |
| `H`  | Linux ARM32                   |
| `M`  | Q9 ARM64                      |
| `V`  | Q9 RV32 (RISC-V 32)           |
| `Y`  | Q9 RV64 (RISC-V 64)           |
| `E`  | Q9 ESP32 (Xtensa LX6)         |

`Y` and `E` have platform blocks only; their compiler blocks follow with the compiler wrappers
that package a Q9 module.

### Compiler codes (2nd letter)

| Code | Compiler                                       |
|------|-------------------------------------------------|
| `C`  | Clang                                          |
| `G`  | GNU GCC                                        |
| `Q`  | QCC (this project's own compiler)              |
| `M`  | native compiler of the reference system on Q9  |
| `X`  | cross compiler of the reference system         |

The letter `Q` is reused
between the system table and the compiler table; this is unambiguous because
each letter's meaning is fixed by its position in the three-letter code, not
by the letter alone (the same principle as ISO country versus currency
codes).

### Build matrix

| Host OS               | Host arch | Compiler      | Target OS              | Target arch | Cross | Code  |
|------------------------|-----------|---------------|-------------------------|-------------|:-----:|:-----:|
| macOS                  | arm64     | Clang         | macOS                   | arm64       |   –   | `ACA` |
| macOS                  | arm64     | Clang         | macOS                   | x86_64      |   X   | `ACI` |
| macOS                  | arm64     | QCC           | Q9/68k                  | 68k         |   X   | `AQQ` |
| macOS                  | x86_64    | Clang         | macOS                   | x86_64      |   –   | `ICI` |
| macOS                  | x86_64    | QCC           | Q9/68k                  | 68k         |   X   | `IQQ` |
| Q9/68k                 | 68k       | QCC           | Q9/68k                  | 68k         |   –   | `QQQ` |
| Linux (Debian)         | x86_64    | GCC           | Linux (Debian)          | x86_64      |   –   | `LGL` |
| Linux (Debian)         | x86_64    | QCC           | Q9/68k                  | 68k         |   X   | `LQQ` |
| Linux (Raspberry OS)   | arm64     | GCC           | Linux (Raspberry OS)    | arm64       |   –   | `RGR` |
| Linux (Raspberry OS)   | arm64     | QCC           | Q9/68k                  | 68k         |   X   | `RQQ` |
| Windows 11             | x86_64    | Clang         | Windows 11              | x86_64      |   –   | `WCW` |
| Windows 11             | x86_64    | QCC           | Q9/68k                  | 68k         |   X   | `WQQ` |
| macOS                  | arm64     | QCC           | Q9 x86                  | x86         |   X   | `AQP` |
| macOS                  | x86_64    | QCC           | Q9 x86                  | x86         |   X   | `IQP` |
| Linux (Debian)         | x86_64    | QCC           | Q9 x86                  | x86         |   X   | `LQP` |
| Linux (Raspberry OS)   | arm64     | QCC           | Q9 x86                  | x86         |   X   | `RQP` |
| Windows 11             | x86_64    | QCC           | Q9 x86                  | x86         |   X   | `WQP` |
| Q9/68k                 | 68k       | QCC           | Q9 x86                  | x86         |   X   | `QQP` |
| Q9 x86                 | x86       | QCC           | Q9 x86                  | x86         |   –   | `PQP` |
| Q9 x86                 | x86       | QCC           | Q9/68k                  | 68k         |   X   | `PQQ` |

Compiler choice per host: Clang covers all three non-Linux hosts (macOS
arm64, macOS x86_64, Windows), so they share one frontend and one set of
diagnostics; GCC stays reserved for the Linux family (Debian and Raspberry
OS), where it is the pre-installed default.

As of 2026-10-02 `qmake.conf` and every `q9makefile` in this repository use
these three-letter codes; the earlier descriptive section names no longer
appear. `ACA`, `AQQ` and `QQQ` have been rebuilt from a clean tree and
verified end to end; `LGL` and `WCW` have a `qmake.conf` section but are still
unverified (no Linux/Windows test host). `ICI` (a true native build on Intel
Mac hardware, as opposed to `ACI`'s Apple-Silicon-hosted cross build) and the
remaining matrix rows (`IQQ`, `RGR`, `RQQ`) are not defined as configuration
sections yet. The same holds for every configuration with the system `P`
(Q9 x86): QCC's x86 back end is still in development, so `AQP` … `PQQ` get
their sections once its options are settled.
