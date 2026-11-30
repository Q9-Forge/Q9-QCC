# Q9-Parsec

EBNF parser and scanner generator: reads an EBNF grammar and generates parser
source code from it (a C reference implementation and 68k assembly).

QCC, the C compiler of this repository, generates its own frontend parser
with this tool from `Q9-FRONTEND-C/q9-qcir/data/qcc.ebnf`.

## Layout

```text
Q9-PARSEC/
├── src/            parsec.cpp (grammar parser, tables, work file) and codegen.cpp (C and 68k parsers)
├── src-qcc/        QCC port of the generator (ebnf.tc, codegen.tc), compiled by QCC itself
├── data/           example grammars (EBNF, Java, Modula-2, Oberon-0, Oberon-07) and the QCC grammar
├── tests/          test grammars with their work files
├── tools/          test simulators (qcc68sim.py, s68sim.py), qccvm.py, qcc_merge.py
├── runtime/        ARM64/Darwin runtime of the hosted test target
└── runtests.sh     regression suite
```

## Usage

```sh
clang++ -std=c++17 -o build/parsec src/parsec.cpp src/codegen.cpp
build/parsec data/oberon0
```

`parsec <base>` reads `<base>.ebnf` and writes the work file `<base>.lextab`
with the sections `[EBNF-SOURCE]`, `[EBNF-RAW-SOURCE]`, `[TS-SYMBOL-TABLE]`,
`[NTS-SYMBOL-TABLE]`, `[PARSER-TABLE]`, `[TESTS]`, `[LEXER]`, `[CODEGEN]` and
`[USER-CODE]`. The last four are edited by hand and preserved on
regeneration. When the grammar is free of errors and left recursion, the
generator also writes `<base>_p.c` and `<base>.s68`; `M68K NATIVE` in the
`[CODEGEN]` section adds `<base>_native.a` in the native psect format.

## Tests

```sh
sh runtests.sh
```

The documentation is kept in `docs/`.
