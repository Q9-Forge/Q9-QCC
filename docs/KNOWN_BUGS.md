# Known QCC bugs and gaps

*German version: [KNOWN_BUGS_de.md](KNOWN_BUGS_de.md)*

Status: 2026-12-08. Each entry was checked with `qcir` and `tools/qccvm.py`. A **silent**
failure means that `qcir` ends with `FAIL` or produces a wrong result without a message;
these are the most urgent. Since 2026-12-04 a `FAIL` at least names the place: qcc reports
`file:line: syntax error near '...'` for the source file. It still gives no reason, so these
entries stay **silent**.

| # | Construct | Reproducer | Result | Kind |
|---|---|---|---|---|
| 6 | `static struct` as local variable | `static struct S s;` in a function | message "static struct locals not yet supported" | reported |
| 7 | `++`/`--` on an element through a pointer | `p[1]++` with `int *p` | message | reported |
| 8 | Static locals of the same name in two functions | `int f(void){ static int c; return c; } int g(void){ static int c; return c; }` | message "duplicate global 'c'" | reported |
| 9 | typedef of a struct defined later | `typedef struct V V; struct V { int a; };` | message "unknown struct or union 'V'" | reported |
| 11 | `sizeof` with a non-constant index | `sizeof(p[i++])` | message "unknown function 'sizeof'" | reported |
| 12 | Static local with a constant at the start of a longer initializer | `static int x = 5 + 3;` in a function | `FAIL` (the number alone matches the constant alternative, which does not backtrack) | **silent** |
| 23 | Self-reference inside a structure typedef | `typedef struct N { struct N *next; } N;` | message "unknown struct or union 'N'" | reported |
| 26 | `stdlib.h` declares the memory functions without `void *` | `free(p)` with `struct S *p` | message "argument expects char*, got struct S*": `malloc`/`calloc`/`realloc` return `char *`, `free`/`realloc` take `char *` (C89: `void *`) | reported |
| 29 | Member of an indexed member through a pointer | `o->syms[i].name = x;`, `strcmp(o->syms[i].name, n)`, `&objs[i].syms[k]` | message "chained member access is not supported in this form"; `&a[i].m[k]` ends with `FAIL` | reported |
| 31 | Pointer cast to `long long` | `(long long)p` | 68k/x86: message "cannot cast a pointer to long long"; workaround `memcpy(&v, &p, sizeof(p))`. Fixed on Q9-ARM64 (LP64, P2Q/Q2P) | reported |

## Notes

**8 Static locals of the same name.** A static local becomes a global variable under its
own name, so a second one of the same name in another function is a duplicate.
Workaround: different names.

**16–23 Found while compiling `qirarm64` with QCC (2026-12-03).** The backend source was
changed to work around them (`qcc_arm64_backend_c.cpp` 0.61): parallel arrays instead of
the CPU table (16, 17), `sizeof(ArenaChunk)` instead of `offsetof` (18), a flat argument
buffer (19), the two 32-bit halves printed directly (20), `sizeof(char *)` (21), `memcpy`
for structure assignments (22), the typedef after the structure (23) and `(char *)` casts
for `free`/`realloc` (26). Each workaround carries a comment with its number; remove it once
the entry is fixed. 16 and 17 are fixed since 2026-12-08 (see "Fixed").

**20, 28, 29 in qrarm64 and qlarm64.** Both tools keep 64-bit values in `int64_t` with the
helpers in `Q9-BACKEND-ARM64/include/q9_rof64.h` (`I64_LOW32`, `I64_SHR1`, `U32_TO_I64`, …),
parse numbers themselves instead of `strtoll`, and use an intermediate pointer for
`p->a[i].m` (29). `LL`/`ULL` work since 2026-12-05 (28). Once QCC also has
`unsigned long long` (20, since 2026-12-08), the helpers can go back to `uint64_t`; this is
still open.

**22 Structure assignment through a pointer.** Affects every backend and is silent.
Workaround: `memcpy(&a[i], &s, sizeof(s))`. Reproducer with the expected output:
`F *a = calloc(4, sizeof(F)); a[0] = *p; printf("%s", a[0].name);` prints nothing instead of
the name.

## Fixed

