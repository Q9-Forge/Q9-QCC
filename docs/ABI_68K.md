# Calling convention of the 68k reference system

*German version: [ABI_68K_de.md](ABI_68K_de.md)*

Status: measured 2026-12-06 (step 1 of [PLAN_REGISTER_ABI.md](PLAN_REGISTER_ABI.md)). This file is
the specification for step 2 (`-regabi` in `qir68k`) and step 3 (variadic functions).

## 1. How it was measured

The probes in `Q9-BACKEND-68K/q9-qir68k/tests/abi_probes/` (`args.c`, `params.c`, `ret.c`,
`variadic.c`, `struct.c`, `regs.c`) are compiled with the C compiler of the reference tool chain to
assembler source (phase `ao`, after the peephole optimizer):

```sh
tools/abi68k_probe.sh /tmp/abi             # default options
tools/abi68k_probe.sh /tmp/abi0 -o=0       # no optimization: prologue copies d0/d1 into slots
tools/abi68k_probe.sh /tmp/abi30 -tp=68030,ld
```

Every probe calls `extern` functions, so that the optimizer cannot fold the call away. The rules
below were the same in all variants that were tried: default optimization and `-o=0`, `-tp=68000`,
`-tp=68000,fp` (floating point through library calls), `-tp=68000,sc`, `-tp=68030,ld`. The CPU and
data model options change only the code inside a function, never the convention. Separately compiled
objects were also linked with the reference linker (section 10).

## 2. Registers

| Register | Role at a call | Kept by the callee? |
|---|---|---|
| d0 | argument 1 (window byte 0-3); result | no, unless the function returns a structure and receives no argument in d0 |
| d1 | argument 2 (window byte 4-7); low half of a `double` result | **yes**, unless it carries an argument or the low half of the result |
| d2-d7 | free | yes |
| a0 | address of the result buffer of a structure result (hidden) | yes (also when it carries the buffer address) |
| a1-a4 | free | yes |
| a5 | frame pointer (`link a5,#-n`) when a function has stack parameters or locals | yes |
| a6 | static storage pointer of the process (globals as `name(a6)`) | never changed |
| a7 | stack pointer | yes |
| fp0-fp7 | free (the result does **not** go into an FPU register) | yes |

The rule is: **a function keeps every register except the ones that carry its arguments and its
result.** Callers rely on it. The probes show a caller that keeps a value in d1 across a call of a
one-argument function, in d0 and d1 across a call of a structure-returning function without
arguments, values in a0/a1/d2-d7/a2-a4 across calls, and fp0 across calls. A caller does not keep a
value in d0 across a call of a `void` function, so d0 counts as clobbered by every call except a
structure-returning one. A callee may change an argument register (d0/d1) that carried an argument,
without restoring it.

## 3. Arguments

### 3.1 Classes

| Type of the argument (after the prototype) | Size | Register window |
|---|---|---|
| `int`, `long`, `unsigned`, pointer, `enum` | 4 | yes |
| `char`, `unsigned char`, `short`, `unsigned short` (prototyped) | 4 | yes, narrow value (section 3.4) |
| `float` (prototyped) | 4 | yes, IEEE single, **not** promoted to `double` |
| `double` | 8 | yes, only as a whole (both halves) |
| structure or union by value (any size) | size rounded up to 4 | **never**; it also closes the window |
| argument of the `...` part of a variadic function | after default promotion | **never** (section 6) |
| argument of a call without prototype | after default promotion (`char`/`short` to `int`, `float` to `double`) | yes |

### 3.2 Register window

d0:d1 form one window of 8 bytes. The arguments are handed out in source order:

```
offset = 0; open = true
for each argument a (named arguments only):
    if a is a structure:                    open = false          -> stack
    elif open and offset + size(a) <= 8:    a goes to d0 (offset 0, a double takes d0:d1)
                                             or d1 (offset 4); offset += size(a)
    else:                                   open = false          -> stack
```

