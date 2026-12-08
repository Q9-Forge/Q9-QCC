# q9-qclib – ARM64 variant

Architecture-dependent ARM64 parts of the Q9 C library. Common headers are
taken from `DEFS/Q9`; ARM64-specific headers live under `DEFS/Q9/arm64/`.

German version: [README_de.md](README_de.md)

The library is built with QCC in the data model LP64 (`datamodel=LP64` in `qcc.conf`): `long`,
`size_t` and pointers have 64 bits, and calls follow AAPCS64, so clang code can call it.
`va_list` is the AAPCS64 `va_list`; `printf`, `fprintf`, `sprintf`, `snprintf`, `vprintf`,
`vfprintf`, `vsprintf` and `vsnprintf` read `%l`, `%ll`, `%z`, `%t`, `%j` as 64-bit values.
The bounded formatters return the full output length and terminate every nonzero-sized buffer.
`hh` and `h` narrow the value. `va_copy` (`stdarg.h`) copies the 32-byte block into a free one
of 16 copy blocks of the library (`q9_va_copy`); `va_end` (`q9_va_end`) releases it again. At
most 16 copies can be live at once; one more stops the program instead of reusing a live block.
`strtoll`, `strtoull` and `llabs` come from `../common/stdlib.c`; `unsigned long` is unsigned
in comparisons, division and shifts since 2026-12-08 (KNOWN_BUGS 20).
Test against the host libc under QEMU: `python3 tests/run_qemu.py tests/snprintf.c
../68k/tests/c99.c` (`Q9_FORGE_ROOT` names the workspace with Q9-OS and DriveWire).
Rebuild the library after every change of the data model or the calling convention in QCC.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
