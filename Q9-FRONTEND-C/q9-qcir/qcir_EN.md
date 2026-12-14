# qcir

Translate preprocessed C source into Q9 stack intermediate representation (IR).

## Usage

```text
qcir @<input.i>
qcir "<c-source>"
qcir -?
```

## Options

| Option | Description |
| --- | --- |
| `@<input.i>` | Read preprocessed C source from `<input.i>` |
| `"<c-source>"` | Parse a literal C source string passed on the command line |
| `-?`, `-h`, `--help` | Show usage summary |

## Description

`qcir` is the C frontend of the Q9 compiler toolchain. It parses preprocessed C source, performs type and semantic checking, and writes target-independent Q9 stack IR to standard output.

On success, `qcir` prints `OK` as the final status line and exits with status `0`. On syntax errors (`FAIL`) or semantic errors (`SEMERR`), diagnostics are reported with file and line locations and the process exits with status `1`.

## Examples

```text
qcir @main.i > main.ir
qcir "int main(void) { return 42; }"
```
