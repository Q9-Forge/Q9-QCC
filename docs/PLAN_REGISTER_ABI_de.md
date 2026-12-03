# Plan: eine Aufrufkonvention auf 68k

*English version: [PLAN_REGISTER_ABI.md](PLAN_REGISTER_ABI.md)*

Stand: Plan, nicht begonnen (2026-12-03). Entscheidung: Die 68k-Bibliotheken bleiben kompatibel
zum Referenzsystem, und QCC übersetzt **jede** Funktion mit der Registerkonvention des
Referenzsystems, so wie der Referenz-C-Compiler. Die Register-Hüllen der Bibliothek entfallen
damit.

## 1. Ausgangslage

QCC benutzt auf 68k heute zwei Aufrufkonventionen (`Q9-BACKEND-68K/q9-qir68k/src/qcc_backend_c.cpp`):

| Aufruf | Konvention heute | Stelle |
|---|---|---|
| extern (`CALLEXT`, Bibliothek) | Registerkonvention: ein 8-Byte-Fenster d0:d1 in Aufrufreihenfolge (ein `double` belegt beide Hälften; passt ein Argument nicht mehr, gehen alle weiteren auf den Stack), der Rest auf den Stack, Ergebnis in d0 | `CALLEXT` |
| intern (`CALL`, eigene Funktionen) | alle Argumente in Quelltextreihenfolge auf den Stack, Ziel `tc_<name>`, der Aufrufer räumt ab; Parameter bei `8+4*(nargs-1-slot)(a5)`, bei variablen Argumentlisten aufsteigend | `CALL`, `slotAddress()` |
| indirekt (`CALLIND`) | Stack, dazu Argument 1 und 2 als Kopie in d0/d1 (seit #35), damit beide Arten von Ziel bis drei Argumente funktionieren | `CALLIND` |
| Funktion als Wert | `PUSHFN` zeigt auf `tc_<name>`, `PUSHFNEXT` auf den externen Einsprung | `PUSHFN`, `PUSHFNEXT` |
| `main` | das Backend erzeugt einen Register-Einsprung `main:`, der `tc_main` ruft | main-Hülle, `startup/q9_start.a` |

Folgen in der Bibliothek (`Q9-QCLIB/68k`):

- 85 erzeugte Register-Einsprünge für die C-Funktionen aus `common/` (`adapters.list`,
  `tools/gen_adapters.py`, neun `src/adp_*.a`); eine C-Datei in `68k/src`, die eine Funktion aus
  `common/` ruft, braucht ebenfalls einen solchen Einsprung (Falle aus #41).
- 44 Funktionen in 12 C-Dateien nehmen einen Argumentrahmen (`int *a`) und werden über
  handgeschriebene Assembler-Hüllen erreicht (`file.a`, `printf.a`, `mem.a`, `extra_*.a`;
  64 Aufrufe von `tc_`-Funktionen aus Assembler).
- Die Assembler-Blattfunktionen (`_os_*`, String- und Speicherroutinen) haben die
  Registerkonvention schon und bleiben, wie sie sind.

Nicht betroffen: das x86- und das ARM64-Backend sowie das IR. Die Änderung liegt im
68k-Backend und in der 68k-Bibliothek; `-largedata` behält Funktionstabelle (a4) und
Extern-Hülle.

## 2. Ziel

- Jede Funktion, die das 68k-Backend erzeugt, wird mit der Registerkonvention betreten:
  dasselbe d0:d1-Bytefenster und dieselbe Stackreihenfolge wie heute bei `CALLEXT`, Ergebnis in
  d0 (d0:d1 bei `double`).
- Jeder Aufruf, intern oder extern, entsteht so wie heute `CALLEXT`.
- Der Prolog einer Funktion kopiert ihre Register-Argumente in die Parameterplätze; Parameter
  vom Stack werden in der Reihenfolge des Referenzsystems gelesen.
- Funktionen mit variabler Argumentliste bekommen den Aufbau, den der Referenz-Compiler benutzt
  (siehe Schritt 1).
- Die Bibliothek verliert `adapters.list`, den Generator, die `adp_*.a` und die
  handgeschriebenen Hüllen; die Rahmenfunktionen bekommen normale Prototypen.
- Objektdateien von QCC und vom Referenz-Compiler lassen sich in beide Richtungen
  zusammenlinken.

## 3. Schritte

Jeder Schritt ist ein eigener PR und besteht die Tests aus Abschnitt 4, bevor der nächste
beginnt.

| # | Schritt | Inhalt | Umfang |
|---|---|---|---|
| 1 | Referenz vermessen | Kleine Proben mit dem Referenz-Compiler übersetzen (`xcc` der Referenz-Werkzeugkette unter Wine, `q9_ref_run`) und disassemblieren: 1 bis 4 Argumente mit `int`/`double` gemischt, eine Funktion mit variabler Argumentliste samt Aufrufer, Struktur als Argument und als Ergebnis, Funktionszeiger, `char`/`short`-Argumente. Ergebnis: eine ABI-Beschreibung `docs/ABI_68K.md` (EN/DE) | klein |
| 2 | Backend hinter einem Schalter | Option `-regabi` in `qir68k`: Prolog kopiert d0/d1, `CALL`/`CALLP` wie `CALLEXT`, `PUSHFN` und Namen ohne `tc_`, keine main-Hülle; der alte Modus bleibt Standard | mittel |
| 3 | Variable Argumentlisten | Prolog und `VAARG` mit dem in Schritt 1 gemessenen Aufbau | mittel |
| 4 | Bibliothek, gemeinsamer Teil | `common/` mit `-regabi` bauen, Adapter gruppenweise entfernen | mittel |
| 5 | Bibliothek, Rahmenfunktionen | Die 44 Rahmenfunktionen mit normalen Prototypen neu schreiben, handgeschriebene Hüllen löschen | mittel |
| 6 | Kompatibilitätsbeweis | Eine QCC-Objektdatei mit einer vom Referenz-Compiler übersetzten zusammenlinken, Aufrufe in beide Richtungen (mit `double` und variabler Argumentliste), auf dem Ziel laufen lassen | klein |
| 7 | Ganze Kette | Selbstübersetzung, byte-gleiche Werkzeuge auf der 68030, alle Q9-Tools (Bau, Start, Funktionstest) | mittel |
| 8 | Umschalten | `-regabi` wird der einzige Modus, alte Codepfade und der Schalter entfallen, Doku und SDK-Ablage nachgezogen | klein |

## 4. Tests in jedem Schritt

- `Q9-PARSEC/runtests.sh` (68k-Simulator-Fälle in beiden Modi, solange der Schalter besteht)
- Golden-Dateien der Bibliothek (`make test`)
- Zieltests gegen die Host-libc (`tests/libc68k.sh`, alle Quellen)
- `qcpp_68k.sh`, `ql68_68k.sh`, `qccb_68k.sh` byte-gleich, `tools/test_selfhost_build.sh`
- ab Schritt 4: der Start- und Funktionstest aller Q9-Tools

## 5. Risiken

- `-largedata`: Interne Aufrufe laufen über die Funktionstabelle, externe über die
  Extern-Hülle; beide müssen a3/a4 mit dem neuen Einsprung richtig halten.
- `double`-Argumente und -Ergebnisse: Das Bytefenster muss genau zur Referenz passen (Schritt 1).
- Selbstübersetzung: Der Compiler selbst wird mit der neuen Konvention gebaut; ein Fehler zeigt
  sich erst in der nächsten Generation der Werkzeuge, daher die byte-gleichen Prüfungen.
- Namenskollisionen: Ohne das Präfix `tc_` teilt eine eigene Funktion den Namensraum mit der
  Bibliothek, wie im Referenzsystem.
- Abstimmung: Eine andere Sitzung arbeitet am ARM64-Backend; das IR darf sich nicht ändern, oder
  die Änderung wird vorher abgesprochen.
- Das SDK muss nach Schritt 8 neu abgelegt werden; jedes Tool wird neu gebaut.

## 6. Offene Entscheidungen

1. Funktionsnamen: `tc_` weglassen (wie die Referenz) oder einen internen Zweitnamen behalten?
2. `static`-Funktionen: ebenfalls mit Registerkonvention (einfach, ein Weg) oder frei?
3. Wie lange bleibt der alte Modus als Rückfall?
4. x86 und ARM64: später an die Aufrufkonventionen ihrer Referenzsysteme angleichen?

---

Diese Datei gehört zum Q9-Forge-Repository. Siehe https://github.com/Q9-Forge.
