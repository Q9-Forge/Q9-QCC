# QCC Stack-IR — Opcode-Referenz

*English version: [IR_OPCODES.md](IR_OPCODES.md)*

Stand: **2026-12-08**

Ausführliches Referenzdokument zur Text-IR, die zwischen dem generierten
QCC-Frontend-Parser und den Backends (QCCVM, 68000, ARM64, C) steht.
Wie das Frontend diese IR erzeugt: `Q9-PARSEC/docs/PARSEC_ARCHITECTURE.md`
Abschnitt 6.

## Modell

- **Operanden-Stack-Maschine**, kein Register-Modell. Jede Zeile ist ein
  Opcode, optional gefolgt von Argumenten, getrennt durch Whitespace.
  Kommentarzeilen beginnen mit `;` oder `#`.
- **Werte und Pointer sind getrennte Konzepte.** Ein Pointer ist intern ein
  Paar `(Block, Offset)` (siehe `Pointer`-Klasse in `tools/qccvm.py`),
  kein simpler Integer — Pointer-Arithmetik läuft über eigene Opcodes
  (`PADD`/`IPADD`/`PSUB`/`PDIFF`), nicht über `ADD`/`SUB`.
- **Typtags** (`<typtag>`), wo relevant: `c`/`b` = 1 Byte (char/bool),
  `p` = Pointer-Breite (architekturabhängig, 68k kleiner als ARM64),
  alles andere = 4 Byte (int/unsigned/enum).
- **Kanonische Semantik-Quelle:** `tools/qccvm.py` — jeder Backend-Codegen
  (68k, ARM64, C) muss für dieselbe IR dasselbe Ergebnis liefern wie der
  QCCVM-Interpreter. Bei Zweifeln an der Semantik eines Opcodes: dort
  nachschauen, nicht raten.
- Aufrufe externer C-Funktionen (`CALLEXT`, `CALLEXTP`, `CALLEXTD`) und
  Mehrdatei-Deklarationen (`FUNCDECL`, `GLOBALDECL`) benötigen das jeweilige
  Backend oder den Linker. QCCVM simuliert weder den nativen Modul-Header
  noch Dispatch-Tabellen oder zielabhängige Aufrufkonventionen.

## Programmstruktur / Deklarationen

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `GLOBAL <name> [init]` | — | globale skalare Variable, optionaler Initialwert |
| `GARRAY <name> <typtag> <len>` | — | globales Array fester Länge |
| `GINIT <name> <idx> <wert>` | — | Initialwert für ein Array-Element (mehrfach pro Array) |
| `GINITD <name> <idx> <hi> <lo>` | — | Initialwert eines globalen `double`, als zwei 32-Bit-Hälften (hi zuerst) — wie `PUSHD`. **Welche Hälfte zuerst im Speicher landet, entscheidet das Backend**: der 68k schreibt zwei `dc.l` (big-endian), ARM64 ein `.quad` (little-endian). Deshalb ein eigener Opcode statt zweier `GINIT` |
| `FUNC <name> <nargs> [isStatic] [attrs]` | — | Funktionsbeginn; Slots `0..nargs-1` = Parameter. `attrs` ist ein Bitfeld für Variadizität und Calling-Convention; siehe unten. Alte Zeilen ohne `attrs` bleiben gültig. |
| `ENDFUNC` | — | Funktionsende (Rahmengröße = höchster Slot+1, vom Backend ermittelt) |
| `LABEL <L>` | — | definiert Sprungziel `L` |
| `FUNCDECL <name> <argc> [static]` | — | Vorwärtsdeklaration ohne Rumpf (Mehrdatei/gegenseitige Rekursion); backend-only. `static=1` erhält die private Namensverfremdung, wenn eine Übersetzungseinheit gezielt in Backend-Teile zerlegt wird. |
| `GLOBALDECL <name> <typ> [static]` | — | `extern`-Variable ohne eigene Allokation; backend-only. Das optionale Flag hat dieselbe Bedeutung wie bei `FUNCDECL`. |

