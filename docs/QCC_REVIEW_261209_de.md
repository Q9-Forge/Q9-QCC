# QCC-Review C89/C99

*Englische Fassung: [QCC_REVIEW_261209.md](QCC_REVIEW_261209.md)*

**Datum des Reviews:** 2026-12-09

**Gutachter:** GitHub Copilot

**Repository:** Q9-Forge/Q9-QCC

**Umfang:** C-Implementierung in `Q9-FRONTEND-C/q9-qcir/` und C-Präprozessor in
`Q9-FRONTEND-C/q9-qcpp/`, dazu die dokumentierten Sprachgrenzen, die vorhandenen
Regressionstests und ausgewählte Belege aus der Implementierung.

> **Anmerkungen (Q9-Forge, 2026-12-09).** Der Text des Reviews ist sinngemäß übersetzt und
> inhaltlich unverändert. Jede Aussage wurde mit `qcir` auf Stand Q9-QCC 4bdfc38 geprüft.
> **Q9-Anmerkung** kennzeichnet eine Korrektur oder Aktualisierung, **Arbeitspaket** nennt die
> Aufgabe im Kapitel „C conformance“ von `WORKPLAN.md` in Q9SDK (`QCC-n`, `C89-n`, `C99-n`).
> Bug-Nummern beziehen sich auf [KNOWN_BUGS_de.md](KNOWN_BUGS_de.md).

## 1. Zusammenfassung

Q9-QCC hat einen umfangreichen C89-Kern und eine wachsende C99-Teilmenge. Die
Implementierung ist kein vollständiger ANSI-C89- oder ISO-C99-Compiler.

Die C89-Implementierung ist brauchbar und umfasst Funktionen, Deklarationen,
Strukturen, Unions, Zeiger, Arrays, Ausdrücke und Kontrollfluss. C99 wird
schrittweise umgesetzt und deckt bereits mehrere wichtige Merkmale ab, darunter
`_Bool`, `inline`, `restrict`, Deklarationen in `for`-Schleifen, benannte
Initialisierer, Compound Literals, flexible Array-Member, `long long`,
variadische Makros und `va_copy`.

Die größten verbleibenden Lücken sind Arrays variabler Länge, komplexe und
imaginäre Typen, hexadezimale Gleitkommaliterale, breite und Unicode-Literale,
Universal Character Names, `_Generic`, vollständige Bibliothekskonformität sowie
mehrere Randfälle bei verschachtelten Deklarationen, Member-Zugriffen und
Initialisierern.

Eine vollständige ISO-Konformitätstestsuite wurde nicht verwendet. Dieses
Dokument beschreibt die Sprachmerkmale, die im Repository nachgewiesen oder
erkennbar sind, und ist nicht als ISO-Zertifizierung zu lesen.

> **Q9-Anmerkung:** `_Generic` ist C11, nicht C99 (Abschnitt 4.2 sagt das selbst). Einfache
> Member-Ketten wie `p->n->v` und `a.b.c` funktionieren; nur Formen mit Index scheitern (Bug 29).
>
> **Arbeitspaket:** VLA `C99-1`, komplexe Typen `C99-12`, Hex-Gleitkomma `C99-8`, breite Literale
> `C89-8`/`C99-11`, UCN `C99-9`, Member-Zugriff `C89-3`, Initialisierer `C89-2`/`C99-2`, Bibliothek
> `C89-10`/`C89-11`/`C99-7`.

## 2. Vorgehen

Das Review stützt sich auf folgende Quellen:

- `Q9-FRONTEND-C/q9-qcir/data/qcc.ebnf`
- `Q9-FRONTEND-C/q9-qcir/data/qcc.lextab`
- `Q9-FRONTEND-C/q9-qcir/data/qcc_p.c`
- `Q9-FRONTEND-C/q9-qcpp/src/qcpp.c`
- `docs/KNOWN_BUGS.md`
- `docs/IR_OPCODES.md`
- Regressionstests für QCC, Präprozessor und Frontend

Folgende Tests wurden ausgeführt:

