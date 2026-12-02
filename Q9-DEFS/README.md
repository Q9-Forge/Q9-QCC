# Q9-DEFS

Sources of the Q9 headers and assembler definitions: the C library (`include/ctype.h` ...
`time.h`), the system headers (`module.h`, `process.h`, `scf.h`, `dir.h`, `UNIX/`, `SPF/` ...)
and `q9sys.d`. The staging (`Q9-QCC/tools/stage_macos_sdk.sh`, and the dependency rules in
the q9makefiles) copies the whole directory to `Q9/68K/DEFS/QCC` of the SDK, where the
compiler call finds it through the variable `DEFS`.

The 68K layout is used: 2-byte alignment, `u_int16` is `unsigned short`, `u_int32` is
`unsigned int`. The ARM64 port has its own freestanding headers in
`Q9-Tools/ports/arm64/include`.
