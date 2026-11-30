# q9-qir68k – 68k backend

`qir68k` translates Q9 stack IR (`.ir`) into Motorola 68000 assembly text
(`.s68k`).

Optimization, assembly and linking are separate tools:

```text
.ir -> qir68k -> .s68k -> qo68k -> qr68k -> .r -> ql68k -> module
```

The sources live under `src/`; `qcc_backend_peephole.c` is included by
`qcc_backend_c.cpp`.

Host build:

```sh
make -C Q9-BACKEND-68K/q9-qir68k
```

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
