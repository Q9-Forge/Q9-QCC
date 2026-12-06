# Q9-QCLIB – C libraries of the Q9 tool chain

German version: [README_de.md](README_de.md)

The C libraries for all target CPUs live here. Code that is the same on every CPU is written
once; each CPU keeps only what really differs.

| Directory | Content |
|---|---|
| `common/` | C code shared by all CPUs, with ordinary prototypes and without CPU switches |
| `68k/` | 68k library `qclib.l`: system call wrappers and fast string routines in assembler, start code `q9_start.r`, CPU-specific C, build and tests |
| `x86/` | x86 library: system service layer and CPU-specific C (not buildable yet, see its README) |
| `arm64/` | placeholder for the ARM64 library |

The public headers stay in `Q9-DEFS/include`.

## Status

- The 68k library moved here unchanged from `Q9-BACKEND-68K/q9-qclib`; its build, golden
  files and target tests are the same.
- `common/` holds the functions shared so far: `search.c` (`qsort`, `bsearch`) and `ctype.c`
  (classification, `tolower`, `toupper`) and `stdlib.c` (`strtol`, `strtoul`, `atoi`, `atol`,
  `abs`, `labs`; 68k keeps its assembler `atoi`, `atol`, `abs`, `labs`), `string.c` (`strlen`,
  `strcmp`, `strcpy`, `strtok`, `memcpy` and others) and `string_more.c` (`strncat`, `strspn`,
  `memcmp`, `memmove`, `bzero` and others; only x86, 68k has them in assembler)
  and `inet.c` (`htonl`, `htons`, `ntohl`, `ntohs`, `inet_addr`, `inet_ntoa`; new on 68k)
  `xdr.c` (XDR memory streams; new on 68k)
  and `time.c` (`gmtime`, `mktime`, `asctime`, `strftime` and others; `time()` stays per CPU).
  Further
  groups
  follow one by one, each checked on 68k against the golden files and the host C library.
- On 68k, programs call the library through the register ABI (arguments in `d0`, `d1`, then
  on the stack). Since step 4 of `docs/PLAN_REGISTER_ABI.md` the C files of `common/` are
  built with `qir68k -regabi`: every function is entered with this convention under its own
  name, so programs built with or without `qcc --regabi` and the C files of `68k/src` call it
  directly; the former generated adapters (`adapters.list`, `gen_adapters.py`,
  `src/adp_*.a`) are gone. The library block of `68k/q9makefile` is written by `68k/tools/gen_q9makefile_block.py`
  from the member order of the Makefile.

## Build

```sh
make -C 68k          # build/qclib.l and build/q9_start.r
make -C 68k test     # golden files
```

With `qmake`, the top-level `q9makefile` walks `Q9-QCLIB` after the 68k back end.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
