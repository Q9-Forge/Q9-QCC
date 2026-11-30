# q9-qo68k – 68k peephole optimizer

`qo68k` optimizes generated 68k assembly text. The architecture extension is
kept: `.s68k` becomes `.opt.s68k`.

The optimizer works on the assembly output of the 68k backend, independently
of the C frontend. It is built and called as a program of its own:

```sh
make -C Q9-BACKEND-68K/q9-qo68k
qo68k input.s68k output.opt.s68k
```

## Large inputs and line endings

Input, line table and synthesis text are allocated dynamically; the former
fixed 2 MiB limit is gone. The reader handles Q9 text with CR line endings as
well as LF and CRLF. The output takes over the line ending style of the
input. Synthesized lines live in stable memory blocks, so that later growth
does not invalidate pointers already stored.

Verified with `qcp.s68` produced in the emulator (6,247,987 bytes, 323,050
lines): the host and 68030 optimizers produced byte-identical output
(5,129,673 bytes; 52,831 optimizations in two passes). The optimized host
output was then assembled to ROF successfully with `qr68k`. `qom.s68` was
also optimized byte-identically on host and target.

The optimizer still keeps the whole input and its line table in memory. The
large sample ran successfully, but it does not replace a systematic test of
memory limits and error paths on every target system.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