- **Umlauts and other UTF-8 text in string literals** (2026-12-30): `"ä"` was a syntax error,
  because the grammar only read bytes up to `~`. Bytes from 0x80 on are now taken as they are,
  so `sizeof("ä")` is 3. A character constant holds one byte, `'ä'` stays an error. Tests:
  `make test` in `q9-qcir`, `runtests.sh`, `Q9-QCLIB/arm64/tests/utf8_string.c` on Q9.
- **Local array without a size** (2026-12-30): `char a[] = "abc";` and `int n[] = { 1, 2 };` in
  a function were reported as "array size must be positive"; only global and static arrays took
  their size from the initializer. Tests as above. An open first dimension of a local array with
  several dimensions (`int m[][2]`) is still reported.
- **Stack arguments through a static buffer** (2026-12-17, 68k kernel with QCC): calls with
  stack arguments to external functions (`CALLEXT`) and calls with a type signature (`long
  long`/`double` by value) took the arguments into the shared buffer `tc_extcall_tmp` and pushed
  them back from there. That is not reentrant: a process preempted in between (the 68k kernel
  is preemptive inside service calls) got the arguments of another one. qir68k 0.82 reorders
  them on the machine stack itself. Tests: `tests/test_callwindow.sh`,
  `tests/test_regabi_interop.sh` (39 cases in 2 modes).
- **`--*p` and `++*p` without parentheses** (2026-12-17, Q9-OS #111): the prefix form through a
  pointer was a syntax error (`syntax error near '*p;'`); only `--(*p)` was accepted. It is now
  the same as `--(*p)` (same IR). Test: `make test` in `q9-qcir`. Found in `q9sh`.
- **qcir read at most 512 KB of input** (2026-12-17, regression of the fix above): the parser
  was regenerated with an outdated Parsec build, whose `main` had a fixed input buffer and no
  `--help`; the 68k build of qcir (`qcc_p.c`, 600 KB preprocessed) failed with `syntax error at
  end of input`. Regenerated with Parsec built from the current source, `--help` restored (it is
  not part of Parsec). Test: `make test` in `q9-qcir` parses a 600 KB input.
- **`bsr` beyond 32 KB in qr68** (2026-12-17, Q9-OS #111): a call to a run-time helper in the
  same file (`tc_mod_i32` ...) more than 32 KB away ended with "branch too far for the word
  form". qr68 0.34 emits a position-independent 26-byte far call sequence instead (no `bsr.l`
  on the 68000). Test: `tests/golden.sh` (`farbsr`, `farbsr_b`).
- **19 and pointers to arrays** (2026-12-08, branch `feature/qcc-dynamic-tables`): `T (*p)[N]`
  as a global variable (before: `FAIL`); `p[i]` with fewer indexes than dimensions is the
  address of row i (before: a load of one element with the element type, which is also 19 for a
  two-dimensional parameter `char b[8][32]`); `p[i] + 1` steps by the row that is left; rows of
  structures with a member access (`p[i][j].a`, also as an assignment target); a row as an
  assignment target and too many indexes are reported. Tests: `Q9-QCLIB/68k/tests/ptrarray.c`
  (68030 emulator, identical to the host), eight checks in `runtests.sh`.
- **37 and smaller limits** (2026-12-08, branch `feature/qcc-small-limits`): an array of
  pointers indexed twice, `u[1][0]`, read and as an assignment target (37); floating-point literals with the suffixes
  `f`/`F` (float, rounded with `FROUND`) and `l`/`L`, and with a leading dot (`.5`); string
  literals longer than 256 bytes (decoded into growing buffers), also adjacent literals as the
  initializer of a global; compound literals with run-time values in their items
  (`(struct S){ .x = i + 1 }`, calls, nested literals); `unsigned int` <-> `double` without a
  sign (4294967295U used to become -1.0; now `U2Q`/`Q2D` and `D2Q`/`Q2I`). Tests:
  `Q9-QCLIB/68k/tests/limits.c`, `clit.c` 0.12 (68030 emulator and ARM64 QEMU, identical to the
  host compiler).

- **32 `long long` and `double` by value** (2026-12-08, branch `feature/qcc-ll-dbl-byvalue`):
  on 68k and x86 these parameters and results no longer go through the global buffers
  `__llArg_N`, `__dblArg_N`, `__llRet` and `__dblRet` (defined in every object file, not
  reentrant). A QCC function that is not variadic and a function pointer take them by value:
  68k by the byte window of the ABI (d0:d1 or the stack, result in d0:d1), x86 through the
  caller's stack (result in edx:eax). The IR carries the type signature as in LP64 (see
  IR_OPCODES.md). Only variadic QCC functions keep the buffers. Along the way: an argument of
  a call through a function pointer is converted to the parameter type (`qf(300)` with a
  `long long` parameter), and the 68k library compiles `llabs`/`strtoll`/`strtoull` like ARM64.
  Tests: `Q9-QCLIB/68k/tests/byvalue.c` (68030 emulator and ARM64 QEMU, identical to the host),
  `Q9-QCLIB/x86/tests/int64.c` checks 23-26 (QEMU).

