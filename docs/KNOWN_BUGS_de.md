# Bekannte Fehler und Lücken in QCC

*English version: [KNOWN_BUGS.md](KNOWN_BUGS.md)*

Stand: 2026-12-08. Jeder Eintrag wurde mit `qcir` und `tools/qccvm.py` nachgeprüft. **Still**
heißt: `qcir` endet mit `FAIL` oder liefert ein falsches Ergebnis ohne Meldung; diese Fälle
sind am dringendsten. Seit 2026-12-04 nennt ein `FAIL` wenigstens die Stelle: qcc meldet
`Datei:Zeile: syntax error near '...'` für die Quelldatei. Einen Grund nennt es weiterhin nicht,
deshalb bleiben diese Einträge **still**.

| # | Konstrukt | Testfall | Ergebnis | Art |
|---|---|---|---|---|
| 6 | `static struct` als lokale Variable | `static struct S s;` in einer Funktion | Meldung „static struct locals not yet supported“ | gemeldet |
| 7 | `++`/`--` auf ein Element über einen Zeiger | `p[1]++` mit `int *p` | Meldung | gemeldet |
| 8 | Gleichnamige `static`-Locals in zwei Funktionen | `int f(void){ static int c; return c; } int g(void){ static int c; return c; }` | Meldung „duplicate global 'c'“ | gemeldet |
| 9 | typedef auf eine erst später definierte Struktur | `typedef struct V V; struct V { int a; };` | Meldung „unknown struct or union 'V'“ | gemeldet |
| 11 | `sizeof` mit nicht konstantem Index | `sizeof(p[i++])` | Meldung „unknown function 'sizeof'“ | gemeldet |
| 12 | Statische lokale Variable, deren Initialisierer mit einer Konstanten beginnt | `static int x = 5 + 3;` in einer Funktion | `FAIL` (die Zahl allein passt auf die Konstanten-Alternative, die nicht zurücksetzt) | **still** |
| 23 | Selbstbezug in einem Struktur-typedef | `typedef struct N { struct N *next; } N;` | Meldung „unknown struct or union 'N'“ | gemeldet |
| 26 | `stdlib.h` deklariert die Speicherfunktionen ohne `void *` | `free(p)` mit `struct S *p` | Meldung „argument expects char*, got struct S*“: `malloc`/`calloc`/`realloc` liefern `char *`, `free`/`realloc` nehmen `char *` (C89: `void *`) | gemeldet |
| 29 | Member eines indizierten Members über einen Zeiger | `o->syms[i].name = x;`, `strcmp(o->syms[i].name, n)`, `&objs[i].syms[k]` | Meldung „chained member access is not supported in this form“; `&a[i].m[k]` endet mit `FAIL` | gemeldet |
| 31 | Zeiger-Cast nach `long long` | `(long long)p` | 68k/x86: Meldung „cannot cast a pointer to long long“; Umweg `memcpy(&v, &p, sizeof(p))`. Auf Q9-ARM64 behoben (LP64, P2Q/Q2P) | gemeldet |

## Hinweise

**8 Gleichnamige `static`-Locals.** Ein lokales `static` wird als globale Variable unter
seinem eigenen Namen angelegt; ein zweites gleichnamiges in einer anderen Funktion ist
deshalb ein Duplikat. Umweg: verschiedene Namen.

**16–23 Gefunden beim Übersetzen von `qirarm64` mit QCC (2026-12-03).** Der Quelltext des
Backends wurde so geändert, dass er sie umgeht (`qcc_arm64_backend_c.cpp` 0.61): parallele
Arrays statt der CPU-Tabelle (16, 17), `sizeof(ArenaChunk)` statt `offsetof` (18), ein
flacher Argumentpuffer (19), die zwei 32-Bit-Hälften direkt ausgegeben (20),
`sizeof(char *)` (21), `memcpy` für Strukturzuweisungen (22), das typedef nach der Struktur
(23) und `(char *)`-Casts für `free`/`realloc` (26). Jede Umgehung trägt einen Kommentar mit
ihrer Nummer; sie wird entfernt, sobald der Eintrag behoben ist. 16 und 17 sind seit 08.12.2026 behoben (siehe „Behoben“).