Once one argument goes to the stack, every later argument goes to the stack too, even if d1 would
still be free. A `double` never splits between d1 and the stack.

| Prototype | d0 | d1 | Stack (ascending from 4(a7) at entry) |
|---|---|---|---|
| `f(int a)` | a | - | - |
| `f(int a, int b, int c, int d)` | a | b | c, d |
| `f(char *p, long n)` | p | n | - |
| `f(double x)` | x high | x low | - |
| `f(int i, double x)` | i | - | x |
| `f(double x, int i)` | x high | x low | i |
| `f(int i, double x, int j)` | i | - | x, j |
| `f(double x, double y)` | x high | x low | y |
| `f(int i, float x)` | i | x (single) | - |
| `f(struct s8 s, int i)` | - | - | s, i |
| `f(int i, struct s8 s, int j)` | i | - | s, j |
| `f(int a, int b, struct s8 s)` | a | b | s |

### 3.3 Stack

- The caller pushes the stack arguments from right to left, so the first stack argument lies at
  4(a7) on entry (8(a5) after `link a5`), the next ones at ascending addresses.
- Every stack argument takes a multiple of 4 bytes. A `double` takes 8 bytes, high long at the
  lower address. A structure is copied into the stack area (its size rounded up to 4).
- The **caller** removes the stack arguments after the call (`addq.l #n,a7` or `lea n(a7),a7`).
  The callee returns with a plain `rts`.

### 3.4 Narrow values (`char`, `short`, small structures)

- **Not extended by the caller.** In a register only the low byte or word is defined (the caller
  loads it with `move.b`/`move.w`), the rest of the register is undefined.
- **On the stack the value stands at the lowest address of its 4-byte slot** ("left-justified"):
  a `char` argument at 8(a5) lies in byte 8, a `short` in bytes 8-9; the other bytes of the slot
  are undefined. The same holds for a structure of 2 or 3 bytes.
- **The callee extends the value itself** (`ext.w`/`ext.l` for signed, clear and `move.b`/`move.w`
  for unsigned).
- With a call without prototype or in the `...` part, `char` and `short` are promoted to `int`
  first; the slot then holds a full `int`.

## 4. Results

| Type | Register |
|---|---|
| `int`, `long`, pointer | d0 |
| `char`, `short` (signed or unsigned) | low byte/word of d0, **not** extended by the callee; the caller extends |
| `float` | d0, IEEE single |
| `double` | d0 high, d1 low |
| structure or union (any size, also 2 and 4 bytes) | through the hidden buffer address in a0 (section 5) |
| `void` | none; d0 counts as clobbered |

## 5. Structure results

- The caller loads the address of the destination (a variable or a temporary of its own frame) into
  **a0** and calls. a0 is not part of the window: d0/d1 stay free for the first arguments
  (`struct s8 f(int, int)`: a0 = buffer, d0, d1 = arguments).
- The callee copies the result to (a0) and returns. It keeps a0 (and d0/d1 when they carried no
  arguments). d0 does **not** hold the buffer address afterwards.
- This holds for every size, also for structures of 2, 4 and 8 bytes.

## 6. Variadic functions

- **Caller:** the named parameters are handed out with the window as in section 3.2. **Every
  argument of the `...` part goes to the stack, even when d0 or d1 is still free.** They get the
  default promotions (`char`/`short` to `int`, `float` to `double`).
  Example `printf(fmt, i, x, j)`: d0 = fmt, stack = i, x (8 bytes), j; d1 is undefined.
- **Callee:** `va_start` gives the address right behind the last named parameter that lies on the
  stack, or 8(a5) (4(a7) at entry) when all named parameters came in registers. `va_arg` reads
  ascending: 4 bytes for `int`/pointer, 8 bytes for `double`.

| Prototype | Named parameters | First `...` argument |
|---|---|---|
| `f(int n, ...)` | n in d0 | 8(a5) |
| `f(char *fmt, ...)` | fmt in d0 | 8(a5) |
| `f(int a, int b, ...)` | d0, d1 | 8(a5) |
| `f(int a, int b, int c, ...)` | d0, d1, c at 8(a5) | 12(a5) |
| `f(double x, ...)` | d0:d1 | 8(a5) |
| `f(int a, double x, ...)` | a in d0, x at 8(a5) | 16(a5) |

