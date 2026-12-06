# Q9-QCLIB/common – shared C code

German version: [README_de.md](README_de.md)

C functions that are the same on every target CPU. Rules for the files here:

- ordinary C prototypes (for example `int atoi(const char *s)`), no argument frames;
- no CPU switches (`#ifdef __Q9_X86__` and the like); what differs belongs in the CPU
  directory or behind a type of `Q9-DEFS/include`;
- the QCC language subset, because the 68k library is built with QCC;
- the usual file header with edition history.

On 68k each public function gets a register-ABI adapter; on x86 the functions are called
directly. Files: `search.c` (`qsort`, `bsearch`), `ctype.c` (classification, `tolower`, `toupper`),
`stdlib.c` (`strtol`, `strtoul`, `atoi`, `atol`, `abs`, `labs`), `string.c` (12 string and
memory functions), `string_more.c` (the string functions that 68k has in assembler; x86 only),
`inet.c` (byte order, `inet_addr`, `inet_ntoa`), `xdr.c` (XDR memory streams), `time.c` (time conversions),
`net_socket.c` (socket calls on the network file manager and `ioctl`), `net_netdb.c` (host,
service and protocol database from the network data modules, `gethostname`, `sethostname`;
68k only), `assert.c` (failure handler of the `assert` macro of `assert.h`; 68k and ARM64).

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