Im optionalen vierten `FUNC`-Feld (`attrs`, nach `isStatic`) steht Bit 0
(`1`) für variadische Funktionen. Bits 1–2 wählen die Aufrufkonvention
(`0` Standard, `2` interrupt, `4` trap, `6` naked). Bit 3 (`8`) wählt
bei Bits 1–2 gleich null den nativen Treibereinstieg.
`FUNC log 1 0 3` kombiniert beispielsweise variadische Argumente mit
der Interrupt-Konvention. `FUNC drv_read 0 0 8` markiert einen Treibereinstieg.
Ältere Zeilen ohne `attrs` bleiben gültig. Das 68k-Backend akzeptiert alte
Textfelder für `interrupt`, `trap` und `naked`. Das alte Textfeld `driver`
wird als Standard behandelt. Neu erzeugte IR verwendet das Bitfeld.

## Modul-Header & System-Schnittstellen (native Module)

Das Frontend emittiert Modul-Metadaten für Quellen mit Modul-Direktiven vor
der ersten Funktion. Die native Ausgabe für Treiber und Dateimanager
erfordert das 68k-Backend mit `-native`.

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `MODHEADER [name=<name>] type=<type> [subtype=<subtype>] attr=<attr> edition=<edition> stack=<bytes>` | — | Schlüssel-Wert-Felder. Das 68k-Backend liest `name`, `type`, `attr`, `edition` und `stack` unabhängig von ihrer Reihenfolge. Für `DRIVER` und `MANAGER` setzt es damit Modulname, Typ, Attribute, Edition und statischen Speicher. `subtype` wird derzeit nicht ausgewertet. |
| `ENTRY <symbol>` | — | Das Frontend kann einen Programmeinstieg angeben. Das aktuelle 68k-Backend akzeptiert die Zeile als Metadatum. Sie ändert den Einstieg nicht. Normale Programme verwenden `main`, Treiber und Dateimanager die Dispatch-Tabelle. |
| `DISPATCHTAB <symbol> ...` oder `DISPATCHTAB <slot>=<symbol> ...` | — | Geordnete Einträge für Treiber und Dateimanager. Der Backend-Parser verwendet die Reihenfolge der Einträge und bei benannten Einträgen das Symbol rechts vom Gleichheitszeichen. `0` erzeugt einen Null-Eintrag. |

Ohne explizite Einträge emittiert das Frontend für Treiber sieben Slots in
dieser Reihenfolge: `init`, `read`, `write`, `getstat`, `setstat`, `term`,
`trap`. Das 68k-Backend füllt kürzere Treibertabellen am Ende mit Nullen auf.

`#DEFMODUL ORG` und `#DEFMODUL ALIGN` sind geplante Direktiven. Das Frontend
meldet dafür einen semantischen Fehler und erzeugt keine entsprechenden
IR-Opcodes. Auch `SECTION` und `INLINEASM` sind in diesem Backend keine
implementierten IR-Opcodes.

## Werte laden/speichern

Lokal (`L`) und global (`G`), je getrennt nach int/char/pointer:

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `PUSH <n>` | `→ n` | Integer-Konstante |
| `LOADL <i>` / `STOREL <i>` | `→ v` / `v →` | lokaler int-Slot |
| `LOADC <i>` / `STOREC <i>` | `→ v` / `v →` | lokaler char-Slot (maskiert auf `0xff`) |
| `LOADP <i>` / `STOREP <i>` | `→ p` / `p →` | lokaler Pointer-Slot |
| `LOADG <name>` / `STOREG <name>` | `→ v` / `v →` | globale int-Variable |
| `LOADGC <name>` / `STOREGC <name>` | `→ v` / `v →` | globale char-Variable |
| `LOADGP <name>` / `STOREGP <name>` | `→ p` / `p →` | globaler Pointer |
| `LARRAY` | — | lokales Array reservieren |

