# qcc

Kompiliert C-Quelldateien zu Q9-Modulen, Objektdateien, Assembler oder IR.

## Aufruf

```text
qcc [Optionen] <Eingabe>...
qcc -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `--target <name>` | Zielprofil aus `qcc.conf` auswählen |
| `--frontend <name>` | Frontend auswählen (Standard: `c`) |
| `--cpu <type>` | CPU-Profil an Backend und Assembler übergeben. 68k: `68000` (Standard), `68010`, `68020`, `68030`, `68040`, `68060`, `cpu32`; wird zu `qir68k -cpu=<type>` und `qr68k -m<n>`, ab dem 68020 sind Aufrufe von Funktionen anderer Dateien `bsr.l` (beliebige Programmgröße) |
| `-mcpu=<type>` | Alias für `--cpu <type>` (z. B. `cortex-a72`, `apple-silicon`) |
| `-o <file>`, `-o=<file>` | Ausgabepfad festlegen (Standard: `output.mod` neben der C-Datei) |
| `-I<dir>` | Suchverzeichnis für Header an den Präprozessor übergeben |
| `-D<name>[=<val>]` | Präprozessor-Makro vordefinieren |
| `-U<name>` | Präprozessor-Makro entfernen |
| `-ansi`, `-std=c89`, `-std=c90` | `__STDC__` im Präprozessor setzen |
| `-std=c99` | `__STDC__` und `__STDC_VERSION__=199901L` setzen |
| `-E` | Nach der Vorverarbeitung anhalten (`.i`) |
| `--emit-ir` | Nach der Erzeugung von Q9-Stack-IR anhalten (`.ir`) |
| `-S` | Nach der Assemblererzeugung anhalten (`.s`) |
| `-c` | Nach dem Assemblieren einer Objektdatei anhalten (`.r`) |
| `-g` | Quelldatei- und Zeileninformationen ausgeben |
| `--no-optimizer` | Assembler-Optimierer überspringen |
| `--stack <size>` | Stackgröße des Moduls festlegen (Standard: `8K`, z. B. `64K`, `512K`) |
| `--largedata` | Großes Datenmodell für umfangreiche Module aktivieren |
| `--tmpdir <dir>` | Verzeichnis für Zwischendateien festlegen |
| `--keep` | Zwischendateien nach der Übersetzung behalten |
| `--dry-run` | Konfigurierte Pipeline nur anzeigen, nicht ausführen |
| `--print-config` | Wirksame Treiberkonfiguration ausgeben |
| `--version` | Version des Compiler-Treibers anzeigen |
| `-?`, `-h`, `--help` | Aufrufhilfe anzeigen |

## Beschreibung

`qcc` ist der Compiler-Treiber der Q9-Toolchain. Er liest die Zieleinstellungen aus `qcc.conf` und steuert die gesamte Übersetzungskette: Präprozessor (`qcpp`), C-Frontend (`qcir`), Ziel-Backend, optionalen Peephole-Optimierer, Assembler und Linker.

Mehrere C-Quelldateien oder vorkompilierte Objektdateien können gemeinsam angegeben werden. Mit den Stufenoptionen (`-E`, `--emit-ir`, `-S`, `-c`) lässt sich die Pipeline nach der jeweiligen Stufe anhalten.

## Beispiele

```text
qcc hello.c -o hello
qcc --target Q9-ARM64 -mcpu=cortex-a72 --stack 64K -o app main.c util.c
qcc -c -I/dd/DEFS/Q9 util.c -o util.r
qcc --print-config
```
