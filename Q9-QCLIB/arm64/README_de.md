# q9-qclib – ARM64-Variante

Architekturabhängige ARM64-Teile der Q9-C-Bibliothek. Gemeinsame Header kommen aus `DEFS/Q9`;
ARM64-eigene Header liegen unter `DEFS/Q9/arm64/`.

English version: [README.md](README.md)

Die Bibliothek wird mit QCC im Datenmodell LP64 gebaut (`datamodel=LP64` in `qcc.conf`): `long`,
`size_t` und Zeiger haben 64 Bit, und Aufrufe folgen AAPCS64, sodass clang-Code sie aufrufen
kann. `va_list` ist das AAPCS64-`va_list`; `printf`, `fprintf`, `sprintf`, `snprintf`, `vprintf`,
`vfprintf`, `vsprintf` und `vsnprintf` lesen `%l`, `%ll`, `%z`, `%t`, `%j` als 64-Bit-Werte.
Die begrenzten Formatierer liefern die vollständige Ausgabelänge und terminieren jeden Puffer
mit positiver Größe. `hh` und `h` kürzen den Wert. `va_copy` (`stdarg.h`) kopiert den
32-Byte-Block in einen freien von 16 Kopierblöcken der Bibliothek (`q9_va_copy`); `va_end`
(`q9_va_end`) gibt ihn wieder frei. Höchstens 16 Kopien können gleichzeitig in Gebrauch sein;
eine weitere hält das Programm an, statt einen belegten Block wiederzuverwenden. `strtoll`,
`strtoull` und `llabs` kommen aus `../common/stdlib.c`; `unsigned long` rechnet seit 08.12.2026
bei Vergleich, Division und Schieben vorzeichenlos (KNOWN_BUGS 20).
Test gegen die Host-libc unter QEMU: `python3 tests/run_qemu.py tests/snprintf.c
../68k/tests/c99.c` (`Q9_FORGE_ROOT` nennt den Arbeitsbereich mit Q9-OS und DriveWire).
Nach jeder Änderung am Datenmodell oder an der Aufrufkonvention in QCC die
Bibliothek neu bauen.

---

Diese Datei ist Teil des Q9-Forge-Repositorys. Siehe https://github.com/Q9-Forge.
