# Known QCC bugs and gaps

*German version: [KNOWN_BUGS_de.md](KNOWN_BUGS_de.md)*

Status: 2026-12-02. Each entry was checked with `qcir` and `tools/qccvm.py`. A **silent**
failure means that `qcir` ends with `FAIL` or produces a wrong result without a message;
these are the most urgent.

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
| 14 | Library call inside a callback that the library calls (68k target, program built with `--largedata`) | `qsort(t, 3, sizeof(char *), cmp)` where `cmp` calls `strcmp` or `strlen` | the program ends without a message at the first comparison; the same call from `main` works, a callback without library call works | **silent** |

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

**14 Library call in a callback.** Found 2026-12-02 with the qsort test of the 68k library; it
also happens with the library from before the move to `Q9-QCLIB`. Entry 14 was checked in the
emulator, not with `qccvm.py`: the same program built without `--largedata` works (the Q9
tools are built that way, Qqsort sorts correctly). The large data model reaches functions
through the tables in a3/a4. Workaround: build without `--largedata`, or compare without
library calls in the callback (the target tests of the library use `-largedata`).

**10 Member access on a cast.** `((T *) p)->a` ends silently with `FAIL`. Workaround: a
pointer variable, `T *q = (T *) p; q->a`.

## Fixed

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
