# Aufrufkonvention des 68k-Referenzsystems

*English version: [ABI_68K.md](ABI_68K.md)*

Stand: gemessen am 06.12.2026 (Schritt 1 von [PLAN_REGISTER_ABI_de.md](PLAN_REGISTER_ABI_de.md)).
Diese Datei ist die Vorgabe für Schritt 2 (`-regabi` in `qir68k`) und Schritt 3 (variadische
Funktionen).

## 1. Wie gemessen wurde

Die Proben in `Q9-BACKEND-68K/q9-qir68k/tests/abi_probes/` (`args.c`, `params.c`, `ret.c`,
`variadic.c`, `struct.c`, `regs.c`) werden mit dem C-Compiler der Referenz-Toolchain zu
Assemblerquelltext übersetzt (Phase `ao`, nach dem Peephole-Optimierer):

```sh
tools/abi68k_probe.sh /tmp/abi             # Standardoptionen
tools/abi68k_probe.sh /tmp/abi0 -o=0       # ohne Optimierung: Prolog kopiert d0/d1 in Slots
tools/abi68k_probe.sh /tmp/abi30 -tp=68030,ld
```

Jede Probe ruft `extern`-Funktionen auf, damit der Optimierer den Aufruf nicht wegfalten kann. Die
Regeln unten waren in allen ausprobierten Varianten gleich: Standardoptimierung und `-o=0`,
`-tp=68000`, `-tp=68000,fp` (Gleitkomma über Bibliotheksaufrufe), `-tp=68000,sc`, `-tp=68030,ld`.
CPU- und Datenmodell-Optionen ändern nur den Code innerhalb einer Funktion, nie die Konvention.
Zusätzlich wurden getrennt übersetzte Objekte mit dem Referenz-Linker gebunden (Abschnitt 10).

## 2. Register

| Register | Rolle beim Aufruf | Vom Aufgerufenen erhalten? |
|---|---|---|
| d0 | Argument 1 (Fensterbyte 0-3); Ergebnis | nein, außer die Funktion liefert eine Struktur und bekommt kein Argument in d0 |
| d1 | Argument 2 (Fensterbyte 4-7); untere Hälfte eines `double`-Ergebnisses | **ja**, außer es trägt ein Argument oder die untere Ergebnishälfte |
| d2-d7 | frei | ja |
| a0 | Adresse des Ergebnispuffers bei Strukturergebnis (versteckt) | ja (auch wenn es die Pufferadresse trägt) |
| a1-a4 | frei | ja |
| a5 | Rahmenzeiger (`link a5,#-n`), wenn eine Funktion Stack-Parameter oder Lokale hat | ja |
| a6 | Zeiger auf den statischen Speicher des Prozesses (Globale als `name(a6)`) | wird nie verändert |
| a7 | Stackzeiger | ja |
| fp0-fp7 | frei (das Ergebnis kommt **nicht** in ein FPU-Register) | ja |

Die Regel lautet: **Eine Funktion erhält jedes Register außer denen, die ihre Argumente und ihr
Ergebnis tragen.** Aufrufer verlassen sich darauf. Die Proben zeigen einen Aufrufer, der einen Wert
in d1 über den Aufruf einer Funktion mit einem Argument hält, in d0 und d1 über den Aufruf einer
strukturliefernden Funktion ohne Argumente, Werte in a0/a1/d2-d7/a2-a4 über Aufrufe hinweg und fp0
über Aufrufe hinweg. Über den Aufruf einer `void`-Funktion hält ein Aufrufer keinen Wert in d0; d0
gilt also bei jedem Aufruf als zerstört, außer bei einer strukturliefernden Funktion. Ein
Aufgerufener darf ein Argumentregister (d0/d1), das ein Argument trug, ändern, ohne es
wiederherzustellen.

## 3. Argumente

### 3.1 Klassen

| Typ des Arguments (nach Prototyp) | Größe | Registerfenster |
|---|---|---|
| `int`, `long`, `unsigned`, Zeiger, `enum` | 4 | ja |
| `char`, `unsigned char`, `short`, `unsigned short` (mit Prototyp) | 4 | ja, schmaler Wert (Abschnitt 3.4) |
| `float` (mit Prototyp) | 4 | ja, IEEE single, **nicht** zu `double` erweitert |
| `double` | 8 | ja, nur als Ganzes (beide Hälften) |
| Struktur oder Union als Wert (jede Größe) | Größe auf 4 aufgerundet | **nie**; sie schließt außerdem das Fenster |
| Argument im `...`-Teil einer variadischen Funktion | nach Standard-Erweiterung | **nie** (Abschnitt 6) |
| Argument eines Aufrufs ohne Prototyp | nach Standard-Erweiterung (`char`/`short` zu `int`, `float` zu `double`) | ja |

