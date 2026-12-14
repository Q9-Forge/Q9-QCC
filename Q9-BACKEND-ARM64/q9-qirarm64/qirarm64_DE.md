# qirarm64

Übersetzt Q9-Stack-Zwischendarstellung (IR) in ARM64-Assembler.

## Aufruf

```text
qirarm64 <Eingabe.ir> <Ausgabe.s> [Optionen]
qirarm64 -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `-part` | Teilmodul ohne erforderliche `main`-Funktion übersetzen |
| `-target=darwin\|q9` | Ausgabe-ABI wählen (`darwin` oder `q9`, Standard: `darwin`) |
| `-mcpu=<cpu>`, `--cpu=<cpu>` | Ziel-CPU-Profil wählen (`cortex-a72`, `apple-silicon`, `apple-m1`..`apple-m6`) |
| `--stats` | Speicher- und IR-Statistiken auf stderr ausgeben |
| `-?`, `-h`, `--help` | Aufrufhilfe anzeigen |

## Beschreibung

`qirarm64` ist der ARM64-Codegenerator der Q9-Compiler-Toolchain. Er übersetzt die von `qcir` erzeugte Q9-Stack-IR in AArch64-Assemblerquelltext für `qoarm64` und `qrarm64`.

Mit `-target=q9` erzeugt `qirarm64` positionsunabhängigen Code für die Q9-OS-ARM64-ABI mit `x28`-relativer Datensegment-Adressierung und Modul-Metadaten. Ohne `-mcpu` gilt standardmäßig `cortex-a72` für `-target=q9` und `apple-silicon` für `-target=darwin`.

## Beispiele

```text
qirarm64 main.ir main.s -target=q9 -mcpu=cortex-a72
qirarm64 util.ir util.s -target=q9 -part
qirarm64 main.ir main.s -target=q9 --stats
```