## 7. Function pointers

- A call through a pointer uses the same convention: the address goes into an address register,
  the arguments into d0/d1/stack, then `jsr (an)`.
- A function name as a value is the address of the function itself (`lea name(pc),an`); there is
  no second entry. A `static` function can be passed this way to another object, so it has to use
  the same convention (section 8).

## 8. `static` functions

`static` functions use exactly the same convention as public functions (measured: call with
d0/d1, address passed to an external function). The label of a `static` function is written
without a colon and stays local to its object (section 10).

## 9. Names, `main`, frame

- A C function or variable `name` has the assembler name `name`: no prefix, no underscore.
- `main(int argc, char **argv)` is entered like any other function: argc in d0, argv in d1.
- The frame shape is not part of the convention: the reference uses `link a5,#-n` only when it
  needs stack parameters or locals and saves exactly the registers it uses.
- Without the option `-r` the reference compiler adds a stack check to every prologue that uses
  a limit in the static storage (a6). Code without that check (QCC) can be linked with code that
  has it.

## 10. Symbol visibility (linker test)

Two objects, each with `static int add(int, int)` and with a function pointer to it, link
without error; with `add` public in both, the reference linker stops with "duplicate symbols".
A label without colon is therefore local to its object, a label with colon is public.

## 11. Differences between QCC/qclib today and the reference

| # | Point | QCC / qclib today | Reference | Effect |
|---|---|---|---|---|
| 1 | `...` arguments | `CALLEXT` hands out the window over **all** arguments and ignores the number of named ones; the first `...` argument of `printf(fmt, x)` lands in d1 | `...` arguments always on the stack | QCC calls of reference variadic functions read wrong arguments. `printf.a` (printf) expects argument 2 in d1 and therefore matches only QCC callers. Step 3 has to change `CALLEXT` and the variadic wrappers together. |
| 2 | Narrow stack arguments | the IR pushes a long; a `char` stands in the **highest** byte of the slot | lowest byte/word of the slot | wrong value for prototyped `char`/`short` arguments that go to the stack (third and later argument, or after a `double`/structure), in both directions |
| 3 | Structure by value | the address of the structure is passed (4 bytes, uses the window) | copy on the stack, window closed | `inet_ntoa(struct in_addr)` (`adapters.list`, `adp_inet.a`) takes the value from d0; a reference-compiled caller passes it on the stack. Every QCC call of a reference function with a structure argument is wrong. |
| 4 | Structure result | address of a static return buffer in d0 | caller buffer in a0 | incompatible in both directions; QCC also is not reentrant here |
| 5 | `float` | same type as `double` (8 bytes) | 4-byte single; prototyped arguments and results in d0 or a 4-byte slot | incompatible for `float` parameters, results and structure fields |
| 6 | Registers kept | QCC functions save no register; adapters and hand-written wrappers change d1, a0, a1, ... | every register except arguments and result is kept | harmless while only QCC code calls QCC code; breaks every call from reference code into QCC code (callbacks such as comparison functions or `atexit`/signal handlers, step 6) |
| 7 | Internal `double` arguments | fixed 2026-12-08 (KNOWN_BUGS 32): `long long` and `double` go by value in d0:d1 or on the stack and return in d0:d1, except for variadic QCC functions | value in d0:d1 or on the stack | none for non-variadic functions |
| 8 | Function as a value | `PUSHFN` gives `tc_<name>` (stack convention) | the function itself | a QCC function pointer given to reference code is called with the wrong convention |
| 9 | Comment in `qcc_backend_c.cpp` (a3 section) | "a0-a4 are temporary registers of the library ABI" | reference-compiled functions keep a0-a4 | the refresh of a3/a4 after `CALLEXT` stays until it is known which hand-written library part changes them; compiled code does not |
| 10 | Comment at `mangledName` | "no visibility concept, every label is visible" | a label without colon is local | the psect suffix of `static` names is not needed in `-regabi` (harmless, can stay) |

