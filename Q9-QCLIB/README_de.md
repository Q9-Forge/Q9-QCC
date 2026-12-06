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
- `common/` enthält die bisher gemeinsamen Funktionen: `search.c` (`qsort`, `bsearch`) und `ctype.c`
  (Klassifizierung, `tolower`, `toupper`) und `stdlib.c` (`strtol`, `strtoul`, `atoi`, `atol`,
  `abs`, `labs`; 68k behält seine Assembler-Fassungen von `atoi`, `atol`, `abs`, `labs`), `string.c` (`strlen`,
  `strcmp`, `strcpy`, `strtok`, `memcpy` und weitere) und `string_more.c` (`strncat`, `strspn`,
  `memcmp`, `memmove`, `bzero` und weitere; nur x86, 68k hat sie in Assembler)
  und `inet.c` (`htonl`, `htons`, `ntohl`, `ntohs`, `inet_addr`, `inet_ntoa`; neu auf 68k)
  `xdr.c` (XDR-Speicherströme; neu auf 68k)
  und `time.c` (`gmtime`, `mktime`, `asctime`, `strftime` und weitere; `time()` bleibt je CPU).
  Weitere
  Gruppen folgen einzeln, jede auf 68k gegen die Golden-Dateien und die Host-C-Bibliothek geprüft.
- Auf 68k rufen Programme die Bibliothek über das Register-ABI auf (Argumente in `d0`, `d1`,
  dann auf dem Stack). Seit Schritt 4 von `docs/PLAN_REGISTER_ABI.md` werden die C-Dateien aus
  `common/` mit `qir68k -regabi` gebaut: Jede Funktion wird unter ihrem eigenen Namen mit dieser
  Konvention betreten, Programme mit und ohne `qcc --regabi` und die C-Dateien in `68k/src`
  rufen sie also direkt auf; die früheren generierten Adapter (`adapters.list`,
  `gen_adapters.py`, `src/adp_*.a`) sind entfallen. Den Bibliotheksblock in `68k/q9makefile` schreibt `68k/tools/gen_q9makefile_block.py`
  aus der Reihenfolge im Makefile.

## Bau

```sh
make -C 68k          # build/qclib.l und build/q9_start.r
make -C 68k test     # Golden-Dateien
```

Mit `qmake` durchläuft das oberste `q9makefile` `Q9-QCLIB` nach dem 68k-Backend.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