**20, 28, 29 in qrarm64 und qlarm64.** Beide Werkzeuge halten 64-Bit-Werte in `int64_t` mit
den Hilfen in `Q9-BACKEND-ARM64/include/q9_rof64.h` (`I64_LOW32`, `I64_SHR1`, `U32_TO_I64`, …),
lesen Zahlen selbst statt mit `strtoll` und nutzen einen Zwischenzeiger für `p->a[i].m` (29).
`LL`/`ULL` gehen seit 05.12.2026 (28). Seit QCC `unsigned long long` kann (20, 08.12.2026),
können die Hilfen auf `uint64_t` zurückgehen; das steht noch aus.

**22 Strukturzuweisung über einen Zeiger.** Betrifft alle Backends und ist still.
Umgehung: `memcpy(&a[i], &s, sizeof(s))`. Testfall mit erwarteter Ausgabe:
`F *a = calloc(4, sizeof(F)); a[0] = *p; printf("%s", a[0].name);` gibt nichts aus statt
des Namens.

## Behoben

- **Umlaute und anderer UTF-8-Text in Zeichenketten** (30.12.2026): `"ä"` war ein Syntaxfehler,
  weil die Grammatik nur Bytes bis `~` las. Bytes ab 0x80 werden jetzt unverändert übernommen,
  `sizeof("ä")` ist also 3. Eine Zeichenkonstante fasst ein Byte, `'ä'` bleibt ein Fehler. Tests:
  `make test` in `q9-qcir`, `runtests.sh`, `Q9-QCLIB/arm64/tests/utf8_string.c` auf Q9.
- **Lokales Feld ohne Größe** (30.12.2026): `char a[] = "abc";` und `int n[] = { 1, 2 };` in einer
  Funktion wurden mit „array size must be positive“ abgelehnt; nur globale und statische Felder
  übernahmen die Größe aus dem Initialisierer. Tests wie oben. Eine offene erste Dimension bei
  einem lokalen Feld mit mehreren Dimensionen (`int m[][2]`) wird weiterhin gemeldet.
- **Stack-Argumente über einen statischen Puffer** (17.12.2026, 68k-Kernel mit QCC): Aufrufe
  mit Stack-Argumenten an externe Funktionen (`CALLEXT`) und Aufrufe mit Typsignatur
  (`long long`/`double` als Wert) legten die Argumente im gemeinsamen Puffer `tc_extcall_tmp` ab
  und legten sie von dort wieder auf den Stack. Das ist nicht reentrant: Ein dazwischen
  unterbrochener Prozess (der 68k-Kernel ist auch in Systemaufrufen preemptiv) bekam die
  Argumente eines anderen. qir68k 0.82 ordnet sie direkt auf dem Maschinenstack um. Tests:
  `tests/test_callwindow.sh`, `tests/test_regabi_interop.sh` (39 Fälle in 2 Modi).
