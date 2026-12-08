# q9-qclib – C library of the Q9 tool chain

`qclib` is the C runtime library for 68000 programs built with the Q9 tool
chain (`qcpp` → `qcir` → `qir68k` → `qr68k` → `ql68k`). It provides the C89
functions that the Q9 tools themselves need, the system call wrappers
(`_os_*`), and the C startup module `q9_start.r`. The Q9 tools are linked
against `qclib` only and run on a real 68030.

## Build

```sh
make            # builds build/qclib.l and build/q9_start.r
make clean
```

The Makefile expects the Q9 tools below `FORGE` (default `../../..`); the
variables `QCPP`, `QCCP` (qcir), `QCCB` (qir68k) and `QR68` can be overridden.
Each C file goes through `qcpp`, `qcir`, `qir68k -native -part` and `qr68k`;
each assembly file is assembled with `qr68k`. Every source file becomes its
own psect and its own ROF member, so the linker includes only what a program
uses. `q9makefile` contains the same build for `qmake`.

Linking a program:

```sh
ql68k -a build/q9_start.r prog.r -l=build/qclib.l -M=8K -O=prog
```

## Library format and member order

`qclib.l` is a simple library: the ROF members are concatenated (`cat`). The
linker scans such a library once, from front to back, so **a member must come
before every member it depends on** (callers before providers). For example
`printf.r` calls `tc_printf_a` and therefore precedes `printf_c.r`; `mem_c.r`
precedes `q9call.r`, which provides `_os_srqmem`. The order is defined by the
`ROFS` list in the Makefile (and the `cat` lines in `q9makefile`); `rdump -l`
shows the order of a built library.

## Startup code

`startup/q9_start.a` is the process entry point. It clears the uninitialised
data, splits the command line into `argc`/`argv` (`argv[0]` is the module
name), provides an empty `envp`, calls the hooks `_iobinit`, `_utinit` and
`_initarg`, then `main`, and finally `exit` with the result of `main`. See
`startup/README.md` and the header of the source file.

## Calling convention

* Arguments 1 and 2 are passed in `d0` and `d1`; further arguments follow the
  return address on the stack (`4(a7)`, `8(a7)`, …, ascending). The caller
  removes its stack arguments. The result is returned in `d0`.
* `qir68k` enters every function with this convention; it is its only mode
  (`docs/ABI_68K.md`, step 8 of `docs/PLAN_REGISTER_ABI.md`). The C files of
  `../common` and of `src/` therefore define the public functions (`fopen`,
  `printf`, `malloc`, …) under their own names with ordinary prototypes and
  need no assembly adapter; the former adapters (`adapters.list`,
  `src/adp_*.a`, `file.a`, `printf.a`, `mem.a`, ten `extra_*.a`) were removed
  in steps 4 and 5 of the plan. Variadic functions such as `printf` and
  `sscanf` are written in C: the named parameters come in `d0`/`d1`, every
  `...` argument lies on the stack.
* The functions written in assembler (string and memory routines, `_os_*`)
  use the same convention, so C and assembler members call each other
  directly.
* A system call is `TRAP #0` followed by the service code word. On error the
  carry flag is set and the error code is in `d1.w`; the `_os_*` wrappers in
  `src/q9call.a` return it in `d0` (0 = success). The service codes are defined
  in the source file itself, so qclib assembles without other source trees.
* `int` and `long` are 32 bits; `char` is signed.

## Supported functions

| Area | Functions |
|---|---|
| stdio | `printf fprintf sprintf snprintf vsprintf vsnprintf fopen fclose freopen fread fwrite fgets gets fputs puts fputc putc putchar getchar getc fgetc ungetc ferror feof clearerr fflush fseek ftell rewind fgetpos fsetpos perror` |
| scanf | `scanf fscanf sscanf` |
| string/memory | `strlen strcmp strncmp strcpy strncpy strcat strncat strchr strrchr strstr strtok strpbrk strspn strcspn strcoll strxfrm strtol strtoul strtoll strtoull memset memcpy memmove memchr memcmp` |
| ctype | `isalnum isalpha isdigit isxdigit isupper islower isspace isprint isgraph ispunct iscntrl tolower toupper` |
| memory | `malloc calloc realloc free` |
| math | `fabs sqrt floor ceil fmod pow exp log sin cos tan atan` and the integer helpers `abs labs llabs div ldiv rand srand` |
| stdlib | `atoi atol getenv system bsearch qsort mblen mbstowcs wcstombs` |
| time | `time clock difftime gmtime localtime mktime asctime ctime strftime sleep` |
| process | `exit abort atexit signal raise` |
| files | `remove rename chown chmod stat` |
| errors | `errno strerror perror` (OS error codes and `EDOM`/`ERANGE`) |
| diagnostics | `assert` (`assert.h`, with and without `NDEBUG`) |

