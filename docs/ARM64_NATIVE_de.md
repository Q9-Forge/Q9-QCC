# QCC auf Q9 ARM64

*English version: [ARM64_NATIVE.md](ARM64_NATIVE.md)*

Der Compiler läuft auf Q9 ARM64 selbst. `qcc -o hello hello.c` in der Q9-Shell baut ein
Programm, das sofort startet. Modul, Objektdatei (`-c`) und Assembler (`-S`) sind byte-gleich
mit dem, was der Host-`qcc --target Q9-ARM64` aus derselben Quelle erzeugt.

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
| `/dd/CMDS` | `qcc qcpp qcir qirarm64 qoarm64 qrarm64 qlarm64`. `qcir` ist der erzeugte Parser `qcc_p.c` |
| `/dd/DEFS/Q9` | `Q9-DEFS/include` |
| `/dd/LIBS/Q9` | `q9_start.r`, `qclib.l` aus `Q9-QCLIB/arm64/build` |
| `/dd/SYS/qcc.conf` | Ziel `Q9-ARM64` und die Werkzeugnamen |

Der Treiber startet außerdem `del` und `makdir` aus den Systemwerkzeugen (Q9-Tools). Seine
temporären Dateien liegen in `build/qcc-tmp` unter dem aktuellen Datenverzeichnis.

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

## Bekannte Grenzen

- Die Stufen brauchen `--stack 64K` (Parser und Backend arbeiten tief rekursiv).
- `long` hat 4 Byte, und `long long`/`double`-Argumente folgen nicht AAPCS64. QCC-Code und
  clang-Code passen bei diesen Typen deshalb nicht zusammen (KNOWN_BUGS 24, 27, 33).
- Ein Programm kann höchstens 64 Speicherblöcke gleichzeitig halten, weil jedes `malloc` ein
  eigener Kernel-Block ist.