## Adressen, Arrays, Pointer

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `ADDRL <i>` | `→ p` | Adresse eines lokalen Slots |
| `ADDRG <name>` | `→ p` | Adresse einer globalen Variable |
| `PUSHADDR L/G/P <i>` | `→ p` | Adresse eines lokalen/globalen Arrays bzw. eines Pointer-Werts selbst |
| `LOADIDX L/P/G <i> <typtag>` | `idx → v` | Array-Element lesen, Index vom Stack |
| `STOREIDX L/P/G <i> <typtag>` | `idx, v →` | Array-Element schreiben |
| `PTRINDEX <typtag>` | `p, idx → p'` | Pointer+Index → skalierte Adresse (echter Pointer, `p[i]`-Muster) |
| `LOADIND <typtag>` | `p → v` | durch Pointer dereferenzieren (lesen) |
| `STOREIND <typtag>` | `p, v →` | durch Pointer dereferenzieren (schreiben) |
| `PADD <typtag>` | `p, n → p'` | Pointer + Ganzzahl, skaliert nach fester Typgröße |
| `IPADD <typtag>` | `n, p → p'` | wie `PADD`, andere Operandenreihenfolge auf dem Stack |
| `IPADDN <bytesize>` | `n, p → p'` | wie `IPADD`, aber mit einer **Laufzeit**-Bytegröße statt fixer Typtag-Größe (gebraucht für `arr[i].feld` bei Arrays von structs, da `IPADD` nur feste Typtag-Größen kennt) |
| `PSUB <typtag>` | `p, n → p'` | Pointer − Ganzzahl |
| `PDIFF <typtag>` | `p1, p2 → n` | Pointer − Pointer → skalierte Ganzzahl-Differenz (beide müssen zum selben Block gehören) |

## Arithmetik/Logik

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `ADD` `SUB` `MUL` `DIV` `MOD` | `a, b → r` | signed, `DIV`/`MOD` runden Richtung 0 (C-Semantik, nicht floor) |
| `UDIV` `UMOD` | `a, b → r` | unsigned-Varianten (32-Bit) |
| `NEG` | `a → -a` | unäres Minus |
| `NOT` | `a → r` | logisches Nicht → 0/1 |
| `NOTBIT` | `a → r` | bitweises Komplement (32-Bit) |
| `BAND` `BXOR` `BOR` | `a, b → r` | bitweise Und/Xor/Oder (32-Bit) |
| `SHL` | `a, n → r` | Shift links |
| `SHR` | `a, n → r` | Shift rechts, signed/arithmetisch |
| `USHR` | `a, n → r` | Shift rechts, unsigned/logisch |
| `NARROWC` | `a → r` | auf ein Byte einschränken (char-Zuweisung/-Cast) |
| `DUP` | `a → a, a` | oberstes Stackelement duplizieren (Wert) |
| `SWAP` | `a, b → b, a` | oberste zwei Stackelemente vertauschen |
| `DUPP` | `p → p, p` | wie `DUP`, für Pointer (semantisch identisch, eigener Opcode zur Klarheit im Backend) |

## Gleitkomma (`double`, seit 2026-09-16)

Ein `double` liegt **nie in einem Slot, sondern immer als Block** — die
Slots sind zielabhängig breit (68k 4 Byte, ARM64 16), ein Block ist es
nicht. Eine lokale Variable wird deshalb mit `LARRAY <i> d 1` reserviert,
eine globale mit `GARRAY <name> d 1`, genau wie bei einer struct-Variablen.
Auf dem Operandenstapel belegt ein `double` 8 Byte.

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `PUSHD <hi> <lo>` | `→ d` | Literal als zwei 32-Bit-Hälften, hi zuerst. Zwei Ganzzahlen statt eines Gleitkommatextes, weil die IR von Werkzeugen gelesen wird, die selbst kein Gleitkomma haben |
| `LOADD <i>` / `STORED <i>` | `→ d` / `d →` | lokale `double`-Variable (Block) |
| `LOADGD <n>` / `STOREGD <n>` | `→ d` / `d →` | globale `double`-Variable |
| `DADD` `DSUB` `DMUL` `DDIV` | `d d → d` | Grundrechenarten |
| `DNEG` | `d → d` | Vorzeichenwechsel |
| `DCMPEQ` `DCMPNE` `DCMPLT` `DCMPLE` `DCMPGT` `DCMPGE` | `d d → i` | Vergleiche, Ergebnis ganzzahlig 0/1 |
| `I2D` | `i → d` | Ganzzahl nach `double` |
| `I2DUNDER` | `i d → d d` | wandelt den Wert **unter** dem obersten um. Gebraucht für `1 + a`: dort liegt die Ganzzahl beim Emittieren schon unter dem `double` |
| `D2I` | `d → i` | `double` nach Ganzzahl, **schneidet Richtung null ab** (C-Regel, auf dem 68k `fintrz`) |
| `DDUP` / `DDROP` | | eigene Formen, weil `DUP`/`DROP` bei 8 Byte mehrdeutig wären |
| `DSWAP` | `x d → d x` | tauscht das oberste `double` mit dem **4-Byte-Wert darunter** (Adresse oder Index). Gebraucht beim Postfix-`++`/`--` über eine Adresse, wo der alte Wert als Ergebnis unter der Adresse bleiben muss. `SWAP` taugt dort nicht — es tauscht zwei Langworte und zerrisse die acht Byte. Auf ARM64 und in der VM belegt ein `double` genau ein Stackelement, dort ist es derselbe Tausch wie `SWAP` |

