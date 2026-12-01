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
