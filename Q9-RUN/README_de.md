# Q9-Run

Q9-Run führt textuelle Stack-IR-Programme von Q9 aus. Der Interpreter lädt
Funktionen und Daten und verarbeitet die unterstützten Befehle auf einer
Stack-Maschine.

Hostversion in diesem Verzeichnis bauen und ausführen:

```sh
make
build/qrun pfad/zum/programm.ir
make test
```

Das optionale Argument `--arch=DATEI` lädt Architektureinstellungen wie die
Zeigergröße. Beispiele für 68k und ARM64 liegen unter `arch/`.

Der Interpreter unterstützt einen Teil des IR-Befehlssatzes und ersetzt noch
nicht jede Ziel-Laufzeitumgebung. Vorzeichenlose Vergleiche werden derzeit wie
vorzeichenbehaftete Vergleiche behandelt. Die Tests enthalten eine Prüfung für
zu große lokale Arrays.

Für den nativen Compilerpfad wird `QRUN_NATIVE` definiert und `src/qrun_all.c`
als eine Übersetzungseinheit übersetzt. `tools/build_native.sh` baut daraus nur
mit der Q9-QCC-Kette (qcpp, qcir, qir68k, qr68k, ql68k mit qclib) das 68k-Modul
`qrun` und prüft dessen Modulkopf. Die Ausführung auf dem Ziel muss noch
geprüft werden.

`qrun_vm_run` lagert die Array- und Zeigerbefehle in `qrun_exec_memory` aus: In
einer Funktion überschreitet die Ausführungsschleife die Sprungweite von 32 KB
des 68000.

## Dateien

| Pfad | Inhalt |
|---|---|
| `src/qrun_main.c` | Kommandozeile, `--arch=`-Datei, Start der VM |
| `src/qrun_ir.c`, `qrun_ir.h` | IR-Leser (Zeilen, Token) und Zeichenkettenpool |
| `src/qrun_vm.c`, `qrun_vm.h` | virtuelle Maschine: Programm laden und ausführen |
| `src/qrun_native.h` | Deklarationen für den nativen Bau (`QRUN_NATIVE`) |
| `src/qrun_all.c` | alle Quellen als eine Übersetzungseinheit für den nativen Bau |
| `tools/qccvm.py` | IR-Interpreter in Python, den die Compiler- und Optimierertests benutzen |
| `tools/qcc_merge.py` | fügt mehrere IR-Dateien zu einem Programm zusammen und prüft dabei, was ein Linker prüfen würde |
| `tools/build_native.sh` | baut das 68k-Modul mit der Q9-QCC-Kette |
| `tests/` | Regressionsprüfungen für `make test` |
| `examples/` | C-Beispiele mit ihrer IR |
| `arch/` | Architektureinstellungen für `--arch=` |
| `docs/` | [Architektur-Globals](docs/ARCH_GLOBALS_de.md) |

## Bedeutung der IR

Die IR-Befehle sind in [../docs/IR_OPCODES_de.md](../docs/IR_OPCODES_de.md) beschrieben.
`tools/qccvm.py` ist der Interpreter, den die Compiler- und Optimierertests benutzen; er legt fest,
wie sich die IR verhält. Q9-Run richtet sich danach: Wo beide voneinander abweichen, hat
`qccvm.py` recht, und Q9-Run wird angepasst.
