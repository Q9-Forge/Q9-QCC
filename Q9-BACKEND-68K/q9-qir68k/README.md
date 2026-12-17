# q9-qir68k – 68k backend

*German version: [README_de.md](README_de.md)*

`qir68k` translates Q9 stack IR (`.ir`) into Motorola 68000 assembly text
(`.s68k`).

Optimization, assembly and linking are separate tools:

```text
.ir -> qir68k -> .s68k -> qo68k -> qr68k -> .r -> ql68k -> module
```

The sources live under `src/`; `qcc_backend_peephole.c` is included by
`qcc_backend_c.cpp`.

Host build:

```sh
make -C Q9-BACKEND-68K/q9-qir68k
```

## Calling convention

Every function is entered with the register convention of the reference
system, the same one the C library `qclib` uses (`docs/ABI_68K.md`). It is the
only mode; the former option `-regabi` and the old stack convention were
removed in step 8 of `docs/PLAN_REGISTER_ABI.md`.

- Arguments 1 and 2 come in `d0` and `d1`, every further one on the stack,
  ascending from `4(a7)` at the entry. The caller removes its stack arguments.
- Variadic functions take only their named parameters in `d0`/`d1`; every
  `...` argument lies on the stack, also when `d1` is still free.
- The result comes back in `d0` (`d0:d1` for a `double` of the library).
- The callee keeps every register except `d0`: the entry saves `d1-d7/a0-a4`
  and, when the body uses the FPU, `fp0/fp1`.
- A function has its plain C name, without a prefix, so QCC objects and
  objects of the reference compiler call each other directly; `main` is
  entered by the C runtime like every other function. A function must not be
  named like a 68k register (`d0`, `a7`, `sp`, ...); the backend rejects it.
- Interrupt, trap and naked functions keep their own entry.

Internal symbols of the backend keep their prefix: runtime helpers
(`tc_mul_i32`, `tc_div_i32`, ...), globals (`tc_g_<name>`) and the entry of a
driver function (`tc_drv_<name>`).

## Target CPU

`-cpu=<cpu>` selects the target CPU: `68000` (default), `68010`, `68020`,
`68030`, `68040`, `68060` or `cpu32`. From the 68020 on (and CPU32) every
reference to a name outside this file uses the 32-bit forms, so a program or
module of any size links without a jump table:

- calls to functions of other files, to runtime helpers of another part
  (`-part` without `-runtime`), to external names (`CALLEXT`) and to `main` of
  another part become `bsr.l`;
- addresses of such functions and of globals of other files become
  `(name,pc)` instead of `name(pc)`.

Calls and addresses inside the file keep the short forms; `qr68k -m2` and above
makes a too far local branch long by itself. Assemble the output with
`qr68k -m<n>` (`-m3` for the 68030). Below the 68020 the output is unchanged.
This is what the 68k kernel needs: about 200 KB of code as a system module,
without a data area for the jump table of `ql68k -a`.

## Tests

- `tests/test_regabi.sh`: C programs on an emulated 68040 (Musashi), also
  with `-largedata` and `-peephole`; run by `Q9-PARSEC/runtests.sh`.
- `tests/test_regabi_interop.sh`: QCC and reference objects linked together,
  calls in both directions on the 68030 of the Q9-Flux emulator.
- `tests/test_cpu.sh`: `-cpu`: a three-part system module with 48 KB between
  the calls and their targets links with `-cpu=68030` (`qr68k -m3`) and fails
  with `-cpu=68000`; the default output is unchanged.
- `tests/test_callwindow.sh`: stack arguments of external and signature calls are
  placed on the machine stack, never through the static buffer `tc_extcall_tmp`
  (reentrancy).
- `tests/test_streaming.sh`: output of the streaming function reader against a
  baseline `qir68k`.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