### 3.2 Registerfenster

d0:d1 bilden ein Fenster von 8 Byte. Die Argumente werden in Quelltextreihenfolge verteilt:

```
offset = 0; offen = wahr
für jedes Argument a (nur benannte Argumente):
    wenn a eine Struktur ist:                 offen = falsch         -> Stack
    sonst wenn offen und offset + groesse(a) <= 8:
                                              a nach d0 (Offset 0, ein double belegt d0:d1)
                                              oder d1 (Offset 4); offset += groesse(a)
    sonst:                                    offen = falsch         -> Stack
```

Sobald ein Argument auf den Stack geht, gehen auch alle folgenden auf den Stack, selbst wenn d1
noch frei wäre. Ein `double` wird nie zwischen d1 und Stack aufgeteilt.

| Prototyp | d0 | d1 | Stack (aufsteigend ab 4(a7) beim Eintritt) |
|---|---|---|---|
| `f(int a)` | a | - | - |
| `f(int a, int b, int c, int d)` | a | b | c, d |
| `f(char *p, long n)` | p | n | - |
| `f(double x)` | x oben | x unten | - |
| `f(int i, double x)` | i | - | x |
| `f(double x, int i)` | x oben | x unten | i |
| `f(int i, double x, int j)` | i | - | x, j |
| `f(double x, double y)` | x oben | x unten | y |
| `f(int i, float x)` | i | x (single) | - |
| `f(struct s8 s, int i)` | - | - | s, i |
| `f(int i, struct s8 s, int j)` | i | - | s, j |
| `f(int a, int b, struct s8 s)` | a | b | s |

### 3.3 Stack

- Der Aufrufer legt die Stack-Argumente von rechts nach links ab; das erste Stack-Argument liegt
  beim Eintritt bei 4(a7) (nach `link a5` bei 8(a5)), die weiteren bei aufsteigenden Adressen.
- Jedes Stack-Argument belegt ein Vielfaches von 4 Byte. Ein `double` belegt 8 Byte, das obere
  Langwort an der niedrigeren Adresse. Eine Struktur wird in den Stackbereich kopiert (Größe auf 4
  aufgerundet).
- Der **Aufrufer** räumt die Stack-Argumente nach dem Aufruf ab (`addq.l #n,a7` oder
  `lea n(a7),a7`). Der Aufgerufene kehrt mit einem einfachen `rts` zurück.

### 3.4 Schmale Werte (`char`, `short`, kleine Strukturen)

- **Der Aufrufer erweitert nicht.** Im Register ist nur das untere Byte bzw. Wort definiert (der
  Aufrufer lädt mit `move.b`/`move.w`), der Rest des Registers ist undefiniert.
- **Auf dem Stack steht der Wert an der niedrigsten Adresse seines 4-Byte-Slots**
  („linksbündig“): ein `char`-Argument bei 8(a5) liegt in Byte 8, ein `short` in Byte 8-9; die
  übrigen Bytes des Slots sind undefiniert. Dasselbe gilt für eine Struktur von 2 oder 3 Byte.
- **Der Aufgerufene erweitert selbst** (`ext.w`/`ext.l` bei vorzeichenbehaftet, löschen und
  `move.b`/`move.w` bei vorzeichenlos).
- Bei einem Aufruf ohne Prototyp oder im `...`-Teil werden `char` und `short` vorher zu `int`
  erweitert; der Slot enthält dann ein volles `int`.

## 4. Ergebnisse

| Typ | Register |
|---|---|
| `int`, `long`, Zeiger | d0 |
| `char`, `short` (mit oder ohne Vorzeichen) | unteres Byte/Wort von d0, vom Aufgerufenen **nicht** erweitert; der Aufrufer erweitert |
| `float` | d0, IEEE single |
| `double` | d0 oben, d1 unten |
| Struktur oder Union (jede Größe, auch 2 und 4 Byte) | über die versteckte Pufferadresse in a0 (Abschnitt 5) |
| `void` | keins; d0 gilt als zerstört |

## 5. Strukturergebnisse

- Der Aufrufer lädt die Adresse des Ziels (eine Variable oder ein Zwischenspeicher im eigenen
  Rahmen) nach **a0** und ruft auf. a0 gehört nicht zum Fenster: d0/d1 bleiben für die ersten
  Argumente frei (`struct s8 f(int, int)`: a0 = Puffer, d0, d1 = Argumente).
