# qlarm64

Bindet ROF64-Objektdateien und Bibliotheken zu einem ausführbaren Q9-ARM64-Modul.

## Aufruf

```text
qlarm64 [Optionen] <Objekt.r>...
qlarm64 -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `-o <ausgabe.mod>` | Pfad des erzeugten Q9-ARM64-Moduls (Standard: `a.mod`) |
| `-n <name>` | Modulname im Q9-Header (Standard: aus dem Ausgabepfad abgeleitet) |
| `-s <stack>` | Stackgröße des Moduls in Bytes überschreiben (`K`- und `M`-Suffix unterstützt) |
| `-e <entry>` | Einstiegspunkt-Symbol überschreiben |
| `-l <bib.l>` | ROF64-Bibliothek/Archiv nach unaufgelösten Symbolen durchsuchen |
| `--stats` | Link-, Sektions- und Speicherstatistiken auf stderr ausgeben |
| `-?`, `-h`, `--help` | Aufrufhilfe anzeigen |

## Beschreibung

`qlarm64` ist der ARM64-Linker der Q9-Compiler-Toolchain. Er liest eine oder mehrere ROF64-Objektdateien (`<Objekt.r>`), bindet benötigte Member aus `-l`-Bibliotheken ein, löst externe Symbole sowie Relokationen auf und schreibt ein ausführbares Q9-ARM64-Modul mit gültigem Header und CRC.

## Beispiele

```text
qlarm64 -o hello -s 8K q9_start.r hello.r -l qclib.l
qlarm64 -o app -n app -s 64K q9_start.r main.r util.r -l qclib.l --stats
```
