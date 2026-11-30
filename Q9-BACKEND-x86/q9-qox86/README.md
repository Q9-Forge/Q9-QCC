# q9-qox86: early x86 assembler prototype

> **Status: 🔴 red: superseded by `qrx86`.** Kept for reference only; not used by the
> QCC driver.

`qox86 <input.a> <output.r>` was the first attempt at an x86-32 assembler. It collects
symbols, handles `psect`, `vsect`, `ends`, `nam`, `dc.l`, `ds.l` and `equ`, and encodes a
small register/immediate subset of the 386 instruction set. Branch and call displacements
are written as zero and never resolved; the object file has no reference lists.

Use `q9-qrx86` instead.