- **`--*p` und `++*p` ohne Klammern** (17.12.2026, Q9-OS #111): Die Präfixform durch einen
  Zeiger war ein Syntaxfehler (`syntax error near '*p;'`); nur `--(*p)` wurde angenommen. Jetzt
  ist sie dasselbe wie `--(*p)` (gleiches IR). Test: `make test` in `q9-qcir`. Gefunden in `q9sh`.
- **qcir las höchstens 512 KB Eingabe** (17.12.2026, Regression des Fixes oben): Der Parser war
  mit einem veralteten Parsec-Build neu erzeugt worden, dessen `main` einen festen Eingabepuffer
  und kein `--help` hatte; der 68k-Bau von qcir (`qcc_p.c`, vorverarbeitet 600 KB) scheiterte mit
  `syntax error at end of input`. Mit Parsec aus der aktuellen Quelle neu erzeugt, `--help` wieder
  eingefügt (es gehört nicht zu Parsec). Test: `make test` in `q9-qcir` liest 600 KB Eingabe.
- **`bsr` über 32 KB in qr68** (17.12.2026, Q9-OS #111): Ein Aufruf einer Laufzeit-Hilfsroutine
  in derselben Datei (`tc_mod_i32` …), die mehr als 32 KB entfernt liegt, endete mit „branch too
  far for the word form“. qr68 0.34 erzeugt stattdessen eine positionsunabhängige 26-Byte-Folge
  für den weiten Aufruf (der 68000 hat kein `bsr.l`). Test: `tests/golden.sh` (`farbsr`,
  `farbsr_b`).
- **19 und Zeiger auf Felder** (08.12.2026, Zweig `feature/qcc-dynamic-tables`): `T (*p)[N]`
  als globale Variable (vorher: `FAIL`); `p[i]` mit weniger Indizes als Dimensionen ist die
  Adresse der Zeile i (vorher: ein Ladebefehl für ein Element mit dem Elementtyp, das ist auch 19
  bei einem zweidimensionalen Parameter `char b[8][32]`); `p[i] + 1` rückt um die verbleibende
  Zeile weiter; Zeilen von Strukturen mit Elementzugriff (`p[i][j].a`, auch als Zuweisungsziel);
  eine Zeile als Zuweisungsziel und zu viele Indizes werden gemeldet. Tests:
  `Q9-QCLIB/68k/tests/ptrarray.c` (68030-Emulator, identisch zum Host), acht Prüfungen in
  `runtests.sh`.
- **37 und kleinere Grenzen** (08.12.2026, Zweig `feature/qcc-small-limits`): ein Feld von
  Zeigern mit zwei Indizes, `u[1][0]`, lesend und als Zuweisungsziel (37); Gleitkomma-Literale mit den Suffixen `f`/`F`
  (float, mit `FROUND` gerundet) und `l`/`L` sowie mit führendem Punkt (`.5`); Zeichenketten über
  256 Byte (in wachsende Puffer dekodiert), auch aneinandergereihte Literale als Initialisierer
  einer globalen Variable; Compound Literals mit Laufzeitwerten in den Elementen
  (`(struct S){ .x = i + 1 }`, Aufrufe, verschachtelte Literale); `unsigned int` <-> `double` ohne
  Vorzeichen (4294967295U wurde zu -1.0; jetzt `U2Q`/`Q2D` und `D2Q`/`Q2I`). Tests:
  `Q9-QCLIB/68k/tests/limits.c`, `clit.c` 0.12 (68030-Emulator und ARM64 unter QEMU, identisch
  zum Host-Compiler).

- **32 `long long` und `double` als Wert** (08.12.2026, Zweig `feature/qcc-ll-dbl-byvalue`):
  Auf 68k und x86 laufen diese Parameter und Ergebnisse nicht mehr über die globalen Puffer
  `__llArg_N`, `__dblArg_N`, `__llRet` und `__dblRet` (in jeder Objektdatei definiert, nicht
  reentrant). Eine QCC-Funktion, die nicht variadisch ist, und ein Funktionszeiger nehmen sie
  als Wert: 68k nach dem Bytefenster der ABI (d0:d1 oder Stack, Ergebnis in d0:d1), x86 über den
  Stack des Aufrufers (Ergebnis in edx:eax). Die IR trägt das Typfeld wie in LP64 (siehe
  IR_OPCODES_de.md). Nur variadische QCC-Funktionen behalten die Puffer. Nebenbei: Ein Argument
  eines Aufrufs über einen Funktionszeiger wird in den Parametertyp umgewandelt (`qf(300)` mit
  `long long`-Parameter), und die 68k-Bibliothek übersetzt `llabs`/`strtoll`/`strtoull` wie ARM64.
  Tests: `Q9-QCLIB/68k/tests/byvalue.c` (68030-Emulator und ARM64 unter QEMU, identisch zum
  Host), `Q9-QCLIB/x86/tests/int64.c` Prüfungen 23-26 (QEMU).

- **1, 2, 3, 10, 18, 21 Formen, die still scheiterten** (08.12.2026, Zweig
  `feature/qcc-silent-bugs`): der Komma-Operator als Anweisung, `i = 1, j = 2;` und `i++, j--;`
  (1; eine eigene Anweisungsform nach `assignStmt`, die Zuweisungsaktionen bleiben unverändert);
  Funktionszeiger als globale Variablen, auch `static` und mit Initialisierer (2), und als
  Struct-Felder (3), beide auch mit `const` vor dem Rückgabetyp; Member-Zugriff auf einen
  geklammerten Ausdruck, `((struct S *)p)->a`, `(*q).a`, auch als Zuweisungsziel und auf
  Bitfeldern (10); `offsetof(Typ, Member)` eingebaut wie `sizeof`, auch durch eingebettete
  Strukturen `a.b` (18); `sizeof(const char *)`, `sizeof(volatile int)` und `sizeof(const T)` mit
  einem typedef-Namen (21). Tests: `Q9-QCLIB/68k/tests/kbsilent.c` (68030-Emulator und ARM64
  unter QEMU, identisch zum Host-Compiler).

- **13, 16, 17, 34 Initialisierer und Aufzählungen** (08.12.2026, Zweig
  `feature/qcc-c99-pkg3-init`, Paket 3 der C99-Arbeiten): `enum { A, B, };` (ohne Namen, mit
  Endkomma) und Aufzählungswerte als ganzzahlige Konstantenausdrücke (`1 << 3`, `A + 1`, `'x'`,
  `sizeof`) (13); globale Arrays von Strukturen mit verschachtelten Listen, `[i] = { .. }`-
  Designatoren und flachen Listen (16); ganzzahlige Konstantenausdrücke als Initialisierer von
  Globalen, Listenelementen und statischen lokalen Listen (17); Adresskonstanten `&v`, `&t[i]`,
  Array- und Funktionsnamen für Zeiger, Zeiger-Arrays und Zeigerfelder von Strukturen auf 68k und
  ARM64 (34). String-Literale und Adressen in Strukturfeldern nutzen den neuen IR-Befehl
  `GINITADDRAT`; qir68k schreibt solche Blöcke mit `dc.b`/`dc.l` in die initialisierte vsect,
  qrarm64 versteht `.quad sym+N`. Offen: das x86-Backend (keine Daten-Initialisierer dieser Art),
  Struktur- und Array-Felder innerhalb einer Initialisiererliste, KNOWN_BUGS 12 (statische lokale
  Variable mit Ausdruck). Tests: `Q9-QCLIB/68k/tests/c99init.c` (68030-Emulator und ARM64-QEMU,
  identisch zum Host-Compiler), qcir-Smoke-Fälle, qccvm-Fälle in `runtests.sh`.

- **20, 38, 39 `unsigned long long`, `long long`-Argumente externer Aufrufe, vorzeichenlose
  Erweiterung** (08.12.2026, Zweig `feature/qcc-c99-pkg2-ull`, Paket 2 der C99-Arbeiten):
  `unsigned long long` (und `unsigned long` in LP64) ist der Basistyp `Q`; Vergleich, Division,
  Rest und Rechtsschieben nutzen `QCMPU*`, `QUDIV`, `QUMOD`, `QUSHR`, die Umwandlungen
  `UQ2D`/`D2UQ`, und ein `unsigned int` wird mit `U2Q` erweitert (mit Nullen; 39). `CALLEXT`
  gibt einem `long long` in ILP32 die Breite 8, damit funktioniert `printf("%lld", v)` auf 68k
  (38). qir68k hat eine vorzeichenlose 64-Bit-Division (auch Divisoren ab 2^63) und `D2Q`/`D2UQ`
  über den vollen Bereich. `uint64_t` ist auf 68k und x86 jetzt `unsigned long long`. Offen: Das
  x86-Backend rechnet seit 08.12.2026 ebenfalls mit 64 Bit (die x86-Bibliothek hat noch kein
strtoll/strtoull/llabs, ihr fehlt `errno`). Offen: `long long`-Parameter und -Ergebnisse von
  QCC-Funktionen laufen auf 68k/x86 weiter über Puffer (32). Tests:
  `Q9-BACKEND-68K/q9-qir68k/tests/test_int64.sh`, `Q9-QCLIB/68k/tests/c99.c` (68030-Emulator und
  ARM64-QEMU, identisch zur Host-libc), qcir-Smoke-Fälle.

- **Nativ übersetzen im ARM64-Gast: qcir stürzte ab** (05.12.2026, Zweig `feature/arm64-lp64`):
  `qcc -o /dd/CMDS/nativehello /dd/nativehello.c` endete nach qcpp mit „qcc: qcir failed“
  (Exit 4). Beide Ursachen sind Alignment-Fehler (Benutzercode läuft mit strenger Ausrichtung):
  Auf main legt das ILP32-Strukturlayout 8-Byte-Zeiger auf 4-Byte-Offsets (24/27, durch LP64
  behoben); auf dem LP64-Zweig wurde eine Struktur unter 8 Byte als Wert mit einem 8-Byte-`ldr`
  aus ihrem 4-Byte-Kopierpuffer geladen (`__structArg_*`/`__structRet_*`, jetzt auf 8 Byte
  aufgerundet). Außerdem ließen sich qirarm64 und qrarm64 nicht mehr mit QCC bauen (Kennungen
  `C`/`H` fehlten in `isNumWord`, Mehrfachzuweisungen). Tests: `tools/test_native_arm64.py`,
  ABI-Fall `call_rev_rgba`.
- **`float` war ein `double`** (05.12.2026, Zweig `feature/arm64-lp64`): `sizeof(float)` war 8,
  sodass Strukturen mit `float`-Feldern anders lagen als bei clang, und auf ARM64 ging ein
  `float`-Parameter in ein d- statt in ein s-Register (ABI-Fall `mixed_fp`). Jetzt ist `float`
  im Speicher ein 4-Byte-IEEE-Single und wird als double gerechnet (Kennung `f`, `LOADF`/
  `STOREF`, `LOADGF`/`STOREGF`, `GINITF`, `FROUND`, siehe `docs/IR_OPCODES_de.md`), auf 68k
  (`fmove.s`) und ARM64 (`fcvt`, s-Register); Zuweisungen, Casts und `return` runden auf
  Single-Genauigkeit. qclib-`scanf` schreibt bei `%f` 4 und bei `%lf` 8 Byte. x86 hat noch kein
  Gleitkomma. Tests: `runtests.sh`, `tools/test_float_68k.sh` (68k-Zielsystem, 20 Fälle), der
  ABI-Test (38 von 38).
- **15, 36 `char`/`short` mit und ohne Vorzeichen** (05.12.2026, Zweig `feature/arm64-lp64`): Das IR
  hatte für `char` und `short` je nur eine Kennung, und jedes Backend erweiterte 1- und 2-Byte-
  Ladevorgänge mit Nullen, sodass `short s = -1` auf allen CPUs als 65535 gelesen wurde und auf
  ARM64 die aufgerufene Funktion schmale Argumente nicht erweiterte. Jetzt laden `short` (`h`) und
  `signed char` (neue Kennung `C`) mit Vorzeichen, `char`, `unsigned char` (`c`) und
  `unsigned short` (neue Kennung `H`) mit Nullen; neue Opcodes `LOADCS`/`STORECS`,
  `LOADLHU`/`STORELHU`, `LOADGCS`/`STOREGCS`, `LOADGHU`/`STOREGHU`, `NARROWCS`, `NARROWHU`;
  `NARROWH` erweitert jetzt mit Vorzeichen. qcir, qccvm und die Backends für 68k, ARM64 und x86
  folgen dem (qrarm64 kann jetzt `ldrsb`/`ldrsh`/`sxtb`/`sxth`). Gewöhnliches `char` bleibt ohne
  Vorzeichen, wie auf ARM64. Tests: `runtests.sh` (qccvm und der native ARM64-short-Test),
  `tools/test_short_68k.sh` (68k-Zielsystem, 15 Fälle), der ABI-Testfall `narrow_args`.
- **24, 27, 28, 33, 35 sowie 31, 32, 34 auf ARM64: Datenmodell LP64 / AAPCS64** (05.12.2026,
  Zweig `feature/arm64-lp64`): `qcc.conf` setzt für Q9-ARM64 `datamodel=LP64`, qcc stellt
  `#defmodel LP64` vor die Quelle, und qcir übersetzt dann wie clang auf ARM64. `long`, `size_t`,
  `ptrdiff_t` und `intptr_t` haben 64 Bit (24 mit natürlicher Ausrichtung und Tail-Padding, 27);
  `long long`, `double` und Strukturen gehen nach AAPCS64 als Wert hin und zurück (x0..x7,
  d0..d7, HFA, Puffer über x8), beschrieben durch ein Typfeld an FUNC und den Aufrufen (32 auf
  ARM64); variadische Funktionen nutzen das AAPCS64-`va_list` (33, dazu `vfprintf`/`vprintf`/
  `vsprintf`); Ganzzahl-Konstanten über 32 Bit und mit `LL`/`ULL` sind 64-Bit-Konstanten (28;
  sie wurden bisher still abgeschnitten); ein globaler Zeiger mit einer Zeichenkette oder Adresse
  als Anfangswert landet in `.data` (35, 34 für einzelne Zeiger); Casts zwischen `long` und
  Zeigern (31 auf ARM64). Das IR für 68k und x86 bleibt unverändert. Test:
  `Q9-BACKEND-ARM64/tests/abi_mixed`, 38 von 38 Fällen mit 15/36 und dem 4-Byte-`float`.
- **22 Struktur-Zuweisung über einen Zeiger oder Index** (05.12.2026): `*p = s`, `q[i] = s` mit
  einem Zeiger `q` und `p->inner = s` speicherten mit einem 4-Byte-Befehl die Quelladresse,
  statt die Struktur zu kopieren, und `q[i]` rückte um 4 Byte statt um die Strukturgröße vor.
  tcAssignStore kopiert jetzt bei jedem indirekten Strukturziel über die Hilfsvariablen, und
  indizierte Ziele über einen Zeiger nutzen die Elementgröße (tcEmitElemIndexStep). Der selbst
  übersetzte qcir hatte den Fehler in `tcSizeofIndexStep` (`*t = tcPointee(*t)`). Tests: drei
  `tc_check68`-Fälle in `runtests.sh` (68k-Simulator; qccvm hält typisierte Zellen und kann die
  Byte-Kopie nicht nachbilden).
- **30 ARM64-`printf`: kein `%l` und keine Gleitkommazahlen** (2026-12-04): zwei Ursachen.
  Der ARM64-Kernel von Q9-OS hatte FP/SIMD für EL0 nicht freigeschaltet (`CPACR_EL1.FPEN`),
  jeder `double`-Befehl beendete den Prozess (ESR-Klasse 0x7); jetzt ist es freigeschaltet, und
  `fpcr`, `fpsr` und `q0`–`q31` liegen im Frame jedes Prozesses (Q9-OS). Der Formatierer in
  `Q9-QCLIB/arm64/src/stdio_arm64.c` 0.12 kann jetzt die Kennzeichen `- + Leerzeichen 0 #`,
  Breite und Genauigkeit (auch `*`), `hh h l ll L` und `d i u o x X p c s n % e E f F g G`, mit
  64-Bit-Ziffern und Rundung zur geraden Ziffer bei exaktem Gleichstand. `long long`/`double`
  liest er aus dem rohen Argumentplatz (33), intern übergibt er sie per Zeiger (32). Geprüft:
  16 printf-Fälle gleich mit der Host-libc, `qoarm64 --stats` gleich mit dem Host.
- **25 ARM64: 32-Bit-Wert auf dem Stack als Zeiger gelesen** (2026-12-03): `qirarm64` legte
  einen 32-Bit-Wert mit `str w0` ab, ein Zeigervergleich holte ihn mit `ldr x1`; die obere
  Hälfte war alter Stack-Inhalt, `buf != NULL` in `printf` war für einen Nullzeiger wahr (Data
  Abort bei `0x724200000000`). `push()` speichert jetzt das X-Register (ein Schreiben in ein
  W-Register löscht die obere Hälfte). Geprüft: `q9-qirarm64/tests/run_tests.sh` 10/10 mit dem
  neuen Fall 10 (schlägt ohne die Korrektur fehl), `qoarm64`-Tests 2/2, und im Q9-ARM64-Image
  liefert die mit QCC übersetzte Kette qcpp, qcc_p, qirarm64, qoarm64 für `qoarm64.c` eine
  Ausgabe, die byte-gleich mit dem Host ist.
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