- **1, 2, 3, 10, 18, 21 Forms that failed silently** (2026-12-08, branch `feature/qcc-silent-bugs`):
  the comma operator as a statement, `i = 1, j = 2;` and `i++, j--;` (1; a statement form of its
  own after `assignStmt`, so the assignment actions stay unchanged); function pointers as global
  variables, also `static` and with an initializer (2), and as structure fields (3), both also
  with `const` before the return type; member access on a parenthesized expression,
  `((struct S *)p)->a`, `(*q).a`, also as an assignment target and on bit fields (10);
  `offsetof(type, member)` built in like `sizeof`, also through embedded structures `a.b` (18);
  `sizeof(const char *)`, `sizeof(volatile int)` and `sizeof(const T)` with a typedef name (21).
  Tests: `Q9-QCLIB/68k/tests/kbsilent.c` (68030 emulator and ARM64 QEMU, identical to the host
  compiler).

- **13, 16, 17, 34 Initializers and enumerations** (2026-12-08, branch `feature/qcc-c99-pkg3-init`,
  package 3 of the C99 work): `enum { A, B, };` (no tag, trailing comma) and enumerator values as
  integer constant expressions (`1 << 3`, `A + 1`, `'x'`, `sizeof`) (13); global arrays of
  structures with nested lists, `[i] = { .. }` designators and flat lists (16); integer constant
  expressions as initializers of globals, list elements and static local lists (17); address
  constants `&v`, `&t[i]`, array and function names for pointers, pointer arrays and pointer fields
  of structures on 68k and ARM64 (34). String literals and addresses in structure fields use the
  new IR opcode `GINITADDRAT`; qir68k writes such blocks with `dc.b`/`dc.l` into the initialized
  vsect, qrarm64 accepts `.quad sym+N`. Still open: the x86 back end (no data initializers of this
  kind), struct and array fields inside an initializer list, KNOWN_BUGS 12 (static local with an
  expression). Tests: `Q9-QCLIB/68k/tests/c99init.c` (68030 emulator and ARM64 QEMU, identical to
  the host compiler), qcir smoke cases, qccvm cases in `runtests.sh`.

- **20, 38, 39 `unsigned long long`, `long long` arguments of extern calls, unsigned widening**
  (2026-12-08, branch `feature/qcc-c99-pkg2-ull`, package 2 of the C99 work): `unsigned long
  long` (and `unsigned long` in LP64) is the base type `Q`; comparison, division, remainder and
  right shift use `QCMPU*`, `QUDIV`, `QUMOD`, `QUSHR`, the conversions `UQ2D`/`D2UQ`, and an
  `unsigned int` widens with `U2Q` (zero extension; 39). `CALLEXT` gives a `long long` the width
  8 in ILP32, so `printf("%lld", v)` works on 68k (38). qir68k got an unsigned 64-bit division
  (divisors of 2^63 and more) and full-range `D2Q`/`D2UQ`. `uint64_t` is `unsigned long long`
  on 68k and x86 now; since 2026-12-08 the x86 back end computes with 64 bits as well (the x86
library still has no strtoll/strtoull/llabs, it has no errno yet). Still open:
  `long long` parameters and results of QCC functions still go through buffers on 68k/x86 (32).
  Tests: `Q9-BACKEND-68K/q9-qir68k/tests/test_int64.sh`, `Q9-QCLIB/68k/tests/c99.c` (68030
  emulator and ARM64 QEMU, identical to the host libc), qcir smoke cases.