| Test | Ergebnis |
|---|---|
| QCC-Treiber, Smoke-Test | bestanden |
| Regressionstests C-Präprozessor | 87 bestanden, 0 fehlgeschlagen |
| C-Frontend, Smoke-Test | bestanden |
| Testziel im Makefile des C-Frontends | bestanden |
| 68k-Linker, Golden-Test | 60 bestanden, 0 fehlgeschlagen |

Der Frontend-Test gab bekannte Parser-Warnungen für das erzeugte `qcc_p.c` aus,
darunter eine inkompatible `realloc`-Deklaration und Warnungen zu Zeiger plus
String.

> **Arbeitspaket:** `QCC-7`.

## 3. Abdeckung ANSI C89/C90

### 3.1 Umgesetzte oder weitgehend umgesetzte Merkmale

#### Typen und Deklarationen

- `char`, `signed char`, `unsigned char`
- `short`, `signed short`, `unsigned short`
- `int`, `signed int`, `unsigned int`
- `long`, `signed long`, `unsigned long`
- `float`
- `double`
- `enum`
- `struct`
- `union`
- `void`
- Arrays und Zeiger
- Mehrere Deklaratoren
- Typedef-Deklarationen
- `extern`
- `static`
- `register`
- `const`
- `volatile`
- Funktionsprototypen und Funktionsdefinitionen
- Funktionsdefinitionen im K&R-Stil
- Variadische Funktionsdeklarationen und -definitionen
- Funktionszeiger als Deklaration, Variable, Feld und Typedef

#### Ausdrücke

- Arithmetische Operatoren
- Bitoperatoren
- Schiebeoperatoren
- Vergleichs- und Gleichheitsoperatoren
- Logische Operatoren
- Zuweisung und zusammengesetzte Zuweisung
- Unäre Operatoren
- Adress- und Dereferenzierungsoperator
- Array-Index
- Zugriff auf Struktur- und Union-Member
- Funktionsaufrufe
- Indirekte Funktionsaufrufe
- Bedingter Ausdruck
- Geklammerte Ausdrücke
- Casts
- `sizeof`
- Inkrement und Dekrement
- Zeichen- und Stringliterale
- Ganzzahlliterale
- Gleitkommaliterale
- Konstante Ausdrücke

#### Anweisungen

- Verbundanweisungen
- `if` und `else`
- `while`
- `do`
- `for`
- `switch`, `case` und `default`
- `break`
- `continue`
- `goto`
- Sprungmarken
- `return`
- Leere Anweisungen
- Ausdrucksanweisungen

#### Präprozessor

- `#include`
- `#define`
- `#undef`
- `#if`
- `#ifdef`
- `#ifndef`
- `#elif`
- `#else`
- `#endif`
- `#error`
- `#line`
- `#pragma`
- `defined`
- `#` (Stringifizierung)
- `##` (Token-Verkettung)
- `__FILE__`
- `__LINE__`
- `__DATE__`
- `__TIME__`
- Prescan und Rescan von Makroparametern

### 3.2 Fehlende oder unvollständige C89-Merkmale

- **Trigraphen sind nicht umgesetzt.** Die Präprozessor-Dokumentation führt das
  ausdrücklich als bekannte Grenze.

> **Q9-Anmerkung:** Bestätigt: `??>` ist ein Syntaxfehler.
>
> **Arbeitspaket:** `C89-9`.

- **Bitfelder sind nicht umgesetzt.** Die Grammatik liest die Feldbreite und
  gibt eine Meldung aus, aber Speicherlayout und maskierter Feldzugriff fehlen.

> **Q9-Anmerkung:** **Falsch.** Bitfelder sind umgesetzt: `struct S { unsigned a:3; unsigned b:5; }`
> mit `s.a = 5; s.b = 9;` erzeugt `BFSTORE 0 3` / `BFSTORE 3 5` und `BFLOAD` im IR, ohne Meldung.
>
> **Arbeitspaket:** `C89-7` (Layout, vorzeichenbehaftete Felder und Initialisierer auf allen drei
> Backends prüfen).

