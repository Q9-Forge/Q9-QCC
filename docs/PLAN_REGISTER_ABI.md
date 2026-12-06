# Plan: one calling convention on 68k

*German version: [PLAN_REGISTER_ABI_de.md](PLAN_REGISTER_ABI_de.md)*

Status: **implemented** (2026-12-06), steps 1 to 8 in Q9-QCC #68 to #74 and #76; see
section 7. Open: the SDK staging after the merge of the chain (section 7.3).

Decision (2026-12-03): the 68k libraries stay compatible with the reference system, and QCC
compiles **every** function with the register convention of the reference system, as the
reference C compiler does. The register wrappers of the library disappear. The convention itself
is described in [ABI_68K.md](ABI_68K.md).

## 1. Starting point (before step 2)

QCC used two calling conventions on 68k (`Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp`):

| Call | Convention then | Where |
|---|---|---|
| external (`CALLEXT`, library) | register convention: an 8-byte window d0:d1 in call order (a `double` takes both halves; once an argument does not fit, all further ones go to the stack), the rest on the stack, result in d0 | `CALLEXT` |
| internal (`CALL`, own functions) | all arguments on the stack in source order, callee `tc_<name>`, caller removes them; parameters at `8+4*(nargs-1-slot)(a5)`, variadic functions ascending | `CALL`, `slotAddress()` |
| indirect (`CALLIND`) | stack, plus argument 1 and 2 copied to d0/d1 (since #35), so both kinds of callee work up to three arguments | `CALLIND` |
| function as a value | `PUSHFN` points to `tc_<name>`, `PUSHFNEXT` to the external entry | `PUSHFN`, `PUSHFNEXT` |
| `main` | the backend emits a register entry `main:` that calls `tc_main` | main wrapper, `startup/q9_start.a` |

Consequences in the library (`Q9-QCLIB/68k`):

- 85 generated register entries for the C functions of `common/` (`adapters.list`,
  `tools/gen_adapters.py`, nine `src/adp_*.a`); a C file in `68k/src` that calls a `common/`
  function needs such an entry too (trap found in #41).
- 44 functions in 12 C files take an argument frame (`int *a`) and are reached through
  hand-written assembler wrappers (`file.a`, `printf.a`, `mem.a`, `extra_*.a`; 64 calls of
  `tc_` functions from assembler).
- The assembler leaf functions (`_os_*`, string and memory routines) already have the register
  convention and stay as they are.

Not affected: the x86 and ARM64 backends and the IR. The change lies in the 68k backend and in
the 68k library; `-largedata` keeps its function table (a4) and the extern wrapper.

## 2. Target

- Every function emitted by the 68k backend is entered with the register convention: the same
  d0:d1 byte window and stack order as `CALLEXT` today, result in d0 (d0:d1 for `double`).
- Every call, internal or external, is generated like `CALLEXT` today.
- The prologue of a function copies its register arguments into their parameter slots;
  parameters from the stack are read in the order of the reference system.
- Variadic functions get the layout the reference compiler uses (see step 1).
- The library loses `adapters.list`, the generator, the `adp_*.a` files and the hand-written
  wrappers; the frame functions get ordinary prototypes.
- Objects of QCC and of the reference compiler can be linked together in both directions.

## 3. Steps

Each step is a PR of its own and passes the tests of section 4 before the next one starts.

| # | Step | Content | Size |
|---|---|---|---|
| 1 | Measure the reference | Compile small probes with the reference compiler (`xcc` of the reference tool chain under Wine, `q9_ref_run`) and disassemble them: 1 to 4 arguments with `int`/`double` mixed, a variadic function and its caller, struct argument and struct result, function pointer, `char`/`short` arguments. Result: an ABI description `docs/ABI_68K.md` (EN/DE) | small |
| 2 | Backend behind a switch | Option `-regabi` in `qir68k`: prologue copies d0/d1, `CALL`/`CALLP` like `CALLEXT`, `PUSHFN` and names without `tc_`, no main wrapper; the old mode stays the default | medium |
| 3 | Variadic functions | Prologue and `VAARG` with the layout measured in step 1 | medium |
| 4 | Library, common part | Build `common/` with `-regabi`, remove the adapters group by group | medium |
| 5 | Library, frame functions | Rewrite the 44 frame functions with ordinary prototypes, delete the hand-written wrappers | medium |
| 6 | Compatibility proof | Link a QCC object with a reference-compiled object, calls in both directions (with `double` and a variadic function), run on the target | small |
| 7 | Whole chain | Self-translation, byte-identical tools on the 68030, all Q9-Tools (build, start, function test) | medium |
| 8 | Switch over | `-regabi` becomes the only mode, the old code paths and the switch go, documentation and SDK staging updated | small |

## 4. Tests for every step

- `Q9-PARSEC/runtests.sh` (68k simulator cases in both modes while the switch exists)
- golden files of the library (`make test`)
- target tests against the host libc (`tests/libc68k.sh`, all sources)
- `qcpp_68k.sh`, `ql68_68k.sh`, `qccb_68k.sh` byte-identical, `tools/test_selfhost_build.sh`
- from step 4: the start and function test of all Q9-Tools

## 5. Risks

- `-largedata`: internal calls go through the function table, external ones through the extern
  wrapper; both must keep a3/a4 right with the new entry.
- `double` arguments and results: the byte window must match the reference exactly (step 1).
- Self-translation: the compiler itself is built with the new convention; a fault shows up only
  in the next generation of the tools, hence the byte-identical checks.
- Name clashes: without the `tc_` prefix an own function shares the name space with the
  library, as in the reference system.
- Coordination: another session works on the ARM64 backend; the IR must not change, or the
  change has to be agreed first.
- The SDK has to be staged again after step 8; every tool is rebuilt.

## 6. Decisions

The questions that were open when the plan started, with the answer that was implemented:

1. Function names: `tc_` is dropped, without an alias; a QCC function has its plain C name, as in
   the reference system. Internal names of the backend keep their prefix (runtime helpers such
   as `tc_mul_i32`, globals `tc_g_<name>`, driver stubs `tc_drv_<name>`).
2. `static` functions: the same register convention, because a function pointer can leave the
   object.
3. Old mode: the default until step 5, selectable until step 7, removed in step 8.
4. x86 and ARM64: not part of this plan; a plan of its own when objects of their reference
   systems have to be linked.

## 7. Result

### 7.1 Steps

| # | Step | PR | Result |
|---|---|---|---|
| 1 | Measure the reference | #68 | `docs/ABI_68K.md` (EN/DE), `tools/abi68k_probe.sh` with six probes |
| 2 | Backend behind a switch | #69 | `qir68k -regabi`, `qcc --regabi` |
| 3 | Variadic functions | #70 | named parameters in the window, every `...` argument on the stack |
| 4 | Library, common part | #71 | `common/` with the register convention, 85 generated adapters removed |
| 5 | Library, frame functions | #72 | 44 frame functions with ordinary prototypes, the hand-written wrappers removed; `CALLEXT` puts every `...` argument on the stack |
| 6 | Compatibility proof | #73 | QCC and reference objects linked together, calls in both directions on the 68030 |
| 7 | Whole chain | #74 | self-translation byte-identical on the 68030, the SYSTEM group of Q9-Tools built, started and tested |
| 8 | Switch over | #76 | the register convention is the only mode |

### 7.2 State after step 8

- `qir68k` enters every function of the default and the driver convention with the register
  convention; interrupt, trap and naked functions keep their own entry. The option `-regabi` of
  `qir68k` and `--regabi` of `qcc` are gone, and so are the `tc_` prefix of function names, the
  native `main:` wrapper and the old stack entry.
- The new `qir68k` gives byte-identical output to the step 7 `qir68k` with `-regabi`; the
  library (`qclib.l`, every member, `q9_start.r`) is unchanged by step 8.
- Every function whose body uses the FPU saves fp0/fp1 on entry, as the reference does. The
  emulator needs the `FMOVEM` fix of Q9-Flux #10 for this: without it a process switch with FPU
  context overwrote the vector table, and FPU programs hung (`Qfree /dd` more than 240 s, with
  the fix 1.4 s).
- Differences to the reference that remain (`docs/ABI_68K.md`, section 11): structures by value
  and structure results, a 4-byte `float`, `char`/`short` arguments on the stack, `double`
  parameters and results of QCC functions called from reference code, and globals named in the
  other object.

### 7.3 Open after the merge

- SDK staging: rebuild the host tools and the library and put them into the SDK, update the
  submodules Q9-QCC and Q9-Flux (with #10), rebuild every Q9-Tools module and the image. Objects
  that QCC built in the old mode (without `-regabi`) cannot be linked with the new ones.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
