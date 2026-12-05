# Known QCC bugs and gaps

*German version: [KNOWN_BUGS_de.md](KNOWN_BUGS_de.md)*

Status: 2026-12-03. Each entry was checked with `qcir` and `tools/qccvm.py`. A **silent**
failure means that `qcir` ends with `FAIL` or produces a wrong result without a message;
these are the most urgent. Since 2026-12-04 a `FAIL` at least names the place: qcc reports
`file:line: syntax error near '...'` for the source file. It still gives no reason, so these
entries stay **silent**.

| # | Construct | Reproducer | Result | Kind |
|---|---|---|---|---|
| 1 | Comma operator as a statement | `i = 1, j = 2;` | `FAIL` | **silent** |
| 2 | Function pointer as global variable | `int (*gfp)(int);` at file scope | `FAIL` | **silent** |
| 3 | Function pointer as structure field | `struct S { int (*fp)(int); };` | `FAIL` | **silent** |
| 6 | `static struct` as local variable | `static struct S s;` in a function | message "static struct locals not yet supported" | reported |
| 7 | `++`/`--` on an element through a pointer | `p[1]++` with `int *p` | message | reported |
| 8 | Static locals of the same name in two functions | `int f(void){ static int c; return c; } int g(void){ static int c; return c; }` | message "duplicate global 'c'" | reported |
| 9 | typedef of a struct defined later | `typedef struct V V; struct V { int a; };` | message "unknown struct or union 'V'" | reported |
| 10 | Member access on a parenthesized cast | `((struct S *) p)->a` | `FAIL` | **silent** |
| 11 | `sizeof` with a non-constant index | `sizeof(p[i++])` | message "unknown function 'sizeof'" | reported |
| 12 | Static local with a constant at the start of a longer initializer | `static int x = 5 + 3;` in a function | `FAIL` (the number alone matches the constant alternative, which does not backtrack) | **silent** |
| 13 | Enumeration without a tag | `enum { E = 3 };` | `FAIL` | **silent** |
| 15 | Signed `short`/`char` read from memory | `short s; short *p = &s; s = -1;` then `*p`, or a `short` struct field | 65535 instead of -1: the IR tags `h`/`c` do not tell signed from unsigned, the 68k backend zero-extends every 1- and 2-byte load | **silent** |
| 16 | Initializer list for an array of structures | `typedef struct { const char *n; int f; } P; static const P t[] = { {"a", 1}, {"b", 2} };` | message "nested initializer list is not supported for this array in this version"; a flat list `{ "a", 1, "b", 2 }` is refused as well | reported |
| 17 | Operator expression in an array initializer | `static const int f[] = { 0, 1 \| 2 };` | `FAIL`; plain numbers work (`{ 0, 3 }`) | **silent** |
| 18 | `offsetof` | `offsetof(struct S, m)` | not in `stddef.h`; the usual definition `((size_t)&((T *)0)->m)` fails because of 10 | reported |
| 19 | Two-dimensional array as a parameter | `void f(char b[8][32]) { g(b[i]); }` | `b[i]` has type `char` instead of `char *` ("argument expects char*, got char") | reported |
| 20 | `unsigned long long` | `unsigned long long v = 1;` | `FAIL`; `long long` works | **silent** |
| 21 | `const` in a type name | `sizeof(const char *)`, `sizeof(const char)` | `FAIL`; `sizeof(char *)` works | **silent** |
| 23 | Self-reference inside a structure typedef | `typedef struct N { struct N *next; } N;` | message "unknown struct or union 'N'" | reported |
| 24 | ARM64: structure size without tail padding | `struct { char *p; int a, b, c; }` | `sizeof` 20 instead of 24 (clang): arrays of such structures differ from the C library and from clang code | **silent** |
| 26 | `stdlib.h` declares the memory functions without `void *` | `free(p)` with `struct S *p` | message "argument expects char*, got struct S*": `malloc`/`calloc`/`realloc` return `char *`, `free`/`realloc` take `char *` (C89: `void *`) | reported |
| 27 | ARM64: `long` and `long long` differ from clang | `sizeof(long)`; a `long long` argument or result | `long` is 4 bytes (clang on ARM64: 8); `long long` goes by pointer and comes back through the global `__llRet` instead of in `x0`: structures with `long`, `printf("%ld")` and calls with `long long` between QCC and clang code do not match | **silent** |
| 28 | Integer suffix `LL`/`ULL` | `long long v = 5LL;` | `FAIL`; without the suffix (`(long long)5`) it works | **silent** |
| 29 | Member of an indexed member through a pointer | `o->syms[i].name = x;`, `strcmp(o->syms[i].name, n)`, `&objs[i].syms[k]` | message "chained member access is not supported in this form"; `&a[i].m[k]` ends with `FAIL` | reported |
| 31 | Pointer cast to `long long` | `(long long)p` | message "cannot cast a pointer to long long"; workaround `memcpy(&v, &p, sizeof(p))` | reported |
| 32 | `long long` and `double` parameters and results go through globals | `static int f(long long v)` in two object files of one program | `qlarm64: duplicate global symbol: __llArg_0` (also `__dblArg_N`, `__llRet`); the globals also make such functions non-reentrant. Workaround: pass a pointer | reported |
| 33 | ARM64: variadic `long long`/`double` in two conventions | `printf("%lld", x)` | an external call (`CALLEXT`) passes the value in its 8-byte slot (a `double` in a general register, AAPCS64 wants `v0`), but `va_arg(ap, long long)` expects QCC's internal pointer and dereferences the value | **silent** |
| 34 | Address constant in an initializer | `int v; int *p = &v;`, `int *q = &t[1];`, `int *r = t;`, `fnptr f = add;`, also in array and structure initializers | `file:line: syntax error near '= &v;'`; only string literals are accepted. Found by the mixed ABI test (`Q9-BACKEND-ARM64/tests/abi_mixed`, case `idref_data`) | reported |
| 35 | ARM64: pointer initialized with a string literal stays null | `static const char *s = "xyz";` | the string goes to `.data`, `s` to `.bss` without a relocation, so `s` is a null pointer at run time (with the MMU off, `s[2]` reads 0 instead of `'z'`). Found by the mixed ABI test, case `private_data` | **silent** |
| 36 | ARM64: narrow parameters are not extended by the callee | `int f(signed char c, short s)` called from clang code | AAPCS64 leaves the upper bits of a narrow argument unspecified, so the callee must sign- or zero-extend it; QCC uses the whole register: `-5` arrives as `251`, `-300` as `65236`. Found by the mixed ABI test, case `narrow_args` | **silent** |

