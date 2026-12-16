# Q9-Make

Q9-Make ist das geplante kleine, portable Buildwerkzeug für Q9-Projekte. Das
Programm heißt `qmake`. Eine gemeinsame Quellbasis und ein einheitliches
`q9makefile`-Format sollen Entwicklungsrechner und Q9-Zielsysteme bedienen;
für jede Plattform wird eine eigene Binary gebaut.

## Festgelegte Richtung

- Der portable Kern verwendet das ISO-C89-Subset, das QCC nachweislich
  unterstützt. Host-Compiler müssen dieselbe Quellbasis übersetzen können.
- Plattformfunktionen werden zur Compilezeit über Plattformadapter gewählt;
  Betriebssystemabfragen werden nicht über den Buildkern verstreut.
- Host- und Target-Builds bleiben getrennt. Ein ausgewähltes
  Target-/Toolchain-Profil liefert CPU, ABI, Compiler-Generation, Werkzeugpfade
  und Ausgabeverzeichnis.
- Compiler, Assembler, Optimierer und Linker bleiben über Konfiguration sowie
  Kommandozeilen- und Environment-Overrides austauschbar.
- Standarddatei ist `q9makefile` ohne Endung; `-f DATEI` bzw. `--file DATEI`
  waehlt eine andere Projektdatei. Ein unabhaengiges `Makefile` kann
  parallel von einer anderen Make-Implementierung verwendet werden.
- Unterverzeichnisse werden nur dann traversiert, wenn sie ausdrücklich
  eingetragen sind. Erst werden Kindkomponenten gebaut, danach lokale
  Sammel-/Linkschritte.
- Vorgesehen sind `-v`, `-vv` und `-n`/`--dry-run`. Ein Dry-run darf keine
  Rezepte ausführen und kein Image verändern.

## Geplante implizite Regeln

Als erste targetabhängige Standardregeln sind `.c` nach relocatable Output
über den ausgewählten C-Treiber und – sofern `.a` Assembler-Quelltext bedeutet
– `.a` nach relocatable Output über den ausgewählten Assembler vorgesehen.
Das Linken von `.r`-Dateien zu einem Modul bleibt explizit, da Modulmetadaten
und Einsprungpunkte vom Target und Projekt abhängen. Explizite Regeln haben
immer Vorrang.

## Erste Plattformziele

- Native `qmake`-Binaries für macOS, Linux und Windows.
- Erstes Q9-Target: Q9/68k.
- Weitere Targets können später eigene Plattformadapter und Toolchainprofile
  ergänzen.

## Erster Prototyp

Der erste C89-Hostprototyp liest einfache Regeln der Form `ziel: abhaengigkeiten`
und eingerueckte Shell-Rezepte aus `q9makefile`. Er baut Abhaengigkeiten zuerst,
entscheidet anhand von Zeitstempeln ueber inkrementelles Bauen, erkennt Zyklen
und unterstuetzt `-n`/`--dry-run`, `-v` und `-vv`. Erfolgreiche Rezepte mit
Ausgabedatei werden in einer Statuszeile zusammengefasst: Der Zielname erscheint
beim Start, nach Abschluss folgen Laufzeit und Haken. Bereits aktuelle Ziele
erhalten ohne Laufzeit einen gruenen Kreis. Die Tool-Ausgabe erscheint bei
Fehlern oder mit `-vv`. Regeln ohne Rezept dienen als
Sammel-/Phony-Regeln. Variablen werden als `NAME = wert` definiert und mit
`$(NAME)` in Rezepten expandiert. Environmentwerte haben Vorrang vor
Dateiwerten; `-DNAME=wert` hat die hoechste Prioritaet. `SUBDIRS = kind-a kind-b`
listet direkte Unterverzeichnisse explizit auf; diese werden rekursiv vor dem
lokalen Ziel gebaut. `EXPORT = NAME ANDERER` gibt die genannten Variablen,
im Elternverzeichnis expandiert, an alle Verzeichnisse darunter weiter (etwa
ein `TARGET_OUTPUT_DIR` fuer alle Tools); dort haben sie Vorrang vor Datei- und
Profilwerten des Kindes, Environment und `-D` gehen weiterhin vor. Ein
explizit angegebenes Ziel wird an Kinder
weitergereicht, sonst waehlt jede Ebene ihre erste Regel. POSIX ist
implementiert; der Windows-CRT-Adapter muss noch unter Windows getestet werden.

