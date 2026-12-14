# qrarm64

Assembliert ARM64-Assemblerquelltext in eine verschiebbare Q9-ROF64-Objektdatei.

## Aufruf

```text
qrarm64 <Eingabe.s> <Ausgabe.r> [-mcpu=<cpu>] [--stats]
qrarm64 -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `-mcpu=<cpu>`, `--cpu=<cpu>` | Ziel-CPU-Profil im ROF64-Header eintragen (`cortex-a72`, `apple-silicon`, `apple-m1`..`apple-m6`) |
| `--stats` | Zeilen-, Befehls-, Sektions-, Symbol- und Speicherstatistiken auf stderr ausgeben |
| `-?`, `-h`, `--help` | Aufrufhilfe anzeigen |

## Beschreibung

`qrarm64` ist der Zweipass-AArch64-Assembler der Q9-Compiler-Toolchain. Er kodiert ARM64-Maschinenbefehle, löst lokale Sprungmarken auf, sammelt Symbole sowie Relokationen und erzeugt eine verschiebbare ROF64-Objektdatei (`<Ausgabe.r>`) für `qlarm64`.

## Beispiele

```text
qrarm64 main.s main.r
qrarm64 main.s main.r -mcpu=cortex-a72
qrarm64 util.s util.r --stats
```