- **Native compile in the ARM64 guest: qcir faulted** (2026-12-05, branch `feature/arm64-lp64`):
  `qcc -o /dd/CMDS/nativehello /dd/nativehello.c` ended with "qcc: qcir failed" (exit 4) after
  qcpp. Both causes are alignment faults (user code runs with strict alignment): on main the
  ILP32 structure layout puts 8-byte pointers at 4-byte offsets (24/27, fixed by LP64); on the
  LP64 branch a structure of under 8 bytes by value was loaded with one 8-byte `ldr` from its
  4-byte copy buffer (`__structArg_*`/`__structRet_*`, now rounded up to 8 bytes). Also qirarm64
  and qrarm64 could not be built by QCC any more (tags `C`/`H` missing in `isNumWord`, chained
  assignments). Tests: `tools/test_native_arm64.py`, ABI case `call_rev_rgba`.
- **`float` was a `double`** (2026-12-05, branch `feature/arm64-lp64`): `sizeof(float)` was 8,
  so structures with `float` fields had another layout than in clang, and on ARM64 a `float`
  parameter went in a d register instead of an s register (ABI case `mixed_fp`). Now `float` is
  a 4-byte IEEE single in memory, computed as double (tag `f`, `LOADF`/`STOREF`, `LOADGF`/
  `STOREGF`, `GINITF`, `FROUND`, see `docs/IR_OPCODES.md`) on 68k (`fmove.s`) and ARM64
  (`fcvt`, s registers); stores, casts and `return` round to single precision. qclib `scanf`
  stores 4 bytes for `%f` and 8 for `%lf`. x86 has no floating point yet. Tests: `runtests.sh`,
  `tools/test_float_68k.sh` (68k target, 20 cases), the ABI test (38 of 38).
- **15, 36 Signed and unsigned `char`/`short`** (2026-12-05, branch `feature/arm64-lp64`): the IR
  had one tag each for `char` and `short`, and every backend zero-extended 1- and 2-byte loads,
  so `short s = -1` read as 65535 on all CPUs, and on ARM64 a callee did not extend narrow
  arguments. Now `short` (`h`) and `signed char` (new tag `C`) load sign-extended, `char`,
  `unsigned char` (`c`) and `unsigned short` (new tag `H`) zero-extended; new opcodes
  `LOADCS`/`STORECS`, `LOADLHU`/`STORELHU`, `LOADGCS`/`STOREGCS`, `LOADGHU`/`STOREGHU`,
  `NARROWCS`, `NARROWHU`; `NARROWH` now sign-extends. qcir, qccvm and the 68k, ARM64 and x86
  backends follow it (qrarm64 got `ldrsb`/`ldrsh`/`sxtb`/`sxth`). Plain `char` stays unsigned, as
  on ARM64. Tests: `runtests.sh` (qccvm and the native ARM64 short test), `tools/test_short_68k.sh`
  (68k target, 15 cases), the ABI test case `narrow_args`.
- **24, 27, 28, 33, 35 and 31, 32, 34 on ARM64: data model LP64 / AAPCS64** (2026-12-05, branch
  `feature/arm64-lp64`): `qcc.conf` sets `datamodel=LP64` for Q9-ARM64, qcc puts `#defmodel LP64`
  in front of the source, and qcir then translates as clang does on ARM64. `long`, `size_t`,
  `ptrdiff_t` and `intptr_t` have 64 bits (24 with natural alignment and tail padding, 27);
  `long long`, `double` and structures are passed and returned by value after AAPCS64 (x0..x7,
  d0..d7, HFA, x8 buffer), described by a type signature on FUNC and the calls (32 on ARM64);
  variadic functions use the AAPCS64 `va_list` (33, also `vfprintf`/`vprintf`/`vsprintf`);
  integer literals above 32 bits and with `LL`/`ULL` are 64-bit constants (28; they used to be
  cut silently); a global pointer initialized with a string or an address lands in `.data`
  (35, 34 for single pointers); `long`/pointer casts (31 on ARM64). The IR for 68k and x86 is
  unchanged. Test: `Q9-BACKEND-ARM64/tests/abi_mixed`, 38 of 38 cases with 15/36 and the 4-byte `float`.
- **22 Structure assignment through a pointer or an index** (2026-12-05): `*p = s`, `q[i] = s`
  with a pointer `q` and `p->inner = s` stored the source address with one 4-byte store instead
  of copying the structure, and `q[i]` moved by 4 bytes instead of the structure size. tcAssignStore
  now copies through the scratch globals for every indirect structure target, and indexed targets
  through a pointer use the element size (tcEmitElemIndexStep). The self-translated qcir had the
  bug in `tcSizeofIndexStep` (`*t = tcPointee(*t)`). Tests: three `tc_check68` cases in
  `runtests.sh` (68k simulator; qccvm keeps typed cells and cannot model the byte copy).