Build und Smoke-Tests: `make test` in diesem Verzeichnis. Das Repository-
`Makefile` dient nur zum Bootstrap; Q9-Make selbst liest standardmaessig
`q9makefile`, alternativ z. B. mit `qmake -f build.mk all`.

Der Prototyp expandiert Variablen nur in Rezepten und liest Environmentwerte,
aendert aber nicht die Prozessumgebung. `SUBDIRS` akzeptiert nur direkte
Kindnamen ohne Pfadtrenner oder `..`; die Rekursion ist auf 16 Ebenen begrenzt.
Host- und Cross-Target-Werkzeuge sind getrennt. Ein fehlendes `.o`-Ziel wird
aus der gleichnamigen `.c`-Quelle mit `$(HOST_CC) $(HOST_CFLAGS) -c -o`
uebersetzt (Vorgaben `HOST_CC=cc`, `HOST_CFLAGS=-std=c89`). Ein fehlendes `.r`
nimmt zuerst eine gleichnamige `.c`-Quelle und `$(TARGET_CC)
$(TARGET_CPPFLAGS) $(TARGET_CFLAGS) -c -o; sonst wird eine `.a`-Assemblerquelle mit
`$(TARGET_AS) $(TARGET_ASFLAGS)` assembliert. Target-Werkzeuge muessen
explizit konfiguriert werden; qmake rät nicht, welcher Zielcompiler gemeint ist.
Damit koennen native Host- und Q9-Builds mit
getrennten Endungen/Ausgaben im selben `q9makefile` stehen. Vorhandene
Ausgaben werden nur bei neuerer Quelle neu gebaut. Das Linken von `.r` zu
Modulen bleibt wegen der Metadaten explizit.

Abweichende Compiler-Syntax kann ein Profil mit `C_TO_R_COMMAND` und
`ASM_TO_R_COMMAND` abbilden. `@SOURCE@` und `@TARGET@` werden durch Quell- und
Zieldatei ersetzt; `$(VARIABLE)` wird anschließend wie in normalen Rezepten
aufgelöst. Ohne diese Vorlagen gelten die obigen Standardbefehle.

Das SDK trennt Entwicklungsplattform und Q9-Zielarchitektur: Host-Programme
liegen beispielsweise in `Q9SDK/DEVTOOLS/MACOS_ARM64/BIN`, `Q9SDK/DEVTOOLS/MACOS_X86_64/BIN`, `Q9SDK/DEVTOOLS/LINUX_X86_64/BIN` und
`Q9SDK/DEVTOOLS/WINDOWS_X86_64/BIN`. Auf Q9 mit QCC gebaute Q9/68k-Module liegen unter
`Q9SDK/Q9/68k/CMDS_QCC`, auf einem Host mit QCC gebaute unter
`Q9SDK/Q9/68k/CMDS_XQCC`. Auf Q9 selbst ist der Konfigurationsordner
`/dd/SYS`.

Fuer Intel-Macs gibt es zusaetzlich das Profil `[ACI]` und das
Ziel `qmake macX64`. Es erzeugt x86_64-Mach-O-Hostwerkzeuge unter
`Q9SDK/DEVTOOLS/MACOS_X86_64/BIN` mit Mindestziel macOS 10.13. Die Binaries
wurden auf Apple Silicon unter Rosetta gestartet; ein Test auf echter
Intel-Hardware steht noch aus.

Je Host/Compiler/Target-Kombination wird in **einer** `qmake.conf` ein benannter
Abschnitt angelegt, z. B. `[ACA]`, `[ACI]`,
`[AQQ]` oder `[QQQ]`.
Gemeinsame Toolchainwerte stehen in `[global]`; jeder Konfigurationsabschnitt
enthaelt seine eigenen Compiler-/Target-Werte. Das Projekt-`q9makefile` hat
dieselben Abschnittsnamen fuer seine Regeln. Die gemeinsame Datei des Q9SDK
ist `$Q9SDK/Q9/SYS/qmake.conf`, eine Datei für alle Entwicklungssysteme. Ist
`Q9SDK` gesetzt, lädt qmake auf macOS, Linux und Windows zuerst diese Datei;
auf Q9 selbst lädt es `/dd/SYS/qmake.conf`, wohin der Image-Bau dieselbe Datei
legt. Fehlt sie, sucht qmake auf macOS das ältere Hostprofil unter
`$Q9SDK/macOS/ARM64/SYS/qmake.conf` oder
`$Q9SDK/macOS/x86_64/SYS/qmake.conf`, passend zur Architektur, fuer die qmake
gebaut wurde. Fehlt auch das, gilt das lokale `TOOLCHAIN_FILE`, falls
vorhanden. Ohne SDK und ohne Profil funktionieren einfache Projekte mit den
eingebauten Vorgaben `cc` und `-std=c89`. Fuer Q9-Zielbuilds sucht qmake
zusaetzlich unter `$Q9SDK/Q9/<arch>/SYS` (sonst `$HOME/Q9SDK/...`); `-C DIR`
laedt explizit `DIR/qmake.conf`. Ohne `-P` baut qmake ein Ziel in
allen Abschnitten, die dieses Ziel definieren. So kann `all` mehrfach vorkommen,
waehrend etwa `all_q9` nur in Q9-Abschnitten steht. `-P <name>` waehlt einen
einzelnen Abschnitt, `--list-configs` zeigt die Namen. Die Variablen bleiben je
Aufruf getrennt; Ausgabepfade sollten daher pro Konfiguration eindeutig sein.
Environment und `-DNAME=value` haben weiterhin Vorrang vor Projekt-/Profilwerten.
Mit `HOST_PLATFORM` (macos, linux, windows oder q9) kann ein Profil auf das
System beschraenkt werden, auf dem sein Compiler laeuft. Bei normalem Aufruf
werden unpassende Abschnitte still uebersprungen; `-v` zeigt den Grund. Ein
explizites `-P` fuer ein unpassendes System ist ein Fehler.
Linkrezepte bleiben explizit. Image-Deployment fehlt noch.

Beispiel: dieselben Labelnamen duerfen pro Konfiguration eigene Regeln haben;
die Ausgabepfade sind absichtlich verschieden:

```text
[global]
DEFS = /dd/DEFS/Q9