The math wrappers (`pow`, `atan2`, `ldexp`, `frexp`, `modf`: `double` in d0:d1, second argument
at 4(a7)), the stream wrappers (`fread`/`fwrite`: d0, d1, rest on the stack) and the generated
adapters for functions with only 4-byte arguments match the reference in where they read their
arguments. They do not keep registers (point 6).

## 12. What step 2 and 3 have to emit

**Entry of a function** (any `FUNC`, also `static` and `main`):

1. `link a5,#-(locals + register parameters)`; a6 stays untouched.
2. Save the registers the function body may change. Simple and safe: `movem.l d1-d7/a0-a4,-(a7)`,
   plus `fmovem` of fp0/fp1 when the function uses the FPU. Later only the registers the emitted
   code really changes (to be listed in step 2; the backend helpers already save what they use).
3. Copy the register parameters into their slots (`move.l d0,-4(a5)`, `move.l d1,-8(a5)`, a
   `double` in d0:d1 as one 8-byte slot). Stack parameters stay where they are and are read at
   `8 + offset(a5)`, the offset ascending from the window algorithm (section 3.2).
4. Narrow parameters: read the byte/word at the **start** of the slot and extend it.

**Return:** result to d0 (d0:d1 for `double`, d0 for `float` as a single); restore the saved
registers **except** the ones carrying the result (for `double` skip d1); `unlk a5`; `rts`.
Structure result: copy to (a0); a0 is restored like the others.

**Call** (`CALL`, `CALLP`, `CALLEXT`, `CALLIND` all alike):

1. Window over the named arguments only (`fixedCount` of the IR); structures close the window.
2. Stack arguments from right to left; narrow values at the lowest address of their slot;
   structures as a copy; `...` arguments promoted and always on the stack.
3. Structure result: a0 = address of the destination buffer.
4. `bsr name` (no `tc_`); afterwards remove the stack arguments; result from d0/d1.
5. After the call the caller may rely on every register except d0 (and d1 for a `double` result
   or when it carried an argument).

`-largedata`: a4/a3 are kept by compiled callees; the call through the function table and the
extern wrapper stay as they are.

## 13. Recommendations for the open decisions (section 6 of the plan)

1. **`tc_` prefix: drop it, no alias.** The reference uses the plain C name; a second entry would
   only bring back the confusion of point 8 (two addresses for one function). The old mode keeps
   `tc_` while it exists, so both modes cannot be mixed by mistake at link time: an object of the
   old mode looks for `tc_x`, one of the new mode for `x`. Name clashes with the library behave as
   in the reference (the own definition wins, the library is searched only for open names).
2. **`static` functions: the same register convention, no freedom.** The reference does it, and a
   `static` function can leave its object as a pointer (`qsort(..., cmp)`); a second convention
   would need a proof per function that its address is never taken. One path also keeps the
   backend smaller. Write `static` labels without colon (local) instead of the psect suffix.
3. **Fallback: the old mode stays the default up to step 5 and selectable up to step 7.** It is
   removed in step 8, right after the first complete green run of section 4 of the plan with
   `-regabi` as the default (self-translation byte-identical, all Q9-Tools on the target) and one
   SDK staging. No longer than that: every test runs twice while two modes exist.
4. **x86 and ARM64: not now, the IR stays as it is.** Align each backend with the convention of its
   reference system only when objects of that system have to be linked with QCC objects. Then it is
   a separate plan per backend in the style of this one, agreed with the session that owns the
   backend (ARM64: PR #67 is still open). The rules here are 68k only. The window and the
   variadic split need no IR change (`fixedCount` and the width list of `CALLEXT` are already
   there); only structure arguments and 4-byte `float` need a width character of their own, a small
   IR extension that has to be agreed with the ARM64 session before step 3.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
