# Q9-QCC – compiler driver

This subproject contains `qcc`, the universal driver of the Q9 tool chain.
Depending on input, target and options it selects the frontend and the
backend chain.

The C frontend lives separately in `Q9-FRONTEND-C/`. The common intermediate
code is the Q9 stack IR with the file extension `.ir`.

## Layout

```text
Q9-QCC/
├── src/        qcc.c (driver), qcc_q9.c and qcc_native_bridge_q9.c (Q9-native build)
├── tests/      smoke test input and configuration-parser test
├── tools/      SDK staging
├── docs/
└── config/     qcc.conf (source tree), qcc-macos-sdk.conf (installed SDK)
```

## Pipeline

```text
qcpp -> .i -> qcir -> .ir -> qir68k -> .s68k -> qo68k (optional) -> qr68k -> .r -> ql68k -> module
```

`-E`, `--emit-ir`, `-S` and `-c` stop after the preprocessor, the frontend,
the assembly output and the object file. `--dry-run` only shows the pipeline,
`--print-config` the effective configuration.

`-I`, `-D` and `-U` go to the preprocessor, and so do `-ansi`, `-std=c89`,
`-std=c90` (they set `__STDC__`) and `-std=c99` (also `__STDC_VERSION__` as
`199901L`).

## Configuration

`qcc` reads the first configuration it finds: `$QCC_CONFIG`,
`config/qcc.conf` in the current source tree, the installed SDK
(`$Q9SDK/macOS/<arch>/SYS/qcc.conf`, `$Q9SDK/Linux/SYS/qcc.conf` or
`$Q9SDK/Windows/SYS/qcc.conf`) and on Q9 `/dd/SYS/qcc.conf`. `[global]` sets
the default target, every `[target.NAME]` section names the tools of one
target (`Q9-68K`, `Q9-x86`, `Q9-ARM64`). `datamodel=LP64` (set for `Q9-ARM64`) makes qcc put
`#defmodel LP64` in front of the preprocessed source: `long`, `size_t` and pointers then have
64 bits and calls follow AAPCS64 (see `docs/IR_OPCODES.md`, section LP64).

## Host SDK and Q9 cross build

The host driver runs qcpp, qcir, qir68k, qo68k, qr68k and ql68k. Host
binaries are installed per architecture under `$Q9SDK/DEVTOOLS/MACOS_ARM64/BIN` or
`$Q9SDK/DEVTOOLS/MACOS_X86_64/BIN`; 68k modules built by QCC go to
`Q9/68k/CMDS_QCC`. Headers, `q9_start.r` and `qclib.l` are installed in
`Q9/68k/DEFS/QCC` and `Q9/68k/LIBS`.

From the repository root qmake builds and stages the host tools and the Q9
modules that QCC can currently build itself:

```sh
Q9SDK/DEVTOOLS/MACOS_ARM64/BIN/qmake -P ACA -DQ9SDK=<sdk-root> all
Q9SDK/DEVTOOLS/MACOS_ARM64/BIN/qmake -P ACA -DQ9SDK=<sdk-root> all-qcc
```

`all` builds qmake, qcc, qcpp, qcir, qir68k, qo68k, qost, qr68k and ql68k as
host programs. `all-qcc` stages the Q9 support files and builds the QCC target
modules for which the complete chain currently succeeds. With `Q9SDK` set,
qcc finds its host profile automatically; `DEVTOOLS/MACOS_ARM64/BIN` must also be on
`PATH`. On Q9 the driver looks for its own stages in `/dd/CMDS_QCC`. Large
programs may need `--largedata --stack 512K`.

The QCC build of the native driver uses `tools/build_qcc_selfhost.sh`; the
finished module is checked with `ident` for CRC and header parity. The native
driver has not yet been run in the Q9 emulator, so its runtime behavior is not
confirmed.

```sh
make
make test
```

## Source lines in the emulator debugger

`qcc -g` enables `qcpp -lines` and carries the source positions through to the
object debug data. When linking a complete module, `ql68` also writes
`<module path>.lines` in the format used by Q9-Flux. For the debugger to show
it, `Q9_LINE_DIR` must point to the directory of that file. The file name
follows the lower-case module name: for `build/demo.mod` the map is
`build/demo.mod.lines`.

```sh
qcc -g -o build/demo.mod demo.c
Q9_LINE_DIR=build q9flux
```

With `-c -g`, qcc stops at the object file; the linker is not run and no Flux
`.lines` map is written.
