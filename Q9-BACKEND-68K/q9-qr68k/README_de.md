# q9-qr68k – 68k-Assembler mit ROF-Ausgabe

[English](README.md)

`qr68k` übersetzt 68k-Assemblerquellen in verschiebbare ROF-Objektdateien für
den Q9-Linker. Der Quelltext wird mit einem 4-KiB-Puffer pro Durchlauf gelesen.
Makroexpansionen sowie Code und initialisierte Daten belegen dynamisch
zugewiesene 4-KiB-Blöcke. Die virtuellen Grenzen betragen 32 MiB für
Makroexpansionen, 16 MiB für Code und 8 MiB für initialisierte Daten.

```sh
make -C Q9-BACKEND-68K/q9-qr68k
qr68k [Optionen] eingabe.a ausgabe.r
```

Mit `-m<n>` wählt man die Ziel-CPU (0 = 68000, 1 = 68010, 2 = 68020/CPU32,
3 = 68030, 4 = 68040, 6 = 68060). Ab `-m2` gibt es die langen Sprünge `bra.l`,
`bsr.l` und `Bcc.l` sowie den Operanden `(ausdruck,pc)` mit 32-Bit-Distanz;
zu weite Sprünge zu lokalen Zielen werden dann von selbst lang.

Die vollständige Beschreibung der Optionen, des Objektformats und der
unterstützten Syntax steht in der [englischen Dokumentation](README.md).
Die Regressionstests laufen mit `make test`; für den Vergleich mit einer
Baseline dient `python3 tests/test_streaming.py /pfad/zur/qr68k-baseline`.
