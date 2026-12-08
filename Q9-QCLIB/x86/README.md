# q9-qclib (x86)

C library for the Q9 x86 target, built with QCC (`--target Q9-x86`).

> **Status: 🔴 red: experimental.** The portable part builds, and `--clib` runs under QEMU up
> to check 37 (`gmtime` of a negative time, see [Open items](#open-items)). The system service
> layer has never run on a target system, and two assembler sources are still missing.

## Contents

| File | Content |
|---|---|
| `../common/ctype.c` | ASCII character classification (shared with 68k) |
| `../common/string.c`, `../common/string_more.c` | `mem*`, `str*`, `bzero`/`bcopy`/`bcmp` (shared with 68k) |
| `src/strerror.c` | `strerror` |
| `../common/stdlib.c` | `strtol`, `strtoul`, `atoi`, `atol`, `abs`, `labs` (shared with 68k; `strtoll`/`strtoull`/`llabs` are left out, the library has no `errno` yet) |
| `src/memory.c` | 64 KiB arena heap: `malloc`, `free`, `calloc`, `realloc` |
| `src/file.c` | unbuffered streams (16 slots, standard paths 0/1/2, pushback, positioning) |
| `src/format.c` | `printf` core for integers and strings (no floating point, no `%n`): C99 `hh`, `ll`/`j` (two cells, low word first), `z`, `t`; `vsnprintf` |
| `src/format_adapters.sx86` | cdecl entries `printf`, `fprintf`, `sprintf`, `snprintf` (QCC cannot define a variadic function for x86 yet) |
| `../common/search.c` | `qsort`, `bsearch` (shared with 68k) |
| `../common/time.c` | `gmtime`, `localtime`, `mktime`, `asctime`, `ctime`, `strftime` (shared with 68k) |
| `../common/inet.c` | byte order, `inet_addr`, `inet_ntoa` (shared with 68k) |
| `../common/xdr.c` | XDR memory streams (RFC 4506) for the RPC tools (shared with 68k) |
| `src/*_native.c` | system service layer: path, file descriptor, process, time, module and memory services |
| `src/q9_x86_svc.h` | service codes, block sizes, status codes and error numbers of the service layer |

The public headers come from `Q9-DEFS/include`.

## Build

```sh
make                    # build/qclib.r: portable part
make runtime-candidate  # build/qclib-native-candidate.r: plus the service layer
```

`qclib.r` is a concatenation of relocatable PSECTs for the `qlx86` linker. An indexed library
format for x86 does not exist yet.

## Tests

```sh
python3 tests/run_backend_semantics.py             # code generator
python3 tests/run_backend_semantics.py --clib      # C library integration
python3 tests/run_backend_semantics.py --int64     # long long / unsigned long long (int64.c)
python3 tests/run_backend_semantics.py --syscalls  # service wrappers against a mock
cc -std=c89 -fno-builtin -Wall -Wextra -Werror src/file.c tests/stream_adapter.c -o /tmp/q9-stream-check
/tmp/q9-stream-check
cc -std=c89 -Wall -Wextra -Werror -Wno-int-to-pointer-cast -Dvsnprintf=q9t_vsnprintf \
   -Dfputc=q9t_fputc src/format.c tests/format_check.c -o /tmp/q9-format-check
/tmp/q9-format-check
```

The Python runs build with QCC, QRX86 and QLX86 and boot the result under QEMU in a small
multiboot frame. They check the generated code, not a target system.

## Open items

- `src/q9_trap.sx86` and `tests/external_pair.sx86` are missing, so `make runtime-candidate`
  and the code generator test (without option) cannot run as delivered.
- `--clib` stops at check 37: `gmtime` of the time -1 does not give 1969-12-31 23:59:59 (also
  without the C99 changes of the format core).
- The headers `module.h`, `process.h`, `setsys.h`, `sg_codes.h`, `UNIX/stat.h`, `RPC/rpc.h`,
  `SPF/BSD/netdb.h` and `SPF/BSD/netinet/in.h` are not yet in `Q9-DEFS/include`.
- Service layer: the parameter block layouts are unconfirmed. They need a test on a real target
  system before use.
- Missing: start-up code, process-separated data addressing, loader relocation, append mode,
  floating point in `printf`, time zones, sockets and the RPC transport.
