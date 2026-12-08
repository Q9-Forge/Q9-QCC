# QCC Stack IR — Opcode Reference

*German version: [IR_OPCODES_de.md](IR_OPCODES_de.md)*

Status: **2026-12-08**

Detailed reference document for the text IR that sits between the
generated QCC frontend parser and the backends (QCCVM, 68000, ARM64, C).
How the frontend emits this IR: `Q9-PARSEC/docs/PARSEC_ARCHITECTURE.md`
section 6.

## Model

- **Operand stack machine**, no register model. Every line is an opcode,
  optionally followed by arguments, separated by whitespace. Comment
  lines start with `;` or `#`.
- **Values and pointers are separate concepts.** A pointer is internally
  a `(block, offset)` pair (see the `Pointer` class in `tools/qccvm.py`),
  not a plain integer -- pointer arithmetic runs through its own opcodes
  (`PADD`/`IPADD`/`PSUB`/`PDIFF`), not `ADD`/`SUB`.
- **Type tags** (`<typetag>`), where relevant: `c`/`b` = 1 byte (char/bool),
  `p` = pointer width (architecture-dependent, smaller on 68k than
  ARM64), everything else = 4 bytes (int/unsigned/enum).
- **Canonical semantics source:** `tools/qccvm.py` -- every backend
  codegen (68k, ARM64, C) must produce the same result as the QCCVM
  interpreter for the same IR. When in doubt about an opcode's
  semantics, check there rather than guessing.
- Two opcode families are **backend-only** and cannot be executed by
  QCCVM: `CALLEXT`/`CALLEXTP` (real `extern` calls against the target C
  library, 68k only) and `FUNCDECL`/`GLOBALDECL` (multi-file forward
  declarations without a body -- pure backend/linker information).

## Program structure / declarations

| Opcode | Stack effect | Description |
|---|---|---|
| `GLOBAL <name> [init]` | — | global scalar variable, optional initial value |
| `GARRAY <name> <typetag> <len>` | — | global array of fixed length |
| `GINIT <name> <idx> <value>` | — | initial value for an array element (multiple per array) |
| `FUNC <name> <nargs> [isStatic] [attrs]` | — | start of function; slots `0..nargs-1` = parameters. Optional `attrs` bitfield carries variadic and calling-convention attributes. |
| `ENDFUNC` | — | end of function (frame size = highest slot+1, determined by the backend) |
| `LABEL <L>` | — | defines jump target `L` |
| `FUNCDECL <name> <argc> [static]` | — | forward declaration without a body (multi-file/mutual recursion); backend-only. `static=1` preserves private-name mangling when one source unit is deliberately split into backend parts. |
| `GLOBALDECL <name> <type> [static]` | — | `extern` variable, no allocation of its own; backend-only. The optional flag has the same artificial-split meaning as for `FUNCDECL`. |

The optional fourth `FUNC` field (`attrs`, after `isStatic`) is a bitfield:
bit 0 (`1`) marks a variadic function; bits 1–2 select the calling convention
(`0` default/driver, `2` interrupt, `4` trap, `6` naked). Calling conventions
are mutually exclusive, while variadic may combine with one. For example,
`FUNC log 1 0 3` is variadic and uses the interrupt convention. Legacy two- and
three-field records remain valid. The 68k backend temporarily accepts the old
textual fourth field as well; newly generated IR always uses the bitfield.

## Loading/storing values

Local (`L`) and global (`G`), each split by int/char/pointer:

| Opcode | Stack effect | Description |
|---|---|---|
| `PUSH <n>` | `→ n` | integer constant |
| `LOADL <i>` / `STOREL <i>` | `→ v` / `v →` | local int slot |
| `LOADC <i>` / `STOREC <i>` | `→ v` / `v →` | local char slot (masked to `0xff`) |
| `LOADP <i>` / `STOREP <i>` | `→ p` / `p →` | local pointer slot |
| `LOADG <name>` / `STOREG <name>` | `→ v` / `v →` | global int variable |
| `LOADGC <name>` / `STOREGC <name>` | `→ v` / `v →` | global char variable |
| `LOADGP <name>` / `STOREGP <name>` | `→ p` / `p →` | global pointer |
| `LARRAY` | — | reserve a local array |

## Addresses, arrays, pointers

