# Known QCC bugs and gaps

*German version: [KNOWN_BUGS_de.md](KNOWN_BUGS_de.md)*

Status: 2026-11-30. Each entry was checked with `qcir` and `tools/qccvm.py`. A **silent**
failure means that `qcir` ends with `FAIL` or produces a wrong result without a message;
these are the most urgent.

| # | Construct | Reproducer | Result | Kind |
|---|---|---|---|---|
| 1 | Comma operator as a statement | `i = 1, j = 2;` | `FAIL` | **silent** |
| 2 | Function pointer as global variable | `int (*gfp)(int);` at file scope | `FAIL` | **silent** |
| 3 | Function pointer as structure field | `struct S { int (*fp)(int); };` | `FAIL` | **silent** |
| 4 | Integer suffix `U` in comparisons | `-1 < 0U` | 1 instead of 0 | **silent, wrong result** |
| 5 | Initializer list on a static local array | `static int a[3] = {1,2,3};` in a function | `FAIL` | **silent**, fixed by the pending qcir extension |
| 6 | `static struct` as local variable | `static struct S s;` in a function | message "static struct locals not yet supported" | reported |
| 7 | `++`/`--` on an element through a pointer | `p[1]++` with `int *p` | message | reported |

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

**4 Integer suffixes.** `U`, `L`, `UL` and `LU` are read as part of the number, but the
value keeps the type `int`; the unsigned conversion rules of C are not applied.

**5 Static local arrays.** Static local arrays without initializer work. The qcir
extension (`for` init with `++`/`--`, `* const`, initializer list on a static local) is
checked and waiting for release.

## Rule

A bug counts as fixed when the whole chain works: QCC frontend → IR → `qccvm.py` →
backend → target system, with a test in `runtests.sh` whose expected value tells the
right result from the typical wrong one.