## Notes

**1 Comma operator as a statement.** The comma operator in the `for` header works
(`for (i = 0, j = n; ...; i++, j--)`). A change that moved the assignment action from
`assignStmt` to `assignItem` made the statement form work and kept the suite green, but
broke the self-hosted compiler on the 68030: after a chained assignment the next simple
assignment lost its store. Smallest reproducer for that side effect:
`char a; char b; char c; int main(){ a = b = 0; c = 1; putint(c); }` prints 0 instead of
1 with the change. The cause lies in the interplay of the action log and backtracking
(see [PARSEC_ARCHITECTURE.md](../Q9-PARSEC/docs/PARSEC_ARCHITECTURE.md), section 5.3);
the change was withdrawn. `runtests.sh` keeps the cases that must stay correct.

**2, 3 Function pointers.** Local variables and parameters work (`int (*fp)(int);`).
Workaround for globals and structure fields: a typedef, `typedef int (*FP)(int); FP gfp;`.

**8 Static locals of the same name.** A static local becomes a global variable under its
own name, so a second one of the same name in another function is a duplicate.
Workaround: different names.

**10 Member access on a cast.** `((T *) p)->a` ends silently with `FAIL`. Workaround: a
pointer variable, `T *q = (T *) p; q->a`.

**16–23 Found while compiling `qirarm64` with QCC (2026-12-03).** The backend source was
changed to work around them (`qcc_arm64_backend_c.cpp` 0.61): parallel arrays instead of
the CPU table (16, 17), `sizeof(ArenaChunk)` instead of `offsetof` (18), a flat argument
buffer (19), the two 32-bit halves printed directly (20), `sizeof(char *)` (21), `memcpy`
for structure assignments (22), the typedef after the structure (23) and `(char *)` casts
for `free`/`realloc` (26). Each workaround carries a comment with its number; remove it once
the entry is fixed. Plan for 16 and 17: lay out the initializer data per field (padding,
pointers of the target size: 4 bytes on 68k and x86, 8 bytes on ARM64) and evaluate
constant expressions in initializers.

**20, 28, 29 in qrarm64 and qlarm64.** Both tools keep 64-bit values in `int64_t` with the
helpers in `Q9-BACKEND-ARM64/include/q9_rof64.h` (`I64_LOW32`, `I64_SHR1`, `U32_TO_I64`, …),
parse numbers themselves instead of `strtoll`, and use an intermediate pointer for
`p->a[i].m` (29). Once QCC has `unsigned long long` and `LL`/`ULL`, go back to `uint64_t`
and remove the helpers. `Q9-DEFS/include/stdint.h` defines no `uint64_t` until then.

**22 Structure assignment through a pointer.** Affects every backend and is silent.
Workaround: `memcpy(&a[i], &s, sizeof(s))`. Reproducer with the expected output:
`F *a = calloc(4, sizeof(F)); a[0] = *p; printf("%s", a[0].name);` prints nothing instead of
the name.

## Fixed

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