- Der Aufgerufene kopiert das Ergebnis nach (a0) und kehrt zurück. Er erhält a0 (und d0/d1, wenn
  sie keine Argumente trugen). In d0 steht danach **nicht** die Pufferadresse.
- Das gilt für jede Größe, auch für Strukturen von 2, 4 und 8 Byte.

## 6. Variadische Funktionen

- **Aufrufer:** Die benannten Parameter werden wie in Abschnitt 3.2 über das Fenster verteilt.
  **Jedes Argument des `...`-Teils geht auf den Stack, auch wenn d0 oder d1 noch frei sind.** Es
  bekommt die Standard-Erweiterungen (`char`/`short` zu `int`, `float` zu `double`).
  Beispiel `printf(fmt, i, x, j)`: d0 = fmt, Stack = i, x (8 Byte), j; d1 ist undefiniert.
- **Aufgerufener:** `va_start` liefert die Adresse direkt hinter dem letzten benannten Parameter,
  der auf dem Stack liegt, oder 8(a5) (4(a7) beim Eintritt), wenn alle benannten Parameter in
  Registern kamen. `va_arg` liest aufsteigend: 4 Byte für `int`/Zeiger, 8 Byte für `double`.

| Prototyp | Benannte Parameter | Erstes `...`-Argument |
|---|---|---|
| `f(int n, ...)` | n in d0 | 8(a5) |
| `f(char *fmt, ...)` | fmt in d0 | 8(a5) |
| `f(int a, int b, ...)` | d0, d1 | 8(a5) |
| `f(int a, int b, int c, ...)` | d0, d1, c bei 8(a5) | 12(a5) |
| `f(double x, ...)` | d0:d1 | 8(a5) |
| `f(int a, double x, ...)` | a in d0, x bei 8(a5) | 16(a5) |

## 7. Funktionszeiger

- Ein Aufruf über einen Zeiger nutzt dieselbe Konvention: Die Adresse kommt in ein Adressregister,
  die Argumente nach d0/d1/Stack, dann `jsr (an)`.
- Ein Funktionsname als Wert ist die Adresse der Funktion selbst (`lea name(pc),an`); einen zweiten
  Einsprung gibt es nicht. Eine `static`-Funktion kann so an ein anderes Objekt weitergegeben
  werden und muss deshalb dieselbe Konvention haben (Abschnitt 8).

## 8. `static`-Funktionen

`static`-Funktionen haben genau dieselbe Konvention wie öffentliche (gemessen: Aufruf mit d0/d1,
Adresse an eine externe Funktion übergeben). Das Label einer `static`-Funktion steht ohne
Doppelpunkt und bleibt lokal in seinem Objekt (Abschnitt 10).

## 9. Namen, `main`, Rahmen

- Eine C-Funktion oder -Variable `name` hat den Assemblernamen `name`: kein Präfix, kein
  Unterstrich.
- `main(int argc, char **argv)` wird wie jede andere Funktion betreten: argc in d0, argv in d1.
- Die Form des Rahmens gehört nicht zur Konvention: Die Referenz nutzt `link a5,#-n` nur, wenn sie
  Stack-Parameter oder Lokale braucht, und sichert genau die Register, die sie benutzt.
- Ohne die Option `-r` setzt der Referenz-Compiler in jeden Prolog eine Stackprüfung, die eine
  Grenze im statischen Speicher (a6) nutzt. Code ohne diese Prüfung (QCC) lässt sich mit Code mit
  Prüfung zusammenbinden.

## 10. Sichtbarkeit von Symbolen (Linker-Test)

Zwei Objekte mit je einer `static int add(int, int)` und einem Funktionszeiger darauf lassen sich
fehlerfrei binden; ist `add` in beiden öffentlich, bricht der Referenz-Linker mit „duplicate
symbols“ ab. Ein Label ohne Doppelpunkt ist also lokal in seinem Objekt, eins mit Doppelpunkt
öffentlich.

## 11. Unterschiede zwischen QCC/qclib heute und der Referenz