On 68k, `vsprintf` and `vsnprintf` accept the runtime's stack-slot `int *`
argument list. `snprintf` and `vsnprintf` return the full formatted length and
always terminate a nonzero-sized destination.
| network | `gethostname sethostname` and the host, service and protocol database (`../common/net_netdb.c`), socket calls (`../common/net_socket.c`) |
| system | `_os_open _os_create _os_close _os_read _os_readln _os_write _os_seek _os_delete _os_dup _os_exit _os_fork _os_wait _os_load _os_link _os_unlink _os_srqmem _os_srtmem _os_chgdir _os_makdir _os_ticks _os_getime _os_setcrc _os_gs_* _os_ss_fd _os_ss_attr _q9_sleep _q9_julnow _q9_stime _os9_gs_free attach detach _getsys` and a few more |

## Behaviour and limitations

* **printf** supports `%d %i %u %o %x %X %p %c %s %f %%` with flags, width and
  precision, and the C99 length modifiers `hh` and `h` (the value is narrowed to
  `char`/`short`), `ll` and `j` (64-bit `long long`, two argument cells, high
  long first) and `l`, `z`, `t` (32 bits like `int` on 68k). Other forms are
  passed through unchanged instead of being dropped silently. Since 2026-12-08
  a `long long`/`unsigned long long` argument of `printf` arrives in full
  (KNOWN_BUGS 38); `vsnprintf` takes a cell array (`tests/c99.c`).
* **FILE** handles are addresses of entries in a path table (16 open files).
  `fopen` supports the modes `"r"` and `"w"` only; `"w"` deletes an existing
  file first. A NULL `FILE*` writes to path 2, so `fprintf(stderr, …)` with an
  unassigned `stderr` still reaches the error channel.
* **I/O is unbuffered**, except `fgets`, which reads 1 KB blocks. Do not mix
  `fgets` and `fread` on the same stream. Line ends are LF (`$0a`); `fgets`
  converts CR to LF.
* **Memory** comes from one arena: the largest free block minus a 2 MB
  reserve, acquired on first use. The most recent block grows in place, so a
  doubling buffer needs no copies. `free` releases nothing; the system
  returns the arena at process exit.
* **strtol** clamps on overflow but does not set `errno = ERANGE`. **strtoll**
  (C99) clamps to `LLONG_MIN`/`LLONG_MAX` and sets `errno = ERANGE`, **strtoull**
  to `ULLONG_MAX`. `strtoll`, `strtoull` and `llabs` are compiled QCC functions:
  `stdlib.h` declares them without `extern`, so QCC passes the `long long` by
  value in d0:d1 or on the stack and gets the result in d0:d1 (since 2026-12-08,
  KNOWN_BUGS 32).
* **errno** is per process; `errno.h` reads it through `_q9_errnop()`, so
  `errno = 0;` works but `errno++` does not (write `errno += 1;`).
* **getchar/getc/fgetc** read path 1 unbuffered with one byte of push-back;
  the stream argument is ignored.
* `strerror` returns its own short texts for the common system codes and `Error <n>` for unknown ones.
* Time has no time zone: `localtime` equals `gmtime`. `_os_getime` returns the seconds
  since 1970 and the tick values of `Q$Time` (tick rate in the upper word, current tick in the
  lower word); `_os_ticks` returns the same tick values, not a running counter.
* `_os_gs_fdaddr` exists so that portable programs link, but the 68k file managers have no
  status code for the file descriptor address: it returns `QErr$UnkSvc`.
* `sethostname` writes the new name into the host name entry that `gethostname` reads (in
  place, the rest of the entry filled with zero bytes) and renews the check sum of the data
  module with `Q$SetCRC`. A name that does not fit into the entry is refused with
  `QErr$Param`.
* `assert` prints `Assertion failed: <condition>, file <file>, line <line>` on `stderr` and
  calls `abort`.
* `printf_c.r` needs QCC's runtime core (`tc_udiv_u32`, `tc_umod_u32`,
  `tc_extcall_tmp`), which every QCC program brings along.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