Auf dem 68k werden daraus FPU-Befehle (`fadd.x`, `fcmp.x` + `FBcc`,
`fintrz.x`), gerechnet wird intern mit 80 Bit, geladen und gespeichert mit
64 — dieselbe Aufteilung, die xcc verwendet. **Genauigkeit:** das VM-Orakel
rechnet mit Pythons 64 Bit. Für Vergleiche zwischen Orakel und Hardware
taugen deshalb nur Werte, die in beiden exakt sind.

Gemischte Ausdrücke (`a + 1`, `10 - a`) lösen die üblichen arithmetischen
Konversionen aus; welcher Opcode das tut, hängt an der Stapellage.

`float` ist seit 05.12.2026 ein eigener 4-Byte-Typ (Abschnitt „float“ unten).

## Vergleiche

Alle Vergleiche: `a, b → 0|1`.

| Familie | Opcodes |
|---|---|
| signed int | `CMPLT` `CMPGT` `CMPLE` `CMPGE` `CMPEQ` `CMPNE` |
| unsigned int | `CMPULT` `CMPUGT` `CMPULE` `CMPUGE` |
| Pointer | `PCMPEQ` `PCMPNE` `PCMPLT` `PCMPLE` `PCMPGT` `PCMPGE` (mit Block-Identitätsprüfung; `EQ`/`NE` erlauben zusätzlich den Nullpointer-Vergleich) |

## Kontrollfluss / Funktionsaufrufe

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `JMP <L>` | — | unbedingter Sprung |
| `JZ <L>` | `a →` | Sprung wenn `a == 0` |
| `JNZ <L>` | `a →` | Sprung wenn `a != 0` |
| `CALL <name> <nargs>` | `a1..aN → r` | Argumente links→rechts gepusht, Ergebnis auf Stack |
| `CALLP <name> <nargs>` | `a1..aN → p` | wie `CALL`, Ergebnis ist ein Pointer (reine Kennzeichnung fürs Backend) |
| `PUSHFN <name>` | `→ p` | Adresse einer QCC-Funktion als Wert (Funktionszeiger); im `-largedata`-Modus über die Funktionsindirektionstabelle berechnet, sonst PC-relativ |
| `CALLIND <nargs>` / `CALLINDP <nargs>` | `f, a1..aN → r`/`p` | indirekter Aufruf; der Funktionszeiger liegt ZUUNTERST (unter den Argumenten), darüber wie bei `CALL` die Argumente links→rechts. Das 68k-Backend lädt zusätzlich a1 nach `d0` und a2 nach `d1`, damit ein Zeiger auf eine Bibliotheksfunktion mit Register-ABI bis zu drei Argumenten funktioniert |
| `RET` / `RETP` | `r →` | Rückgabewert vom Stack, Rahmen abbauen, zurück zum Aufrufer |
| `CALLEXT <name> <argc> <fixedCount> [widths]` / `CALLEXTP ...` / `CALLEXTD ...` | `a1..aN → r` | Externer 68k-Aufruf mit skalarer, Pointer- oder Double-Rückgabe. `fixedCount` ist die Zahl der fest deklarierten Argumente. `widths` enthält je Argument ein Zeichen (`4` oder `8`) und entfällt bei null Argumenten. |