| Opcode | Stack effect | Description |
|---|---|---|
| `ADDRL <i>` | `→ p` | address of a local slot |
| `ADDRG <name>` | `→ p` | address of a global variable |
| `PUSHADDR L/G/P <i>` | `→ p` | address of a local/global array, or of a pointer value itself |
| `LOADIDX L/P/G <i> <typetag>` | `idx → v` | read an array element, index from the stack |
| `STOREIDX L/P/G <i> <typetag>` | `idx, v →` | write an array element |
| `STOREIDXKEEP L/P/G <i> <typetag>` | `idx, v → v` | write an array element and keep the assigned value |
| `PTRINDEX <typetag>` | `p, idx → p'` | pointer+index → scaled address (real pointer, `p[i]` pattern) |
| `LOADIND <typetag>` | `p → v` | dereference through a pointer (read) |
| `STOREIND <typetag>` | `p, v →` | dereference through a pointer (write) |
| `STOREINDKEEP <typetag>` | `p, v → v` | write through a pointer and keep the assigned value |
| `PADD <typetag>` | `p, n → p'` | pointer + integer, scaled by the fixed type size |
| `IPADD <typetag>` | `n, p → p'` | like `PADD`, operands in the other order on the stack |
| `IPADDN <bytesize>` | `n, p → p'` | like `IPADD`, but with a **runtime** byte size instead of a fixed type-tag size (needed for `arr[i].field` on arrays of structs, since `IPADD` only knows fixed type-tag sizes) |
| `PSUB <typetag>` | `p, n → p'` | pointer − integer |
| `PDIFF <typetag>` | `p1, p2 → n` | pointer − pointer → scaled integer difference (both must belong to the same block) |

## Arithmetic/logic

| Opcode | Stack effect | Description |
|---|---|---|
| `ADD` `SUB` `MUL` `DIV` `MOD` | `a, b → r` | signed, `DIV`/`MOD` round toward 0 (C semantics, not floor) |
| `UDIV` `UMOD` | `a, b → r` | unsigned variants (32-bit) |
| `NEG` | `a → -a` | unary minus |
| `NOT` | `a → r` | logical not → 0/1 |
| `NOTBIT` | `a → r` | bitwise complement (32-bit) |
| `BAND` `BXOR` `BOR` | `a, b → r` | bitwise and/xor/or (32-bit) |
| `SHL` | `a, n → r` | shift left |
| `SHR` | `a, n → r` | shift right, signed/arithmetic |
| `USHR` | `a, n → r` | shift right, unsigned/logical |
| `NARROWC` | `a → r` | narrow to one byte (char assignment/cast) |
| `DUP` | `a → a, a` | duplicate the top stack element (value) |
| `SWAP` | `a, b → b, a` | swap the top two stack elements |
| `DUPP` | `p → p, p` | like `DUP`, for pointers (semantically identical, its own opcode for clarity in the backend) |

## Comparisons

All comparisons: `a, b → 0|1`.

| Family | Opcodes |
|---|---|
| signed int | `CMPLT` `CMPGT` `CMPLE` `CMPGE` `CMPEQ` `CMPNE` |
| unsigned int | `CMPULT` `CMPUGT` `CMPULE` `CMPUGE` |
| pointer | `PCMPEQ` `PCMPNE` `PCMPLT` `PCMPLE` `PCMPGT` `PCMPGE` (with block-identity check; `EQ`/`NE` additionally allow comparison against the null pointer) |

## Control flow / function calls

| Opcode | Stack effect | Description |
|---|---|---|
| `JMP <L>` | — | unconditional jump |
| `JZ <L>` | `a →` | jump if `a == 0` |
| `JNZ <L>` | `a →` | jump if `a != 0` |
| `CALL <name> <nargs>` | `a1..aN → r` | arguments pushed left→right, result on the stack |
| `CALLP <name> <nargs>` | `a1..aN → p` | like `CALL`, result is a pointer (pure marker for the backend) |
| `PUSHFN <name>` | `→ p` | address of a QCC function as a value (function pointer); in `-largedata` mode computed via the function indirection table, otherwise PC-relative |
| `CALLIND <nargs>` / `CALLINDP <nargs>` | `f, a1..aN → r`/`p` | indirect call; the function pointer sits AT THE BOTTOM (below the arguments), above it the arguments left→right as with `CALL`. The 68k back end also loads a1 into `d0` and a2 into `d1`, so a pointer to a library function with the register ABI works for up to three arguments |
| `RET` / `RETP` | `r →` | return value from the stack, tear down the frame, back to the caller |
| `CALLEXT <name> <argc> <...>` / `CALLEXTP ...` | `a1..aN → r`/`p` | call a real `extern` function via the ABI of the target C library (fixed parameters in `d0`/`d1`, only the variadic `"..."` overflow on the stack); backend-only (68k) |

## Miscellaneous

