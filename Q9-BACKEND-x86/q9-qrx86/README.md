# q9-qrx86: x86 assembler

> **Status: 🔴 red: subset assembler.** Covers the instructions that QIRX86 emits today;
> the object profile is private to QCC and has not been tested on a target system.

`qrx86 <input.sx86> <output.r>` reads x86-32 assembly text of the QIRX86 backend and
writes one ROF object in the private QCC profile that `qlx86` reads.

## Supported input

- Directives: `nam`, `psect`, `vsect`, `ends`, `end`, `entry`, `global`/`globl`/`export`,
  `dc.b/w/l`, `ds.b/w/l`, `align`, `even`
- Instructions: `mov`, `movzx`, `movsx`, `lea`, `push`, `pop`, `xchg`, `add`, `sub`, `and`,
  `or`, `xor`, `cmp`, `test`, `inc`, `dec`, `imul`, `mul`, `div`, `idiv`, `neg`, `not`,
  `cdq`, `shl`, `shr`, `sar`, `call`, `jmp`, conditional jumps, `setcc`, `int`, `leave`,
  `nop`, `ret`
- Operands: registers (8/16/32 bit), immediates, memory `[base + index*scale + disp]`
  with `byte`/`word`/`dword` size prefixes

Local branch targets are resolved after reading (rel8 range checked). Undefined call and
branch targets become external references; symbolic `dc.l` values and absolute symbolic
memory operands become external or local references. Symbolic displacements with a base
register are supported only in the QIRX86 PIC form `[edx + __offset_name]`.

Unsupported input is rejected with the line number. One PSECT per file; no macros, no
general expressions.

## Build

```sh
make
```

The `test` target needs `tests/tool_backend_smoke.sx86`, which does not exist yet.