Für externe Aufrufe sind `d0:d1` ein 8-Byte-Registerfenster. Jedes Argument
passt entweder vollständig hinein oder geht auf den Stack. Sobald ein
Argument auf den Stack geht, folgen ihm alle weiteren Argumente.
`fixedCount` entscheidet nicht über die Registerbelegung.

## Sonstiges

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `DROP` | `a →` | oberen Stackwert verwerfen (unbenutztes Ausdrucksergebnis) |
| `PRINT` | `a →` | Debug-Ausgabe als signed int (Builtin `putint`) |
| `PRINTU` | `a →` | Debug-Ausgabe als unsigned int (Builtin `putuint`) |
| `PRINTC` | `a →` | Debug-Ausgabe als Zeichen (Builtin `putchar`) |

## char und short mit Vorzeichen

- **`char`/`short` mit und ohne Vorzeichen** (05.12.2026, KNOWN_BUGS 15, alle Ziele): Die
  Kennungen `c` (char, unsigned char) und `H` (unsigned short) laden mit Nullen, `C` (signed
  char) und `h` (short) mit Vorzeichen. Opcodes: `LOADC`/`LOADCS`, `LOADLH`/`LOADLHU`,
  `LOADGC`/`LOADGCS`, `LOADGH`/`LOADGHU` (und die `STORE`-Gegenstücke, die dieselben Bytes
  schreiben); `NARROWC`/`NARROWHU` erweitern mit Nullen, `NARROWCS`/`NARROWH` mit Vorzeichen.

## float

- **`float` als 4-Byte-Typ** (05.12.2026, alle Ziele mit Gleitkomma): Kennung `f`. Ein float
  liegt im Speicher als IEEE-Single (4 Byte) und auf dem Operandenstapel als double, float-Rechnung
  nutzt deshalb die `D*`-Opcodes (FLT_EVAL_METHOD 1). `LOADF n`/`STOREF n` (Rahmenblock,
  `LARRAY n f 1`), `LOADGF name`/`STOREGF name` (global, `GARRAY name f n`), `LOADIND f`/
  `STOREIND f`, `LOADIDX .. f`/`STOREIDX .. f` wandeln zwischen beiden Formaten; `GINITF name idx
  bits` gibt einem globalen float seinen Anfangswert als Single-Bitmuster; `FROUND` rundet den
  obersten double auf Single-Genauigkeit (Casts nach `float`, `return` in einer float-Funktion auf
  68k/x86). Auf ARM64 gehen float-Parameter und -Ergebnisse in s-Registern (Signaturklasse `f`).

## LP64 (Q9-ARM64)

Seit 05.12.2026 übersetzt qcir im Datenmodell LP64, wenn die vorverarbeitete Quelle mit
`#defmodel LP64` beginnt; qcc schreibt diese Zeile, wenn `qcc.conf` `datamodel=LP64` setzt
(Q9-ARM64). Ohne sie gilt ILP32, und das IR ist genau wie oben beschrieben (68k, x86). In LP64:

- `long`, `size_t`, `ptrdiff_t`, `intptr_t` sind 64-Bit-Ganzzahlen (Kennung `q`); Strukturen
  haben natürliche Ausrichtung und Tail-Padding, ihre Offsets und Größen sind feste Zahlen (kein
  `k+nP`).
- `long long`, `double` und Strukturen gehen als Wert hin und zurück. Aufrufe und Rückgaben
  dieser Typen nutzen `CALLP`/`CALLINDP`/`CALLEXTP`/`RETP` (den ganzen 64-Bit-Platz). Die Puffer
  `__llArg_N`, `__dblArg_N`, `__llRet`, `__dblRet` entfallen.
- **Typfeld.** `FUNC`, `CALL`, `CALLP`, `CALLIND`, `CALLINDP` und die `CALLEXT`-Familie bekommen
  einen weiteren Operanden `R:A1A2...` (er enthält immer `:`): `R` ist die Klasse des
  Ergebnisses, `Ai` die Klasse jedes Arguments in Argumentreihenfolge. Klassen: `i` Ganzzahl bis
  32 Bit, `q` 64-Bit-Ganzzahl, `p` Zeiger (auch eine Struktur über 16 Byte, übergeben als Adresse
  einer Kopie), `d` double, `A` Struktur bis 8 Byte, `B` bis 16 Byte, `E`..`H` HFA aus 1..4
  doubles. Die Ergebnisklasse `M<Größe>` ist eine Struktur, die über x8 im Speicher
  zurückkommt. Auf dem IR-Stack liegt in jedem Fall die Adresse einer Struktur. Bei einer
  variadischen Funktion nennt `FUNC` die benannten Parameter. Das Backend folgt damit AAPCS64
  (x0..x7, d0..d7, Stack, x8).