| Opcode | Stack effect | Description |
|---|---|---|
| `DROP` | `a →` | discard the top stack value (unused expression result) |
| `PRINT` | `a →` | debug output as signed int (builtin `putint`) |
| `PRINTU` | `a →` | debug output as unsigned int (builtin `putuint`) |
| `PRINTC` | `a →` | debug output as a character (builtin `putchar`) |

## Signed char and short

- **Signed and unsigned `char`/`short`** (2026-12-05, KNOWN_BUGS 15, all targets): tags `c`
  (char, unsigned char) and `H` (unsigned short) load zero-extended, `C` (signed char) and `h`
  (short) sign-extended. Opcodes: `LOADC`/`LOADCS`, `LOADLH`/`LOADLHU`, `LOADGC`/`LOADGCS`,
  `LOADGH`/`LOADGHU` (and the `STORE` counterparts, which store the same bytes);
  `NARROWC`/`NARROWHU` zero-extend, `NARROWCS`/`NARROWH` sign-extend.

## float

- **`float`, a 4-byte type** (2026-12-05, all targets with floating point): tag `f`. A float is
  stored as an IEEE single (4 bytes) and is a double on the operand stack, so float arithmetic
  uses the `D*` opcodes (FLT_EVAL_METHOD 1). `LOADF n`/`STOREF n` (frame block, `LARRAY n f 1`),
  `LOADGF name`/`STOREGF name` (global, `GARRAY name f n`), `LOADIND f`/`STOREIND f`,
  `LOADIDX .. f`/`STOREIDX .. f` convert between the two formats; `GINITF name idx bits` gives a
  global float its initial value as a single bit pattern; `FROUND` rounds the top double to single
  precision (casts to `float`, `return` in a float function on 68k/x86). On ARM64 a float
  parameter or result is passed in an s register (signature class `f`).

## LP64 (Q9-ARM64)

Since 2026-12-05 qcir translates in the data model LP64 when the preprocessed source starts with
`#defmodel LP64`; qcc writes this line when `qcc.conf` sets `datamodel=LP64` (Q9-ARM64). Without
it the model is ILP32 and the IR is exactly as described above (68k, x86). In LP64:

- `long`, `size_t`, `ptrdiff_t`, `intptr_t` are 64-bit integers (tag `q`); structures get natural
  alignment and tail padding, their offsets and sizes are concrete numbers (no `k+nP`).
- `long long`, `double` and structures are passed and returned by value. Calls and returns of
  these types use `CALLP`/`CALLINDP`/`CALLEXTP`/`RETP` (the full 64-bit slot). The buffers
  `__llArg_N`, `__dblArg_N`, `__llRet`, `__dblRet` are not used.
- **Type signature.** `FUNC`, `CALL`, `CALLP`, `CALLIND`, `CALLINDP` and the `CALLEXT` family get
  one more operand `R:A1A2...` (it always contains `:`): `R` is the class of the result, `Ai` the
  class of each argument, in argument order. Classes: `i` integer up to 32 bits, `q` 64-bit
  integer, `p` pointer (also a structure larger than 16 bytes, passed by the address of a copy),
  `d` double, `A` structure up to 8 bytes, `B` up to 16 bytes, `E`..`H` HFA of 1..4 doubles. A
  result class `M<size>` is a structure returned in memory through x8. The IR stack holds the
  address of a structure in every case. For a variadic function `FUNC` lists the named
  parameters. The backend uses the signature to follow AAPCS64 (x0..x7, d0..d7, stack, x8).
- `GINITADDR <name> <idx> <target> [<offset>]`: the target may be a global or a function; the
  optional byte offset gives `&t[i]`. A scalar pointer with `GINITADDR` is initialized data.
- `PUSHQ <hi> <lo>` (64-bit constant, two unsigned 32-bit halves) is also produced for integer
  literals above 32 bits or with `LL`/`ULL`, and in LP64 for literals with `L`.
- `Q2P` / `P2Q`: casts between `long` and pointers; no-ops on ARM64.
- `va_list` is the address of an AAPCS64 `va_list` block (32 bytes: `__stack`, `__gr_top`,
  `__vr_top`, `__gr_offs`, `__vr_offs`). `VASTART` fills it, `VAARG` reads integers and pointers
  from the saved x registers, doubles (tag `d`) from the saved q registers, then from the stack.

## Initialized data (address constants, structures)

| Opcode | Description |
|---|---|
| `GINITAT <name> <byteoffset> <tag> <value>` | scalar field of a global structure (or of an element of an array of structures) at a byte offset; the backend lays the value out in its byte order |
| `GINITADDR <name> <idx> <target> [<offset>]` | slot `idx` of a pointer array or a single pointer holds the address of `target`, a global or a function, plus a byte offset (`&t[2]`, since 2026-12-08 on 68k as well) |
| `GINITADDRAT <name> <byteoffset> <target> [<offset>]` | pointer field in the byte block of a global structure (or an array of structures): a string literal (`__strN`), `&v`, an array or a function name (since 2026-12-08; 68k, ARM64, qccvm) |