[ACA]
all:
	clang -c src.c -o build/ACA/src.o
all_mac:
	qmake -P ACA all

[QQQ]
all:
	qcc --no-optimizer -c -o build/QQQ/src.r src.c
all_q9:
	qmake -P QQQ all
```

`qmake all` baut beide `all`-Regeln; `qmake all_q9` nur die Q9-Regel.

Das gemeinsame Profil liegt unter [`toolchains/qmake.conf`](toolchains/qmake.conf)
und enthaelt die Abschnitte `[ACA]`, `[ACI]`, `[AQQ]`, `[LGL]`, `[LQQ]`,
`[WCW]`, `[WQQ]` und `[QQQ]`. Die acht QCC-Werkzeuge `qcc`, `qcpp`, `qcir`,
`qir68k`, `qo68k`, `qost`, `qr68k` und `ql68k` besitzen jeweils ein eigenes
`q9makefile` mit Host- und QCC-Cross-Abschnitten.
Dieselbe Datei liegt auf dem Q9-System
unter `/dd/SYS/qmake.conf`; qmake liest sie dort ohne weitere Option, und
`qmake -P QQQ` wählt den Q9-Abschnitt. Es gibt keine einzelne Profil-Datei pro Kombination.

Ohne Zielargument nimmt `qmake` in jedem Konfigurationsabschnitt dessen erste
lokale Regel. Ein erstes `help:`-Ziel kann also je Konfiguration eine Hilfe
ausgeben. Die Ausgabe der Rezepte wird mitgeschnitten; Ziele, die in
`INTERACTIVE = start …` stehen, laufen dagegen direkt am Terminal, ohne
Mitschnitt und Statuszeile, und können Eingaben lesen, etwa um einen Emulator
zu starten. Erzeugt das Rezept keine gleichnamige Datei, wird es bei jedem Aufruf
ausgefuehrt. Fuer abgeschlossene Buildschritte koennen Rezepte eine Markerdatei
(z. B. mit `touch .built`) erstellen; deren Zeitstempel wird bei Folgelaeufen
fuer die Aktualitaetspruefung verwendet.

## Namensschema fuer Konfigurationen

Jede Toolchain-Konfiguration (ein benannter Abschnitt in `qmake.conf` und in
jedem `q9makefile`) wird durch einen festen Dreibuchstaben-Code identifiziert:
`<Buildsystem><Compiler><Zielsystem>`. Der erste und der dritte Buchstabe
stammen aus derselben Systemtabelle; Buildsystem und Zielsystem unterscheiden
sich nur bei Cross-Konfigurationen.

### Systemcodes (1. und 3. Stelle)

| Code | System                        |
|------|-------------------------------|
| `A`  | macOS arm64 (Apple Silicon)   |
| `I`  | macOS x86_64 (Intel)          |
| `Q`  | Q9 68K                        |
| `P`  | Q9 x86 (PC)                   |
| `L`  | Linux (Debian) x86_64         |
| `R`  | Linux (Raspberry OS) arm64    |
| `W`  | Windows 11 x86_64             |
| `H`  | Linux ARM32                   |
| `M`  | Q9 ARM64                      |
| `V`  | Q9 RV32 (RISC-V 32)           |
| `Y`  | Q9 RV64 (RISC-V 64)           |
| `E`  | Q9 ESP32 (Xtensa LX6)         |

Für `Y` und `E` gibt es erst Plattform-Blöcke; ihre Compiler-Blöcke folgen mit den
Compiler-Hüllen, die ein Q9-Modul verpacken.

### Compiler-Codes (2. Stelle)

| Code | Compiler                                         |
|------|---------------------------------------------------|
| `C`  | Clang                                            |
| `G`  | GNU GCC                                          |
| `Q`  | QCC (der eigene Compiler dieses Projekts)        |
| `M`  | nativer Compiler des Referenzsystems auf Q9      |
| `X`  | Cross-Compiler des Referenzsystems               |

Der Buchstabe `Q` wird in der System- und in der Compiler-Tabelle wiederverwendet; das ist
eindeutig, weil die Bedeutung jedes Buchstabens allein von seiner Position
im Dreibuchstaben-Code abhaengt, nicht vom Buchstaben selbst (dasselbe
Prinzip wie bei ISO-Laender- gegenueber Waehrungscodes).

### `[target: ...]`-Abschnitte in einer q9makefile

Eine q9makefile kann mehrere Konfigurationen mit einem Abschnitt `[target: COMPILER OS CPU]`
beschreiben, mit den Wörtern aus `[letters: ...]` in `qmake.conf` und `*` für jeden Wert. Für eine
Konfiguration nimmt qmake:

1. den Abschnitt mit ihrem genauen Namen (`[AQQ]`), wenn die q9makefile einen hat;
2. sonst den `[target: ...]`-Abschnitt, der zu ihrem Compiler und Zielsystem passt und die meisten
   festen Wörter hat. Zwei gleich genau passende Abschnitte sind ein Fehler.

Beispiel: Ein Abschnitt baut ein Programm mit QCC für Q9/68k auf jedem Entwicklungssystem.

```text
[target: QCC Q9 68K]
all: $(TARGET_OUTPUT_DIR)/$(APP)
$(TARGET_OUTPUT_DIR)/$(APP): free.c $(TARGET_TOOL_DEPS)
	$(TARGET_RUN_PREFIX) $(TARGET_CC) $(TARGET_CFLAGS) -I$(DEFS) -o "$(TARGET_OUTPUT_DIR)/$(APP)" $(SOURCE)