- **Verkettete Member-Zugriffe sind unvollständig.** Formen wie `p->n->v` und
  `a.b->c` werden erkannt, aber nicht vollständig erzeugt.

> **Q9-Anmerkung:** **Falsch.** `p->n->v`, `a.b->c` und `a.b.c` (auch als Zuweisungsziel) erzeugen
> korrektes IR. Nur die Formen mit Index unten scheitern.

- **Kombinationen aus Index und Member sind unvollständig.** Die Bugliste
  verzeichnet Fehler bei Formen wie:
  - `o->syms[i].name`
  - `strcmp(o->syms[i].name, n)`
  - `&objs[i].syms[k]`
  - `&a[i].m[k]`

> **Q9-Anmerkung:** Bestätigt (Bug 29): `o->syms[i].name = x` meldet „indexed member address must
> end after its subscript“; `&a[i].m[k]` endet mit `FAIL`.
>
> **Arbeitspaket:** `C89-3`.

- **Namenskollisionen statischer lokaler Variablen werden nicht behandelt.** Eine
  statische lokale Variable wird zu einem globalen Namen übersetzt. Zwei
  Funktionen mit gleichnamigen statischen Variablen erzeugen ein doppeltes
  globales Symbol.

> **Q9-Anmerkung:** Bestätigt (Bug 8, Meldung „duplicate global 'c'“).
>
> **Arbeitspaket:** `C89-2`.

- **`void *` ist nicht überall vollständig umgesetzt.** Bei `malloc`, `calloc`,
  `realloc` und `free` wird teils Zeiger auf `char` statt Zeiger auf `void`
  verwendet.

> **Q9-Anmerkung:** Bestätigt (Bug 26).
>
> **Arbeitspaket:** `C89-4`.

- **Casts von Zeigern nach `long long` sind auf 68k und x86 unvollständig.**
  ARM64 (LP64) hat eine vollständigere Umsetzung.

> **Q9-Anmerkung:** `long long` ist ein C99-Typ, das ist also keine C89-Lücke. Als Bug 31
> bestätigt.
>
> **Arbeitspaket:** `QCC-4`.

- **Einige Kombinationen aus Arrays und Membern werden bewusst nicht
  unterstützt.** Beispiele sind echte zweidimensionale Zugriffe in manchen
  Strukturzusammenhängen und verkettete Indizes nach einem Struktur-Member.

> **Q9-Anmerkung:** **Veraltet.** Seit Q9-QCC #95 (Bug 19) funktionieren Zeiger auf Arrays und
> Teilindizes, und `s->m[i][j]` auf ein zweidimensionales Member-Array erzeugt korrektes IR. Offen
> bleibt Bug 29 (Index innerhalb einer Member-Kette).
>
> **Arbeitspaket:** `C89-3`.

- **Statische lokale Strukturen sind nicht vollständig umgesetzt.**

> **Q9-Anmerkung:** Bestätigt (Bug 6, mit Meldung).
>
> **Arbeitspaket:** `C89-2`.

- **Die C89-Bibliothek ist nicht auf Konformität getestet.** Dieses Review deckt
  das Sprach-Frontend und das Verhalten der Projektbibliothek ab, nicht eine
  unabhängig geprüfte C89-Bibliothekstestsuite.

> **Arbeitspaket:** `C89-10`.
>
> **Q9-Anmerkung:** **Im Review nicht erwähnt:**
> - `<float.h>` und `<setjmp.h>` fehlen, obwohl C89 sie verlangt (`setjmp`/`longjmp` stehen in der
>   68k-Bibliothek): `C89-11`.
> - Breite Literale `L'a'` und `L"..."` sind C89, nicht C99, und enden mit einem Syntaxfehler: `C89-8`.
> - Bytes außerhalb von ASCII in Literalen: `char *s = "ä";` endet mit stillem `FAIL`: `C89-1`.
> - Struktur-Tags: `typedef struct V V;` vor der Definition (Bug 9) und die Selbstreferenz
>   `typedef struct N { struct N *next; } N;` (Bug 23): `C89-5`.
> - `++`/`--` auf ein indiziertes Element anderer skalarer Typen (Bug 7), `sizeof(p[i++])`
>   (Bug 11): `C89-6`.