Byte offsets may carry a pointer part (`k+nP`). The backend relocates the addresses at load
time (68k: initialized vsect; ARM64: relocated `.quad`).

## 64-bit integers (`long long`, `unsigned long long`)

A 64-bit value (tag `q`) takes eight bytes on the IR stack, like a double. `long long` and
`unsigned long long` (C99, since 2026-12-08; in LP64 also `unsigned long`) share every load,
store and arithmetic opcode; only the operations in the second table depend on the sign.

| Opcode | Stack effect | Description |
|---|---|---|
| `PUSHQ <hi> <lo>` | `→ q` | 64-bit constant as two unsigned 32-bit halves |
| `LOADQ`/`STOREQ <i>`, `LOADGQ`/`STOREGQ <name>`, `LOADIND q`/`STOREIND q` | | as the 32-bit forms |
| `QADD` `QSUB` `QMUL` `QAND` `QOR` `QXOR` | `a, b → r` | two's complement, the same for both types |
| `QNEG` `QNOT` | `a → r` | negation, bitwise complement |
| `QSHL` | `a, n → r` | shift left; the count `n` is a 32-bit int |
| `QCMPEQ` `QCMPNE` | `a, b → 0\|1` | equality |
| `I2Q` / `I2QUNDER` | `i → q` / `i, q → q, q` | sign extension of the int on top / below a 64-bit top |
| `Q2I` | `q → i` | low 32 bits |
| `Q2P` / `P2Q` | | LP64 only, no-ops |

| Signed (`long long`) | Unsigned (`unsigned long long`) | Description |
|---|---|---|
| `QDIV` `QMOD` | `QUDIV` `QUMOD` | division and remainder (signed: truncated towards 0) |
| `QSHR` | `QUSHR` | shift right: sign or zeros shifted in |
| `QCMPLT` `QCMPLE` `QCMPGT` `QCMPGE` | `QCMPULT` `QCMPULE` `QCMPUGT` `QCMPUGE` | order comparisons |
| `I2Q` `I2QUNDER` | `U2Q` `U2QUNDER` | widening of a 32-bit value: `U2Q` zero-extends an `unsigned int` (before 2026-12-08 an `unsigned int` was sign-extended, KNOWN_BUGS 39) |
| `D2Q` `Q2D` | `D2UQ` `UQ2D` | conversion from/to double, truncated towards 0 |

In ILP32 a `long long` argument of `CALLEXT` has the width `8` in the width list (since
2026-12-08; it used to be `4`, KNOWN_BUGS 38).

## `long long` and `double` by value in ILP32 (68k, x86)

Since 2026-12-08 (KNOWN_BUGS 32) a `long long` or `double` (a `float` is a `double` in ILP32) goes
by value to a QCC function that is not variadic and to a function pointer, and comes back by
value. The buffers `__llArg_N`, `__dblArg_N`, `__llRet` and `__dblRet` remain only for variadic QCC
functions; external calls (`CALLEXT`) are unchanged.

- `FUNC`, `CALL`, `CALLP`, `CALLIND` and `CALLINDP` carry the type signature `R:A1A2...` as in LP64,
  but only when an 8-byte class (`q`, `d`, `f`) occurs in it; without one the IR is unchanged.
- On the IR stack the argument is the 8-byte value itself. In the body the parameter slot still
  holds the **address** of the value (`LOADP n; LOADIND q`): the back end provides it (68k: the
  value comes in d0:d1 or on the stack by the byte window of docs/ABI_68K.md and is reached
  through the slot; x86: the caller leaves the value on its stack and passes its address in the
  4-byte slot of the internal entry; the cdecl wrapper of a function pointer passes it whole).
- An 8-byte result returns by value: `RET` of such a function takes eight bytes (68k: d0 high,
  d1 low; x86: edx:eax), and the caller finds the value on the IR stack after the call. A
  function that ends without `return` returns `PUSHQ 0 0` or `PUSHD 0 0`.
- qccvm gives the callee a one-cell block with the value.

## See also

- `Q9-PARSEC/docs/PARSEC_ARCHITECTURE.md` section 6 -- how the IR comes about, emission
  patterns (how parser actions produce the IR), function ABI
  (slots/frames).
- `tools/qccvm.py` -- reference interpreter, also the test oracle for
  all backends.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
