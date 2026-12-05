# Bekannte Fehler und Lücken in QCC

*English version: [KNOWN_BUGS.md](KNOWN_BUGS.md)*

Stand: 2026-12-03. Jeder Eintrag wurde mit `qcir` und `tools/qccvm.py` nachgeprüft. **Still**
heißt: `qcir` endet mit `FAIL` oder liefert ein falsches Ergebnis ohne Meldung; diese Fälle
sind am dringendsten. Seit 2026-12-04 nennt ein `FAIL` wenigstens die Stelle: qcc meldet
`Datei:Zeile: syntax error near '...'` für die Quelldatei. Einen Grund nennt es weiterhin nicht,
deshalb bleiben diese Einträge **still**.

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
| 16 | Initialisierungsliste für ein Array aus Strukturen | `typedef struct { const char *n; int f; } P; static const P t[] = { {"a", 1}, {"b", 2} };` | Meldung „nested initializer list is not supported for this array in this version“; auch eine flache Liste `{ "a", 1, "b", 2 }` wird abgelehnt | gemeldet |
| 17 | Ausdruck mit Operator in einer Array-Initialisierung | `static const int f[] = { 0, 1 \| 2 };` | `FAIL`; einfache Zahlen gehen (`{ 0, 3 }`) | **still** |
| 18 | `offsetof` | `offsetof(struct S, m)` | fehlt in `stddef.h`; die übliche Definition `((size_t)&((T *)0)->m)` scheitert an 10 | gemeldet |
| 19 | Zweidimensionales Array als Parameter | `void f(char b[8][32]) { g(b[i]); }` | `b[i]` hat den Typ `char` statt `char *` („argument expects char*, got char“) | gemeldet |
| 20 | `unsigned long long` | `unsigned long long v = 1;` | `FAIL`; `long long` geht | **still** |
| 21 | `const` in einem Typnamen | `sizeof(const char *)`, `sizeof(const char)` | `FAIL`; `sizeof(char *)` geht | **still** |
| 23 | Selbstbezug in einem Struktur-typedef | `typedef struct N { struct N *next; } N;` | Meldung „unknown struct or union 'N'“ | gemeldet |
| 24 | ARM64: Strukturgröße ohne Auffüllen am Ende | `struct { char *p; int a, b, c; }` | `sizeof` 20 statt 24 (clang): Arrays solcher Strukturen sind anders angeordnet als in der C-Bibliothek und in clang-Code | **still** |
| 26 | `stdlib.h` deklariert die Speicherfunktionen ohne `void *` | `free(p)` mit `struct S *p` | Meldung „argument expects char*, got struct S*“: `malloc`/`calloc`/`realloc` liefern `char *`, `free`/`realloc` nehmen `char *` (C89: `void *`) | gemeldet |
| 27 | ARM64: `long` und `long long` anders als bei clang | `sizeof(long)`; ein `long long`-Argument oder -Ergebnis | `long` hat 4 Byte (clang auf ARM64: 8); `long long` geht als Zeiger hinein und kommt über die globale Variable `__llRet` zurück statt in `x0`: Strukturen mit `long`, `printf("%ld")` und Aufrufe mit `long long` zwischen QCC- und clang-Code passen nicht zusammen | **still** |
| 28 | Ganzzahl-Suffix `LL`/`ULL` | `long long v = 5LL;` | `FAIL`; ohne Suffix (`(long long)5`) geht es | **still** |
| 29 | Member eines indizierten Members über einen Zeiger | `o->syms[i].name = x;`, `strcmp(o->syms[i].name, n)`, `&objs[i].syms[k]` | Meldung „chained member access is not supported in this form“; `&a[i].m[k]` endet mit `FAIL` | gemeldet |
| 31 | Zeiger-Cast nach `long long` | `(long long)p` | Meldung „cannot cast a pointer to long long“; Umgehung `memcpy(&v, &p, sizeof(p))` | gemeldet |
| 32 | `long long`- und `double`-Parameter und -Ergebnisse laufen über globale Variablen | `static int f(long long v)` in zwei Objektdateien eines Programms | `qlarm64: duplicate global symbol: __llArg_0` (auch `__dblArg_N`, `__llRet`); die globalen Variablen machen solche Funktionen außerdem nicht wiedereintrittsfähig. Umgehung: einen Zeiger übergeben | gemeldet |
| 33 | ARM64: variadisches `long long`/`double` in zwei Konventionen | `printf("%lld", x)` | ein externer Aufruf (`CALLEXT`) übergibt den Wert in seinem 8-Byte-Platz (ein `double` in einem Allzweckregister, AAPCS64 will `v0`), `va_arg(ap, long long)` erwartet aber QCCs internen Zeiger und dereferenziert den Wert | **still** |
| 34 | Adresskonstante in einer Initialisierung | `int v; int *p = &v;`, `int *q = &t[1];`, `int *r = t;`, `fnptr f = add;`, auch in Feld- und Struktur-Initialisierungen | `Datei:Zeile: syntax error near '= &v;'`; nur Zeichenketten werden angenommen. Gefunden vom gemischten ABI-Test (`Q9-BACKEND-ARM64/tests/abi_mixed`, Fall `idref_data`) | gemeldet |
| 35 | ARM64: mit einer Zeichenkette initialisierter Zeiger bleibt null | `static const char *s = "xyz";` | die Zeichenkette landet in `.data`, `s` in `.bss` ohne Relokation, also ist `s` zur Laufzeit ein Nullzeiger (ohne MMU liest `s[2]` 0 statt `'z'`). Gefunden vom gemischten ABI-Test, Fall `private_data` | **still** |
| 36 | ARM64: schmale Parameter werden von der aufgerufenen Funktion nicht erweitert | `int f(signed char c, short s)`, aufgerufen aus clang-Code | AAPCS64 lässt die oberen Bits eines schmalen Arguments offen, die aufgerufene Funktion muss also selbst vorzeichenrichtig erweitern; QCC nimmt das ganze Register: `-5` kommt als `251` an, `-300` als `65236`. Gefunden vom gemischten ABI-Test, Fall `narrow_args` | **still** |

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