## 4. Abdeckung C99

### 4.1 Umgesetzte C99-Merkmale

- `_Bool`
- `inline`
- `restrict` in Deklarationen und Zeigerdeklarationen
- Variablendeklaration am Anfang der `for`-Initialisierung
- Schleifenlokaler Gültigkeitsbereich für Deklarationen in `for`
- Gemischte Deklarationen und Anweisungen in Blöcken
- Benannte Initialisierer für Arrays
- Benannte Initialisierer für Strukturen und Unions
- Compound Literals
- Adresse von Compound Literals
- Flexible Array-Member
- `long long`
- `unsigned long long`
- 64-Bit-Ganzzahlarithmetik
- Variadische Makros nach C99
- `...` und `__VA_ARGS__`
- `_Pragma`
- `__func__`
- `va_copy`
- Abschließendes Komma in Enum-Deklarationen
- Namenlose Enum-Deklarationen
- Konstante Ausdrücke mit `enum`
- Ganzzahlige konstante Ausdrücke in Initialisierern und Array-Größen
- Adresskonstanten in Zeiger-Initialisierern
- Initialisierer für Arrays und Strukturen
- Suffixe `LL`, `ULL` und gemischte Ganzzahlsuffixe
- Gleitkommasuffixe `f`, `F`, `l`, `L`
- Gleitkommaliterale mit führendem Punkt
- `stdbool.h`
- `stdint.h`
- Teile von `stdarg.h`
- Ganzzahlgrenzen und Konstantenmakros nach C99

Die Grammatik des Frontends enthält C99-Merkmale in den Regeln für
Funktionsspezifizierer, Deklarationen in `for`-Schleifen, Initialisierung,
Compound Literals und Ganzzahlsuffixe.

### 4.2 Fehlende oder unvollständige C99-Merkmale

#### Arrays variabler Länge

Arrays variabler Länge (VLA) sind nicht umgesetzt. Array-Grenzen müssen auf den
unterstützten Deklarationswegen fest oder zur Übersetzungszeit bestimmbar sein.

Es gibt keine allgemeine Unterstützung für:

- Array-Größen zur Laufzeit in lokalen Deklarationen
- `[*]`-Parameter
- `sizeof(array)` mit Laufzeitgröße
- `typedef`-Namen mit Laufzeit-Array-Größe

> **Q9-Anmerkung:** Bestätigt. `int a[n];` erzeugt vier Folgemeldungen („array size: not a
> constant“, „array size must be positive“, …) statt einer.
>
> **Arbeitspaket:** `C99-1`.

#### Komplexe und imaginäre Typen

- `_Complex` ist nicht umgesetzt.
- `_Imaginary` ist nicht umgesetzt.
- `<complex.h>` ist nicht umgesetzt.

> **Q9-Anmerkung:** Bestätigt (`double _Complex z;` ist ein Syntaxfehler).
>
> **Arbeitspaket:** `C99-12`.

#### Breite und Unicode-Literale

- Breite Stringliterale `L"..."` setzt das Frontend nicht vollständig um.
- Breite Zeichenliterale `L'...'` sind nicht vollständig umgesetzt.
- Die C99-Literale `u""` und `U""` sind nicht umgesetzt.
- Universal Character Names wie `\uXXXX` und `\UNNNNNNNN` sind nicht umgesetzt.
- `<wchar.h>` und `<wctype.h>` sind nicht vollständig.

> **Q9-Anmerkung:** Korrekturen: `L"..."` und `L'...'` gibt es schon in C89 (`C89-8`). `u""` und
> `U""` sind C11, nicht C99 (zurückgestellt). `<wchar.h>` und `<wctype.h>` fehlen ganz. UCNs
> bestätigt: `"ä"` ist ein Syntaxfehler.
>
> **Arbeitspaket:** `C89-8`, `C99-9`, `C99-11`.

#### Hexadezimale Gleitkommaliterale

