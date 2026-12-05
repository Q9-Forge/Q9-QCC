# QCC auf Q9 ARM64

*English version: [ARM64_NATIVE.md](ARM64_NATIVE.md)*

Der Compiler läuft auf Q9 ARM64 selbst. `qcc -o hello hello.c` in der Q9-Shell baut ein
Programm, das sofort startet. Modul, Objektdatei (`-c`) und Assembler (`-S`) sind byte-gleich
mit dem, was der Host-`qcc --target Q9-ARM64` aus derselben Quelle erzeugt.

`-o=hello` wirkt wie `-o hello`. Ohne `-o` heißt das Modul `output.mod` und liegt neben der
C-Datei. qcc gibt den Pfad des Moduls aus. Fehler nennen die Quelldatei und die Zeile, zum
Beispiel `dir_arm64.h:33: syntax error near '...'` oder `hello.c:4:8: unknown variable 'x'`.

## In ein Image installieren

```sh
tools/install_arm64_image.sh [DD-Verzeichnis] [CPU]
```

- Standard für das DD-Verzeichnis ist `$Q9SDK/DIST/ARM64/Pi400/DD`, Standard-CPU ist `cortex-a72`.
- Den Emulator vorher beenden. Das Skript bricht ab, solange ein Emulator das Verzeichnis als `/dd`
  nutzt.
- Voraussetzungen sind die Host-Werkzeuge (`make` in `Q9-QCC` sowie in den Frontends und Backends)
  und die ARM64-C-Bibliothek (`make` in `Q9-QCLIB/arm64`).

Das Skript übersetzt jedes Werkzeug mit `qcc --target Q9-ARM64 --stack 64K` und installiert:

| Pfad | Inhalt |
|---|---|
| `/dd/CMDS` | `qcc qcpp qcir qirarm64 qoarm64 qrarm64 qlarm64 qmake`. `qcir` ist der erzeugte Parser `qcc_p.c` |
| `/dd/DEFS/Q9` | `Q9-DEFS/include` |
| `/dd/LIBS/Q9` | `q9_start.r`, `qclib.l` aus `Q9-QCLIB/arm64/build` |
| `/dd/SYS/qcc.conf` | Ziel `Q9-ARM64`, die Werkzeugnamen und `datamodel=LP64` |
| `/dd/SYS/qmake.conf` | `Q9-Make/toolchains/qmake.conf` |
| `/dd/CMDS_QCC` | leer; Ausgabeverzeichnis von `qmake -P MQM` |

Der Treiber startet außerdem `del` und `makdir` aus den Systemwerkzeugen (Q9-Tools). Seine
temporären Dateien liegen in `build/qcc-tmp` unter dem aktuellen Datenverzeichnis.

`tools/test_native_arm64.py` prüft den ganzen Weg unter QEMU: Es baut den Kernel aus
`$Q9_FORGE_ROOT/Q9-OS`, installiert den Compiler mit diesem Skript in ein temporäres `/dd`,
übersetzt in Q9 ein Hallo-Programm (`qcc -o /dd/CMDS/nativehello /dd/nativehello.c`) und startet es.

## Voraussetzungen im Kernel

Der ARM64-Kernel von Q9-OS braucht diese Änderungen:
- Q9-OS #70: 16 MiB Speicher und Moduldaten bis 16 MiB. Allein der Präprozessor hat 4,1 MiB
  statische Daten.
- Q9-OS #71: Moduldateien bis 2 MiB. Das Parser-Modul hat 1,2 MB.
- Q9-OS #72: FP/SIMD für EL0 freigeschaltet und pro Prozess gesichert (`double` in `printf` und in
  den Stufen).

## Funktionsweise

- `Q9-QCC/src/qcc_arm64.c` baut den Treiber mit `qcc_native_bridge_arm64.c`. Die Brücke startet
  jede Stufe mit `Q$Fork` und wartet mit `Q$Wait` auf sie. Sie leitet die Standardausgabe mit
  `I$Create`/`I$Dup` um, kopiert Dateien mit stdio und macht das gelinkte Modul ausführbar.
- Jedes ARM64-Programm liest seine Argumente aus einer Parameterzeile (`start_c.c`).
- Die Quellen der Werkzeuge bleiben normales C, mit Umgehungen für QCC-Lücken. Jede Umgehung ist im
  Quelltext mit ihrer Nummer aus [KNOWN_BUGS_de.md](KNOWN_BUGS_de.md) markiert; sie wird entfernt,
  sobald der Eintrag behoben ist.

## qmake

`qmake` (Q9-Make mit `src/platform_arm64.c`) läuft auf Q9 ARM64. Es liest `./q9makefile`, sein
Konfigurationsverzeichnis ist `/dd/SYS`. Die Konfiguration für Q9 ARM64 ist `[MQM]` (Systembuchstabe
M, Ausgabe nach `/dd/CMDS_QCC`); `[AQM]`, `[LQM]` und `[RQM]` bauen von macOS und Linux aus für Q9
ARM64. Auf Q9 vergleicht qmake zusätzlich `HOST_ARCH` mit der CPU, für die es gebaut ist, ein
Q9/68k-Abschnitt wird auf Q9 ARM64 also übersprungen. Eine Rezeptzeile darf Befehle enthalten, die mit `&&`
verknüpft sind, aber keine Pipes, Umleitungen oder Shell-Variablen. Die Projektdateien des SDK sind
noch für eine Host-Shell geschrieben (`PATH=...`, `mkdir -p`) und brauchen erst Q9-Abschnitte, bevor
sie auf Q9 laufen.

qmake liest die Änderungszeiten aus dem Dateideskriptor (I$GetStt SS_FD, minutengenau), auch auf
dem DHF-Host-Dateisystem. Eine Ausgabe-Erfassung gibt es noch nicht (kein `tmpfile`), die Befehle
laufen sichtbar.

## Bekannte Grenzen

- Die Stufen brauchen `--stack 64K` (Parser und Backend arbeiten tief rekursiv).
- Datenmodell LP64 (seit 05.12.2026): `long`, `size_t` und Zeiger haben 64 Bit, Strukturen und
  Aufrufe folgen AAPCS64, sodass sich QCC-Code und clang-Code gegenseitig aufrufen (Test:
  `Q9-BACKEND-ARM64/tests/abi_mixed`). Noch anders als bei clang: `unsigned long` rechnet
  mit Vorzeichen (KNOWN_BUGS 20).
- Ein Programm kann höchstens 64 Speicherblöcke gleichzeitig halten, weil jedes `malloc` ein
  eigener Kernel-Block ist.
- Dateirechte: Programme nutzen wie auf 68k das Attributbyte aus `modes.h`; `stat` liest es aus dem
  Dateideskriptor. Der Kernel erwartet ein Rechte-Wort mit einer Gruppe. Die Bibliothek gibt der
  Gruppe die öffentlichen Rechte, weil das Attributbyte keine Gruppe kennt.
- Der Kernel hat keinen Umbenennen-Dienst. `rename` kopiert die Datei innerhalb ihres Verzeichnisses
  (die Attribute bleiben, Änderungs- und Erstellungsdatum werden neu gesetzt) und löscht die alte; Verzeichnisse lassen
  sich nicht umbenennen.
