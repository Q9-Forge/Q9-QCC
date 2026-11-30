# startup/ – C startup module (`q9_start.a`)

The only startup code of the Q9 tool chain.

## Background

`q9_start.a` implements the documented process start interface of the target
system (register state at program start, memory layout, program end) on top of
the `qclib` interface. It additionally provides the process globals that C
programs and C libraries for the target system expect from the startup module
(see the header comment of the file).

## Name scheme of the system definitions

The names come from `q9sys.d`:

| Prefix   | Meaning |
|----------|---------|
| `Q$xxx`  | system calls (function codes) |
| `IQ$xxx` | I/O calls |
| `EQ$xxx` | error codes |
| `QM$xxx` | module header fields |

## Behaviour

* clears the uninitialised data area itself,
* splits the command line into `argc`/`argv` (white space separates, `'..'`
  and `".."` group, no escape character; `argv[0]` = module name;
  `argv[argc]` = NULL),
* provides an empty `envp`,
* calls `_iobinit`, `_utinit`, `_initarg`, then `main(argc, argv, envp)` and
  finally `exit(status)`; with too little memory the process ends with
  `EQ$MemFul`,
* provides the process globals `errno`, `_environ`, `_modhead`, `_modname`,
  `_sttop`, `_stbot`, `_mtop`, `_stklimit`, `_maxstack` and `_sysglob`.

## Build

    make build/q9_start.r        # in the q9-qclib directory

Link a program with `q9_start.r` first:

    ql68k -a build/q9_start.r prog.r -l=build/qclib.l -M=8K -O=prog

## Tested

* Test program with `argc`/`argv`, an uninitialised array, an initialised
  variable and an exit status, on a 68030.
* The Q9 tools themselves (`qcpp`, the linker) run with this startup code
  and produce the same output as on the host.

## Open points

* The exit status and the `EQ$MemFul` error path are not verified on the
  target.
* `MINSTK` (1024) is an estimate.
* Only one init block (as produced by the Q9 linker) is supported.
* No stack checking, no trap or signal handling.