Hexadezimale Gleitkommaliterale wie `0x1p-2` sind nicht umgesetzt.

> **Q9-Anmerkung:** Bestätigt.
>
> **Arbeitspaket:** `C99-8`.

#### `_Generic`

C99 selbst enthält `_Generic` nicht; es kam mit C11. In QCC ist es nicht
umgesetzt.

> **Q9-Anmerkung:** Richtig, aber Abschnitt 1 zählt `_Generic` trotzdem zu den C99-Lücken.
>
> **Arbeitspaket:** zurückgestellt (Zeile C11).

#### `_Alignas`, `_Alignof`, Atomics und C11-Merkmale

Folgende C11-Merkmale sind nicht umgesetzt:

- `_Alignas`
- `_Alignof`
- `_Atomic`
- `_Noreturn`
- `_Static_assert`
- `thread_local`
- `_Generic`

> **Q9-Anmerkung:** Bestätigt (`_Static_assert(1, "x");` ist ein Syntaxfehler).
>
> **Arbeitspaket:** zurückgestellt (Zeile C11).

#### `restrict`

`restrict` wird syntaktisch erkannt. Die Implementierung liest den Qualifizierer
und vermeidet, versehentlich den const-Zustand des Ziels zu setzen, setzt aber
keine Alias-Analyse oder Optimierung im Sinne von C99-`restrict` um.

> **Q9-Anmerkung:** Keine Konformitätslücke: `restrict` erlaubt dem Compiler nur Optimierungen,
> eine konforme Implementierung darf es ignorieren.
>
> **Arbeitspaket:** `C99-10` (als reine Syntax dokumentieren).

#### `inline`

`inline` wird für externe Deklarationen, `static inline` und die Reihenfolge mit
`static` erkannt. Die vollständigen C99-Bindungsregeln für `inline`, externe
`inline`-Definitionen über Übersetzungseinheiten hinweg und das vollständige
Symbol- bzw. Einmal-Definitions-Verhalten sind weder dokumentiert noch auf
Konformität getestet.

> **Arbeitspaket:** `C99-5`.

#### Benannte Initialisierer

Die Implementierung unterstützt Array- und Struktur-Designatoren sowie
abschließende Kommas.

Unvollständig oder offen sind:

- tiefer verschachtelte Struktur- und Array-Initialisierer
- verschachtelte Klammern zusammen mit wiederholten Designatoren
- Initialisierer mit allen Formen konstanter Ausdrücke nach C99
- Ausdrücke in statischen lokalen Variablen, die vom Backtracking abhängen
- einheitliche Behandlung zu langer Initialisierungslisten

Die Bugliste dokumentiert einen offenen Fall eines statischen lokalen
Initialisierers mit konstantem Ausdruck, zum Beispiel `static int x = 5 + 3;`.

> **Q9-Anmerkung:** Bug 12 ist ein C89-Problem (statischer Initialisierer), kein C99-Problem; als
> stilles `FAIL` bestätigt. „Zu lange Initialisierungslisten“: Die Grenze von 256 Werten wurde mit
> Q9-QCC #98 aufgehoben.
>
> **Arbeitspaket:** `C89-2` (Bug 12), `C99-2` (verschachtelte Designatoren).

#### Compound Literals

Compound Literals mit einfachen Werten, Array-Typen, Strukturtypen und
Laufzeitausdrücken als Elementen werden unterstützt.

Unvollständig sind:

- tief verschachtelte Compound Literals
- manche Cast-Operanden und Zeigerkombinationen
- Randfälle bei Lebensdauer und Gültigkeitsbereich
- Adresse von Compound Literals in jedem erlaubten Ausdruckszusammenhang

> **Arbeitspaket:** `C99-3`.

#### Flexible Array-Member

Flexible Array-Member werden erkannt, ein grundlegendes Layout ist vorhanden.

Nicht oder nicht vollständig umgesetzt:

- flexible Array-Member in Unions
- flexible Array-Member vor einem benannten Member
- `sizeof` auf einen flexiblen Array-Member
- alle Randfälle bei Initialisierung und Speicheranforderung einer Struktur mit
  flexiblem Array

