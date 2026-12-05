# q9-ql68k – ROF-Linker für 68k-Module

[English](README.md)

`ql68k` liest ROF-Objekte und Bibliotheken und erzeugt ladbare 68k-Module
oder rohe Binärbilder. Die Implementierung bleibt im C89-Teilbereich, den
QCC selbst übersetzen kann.

## Build und Tests

- `make` baut den Host-Linker nach `build/ql68k`.
- `make test` führt die Golden-Tests aus; dafür wird `qr68k` benötigt.
- `make clean` entfernt den Host-Build.

## Speicher

Eingabe und Ausgabe verwenden bedarfsgerecht angelegte 4-KiB-Blöcke mit
einem virtuellen Limit von jeweils 32 MiB, auch auf dem Q9. Nur verwendete
Blöcke belegen Heap-Speicher. Die Blockzeigertabellen sind statisch; die
Nutzdaten der Ein- und Ausgabe vergrößern den Modulkopf-Datenspeicher nicht.

Das nicht-remote Datenfenster ist auf 65536 Bytes begrenzt, weil
`d16(a6)` nicht weiter reicht. Remote-Daten sind von dieser Grenze ausgenommen. Der Linker unterstützt bis zu 256 ROFs, 2048 Bibliotheksmodule,
32768 Symbole und 16384 Zeiger pro Liste.

Weitere Details zum ROF-Format, Modulaufbau und den Linkeroptionen stehen in
[README.md](README.md).
