# Mixed QCC/clang ABI test (Q9 ARM64)

*German version: [README_de.md](README_de.md)*

Acceptance test for LP64 and AAPCS64 in QCC: code from QCC and code from clang must call each
other and share data structures inside one Q9 ARM64 module.

## How it works

- `abi_cases.c` and `abi_idref.c` are compiled twice: by QCC with `-DABI_SIDE_QCC` (functions
  `q_*`) and by clang (functions `c_*`).
- The clang driver `abi_driver.c` runs every case on both sides with the same arguments and
  compares the raw 64-bit results; floating-point results are compared bit by bit.
- The `call_*` functions test calls from QCC code into clang code; the other cases test calls
  from clang code into QCC code, callbacks in both directions, structure layout, variadic
  functions, initialized private data and a global shared between both compilers.
- QCC code reaches the module through `qcc -S`; clang assembles it. The module is linked and
  packaged like the clang commands of the kernel build (`ld.lld`, `shared_program.ld`,
  `shared_module.build_shared` from `Q9-OS/kernel/kernel_arm64`).
- `run_abi_mixed.py` builds the kernel, boots it under QEMU with DriveWire RFM and runs each
  case as its own command, so a fault in one case does not hide the others.
- When QCC cannot compile `abi_idref.c`, `abi_idref_stub.c` stands in and the case
  `idref_data` is reported as not built.

## Running

```sh
python3 Q9-BACKEND-ARM64/tests/abi_mixed/run_abi_mixed.py            # all cases
python3 Q9-BACKEND-ARM64/tests/abi_mixed/run_abi_mixed.py add_long   # selected cases
```

Needs the built QCC tools (`qcc`, `qcpp`, `qcir`, `qirarm64`, `qoarm64`), LLVM (`clang`,
`ld.lld`, `llvm-nm`, `llvm-objcopy`, `llvm-readelf`), `qemu-system-aarch64` and the DriveWire
server next to the Q9-QCC checkout. `Q9_FORGE_ROOT` names the workspace when the checkout is
elsewhere (for example a worktree), `Q9_TOOLS_ROOT` the Q9-Tools checkout. `--keep` keeps the
work directory.

## Status

2026-12-05, before the LP64/AAPCS64 work: 5 of 38 cases passed. The failures matched the known
differences (`docs/KNOWN_BUGS.md` 22, 24, 27, 32, 33) and three new ones (34, 35, 36).

2026-12-05, branch `feature/arm64-lp64` (data model LP64, signed/unsigned `char`/`short`,
4-byte `float` in s registers): all 38 cases pass. Since then `rev_rgba`/`call_rev_rgba` (a
4-byte structure of chars by value) make 40; `call_rev_rgba` crashed with an alignment fault
until the copy buffers of structures were rounded up to 8 bytes.

`Q9_QEMU_EXTRA` passes extra QEMU options, for example `-d int,guest_errors -D qemu.log` to log
the exception of a crashing case (fault address, exception class).