> **Q9-Anmerkung:** **Größtenteils falsch.** Ein flexibler Array-Member in einer Union wird
> abgewiesen („not allowed in a union“), einer vor einem weiteren Member ebenso („must be the last
> field“), und `sizeof(struct F)` liefert die Größe ohne das Array. `sizeof` auf den Member selbst
> ist kein gültiges C (unvollständiger Typ). Offen sind nur die Initialisierungsfälle.
>
> **Arbeitspaket:** `C99-4`.

#### 64-Bit-Werte

`long long` und `unsigned long long` werden unterstützt, einschließlich
64-Bit-Arithmetik und zielspezifischer Aufrufkonventionen.

Verbleibende Einschränkungen:

- die Unterstützung von `long long` und breiten Werten unterscheidet sich
  zwischen 68k, x86 und ARM64
- Parameter und Ergebnisse von Funktionen auf ILP32 (68k/x86) hatten früher
  Probleme mit Wiedereintrittsfähigkeit; für nicht-variadische Funktionen sind
  sie als behoben dokumentiert
- Zeiger-Casts nach 64-Bit-Ganzzahltypen sind auf 68k/x86 unvollständig
- Randfälle bei Umwandlungen zwischen vorzeichenbehaftet und vorzeichenlos
  brauchen noch eine Prüfung je Ziel

> **Arbeitspaket:** `QCC-3`, `QCC-4`.

#### Bibliothek

Die Header und Quellen des Projekts unterstützen die C99-Bibliothek teilweise.

Fehlend oder unvollständig:

- vollständige Konformität von `<inttypes.h>`
- vollständige Unterstützung von `<iso646.h>`
- `<complex.h>`
- `<tgmath.h>`
- vollständige Header für breite Zeichen
- vollständige Abdeckung der Typen fester, Mindest- und schnellster Breite
- das Grenzverhalten aller C99-Bibliotheksfunktionen
- vollständige `errno`- und zielspezifische Fehlersemantik
- unabhängige Konformitätstests für alle Funktionen der Standardbibliothek

> **Q9-Anmerkung:** `<iso646.h>`, `<complex.h>`, `<tgmath.h>`, `<wchar.h>` und `<wctype.h>` fehlen
> ganz; `<inttypes.h>` hat kein `strtoimax`/`imaxabs`.
>
> **Arbeitspaket:** `C99-7`, `C99-11`, `C99-12`, `C89-10`.

## 5. Präprozessor

Der Präprozessor setzt einen großen Teil des Verhaltens nach C89 und C99 um,
darunter variadische Makros, `_Pragma`, `##`, leere Makroargumente,
Platzhalter und reproduzierbare Werte für `__DATE__`/`__TIME__`.

Bekannte Grenzen:

- keine Trigraphen
- die Arithmetik in `#if` ist auf 32-Bit-Ziele ausgelegt
- `-Dx=a+b` führt für den ganzen Ausdruck keinen zweiten Lexer-Durchlauf aus
- ein Makro-Prescan kann keine Aufrufklammer jenseits der Argumentgrenze
  verbrauchen
- tiefe Verschachtelung von Makros und Argumenten endet an festen Grenzen
- die Zeilennummern können sich bei manchen Include-Kombinationen verschieben
- breite Literal-Präfixe wie `L"..."` werden nur in wenigen Sonderfällen
  erkannt

> **Arbeitspaket:** Trigraphen `C89-9`, `#if` mit 64 Bit `C99-6`, `-D`/Prescan/Zeilennummern
> `QCC-6`, Verschachtelungsgrenzen `QCC-5`, breite Präfixe `C89-8`.

## 6. Bekannte interne Einschränkungen

Das Frontend enthält bewusst Ziel- und Implementierungsgrenzen, die nicht der
normalen C-Semantik entsprechen.

- Pools und Felder fester Größe
- feste Höchstzahl an Array-Dimensionen
- feste Höchstlängen für Bezeichner und Literale in mehreren Parser-Strukturen
- erzeugter statt handgeschriebener Parser-Quelltext
- der Parser-Quelltext muss nach Grammatikänderungen neu erzeugt werden
- durch Backtracking können nicht unterstützte Konstrukte ohne genaue Meldung
  scheitern