**16–23 Gefunden beim Übersetzen von `qirarm64` mit QCC (2026-12-03).** Der Quelltext des
Backends wurde so geändert, dass er sie umgeht (`qcc_arm64_backend_c.cpp` 0.61): parallele
Arrays statt der CPU-Tabelle (16, 17), `sizeof(ArenaChunk)` statt `offsetof` (18), ein
flacher Argumentpuffer (19), die zwei 32-Bit-Hälften direkt ausgegeben (20),
`sizeof(char *)` (21), `memcpy` für Strukturzuweisungen (22), das typedef nach der Struktur
(23) und `(char *)`-Casts für `free`/`realloc` (26). Jede Umgehung trägt einen Kommentar mit
ihrer Nummer; sie wird entfernt, sobald der Eintrag behoben ist. Plan für 16 und 17: die
Initialisierungsdaten feldweise anlegen (Auffüllbytes, Zeiger in Zielgröße: 4 Byte auf 68k
und x86, 8 Byte auf ARM64) und konstante Ausdrücke in Initialisierungen auswerten.

**20, 28, 29 in qrarm64 und qlarm64.** Beide Werkzeuge halten 64-Bit-Werte in `int64_t` mit
den Hilfen in `Q9-BACKEND-ARM64/include/q9_rof64.h` (`I64_LOW32`, `I64_SHR1`, `U32_TO_I64`, …),
lesen Zahlen selbst statt mit `strtoll` und nutzen einen Zwischenzeiger für `p->a[i].m` (29).
Sobald QCC `unsigned long long` und `LL`/`ULL` kann, zurück zu `uint64_t` und die Hilfen
entfernen. `Q9-DEFS/include/stdint.h` definiert bis dahin kein `uint64_t`.

**22 Strukturzuweisung über einen Zeiger.** Betrifft alle Backends und ist still.
Umgehung: `memcpy(&a[i], &s, sizeof(s))`. Testfall mit erwarteter Ausgabe:
`F *a = calloc(4, sizeof(F)); a[0] = *p; printf("%s", a[0].name);` gibt nichts aus statt
des Namens.

## Behoben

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