- `GINITADDR <name> <idx> <ziel> [<offset>]`: Das Ziel kann eine globale Variable oder eine
  Funktion sein; der optionale Byte-Offset ergibt `&t[i]`. Ein einzelner Zeiger mit `GINITADDR`
  gehört zu den initialisierten Daten.
- `PUSHQ <hi> <lo>` (64-Bit-Konstante, zwei vorzeichenlose 32-Bit-Hälften) entsteht auch für
  Ganzzahl-Konstanten über 32 Bit oder mit `LL`/`ULL`, in LP64 auch für Konstanten mit `L`.
- `Q2P` / `P2Q`: Casts zwischen `long` und Zeigern; auf ARM64 ohne Wirkung.
- `va_list` ist die Adresse eines AAPCS64-`va_list`-Blocks (32 Byte: `__stack`, `__gr_top`,
  `__vr_top`, `__gr_offs`, `__vr_offs`). `VASTART` füllt ihn, `VAARG` liest Ganzzahlen und Zeiger
  aus den gesicherten x-Registern, doubles (Kennung `d`) aus den gesicherten q-Registern, danach
  vom Stack.

## Initialisierte Daten (Adresskonstanten, Strukturen)

| Opcode | Beschreibung |
|---|---|
| `GINITAT <name> <byteoffset> <tag> <wert>` | skalares Feld einer globalen Struktur (oder eines Elements eines Struktur-Arrays) an einem Byte-Offset; das Backend legt den Wert in seiner Byte-Reihenfolge ab |
| `GINITADDR <name> <idx> <ziel> [<offset>]` | Slot `idx` eines Zeiger-Arrays oder ein einzelner Zeiger enthält die Adresse von `ziel`, einer globalen Variable oder Funktion, plus Byte-Offset (`&t[2]`, seit 08.12.2026 auch auf 68k) |
| `GINITADDRAT <name> <byteoffset> <ziel> [<offset>]` | Zeigerfeld im Byte-Block einer globalen Struktur (oder eines Struktur-Arrays): ein String-Literal (`__strN`), `&v`, ein Array- oder Funktionsname (seit 08.12.2026; 68k, ARM64, qccvm) |

Byte-Offsets können einen Zeigeranteil tragen (`k+nP`). Das Backend lässt die Adressen beim
Laden verschieben (68k: initialisierte vsect; ARM64: relozierte `.quad`).

## 64-Bit-Ganzzahlen (`long long`, `unsigned long long`)

Ein 64-Bit-Wert (Tag `q`) belegt wie ein double acht Byte auf dem IR-Stack. `long long` und
`unsigned long long` (C99, seit 2026-12-08; in LP64 auch `unsigned long`) teilen alle Lade-,
Speicher- und Rechenbefehle; nur die Befehle der zweiten Tabelle hängen vom Vorzeichen ab.

| Opcode | Stack-Effekt | Beschreibung |
|---|---|---|
| `PUSHQ <hi> <lo>` | `→ q` | 64-Bit-Konstante als zwei vorzeichenlose 32-Bit-Hälften |
| `LOADQ`/`STOREQ <i>`, `LOADGQ`/`STOREGQ <name>`, `LOADIND q`/`STOREIND q` | | wie die 32-Bit-Formen |
| `QADD` `QSUB` `QMUL` `QAND` `QOR` `QXOR` | `a, b → r` | Zweierkomplement, für beide Typen gleich |
| `QNEG` `QNOT` | `a → r` | Negation, bitweises Komplement |
| `QSHL` | `a, n → r` | Linksschieben; der Zähler `n` ist ein 32-Bit-int |
| `QCMPEQ` `QCMPNE` | `a, b → 0\|1` | Gleichheit |
| `I2Q` / `I2QUNDER` | `i → q` / `i, q → q, q` | Vorzeichenerweiterung des int oben / unter einem 64-Bit-Wert |
| `Q2I` | `q → i` | untere 32 Bit |
| `Q2P` / `P2Q` | | nur LP64, ohne Wirkung |

