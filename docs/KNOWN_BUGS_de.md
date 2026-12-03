# Bekannte Fehler und Lücken in QCC

*English version: [KNOWN_BUGS.md](KNOWN_BUGS.md)*

Stand: 2026-12-03. Jeder Eintrag wurde mit `qcir` und `tools/qccvm.py` nachgeprüft. **Still**
heißt: `qcir` endet mit `FAIL` oder liefert ein falsches Ergebnis ohne Meldung; diese Fälle
sind am dringendsten.

| # | Konstrukt | Testfall | Ergebnis | Art |
|---|---|---|---|---|
| 1 | Komma-Operator als Anweisung | `i = 1, j = 2;` | `FAIL` | **still** |
| 2 | Funktionszeiger als globale Variable | `int (*gfp)(int);` auf Dateiebene | `FAIL` | **still** |
| 3 | Funktionszeiger als Struct-Feld | `struct S { int (*fp)(int); };` | `FAIL` | **still** |
| 6 | `static struct` als lokale Variable | `static struct S s;` in einer Funktion | Meldung „static struct locals not yet supported“ | gemeldet |
| 7 | `++`/`--` auf ein Element über einen Zeiger | `p[1]++` mit `int *p` | Meldung | gemeldet |
| 8 | Gleichnamige `static`-Locals in zwei Funktionen | `int f(void){ static int c; return c; } int g(void){ static int c; return c; }` | Meldung „duplicate global 'c'“ | gemeldet |
| 9 | typedef auf eine erst später definierte Struktur | `typedef struct V V; struct V { int a; };` | Meldung „unknown struct or union 'V'“ | gemeldet |
| 10 | Member-Zugriff auf einen geklammerten Cast | `((struct S *) p)->a` | `FAIL` | **still** |
| 11 | `sizeof` mit nicht konstantem Index | `sizeof(p[i++])` | Meldung „unknown function 'sizeof'“ | gemeldet |
| 12 | Statische lokale Variable, deren Initialisierer mit einer Konstanten beginnt | `static int x = 5 + 3;` in einer Funktion | `FAIL` (die Zahl allein passt auf die Konstanten-Alternative, die nicht zurücksetzt) | **still** |
| 13 | Aufzählung ohne Namen | `enum { E = 3 };` | `FAIL` | **still** |
| 15 | Vorzeichenbehaftetes `short`/`char` aus dem Speicher lesen | `short s; short *p = &s; s = -1;`, dann `*p`, oder ein `short`-Strukturfeld | 65535 statt -1: Die IR-Kennzeichen `h`/`c` unterscheiden nicht zwischen mit und ohne Vorzeichen, das 68k-Backend erweitert jeden 1- und 2-Byte-Ladevorgang mit Nullen | **still** |

## Hinweise

**1 Komma-Operator als Anweisung.** Im `for`-Kopf funktioniert er
(`for (i = 0, j = n; ...; i++, j--)`). Eine Änderung, die die Zuweisungsaktion von
`assignStmt` nach `assignItem` verlegte, machte die Anweisungsform möglich und ließ die
Suite grün, brach aber den selbst übersetzten Compiler auf dem 68030: Nach einer
Kettenzuweisung verlor die nächste einfache Zuweisung ihren Store. Kleinster Testfall für
diese Nebenwirkung: `char a; char b; char c; int main(){ a = b = 0; c = 1; putint(c); }`
gibt mit der Änderung 0 statt 1 aus. Die Ursache liegt im Zusammenspiel von Aktionsprotokoll
und Backtracking (siehe [PARSEC_ARCHITECTURE.md](../Q9-PARSEC/docs/PARSEC_ARCHITECTURE.md),
Abschnitt 5.3); die Änderung wurde zurückgenommen. `runtests.sh` hält die Fälle fest, die
richtig bleiben müssen.

**2, 3 Funktionszeiger.** Lokale Variablen und Parameter gehen (`int (*fp)(int);`).
Umweg für globale Variablen und Struct-Felder: ein typedef,
`typedef int (*FP)(int); FP gfp;`.

**8 Gleichnamige `static`-Locals.** Ein lokales `static` wird als globale Variable unter
seinem eigenen Namen angelegt; ein zweites gleichnamiges in einer anderen Funktion ist
deshalb ein Duplikat. Umweg: verschiedene Namen.