| # | Punkt | QCC / qclib heute | Referenz | Wirkung |
|---|---|---|---|---|
| 1 | `...`-Argumente | `CALLEXT` verteilt das Fenster über **alle** Argumente und ignoriert die Zahl der benannten; das erste `...`-Argument von `printf(fmt, x)` landet in d1 | `...`-Argumente immer auf dem Stack | QCC-Aufrufe variadischer Referenzfunktionen lesen falsche Argumente. `printf.a` (printf) erwartet Argument 2 in d1 und passt deshalb nur zu QCC-Aufrufern. Schritt 3 muss `CALLEXT` und die variadischen Hüllen gemeinsam ändern. |
| 2 | Schmale Stack-Argumente | die IR legt ein Langwort ab; ein `char` steht im **höchsten** Byte des Slots | niedrigstes Byte/Wort des Slots | falscher Wert bei `char`/`short`-Argumenten mit Prototyp, die auf den Stack gehen (drittes und späteres Argument oder nach `double`/Struktur), in beiden Richtungen |
| 3 | Struktur als Wert | die Adresse der Struktur wird übergeben (4 Byte, nutzt das Fenster) | Kopie auf dem Stack, Fenster geschlossen | `inet_ntoa(struct in_addr)` (`adapters.list`, `adp_inet.a`) holt den Wert aus d0; ein von der Referenz übersetzter Aufrufer legt ihn auf den Stack. Jeder QCC-Aufruf einer Referenzfunktion mit Strukturargument ist falsch. |
| 4 | Strukturergebnis | Adresse eines statischen Rückgabepuffers in d0 | Puffer des Aufrufers in a0 | in beiden Richtungen unverträglich; QCC ist hier außerdem nicht reentrant |
| 5 | `float` | derselbe Typ wie `double` (8 Byte) | 4-Byte-single; Argumente mit Prototyp und Ergebnisse in d0 bzw. einem 4-Byte-Slot | unverträglich bei `float`-Parametern, -Ergebnissen und -Strukturfeldern |
| 6 | Erhaltene Register | QCC-Funktionen sichern kein Register; Adapter und handgeschriebene Hüllen ändern d1, a0, a1, ... | jedes Register außer Argumenten und Ergebnis bleibt erhalten | harmlos, solange nur QCC-Code QCC-Code ruft; bricht jeden Aufruf aus Referenzcode in QCC-Code (Rückruffunktionen wie Vergleichsfunktionen oder `atexit`-/Signal-Handler, Schritt 6) |
| 7 | Interne `double`-Argumente | behoben 08.12.2026 (KNOWN_BUGS 32): `long long` und `double` gehen als Wert in d0:d1 oder auf dem Stack und kommen in d0:d1 zurück, außer bei variadischen QCC-Funktionen | Wert in d0:d1 oder auf dem Stack | keine bei nicht variadischen Funktionen |
| 8 | Funktion als Wert | `PUSHFN` liefert `tc_<name>` (Stack-Konvention) | die Funktion selbst | ein QCC-Funktionszeiger, der an Referenzcode geht, wird mit der falschen Konvention gerufen |
| 9 | Kommentar in `qcc_backend_c.cpp` (a3-Abschnitt) | „a0-a4 sind temporäre Register der Bibliotheks-ABI“ | von der Referenz übersetzte Funktionen erhalten a0-a4 | das Nachladen von a3/a4 nach `CALLEXT` bleibt, bis geklärt ist, welcher handgeschriebene Bibliotheksteil sie ändert; übersetzter Code tut es nicht |
| 10 | Kommentar bei `mangledName` | „kein Sichtbarkeitskonzept, jedes Label ist sichtbar“ | ein Label ohne Doppelpunkt ist lokal | das psect-Suffix der `static`-Namen ist in `-regabi` nicht nötig (harmlos, kann bleiben) |

Die Mathe-Hüllen (`pow`, `atan2`, `ldexp`, `frexp`, `modf`: `double` in d0:d1, zweites Argument bei
4(a7)), die Stream-Hüllen (`fread`/`fwrite`: d0, d1, Rest auf dem Stack) und die erzeugten Adapter
für Funktionen mit nur 4-Byte-Argumenten stimmen darin, wo sie ihre Argumente lesen, mit der
Referenz überein. Register erhalten sie nicht (Punkt 6).

## 12. Was Schritt 2 und 3 erzeugen müssen

**Eintritt einer Funktion** (jedes `FUNC`, auch `static` und `main`):

1. `link a5,#-(Lokale + Registerparameter)`; a6 bleibt unberührt.
2. Die Register sichern, die der Funktionsrumpf ändern kann. Einfach und sicher:
   `movem.l d1-d7/a0-a4,-(a7)`, dazu `fmovem` von fp0/fp1, wenn die Funktion die FPU nutzt. Später
   nur die Register, die der erzeugte Code wirklich ändert (in Schritt 2 aufzulisten; die
   Backend-Hilfsroutinen sichern schon selbst, was sie nutzen).
