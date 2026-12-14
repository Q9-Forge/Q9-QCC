# qcpp

Preprocess C source files for the Q9 compiler toolchain.

## Usage

```text
qcpp [options] <input.c> <output.i>
qcpp -?
```

## Options

| Option | Description |
| --- | --- |
| `-D<name>[=<value>]` | Predefine a macro (default value: `1`) |
| `-U<name>` | Remove a predefined or earlier macro definition |
| `-I<directory>` | Add a search directory for `#include` files |
| `-ansi`, `-std=c89`, `-std=c90` | Define `__STDC__` as `1` |
| `-std=c99` | Define `__STDC__` as `1` and `__STDC_VERSION__` as `199901L` |
| `-nopredef` | Do not define built-in target macros |
| `-lines` | Emit `#line` markers for source line tracking |
| `-min` | Do not pad skipped lines with blank lines |
| `-asm-strip` | Omit `#asm` and `#endasm` markers from output |
| `-v` | Report the number of bytes read and written |
| `-fdate=<text>` | Override the value of `__DATE__` |
| `-ftime=<text>` | Override the value of `__TIME__` |
| `-?`, `-h` | Show usage summary |

## Description

`qcpp` is the self-hostable ISO C89 preprocessor of the Q9 toolchain with support for C99 variadic macros, `_Pragma`, `#asm`/`#endasm` blocks, and Q9 directives (`#defos`, `#defmodul`, `#org`, `#section`).

It expands `#include` directives, evaluates conditional compilation blocks (`#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`), and performs macro substitution before writing the preprocessed translation unit to `<output.i>`.

## Examples

```text
qcpp -I/dd/DEFS/Q9 main.c main.i
qcpp -std=c99 -DDEBUG=1 -lines app.c app.i
qcpp -nopredef -min -v module.c module.i
```
