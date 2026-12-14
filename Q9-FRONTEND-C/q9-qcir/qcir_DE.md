# qcir

Übersetzt vorverarbeiteten C-Quelltext in die Q9-Stack-Zwischendarstellung (IR).

## Aufruf

```text
qcir @<Eingabe.i>
qcir "<c-quelltext>"
qcir -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `@<Eingabe.i>` | Vorverarbeiteten C-Quelltext aus `<Eingabe.i>` lesen |
| `"<c-quelltext>"` | Direkt auf der Kommandozeile übergebenen C-Quelltext parsen |
| `-?`, `-h`, `--help` | Aufrufhilfe anzeigen |

## Beschreibung

`qcir` ist das C-Frontend der Q9-Compiler-Toolchain. Es parst vorverarbeiteten C-Quelltext, führt Typ- und Semantikprüfungen durch und gibt zielunabhängige Q9-Stack-IR auf der Standardausgabe aus.

Bei Erfolg gibt `qcir` abschließend `OK` aus und beendet sich mit Status `0`. Bei Syntaxfehlern (`FAIL`) oder Semantikfehlern (`SEMERR`) werden Meldungen mit Datei- und Zeilenangabe ausgegeben und der Rückgabewert ist `1`.

## Beispiele

```text
qcir @main.i > main.ir
qcir "int main(void) { return 42; }"
```