3. Die Registerparameter in ihre Slots kopieren (`move.l d0,-4(a5)`, `move.l d1,-8(a5)`, ein
   `double` in d0:d1 als ein 8-Byte-Slot). Stack-Parameter bleiben, wo sie sind, und werden bei
   `8 + Offset(a5)` gelesen, der Offset aufsteigend aus dem Fensteralgorithmus (Abschnitt 3.2).
4. Schmale Parameter: das Byte/Wort am **Anfang** des Slots lesen und erweitern.

**Rückkehr:** Ergebnis nach d0 (d0:d1 bei `double`, d0 bei `float` als single); die gesicherten
Register **außer** denen mit dem Ergebnis zurückholen (bei `double` d1 auslassen); `unlk a5`;
`rts`. Strukturergebnis: nach (a0) kopieren; a0 wird wie die anderen zurückgeholt.

**Aufruf** (`CALL`, `CALLP`, `CALLEXT`, `CALLIND` alle gleich):

1. Fenster nur über die benannten Argumente (`fixedCount` der IR); Strukturen schließen das
   Fenster.
2. Stack-Argumente von rechts nach links; schmale Werte an der niedrigsten Adresse ihres Slots;
   Strukturen als Kopie; `...`-Argumente erweitert und immer auf dem Stack.
3. Strukturergebnis: a0 = Adresse des Zielpuffers.
4. `bsr name` (ohne `tc_`); danach die Stack-Argumente abräumen; Ergebnis aus d0/d1.
5. Nach dem Aufruf darf sich der Aufrufer auf jedes Register verlassen außer d0 (und d1 bei einem
   `double`-Ergebnis oder wenn es ein Argument trug).

`-largedata`: a4/a3 werden von übersetzten Aufgerufenen erhalten; der Aufruf über die
Funktionstabelle und die extern-Hülle bleiben, wie sie sind.

## 13. Empfehlungen zu den offenen Entscheidungen (Abschnitt 6 des Plans)

1. **`tc_`-Präfix: weglassen, kein Alias.** Die Referenz nutzt den reinen C-Namen; ein zweiter
   Einsprung brächte nur die Verwirrung von Punkt 8 zurück (zwei Adressen für eine Funktion). Der
   alte Modus behält `tc_`, solange es ihn gibt; so lassen sich beide Modi beim Binden nicht
   versehentlich mischen: Ein Objekt des alten Modus sucht `tc_x`, eins des neuen `x`.
   Namenskollisionen mit der Bibliothek verhalten sich wie in der Referenz (die eigene Definition
   gewinnt, die Bibliothek wird nur für offene Namen durchsucht).
2. **`static`-Funktionen: dieselbe Registerkonvention, keine Freiheit.** Die Referenz macht es so,
   und eine `static`-Funktion kann ihr Objekt als Zeiger verlassen (`qsort(..., cmp)`); eine zweite
   Konvention bräuchte je Funktion den Nachweis, dass ihre Adresse nie genommen wird. Ein Weg hält
   außerdem das Backend kleiner. `static`-Labels ohne Doppelpunkt (lokal) statt des psect-Suffixes
   schreiben.
3. **Rückfall: Der alte Modus bleibt bis Schritt 5 Standard und bis Schritt 7 wählbar.** Er fällt in
   Schritt 8 weg, direkt nach dem ersten vollständig grünen Lauf von Abschnitt 4 des Plans mit
   `-regabi` als Standard (Selbstübersetzung byte-identisch, alle Q9-Tools auf dem Ziel) und einem
   SDK-Staging. Nicht länger: Solange es zwei Modi gibt, läuft jeder Test doppelt.
4. **x86 und ARM64: jetzt nicht, die IR bleibt, wie sie ist.** Jedes Backend erst dann an die
   Konvention seines Referenzsystems angleichen, wenn Objekte dieses Systems mit QCC-Objekten
   gebunden werden müssen. Dann als eigener Plan je Backend nach dem Muster dieses Plans,
   abgestimmt mit der Sitzung, der das Backend gehört (ARM64: PR #67 ist noch offen). Die Regeln
   hier gelten nur für 68k. Fenster und variadische Aufteilung brauchen keine IR-Änderung
   (`fixedCount` und die Breitenliste von `CALLEXT` gibt es schon); nur Strukturargumente und
   4-Byte-`float` brauchen ein eigenes Breitenzeichen, eine kleine IR-Erweiterung, die vor
   Schritt 3 mit der ARM64-Sitzung abzustimmen ist.

---

Diese Datei gehört zum Q9-Forge-Repository. Siehe https://github.com/Q9-Forge.
