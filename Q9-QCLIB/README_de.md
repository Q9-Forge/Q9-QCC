# Q9-QCLIB – C-Bibliotheken der Q9-Werkzeugkette

Englische Fassung: [README.md](README.md)

Hier liegen die C-Bibliotheken für alle Ziel-CPUs. Code, der auf jeder CPU gleich ist, wird
einmal geschrieben; jede CPU behält nur, was sich wirklich unterscheidet.

| Verzeichnis | Inhalt |
|---|---|
| `common/` | gemeinsamer C-Code aller CPUs, mit normalen Prototypen und ohne CPU-Schalter |
| `68k/` | 68k-Bibliothek `qclib.l`: Systemaufruf-Wrapper und schnelle String-Routinen in Assembler, Startcode `q9_start.r`, CPU-eigenes C, Bau und Tests |
| `x86/` | x86-Bibliothek: Systemdienst-Schicht und CPU-eigenes C (noch nicht baubar, siehe dortiges README) |
| `arm64/` | Platzhalter für die ARM64-Bibliothek |

Die öffentlichen Header bleiben in `Q9-DEFS/include`.

## Stand

- Die 68k-Bibliothek ist unverändert aus `Q9-BACKEND-68K/q9-qclib` hierher umgezogen; Bau,
  Golden-Dateien und Zieltests sind gleich geblieben.
- `common/` ist noch leer. Die Funktionen ziehen gruppenweise um (zuerst `qsort`/`bsearch` und
  `ctype`), jede Gruppe auf 68k gegen die Golden-Dateien und die Host-C-Bibliothek geprüft.
- Auf 68k rufen Programme die Bibliothek über das Register-ABI auf (Argumente in `d0`, `d1`,
  dann auf dem Stack). Eine C-Funktion aus `common/` wird deshalb über einen kleinen
  Assembler-Adapter erreicht; diese Adapter sollen aus einer Liste von Namen und
  Argumentzahlen erzeugt werden.

## Bau

```sh
make -C 68k          # build/qclib.l und build/q9_start.r
make -C 68k test     # Golden-Dateien
```

Mit `qmake` durchläuft das oberste `q9makefile` `Q9-QCLIB` nach dem 68k-Backend.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
