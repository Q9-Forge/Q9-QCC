# User Guide

## What the project does

`parsec` reads an EBNF grammar and generates parser source code from it. The
work file `<name>.lextab` contains the generated tables as well as the blocks
that are meant to be edited: lexer, tests and user code.

## Build and full test

On macOS/Linux:

```sh
./runtests.sh
```

The run builds the required programs and checks QCCVM, the 68000 simulator
and ARM64/Darwin. The run is successful only with `=== ALL TESTS OK ===`.

## Using QCC

The reference grammar lives in `data/qcc.ebnf`. After generating it, the QCC
parser is built. A small program can then be translated into IR and executed
with the VM:

```sh
build/parsec data/qcc
cc -w -o build/qcc_p data/qcc_p.c
build/qcc_p 'int main(){ putint(2 + 3 * 4); }' > build/example.ir
python3 tools/qccvm.py build/example.ir
```

## Supported QCC features

Available are variables, one-dimensional arrays, functions with parameters
and recursion, `if/else`, `while`, `return`, `putint`, `putuint`, `putchar`,
arithmetic and logical expressions, and pointers. Pointers are typed; `char*`
scales byte by byte, `int*` element by element in 4-byte steps.

Example:

```c
int main() {
  int a[2] = {10, 20};
  int *p = a;
  *(p + 1) += 2;
  putint(*p);
  putint(p[1]);
}
```

## Important files

- `data/qcc.ebnf`: language grammar
- `data/qcc.lextab`: generated tables plus user actions
- `tools/qccvm.py`: IR interpreter
- `runtests.sh`: mandatory regression tests

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
