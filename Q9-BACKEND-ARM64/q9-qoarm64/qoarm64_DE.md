# qoarm64

Optimiert von `qirarm64` erzeugten ARM64-Assembler durch Peephole-Regeln.

## Aufruf

```text
qoarm64 <Eingabe.s> <Ausgabe.s> [--stats]
qoarm64 -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `--stats` | Peephole-Statistiken und eingesparte Zeilen auf stderr ausgeben |
| `-?`, `-h`, `--help` | Aufrufhilfe anzeigen |

## Beschreibung

`qoarm64` ist der ARM64-Peephole-Optimierer der Q9-Compiler-Toolchain. Er arbeitet über ein gleitendes Befehlsfenster im erzeugten AArch64-Assembler und entfernt überflüssige Stack-Push/Pop-Folgen, faltet triviale Register-Moves, fasst aufeinanderfolgende Stackpointer-Anpassungen zusammen und beseitigt überflüssige Fall-through-Sprünge.

Er liest `<Eingabe.s>` und schreibt den optimierten Assembler nach `<Ausgabe.s>`.

## Beispiele

```text
qoarm64 main.s main.opt.s
qoarm64 main.s main.opt.s --stats
```
