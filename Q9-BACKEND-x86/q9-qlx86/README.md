# q9-qlx86: x86 linker

> **Status: 🔴 red: prototype.** Linking works only for the private QCC object profile
> and has not been tested on a target system.

`qlx86` reads ROF objects written by `qrx86` and supports four modes:

| Mode | Purpose |
|---|---|
| `--inspect <input.r>` | parse all PSECTs of a ROF file and print header, sizes, globals and references |
| `--inspect-library [--library-symbols] <input.l>` | decode and check the index of a type-1 ROF library (hash table, global definitions, PSECT index, reference lists) |
| `--emit-prototype <input.r> -O=<file>` | link concatenated QCC PSECTs into a private, non-loadable diagnostic container with a 56-byte header; applies PC-relative, absolute and EDX-relative (QIRX86 PIC) references |
| `--emit-module-candidate [-b=2\|4\|8\|16] <input.r> -O=<file>` | write an x86 module (header, name, code, data descriptor, parity, CRC) for flat inputs without symbols or references |

Three ROF profiles are recognized: the private QCC profile (big-endian, 32-bit counts,
series marker 999) and two native profiles (little-endian; 16-bit counts, or edition 9.2
with 32-bit counts). Native profiles can be inspected but not linked.

## Build and test

```sh
make
```

`tests/` does not exist yet. The tool was checked by linking QCC output of the x86 C
library; see the migration report.

## Open items

- Module output with symbols and references (runtime relocation lists)
- Linking native ROF input and resolving symbols from libraries
- Test on a target system