**10 Member-Zugriff auf einen Cast.** `((T *) p)->a` endet still mit `FAIL`. Umweg: eine
Zeigervariable, `T *q = (T *) p; q->a`.

## Behoben

- **putchar umging die Bibliothek** (2026-12-03): `putchar` war immer die eingebaute Ausgabe,
  die das Byte unverändert auf Pfad 1 schreibt. Am Terminal kam ein CR-Zeilenende deshalb ohne
  LF (`dir` ließ den Prompt in seiner letzten Zeile stehen), und ein neu geöffnetes stdout
  wurde übergangen. Ein Programm, das `putchar` deklariert (stdio.h), ruft jetzt die
  Bibliothek; nur ein undeklariertes `putchar` bleibt eingebaut (Testprogramme). Geprüft:
  `runtests.sh` (Wahl im IR), die Bytes am Zielterminal (`\r\n`), die Zieltests strtol und
  time gleich zum Host.
- **Strukturfeld als Wertparameter** (2026-12-03, gefunden über die Q9-Netzwerk-Tools): Ein Feld,
  das selbst eine Struktur ist (`s.a`, `p->a`, `g.a`, `s.t[i]`), wurde mit `LOADIND` gelesen;
  sein erstes Wort diente damit als Adresse der Kopie. `inet_ntoa(sa.sin_addr)` gab `0.0.0.0`
  aus oder endete mit einem Busfehler (`ping`, `ifconfig`); auch eine Strukturzuweisung aus
  einem solchen Feld war falsch. Ein Strukturwert ist jetzt seine Adresse. Geprüft: fünf Fälle
  in `runtests.sh` im 68k-Simulator (falscher Code ergibt 0), der Zieltest
  `Q9-QCLIB/68k/tests/inet.c` gleich zur Host-libc, qcpp, ql68k und qccb byte-gleich auf der
  68030, Selbstübersetzung 5/5.
- **14 Bibliotheksaufruf in einem Rückruf** (2026-12-03): Unter `-largedata` läuft jeder
  Bibliotheksaufruf über eine Hülle, die die Rücksprungadresse ihrer Aufrufstelle in d7
  aufbewahrte, solange die Bibliotheksfunktion lief. Ein Rückruf, der selbst die Bibliothek
  aufrief (`qsort` -> `cmp` -> `strcmp`), überschrieb d7, und der äußere Aufruf kehrte später in
  den Rückruf zurück; das Programm endete ohne Meldung. Die Hülle legt die Rücksprungadresse jetzt
  auf einen kleinen eigenen Stapel (`tc_extret_stk`, 64 Ebenen; ein voller Stapel beendet das
  Programm mit QErr$StkOvf) und benutzt nur a1/a2. Geprüft: Der Zieltest
  `Q9-QCLIB/68k/tests/callback.c` (qsort und bsearch, drei Verschachtelungsebenen) ist identisch
  mit der Host-libc und scheitert mit dem alten Backend; `runtests.sh` prüft die Form der Hülle;
  qcpp, ql68k und qccb laufen auf der 68030 byte-gleich.
- **4 Ganzzahl-Suffix `U`** (2026-12-01): `tc_number` las das Suffix hinter statt in der
  Zahl. Konstanten mit `U` und Konstanten jenseits von `int` (`0x80000000`) sind jetzt
  `unsigned int`; `-1 < 0U` ergibt 0. Geprüft mit `qccvm.py` und dem 68k-Simulator
  (`runtests.sh`); der Lauf auf dem Zielsystem steht noch aus. `0U` ist keine
  Nullzeiger-Konstante mehr, `p == 0U` wird gemeldet.
- **5 Initialisiererliste an lokalem `static`-Array** (2026-11-30), seit 2026-12-01 auch eine
  Zeichenkette (`static const char m[] = "abc";`).

## Regel

Ein Fehler gilt als behoben, wenn die ganze Kette läuft: QCC-Frontend → IR → `qccvm.py` →
Backend → Zielsystem, mit einem Test in `runtests.sh`, dessen Sollwert das richtige Ergebnis
vom typischen falschen unterscheidet.
