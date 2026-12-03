# Plan: memory use of the 68k tools

*German version: [PLAN_MEMORY_68K_de.md](PLAN_MEMORY_68K_de.md)*

Status: plan, not started (2026-12-03). Aim: the tools of the chain run on the Q9 (68030, 16 MB
RAM) even with large sources, and their memory grows with the input instead of taking a fixed
maximum at start. The model is the ARM64 backend (`qirarm64`, Q9-QCC 972d090): two streaming
passes over the IR file, one permanent arena for globals and signatures and one arena for the
instructions of **one** function, reset after every function.

## 1. Starting point (measured 2026-12-03)

Data memory that the self-translated modules request at start (module header):

| Tool | Data memory | largest static arrays (host build) |
|---|---:|---|
| qcir | 0.5 MB | – |
| qcpp | 4.1 MB | `srcArena` 2 MB, `pool` 0.5 MB |
| ql68k | 7.6 MB | `inBuf`, `outBuf` (32 MB each on the host) |
| qir68k | 10.8 MB | `ir[163840]` (the whole IR text, 15 MB on the host) |
| qr68k | **42.1 MB** | `srcArena` 32 MB, `codeBuf` 16 MB, `idataBuf` 8 MB |

`qr68k` cannot start on the Q9, and no two of the others fit into memory at the same time. The
cause is the same everywhere: fixed arrays for the worst case.

## 2. Steps

| # | Tool | Change | expected need |
|---|---|---|---|
| 1 | shared | small arena module (blocks of e.g. 32 KB from `malloc`, reset, release), the same on the host and the Q9 | – |
| 2 | qir68k | streaming as on ARM64: pass 1 collects globals and function heads, pass 2 reads one function at a time into an arena that is reset afterwards | largest function plus globals |
| 3 | qr68k | do not keep the source in memory (read the file again for the second pass), code and data buffers grow with the actual size | size of the produced module |
| 4 | ql68k | input and output buffers in the actual size of the files | sum of the inputs plus the module |
| 5 | qcpp | the source arena grows when needed | size of the source |

## 3. Method

- **realloc with doubling** for buffers that are only addressed by offsets: code and data buffers
  of qr68k, input and output buffers of ql68k, the source of qcpp. Start small, double when full.
- **Arena of fixed blocks** where pointers point into the memory (the IR instructions of qir68k
  keep pointers to their argument texts): a full block gets a successor, nothing moves, so the
  pointers stay valid. realloc would move the buffer and leave the old pointers dangling.
- **Streaming per function** in qir68k on top: doubling briefly needs the old and the new block
  at the same time (a growing 8 MB buffer needs 24 MB for a moment, and contiguous), which fails
  early on 16 MB with fragmented memory.
- **The stack stays fixed:** its size is set at link time (`-M=`, module header) and cannot
  grow; choose it to fit, measure it (qcir has 1 MB because of its recursive parser) and report
  an overflow instead of crashing.

## 4. Checks

- Output byte-identical to before: `qcpp_68k.sh`, `ql68_68k.sh`, `qccb_68k.sh`, self-translation,
  `Q9-PARSEC/runtests.sh`, golden files of the library.
- Measure memory: data memory in the module header before/after and the peak on the host
  (`/usr/bin/time -l`) with a large input (`qcc_p.c`, about 162 000 IR lines).
- On the target: `qr68k` runs on the Q9; the whole chain translates a large file.

## 5. Relation to the calling-convention plan

The two projects are independent (this plan changes the tools, the other one the code
generation). Proposal: this plan first, because it is small, has an immediate effect on the target
and makes the target checks of the larger rework possible in the first place.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
