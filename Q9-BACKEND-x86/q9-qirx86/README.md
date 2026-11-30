# q9-qirx86 – x86-32 backend

`qirx86` translates Q9 stack IR (`.ir`) into x86-32 assembly text (`.sx86`).

Optimization, assembly and linking are separate tools:

```text
.ir -> qirx86 -> .sx86 -> assembler -> .r -> linker -> module
```

The sources live under `src/`.

Host build:

```sh
make -C Q9-BACKEND-x86/q9-qirx86
```

## Architecture

- **Assembly output**: Intel syntax, x86-32
- **Assembler symbols**: defined functions are exported as `tc_<name>`;
  global data uses `tc_g_<name>` and the PIC alias `__offset_<name>`.
- **Comparison lowering**: comparisons and logical NOT use `setcc` followed by
  `movzx`, so the result flags are captured before another instruction changes
  them.
- **Stack-based model**: the IR stack is emulated on the machine stack via
  EAX (as on 68k).
- **Position-independent code (PIC)**: CALL $+5 / POP / LEA for data access.
- **Relocation**: handled by the assembler and linker, not by the backend.

## IR semantics

Reference: `docs/IR_OPCODES.md`. Every backend (68k, ARM64, C, x86) must
produce the same result as `tools/qccvm.py`.

## Supported IR opcodes

### Stack and memory
PUSH, LOADL, STOREL, LOADG, STOREG, ADDRL, ADDRG, LOADIND, STOREIND, LOADIDX, STOREIDX

### Arithmetic
ADD, SUB, NEG, MUL, DIV, MOD, UDIV, UMOD

### Comparisons
CMPEQ, CMPNE, CMPLT, CMPLE, CMPGT, CMPGE, CMPULT, CMPULE, CMPUGT, CMPUGE

### Bitwise
BAND, BOR, BXOR, NOT, NOTBIT, SHL, SHR, USHR, NARROWC

### Control flow
JMP, JZ, JNZ, LABEL

### Functions
CALL, RET, RETP, PUSHFN, CALLP, CALLIND

### Data
GLOBAL, GARRAY, GINIT (parsed; relocation is done by the linker)

## Frame layout (x86-32 cdecl)

```
[ESP]           = top of stack
[EBP + 4]       = return address
[EBP + 8+]      = parameters (param0 at the highest offset)
[EBP - 4:...]   = local variables
```

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