```

Was sich zwischen den Entwicklungssystemen unterscheidet, steht in den Host-Blöcken von
`qmake.conf`: `TARGET_RUN_PREFIX` legt das Ausgabeverzeichnis an und findet die Werkzeugkette
(Windows: nur das Verzeichnis; Q9: leer), `TARGET_TOOL_DEPS` nennt die Dateien, von denen ein
QCC-Bau abhängt (unter Windows und auf Q9 leer). Eine Variable in den Voraussetzungen darf zu
mehreren Dateien oder zu keiner werden.

Ohne `-P` führt qmake jede Konfiguration aus, die ein solcher Abschnitt abdeckt: jede Kombination
der Buchstabentabellen, deren Compiler und Zielsystem passen und die `qmake.conf` vollständig
beschreibt (ein Abschnitt mit ihrem Namen, oder ein `[host: OS CPU]`- und ein
`[target: COMPILER OS CPU]`-Block ohne `*`). `--list-configs` zeigt sie. Konfigurationen für ein
anderes Entwicklungssystem werden wie bisher übersprungen. Eine q9makefile darf bis zu 48
Konfigurationen haben.

`qmake -P NAME --dump-rules` gibt die Regeln und Befehle aus, die für eine Konfiguration gelten
(mit dem gewählten Abschnitt), ohne etwas auszuführen.

### Build-Matrix

| Buildsystem-OS         | Arch      | Compiler      | Zielsystem-OS           | Arch        | Cross | Code  |
|-------------------------|-----------|---------------|---------------------------|-------------|:-----:|:-----:|
| macOS                  | arm64     | Clang         | macOS                   | arm64       |   –   | `ACA` |
| macOS                  | arm64     | Clang         | macOS                   | x86_64      |   X   | `ACI` |
| macOS                  | arm64     | QCC           | Q9/68k                  | 68k         |   X   | `AQQ` |
| macOS                  | x86_64    | Clang         | macOS                   | x86_64      |   –   | `ICI` |
| macOS                  | x86_64    | QCC           | Q9/68k                  | 68k         |   X   | `IQQ` |
| Q9/68k                 | 68k       | QCC           | Q9/68k                  | 68k         |   –   | `QQQ` |
| Linux (Debian)         | x86_64    | GCC           | Linux (Debian)          | x86_64      |   –   | `LGL` |
| Linux (Debian)         | x86_64    | QCC           | Q9/68k                  | 68k         |   X   | `LQQ` |
| Linux (Raspberry OS)   | arm64     | GCC           | Linux (Raspberry OS)    | arm64       |   –   | `RGR` |
| Linux (Raspberry OS)   | arm64     | QCC           | Q9/68k                  | 68k         |   X   | `RQQ` |
| Windows 11             | x86_64    | Clang         | Windows 11              | x86_64      |   –   | `WCW` |
| Windows 11             | x86_64    | QCC           | Q9/68k                  | 68k         |   X   | `WQQ` |
| macOS                  | arm64     | QCC           | Q9 x86                  | x86         |   X   | `AQP` |
| macOS                  | x86_64    | QCC           | Q9 x86                  | x86         |   X   | `IQP` |
| Linux (Debian)         | x86_64    | QCC           | Q9 x86                  | x86         |   X   | `LQP` |
| Linux (Raspberry OS)   | arm64     | QCC           | Q9 x86                  | x86         |   X   | `RQP` |
| Windows 11             | x86_64    | QCC           | Q9 x86                  | x86         |   X   | `WQP` |
| Q9/68k                 | 68k       | QCC           | Q9 x86                  | x86         |   X   | `QQP` |
| Q9 x86                 | x86       | QCC           | Q9 x86                  | x86         |   –   | `PQP` |
| Q9 x86                 | x86       | QCC           | Q9/68k                  | 68k         |   X   | `PQQ` |

Begruendung der Compiler-Wahl je Host: Clang deckt alle drei Nicht-Linux-Hosts
ab (macOS arm64, macOS x86_64, Windows) und teilt sich damit ein Frontend und
eine Diagnoseausgabe; GCC bleibt der Linux-Familie (Debian und Raspberry OS)
vorbehalten, wo es bereits vorinstalliert ist.

Stand 2026-10-02 verwenden `qmake.conf` und jedes `q9makefile` in diesem
Repository diese Dreibuchstaben-Codes; die frueheren beschreibenden
Abschnittsnamen kommen nicht mehr vor. `ACA`, `AQQ` und `QQQ` wurden aus einem
sauberen Baum neu gebaut und Ende-zu-Ende verifiziert; `LGL` und `WCW`
besitzen einen `qmake.conf`-Abschnitt, sind aber noch unverifiziert (kein
Linux-/Windows-Testrechner). `ICI` (ein echter nativer Build auf
Intel-Mac-Hardware, im Unterschied zum Apple-Silicon-gehosteten Cross-Build
`ACI`) und die restlichen Matrixzeilen (`IQQ`, `RGR`, `RQQ`) sind noch nicht
als Konfigurationsabschnitt angelegt. Dasselbe gilt für alle Konfigurationen
mit dem System `P` (Q9 x86): Das x86-Backend von QCC ist noch in Arbeit,
`AQP` … `PQQ` bekommen ihre Abschnitte, sobald seine Optionen feststehen.
