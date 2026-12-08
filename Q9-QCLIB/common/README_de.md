# Q9-QCLIB/common – gemeinsamer C-Code

Englische Fassung: [README.md](README.md)

C-Funktionen, die auf jeder Ziel-CPU gleich sind. Regeln für die Dateien hier:

- normale C-Prototypen (zum Beispiel `int atoi(const char *s)`), keine Argumentrahmen;
- keine CPU-Schalter (`#ifdef __Q9_X86__` und ähnliche); was sich unterscheidet, gehört in das
  CPU-Verzeichnis oder hinter einen Typ aus `Q9-DEFS/include`;
- der QCC-Sprachumfang, weil die 68k-Bibliothek mit QCC gebaut wird;
- der übliche Dateikopf mit Edition History.

Auf 68k werden die Dateien mit der Registerkonvention gebaut (einziger Modus von `qir68k`) und wie auf x86
direkt unter ihrem eigenen Namen aufgerufen. Der 68k-Bau definiert `QCLIB_ASM_ATOI_ABS`; damit
fallen `atoi`, `atol`, `abs` und `labs` aus `stdlib.c` weg, weil 68k sie in Assembler hat. Dateien: `search.c` (`qsort`, `bsearch`), `ctype.c` (Klassifizierung, `tolower`, `toupper`),
`stdlib.c` (`strtol`, `strtoul`, `atoi`, `atol`, `abs`, `labs`; C99-`strtoll`, `strtoull` und `llabs` nur auf
68k und ARM64, das x86-Backend kann noch nicht 64 Bit rechnen), `string.c` (12 String- und
Speicherfunktionen), `string_more.c` (die Stringfunktionen, die 68k in Assembler hat; nur x86),
`inet.c` (Byte-Reihenfolge, `inet_addr`, `inet_ntoa`), `xdr.c` (XDR-Speicherströme), `time.c` (Zeitumrechnung),
`net_socket.c` (Socket-Aufrufe über den Netzwerk-Dateimanager und `ioctl`), `net_netdb.c`
(Host-, Dienst- und Protokolldatenbank aus den Netzwerk-Datenmodulen, `gethostname`,
`sethostname`; nur 68k), `assert.c` (Fehlerbehandlung des Makros `assert` aus `assert.h`; 68k
und ARM64).

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