- 68k ist das vollständigste Backend
- x86, ARM64 und RISC-V sind ungleich weit
- die native Ausführung von QCC auf Q9 ist im Emulator nicht vollständig
  geprüft

> **Q9-Anmerkung:** **Teilweise veraltet.** Seit Q9-QCC #95, #97 und #98 vergrößern die Werkzeuge
> ihre Tabellen bei Bedarf; feste Grenzen bleiben für 255 Strukturen/Signaturen und einige Längen.
> Die ganze Kette lief im 68030-Emulator (Q9-QCC #60–#64, #93; `ql68.c` byte-identisch zum Host).
>
> **Arbeitspaket:** `QCC-5`, `QCC-2` (Meldungen).

## 7. Prioritäten

Folgende Punkte sollten zuerst angegangen werden, um QCC zu einer unabhängig
prüfbaren C89/C99-Implementierung zu machen.

### Hohe Priorität

1. Eine vollständige C89/C99-Konformitäts- und Negativ-Testsuite anlegen.
2. Meldungen bei stillen Parser-Fehlern verbessern.
3. Arrays variabler Länge umsetzen oder klar abweisen.
4. Kombinationen aus Zeiger, Member und Index vervollständigen.
5. Die restlichen `char *`-Darstellungen von `void *` ersetzen.
6. Initialisierer-Ausdrücke statischer lokaler Variablen vervollständigen.
7. Funktionszeiger, Strukturrückgaben und 64-Bit-Aufrufkonventionen auf allen
   Backends einheitlich prüfen.

> **Arbeitspaket:** 1 `QCC-1`, 2 `QCC-2`, 3 `C99-1`, 4 `C89-3`, 5 `C89-4`, 6 `C89-2`, 7 `QCC-3`.
> Zusätzlich mit hoher Priorität: `C89-1` (Bytes außerhalb von ASCII in Literalen).

### Mittlere Priorität

1. Verschachtelte benannte Initialisierer vervollständigen.
2. Regeln für Lebensdauer und Gültigkeitsbereich von Compound Literals
   vervollständigen.
3. Layout- und Abweisungsregeln für flexible Array-Member vervollständigen.
4. `restrict`-Semantik verbessern oder als reine Syntax dokumentieren.
5. Trigraphen und breite Literale verbessern.
6. Mehr portable Konformitätstests für die C-Bibliothek ergänzen.

> **Arbeitspaket:** 1 `C99-2`, 2 `C99-3`, 3 `C99-4` (größtenteils erledigt), 4 `C99-10`,
> 5 `C89-9`/`C89-8`, 6 `C89-10`.

### Niedrigere Priorität

1. `_Complex` und `_Imaginary` ergänzen.
2. Hexadezimale Gleitkommaliterale ergänzen.
3. Universal Character Names und breite Literale ergänzen.
4. `<complex.h>` und `<tgmath.h>` ergänzen.
5. C11-`_Generic`, `_Atomic`, `_Alignas`, `_Alignof` und `_Noreturn` erst
   erwägen, wenn die C99-Grundkonformität erreicht ist.

> **Arbeitspaket:** 1 `C99-12`, 2 `C99-8`, 3 `C99-9`/`C89-8`, 4 `C99-12`/`C99-11`,
> 5 zurückgestellt (Zeile C11).

## 8. Gesamtbewertung

Q9-QCC hat einen produktionsreifen C89-Kern und eine große, aktiv erweiterte
C99-Teilmenge. Die Implementierung ist für die 68k-Werkzeugkette und für viele
reale Q9-System- und Bibliotheksquellen glaubwürdig.

Sie ist noch kein vollständiger ANSI-C89- oder ISO-C99-Compiler. Die
Konformität sollte weiter an ausdrücklichen Merkmalstests und an der Ausführung
auf dem Ziel gemessen werden, nicht nur am erfolgreichen Übersetzen der
Projektquellen.