| Vorzeichenbehaftet (`long long`) | Vorzeichenlos (`unsigned long long`) | Beschreibung |
|---|---|---|
| `QDIV` `QMOD` | `QUDIV` `QUMOD` | Division und Rest (vorzeichenbehaftet: Richtung 0 abgeschnitten) |
| `QSHR` | `QUSHR` | Rechtsschieben: Vorzeichen oder Nullen werden nachgeschoben |
| `QCMPLT` `QCMPLE` `QCMPGT` `QCMPGE` | `QCMPULT` `QCMPULE` `QCMPUGT` `QCMPUGE` | Größenvergleiche |
| `I2Q` `I2QUNDER` | `U2Q` `U2QUNDER` | Erweiterung eines 32-Bit-Werts: `U2Q` erweitert ein `unsigned int` mit Nullen (vor 2026-12-08 mit Vorzeichen, KNOWN_BUGS 39) |
| `D2Q` `Q2D` | `D2UQ` `UQ2D` | Umwandlung von/nach double, Richtung 0 abgeschnitten |

In ILP32 hat ein `long long`-Argument von `CALLEXT` in der Breitenliste die Breite `8` (seit
2026-12-08; vorher `4`, KNOWN_BUGS 38).

## `long long` und `double` als Wert in ILP32 (68k, x86)

Seit 08.12.2026 (KNOWN_BUGS 32) geht ein `long long` oder `double` (ein `float` ist in ILP32 ein
`double`) als Wert an eine QCC-Funktion, die nicht variadisch ist, und an einen Funktionszeiger,
und kommt als Wert zurück. Die Puffer `__llArg_N`, `__dblArg_N`, `__llRet` und `__dblRet` bleiben
nur für variadische QCC-Funktionen; externe Aufrufe (`CALLEXT`) bleiben unverändert.

- `FUNC`, `CALL`, `CALLP`, `CALLIND` und `CALLINDP` tragen das Typfeld `R:A1A2...` wie in LP64,
  aber nur, wenn darin eine 8-Byte-Klasse (`q`, `d`, `f`) vorkommt; ohne sie bleibt die IR gleich.
- Auf dem IR-Stack ist das Argument der 8-Byte-Wert selbst. Im Rumpf hält der Parameterplatz
  weiterhin die **Adresse** des Werts (`LOADP n; LOADIND q`): Das Backend stellt sie bereit (68k:
  der Wert kommt nach dem Bytefenster aus docs/ABI_68K_de.md in d0:d1 oder auf dem Stack und
  wird über den Platz erreicht; x86: der Aufrufer lässt den Wert auf seinem Stack und übergibt
  seine Adresse im 4-Byte-Platz des internen Einsprungs; der cdecl-Adapter eines
  Funktionszeigers übergibt ihn am Stück).
- Ein 8-Byte-Ergebnis kommt als Wert zurück: `RET` einer solchen Funktion nimmt acht Byte (68k:
  d0 oben, d1 unten; x86: edx:eax), und der Aufrufer findet den Wert nach dem Aufruf auf dem
  IR-Stack. Eine Funktion, die ohne `return` endet, liefert `PUSHQ 0 0` bzw. `PUSHD 0 0`.
- qccvm gibt dem Aufgerufenen einen Block aus einer Zelle mit dem Wert.

## Siehe auch

- `Q9-PARSEC/docs/PARSEC_ARCHITECTURE.md` Abschnitt 6 — Entstehung der IR, Emissions-Muster
  (wie Parser-Aktionen die IR erzeugen), Funktions-ABI (Slots/Frames).
- `docs/SYSTEM_INTERFACE.md` — Modul-Definition (`#DEFMODUL`), Calling-Conventions (`driver`, `interrupt`, `trap`), Syscall-Archetypen und Inline-Assembler.
- `tools/qccvm.py` — Referenzinterpreter, gleichzeitig Test-Orakel für
  alle Backends.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