- **30 ARM64 `printf`: no `%l` and no floating point** (2026-12-04): two causes. The Q9-OS
  ARM64 kernel did not enable FP/SIMD for EL0 (`CPACR_EL1.FPEN`), so every `double` instruction
  ended the process (ESR class 0x7); it now enables it and keeps `fpcr`, `fpsr` and `q0`–`q31`
  in each process frame (Q9-OS). The formatter in `Q9-QCLIB/arm64/src/stdio_arm64.c` 0.12 now
  handles flags `- + space 0 #`, width and precision (also `*`), `hh h l ll L`, and
  `d i u o x X p c s n % e E f F g G`, with 64-bit digits and round half to even on exact
  ties. It reads `long long`/`double` arguments from their raw slot (33) and passes values by
  pointer internally (32). Checked: 16 printf cases identical to the host libc,
  `qoarm64 --stats` identical to the host.
- **25 ARM64: 32-bit stack value read as a pointer** (2026-12-03): `qirarm64` pushed a
  32-bit value with `str w0` and a pointer compare popped it with `ldr x1`; the upper half was
  stale stack, so `buf != NULL` in `printf` was true for a null pointer (data abort at
  `0x724200000000`). `push()` now stores the X register (a write to a W register clears the
  upper half). Checked: `q9-qirarm64/tests/run_tests.sh` 10/10 with the new case 10 (fails
  without the fix), `qoarm64` tests 2/2, and in the Q9 ARM64 image the chain qcpp, qcc_p,
  qirarm64, qoarm64 built by QCC gives output byte-identical to the host for `qoarm64.c`.
- **putchar bypassed the library** (2026-12-03): `putchar` was always the built-in output,
  which writes the byte to path 1 as is. On a terminal a CR line end therefore came without LF
  (`dir` left the prompt on its last line), and a reopened stdout was ignored. A program that
  declares `putchar` (stdio.h) now calls the library; only an undeclared `putchar` stays
  built in (test programs). Checked: `runtests.sh` (IR choice), the bytes on the target
  terminal (`\r\n`), the target tests strtol and time identical to the host.
- **Struct field passed by value** (2026-12-03, found through the Q9 network tools): a field
  that is itself a struct (`s.a`, `p->a`, `g.a`, `s.t[i]`) was read with `LOADIND`, so its
  first word served as the address of the copy. `inet_ntoa(sa.sin_addr)` printed `0.0.0.0` or
  ended with a bus error (`ping`, `ifconfig`); a struct assignment from such a field was wrong
  too. A struct value is now its address. Checked: five cases in `runtests.sh` on the 68k
  simulator (wrong code gives 0), the target test `Q9-QCLIB/68k/tests/inet.c` identical to the
  host libc, qcpp, ql68k and qccb byte-identical on the 68030, self-translation 5/5.
- **14 Library call in a callback** (2026-12-03): under `-largedata` every library call goes
  through an extern wrapper, which kept the return address of its call site in d7 while the
  library function ran. A callback that called the library again (`qsort` -> `cmp` -> `strcmp`)
  overwrote d7, and the outer call later returned into the callback; the program ended without a
  message. The wrapper now keeps the return address on a small stack of its own
  (`tc_extret_stk`, 64 levels; a full stack ends the program with QErr$StkOvf) and touches only
  a1/a2. Checked: the target test `Q9-QCLIB/68k/tests/callback.c` (qsort and bsearch, three
  nesting levels) is identical to the host libc and fails with the old backend; `runtests.sh`
  checks the shape of the wrapper; qcpp, ql68k and qccb run byte-identical on the 68030.
- **4 Integer suffix `U`** (2026-12-01): `tc_number` read the suffix behind the number
  instead of in it. Constants with `U` and constants beyond `int` (`0x80000000`) are now
  `unsigned int`; `-1 < 0U` gives 0. Checked with `qccvm.py` and the 68k simulator
  (`runtests.sh`); the run on the target system is still open. `0U` is no longer a null
  pointer constant, `p == 0U` is reported.
- **5 Initializer list on a static local array** (2026-11-30), since 2026-12-01 also a
  string (`static const char m[] = "abc";`).

## Rule

A bug counts as fixed when the whole chain works: QCC frontend → IR → `qccvm.py` →
backend → target system, with a test in `runtests.sh` whose expected value tells the
right result from the typical wrong one.
