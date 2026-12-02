# Bekannte Fehler und Lücken in QCC

*English version: [KNOWN_BUGS.md](KNOWN_BUGS.md)*

Stand: 2026-12-02. Jeder Eintrag wurde mit `qcir` und `tools/qccvm.py` nachgeprüft. **Still**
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
| 14 | Bibliotheksaufruf in einem Rückruf, den die Bibliothek aufruft (68k-Ziel, Programm mit `--largedata` gebaut) | `qsort(t, 3, sizeof(char *), cmp)`, wobei `cmp` `strcmp` oder `strlen` aufruft | das Programm endet beim ersten Vergleich ohne Meldung; derselbe Aufruf aus `main` geht, ein Rückruf ohne Bibliotheksaufruf geht | **still** |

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

**14 Bibliotheksaufruf in einem Rückruf.** Gefunden am 2026-12-02 mit dem qsort-Test der
68k-Bibliothek; er tritt auch mit der Bibliothek vor dem Umzug nach `Q9-QCLIB` auf. Eintrag 14
wurde im Emulator geprüft, nicht mit `qccvm.py`: dasselbe Programm ohne `--largedata` gebaut
läuft (so werden die Q9-Werkzeuge gebaut, Qqsort sortiert richtig). Das große Datenmodell
erreicht Funktionen über die Tabellen in a3/a4. Umweg: ohne `--largedata` bauen oder im
Rückruf ohne Bibliotheksaufrufe vergleichen (die Zieltests der Bibliothek nutzen `-largedata`).

**10 Member-Zugriff auf einen Cast.** `((T *) p)->a` endet still mit `FAIL`. Umweg: eine
Zeigervariable, `T *q = (T *) p; q->a`.

## Behoben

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
