# Q9-QCLIB/common – gemeinsamer C-Code

Englische Fassung: [README.md](README.md)

C-Funktionen, die auf jeder Ziel-CPU gleich sind. Regeln für die Dateien hier:

- normale C-Prototypen (zum Beispiel `int atoi(const char *s)`), keine Argumentrahmen;
- keine CPU-Schalter (`#ifdef __Q9_X86__` und ähnliche); was sich unterscheidet, gehört in das
  CPU-Verzeichnis oder hinter einen Typ aus `Q9-DEFS/include`;
- der QCC-Sprachumfang, weil die 68k-Bibliothek mit QCC gebaut wird;
- der übliche Dateikopf mit Edition History.

Auf 68k bekommt jede öffentliche Funktion einen Register-ABI-Adapter; auf x86 werden die
Funktionen direkt aufgerufen. Dateien: `search.c` (`qsort`, `bsearch`), `ctype.c` (Klassifizierung, `tolower`, `toupper`),
`stdlib.c` (`strtol`, `strtoul`, `atoi`, `atol`, `abs`, `labs`), `string.c` (12 String- und
Speicherfunktionen), `string_more.c` (die Stringfunktionen, die 68k in Assembler hat; nur x86),
`inet.c` (Byte-Reihenfolge, `inet_addr`, `inet_ntoa`), `xdr.c` (XDR-Speicherströme), `time.c` (Zeitumrechnung),
`net_socket.c` (Socket-Aufrufe über den Netzwerk-Dateimanager und `ioctl`), `net_netdb.c`
(Host-, Dienst- und Protokolldatenbank aus den Netzwerk-Datenmodulen, `gethostname`,
`sethostname`; nur 68k), `assert.c` (Fehlerbehandlung des Makros `assert` aus `assert.h`; 68k
und ARM64).

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
