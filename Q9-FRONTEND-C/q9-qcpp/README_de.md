# q9-qcpp – C-Präprozessor der Q9-Werkzeugkette

[English version](README.md)

Programm: **`qcpp`**

```
qcpp [Optionen] <Eingabe.c> <Ausgabe.i>
```

QCC hat keinen eigenen Präprozessor-Schritt. `qcpp` übernimmt diese Aufgabe
ausschließlich mit den Werkzeugen des Projekts, damit ein Q9-System-Image
keine externen Werkzeuge zum Erstellen der Compiler-Werkzeugkette benötigt.
`qcpp` läuft auf Entwicklungsrechnern und nativ auf Q9/68k und erzeugt auf
beiden byte-identische Ausgaben.

## Sprachumfang

ISO-C89-Abschnitt 3.8 sowie die Präprozessor-Erweiterungen von C99 (variadische
Makros, leere Makroargumente, `_Pragma`, `__STDC_VERSION__`): `#define` (Objekt-,
Funktions- und variadische Makros),
`#undef`, `#include` (`"…"` und `<…>`), `#if` / `#ifdef` / `#ifndef` / `#elif` /
`#else` / `#endif`, `#line`, `#error`, `#pragma`, die Operatoren `#` und `##`,
`defined`, `__FILE__` / `__LINE__` / `__DATE__` / `__TIME__` / `__STDC__` /
`__STDC_VERSION__`.

Zusätzlich unterstützt `qcpp`:

- **`#asm` / `#endasm`** – Inline-Assemblerblöcke. Makros werden im Block
  expandiert, C-Kommentare entfernt und Assembler-Kommentare mit `*` erhalten.
  Die Markierungen bleiben standardmäßig in der Ausgabe; `-asm-strip` entfernt
  sie.
- **Q9-Direktiven** `#defos`, `#defmodul`, `#org` und `#section` werden in
  Kleinbuchstaben an das Frontend weitergegeben.
- **`//`-Zeilenkommentare** – nicht Teil von C89, aber in SDK-Quellen verwendet.
- **`#pragma once`** – verhindert das erneute Einlesen eines Headers über
  denselben Pfad.
- **`_Pragma("…")`** (C99 6.10.9), auch als Ergebnis einer Makroexpansion: Die
  Zeichenkette wird entquotet und als eigene `#pragma`-Zeile ausgegeben;
  `_Pragma("once")` wirkt wie `#pragma once`.
- **Leere Makroargumente** (C99 6.10.3) wie `F(1, , 3)` oder `F()`; ein leerer
  Operand von `##` ist ein Platzhalter, `CAT(, y)` ergibt also `y` und
  `CAT(,)` nichts.
- **`#warning`, `#ident` / `#sccs`** sowie Zeilenmarkierungen der Form
  `# <number> "file"` anderer Präprozessoren.
- **Alle drei Zeilenenden**: LF, CR+LF und CR. Die Zeicheneingabe normalisiert
  sie, sodass der Lexer nur LF verarbeitet.

## Vordefinierte Makros

`_Q9` und `_Q9OS` sind Kennungen der Q9-Werkzeugkette. `_OSK` und `_UCC` sind
Kompatibilitätsmakros für bestehende Zielquellen. `__STDC__` wird nur mit
`-ansi`, `-std=c89`/`-std=c90` oder `-std=c99` gesetzt; `-std=c99` setzt
zusätzlich `__STDC_VERSION__` auf `199901L`. `-nopredef` entfernt alle vier Zielmakros.

## Optionen

| Option | Wirkung |
|---|---|
| `-D<Name>[=<Wert>]` | Makro vorab definieren |
| `-U<Name>` | Makro entfernen |
| `-I<Verzeichnis>` | Suchpfad für `#include` |
| `-ansi`, `-std=c89`, `-std=c90` | `__STDC__` auf 1 setzen |
| `-std=c99` | `__STDC__` auf 1 und `__STDC_VERSION__` auf `199901L` setzen |
| `-nopredef` | Zielmakros nicht vordefinieren |
| `-lines` | `#line`-Markierungen ausgeben |
| `-min` | übersprungene Zeilen nicht mit Zeilenumbrüchen auffüllen |
| `-asm-strip` | `#asm`- und `#endasm`-Markierungen auslassen |
| `-v` | gelesene und geschriebene Bytezahl melden |
| `-fdate=<Text>`, `-ftime=<Text>` | Werte von `__DATE__` / `__TIME__` setzen |

## Entwurfsentscheidungen

- **Im QCC-Sprachumfang geschrieben.** Keine Unions, kein `->`, kein `float`,
  nur Blockkommentare, Arraygrößen als Literale und Metadatentabellen mit fester
  Kapazität. Quelltext und internierte Zeichenketten liegen in dynamisch
  allokierten Blöcken. QCC kann daher `qcpp` selbst übersetzen.
- **Quelltext und Zeichenketten wachsen nach Bedarf.** Beide Speicherbereiche
  verwenden separat allokierte 8-KiB-Blöcke. Die virtuellen Obergrenzen liegen
  bei 16 MiB für Quelltext und 4 MiB für Zeichenketten; nur benutzte Blöcke
  belegen Heap-Speicher. Internierte Zeichenketten bleiben jeweils in einem
  Block, damit die Pool-Zeiger zusammenhängend und stabil sind.
- **Ausgabe in eine Datei, Diagnose auf Standardausgabe**, im Format
  `qcpp: <Datei>:<Zeile>: <Text>`.
- **Bei Modellgrenzen abbrechen.** Volle Tabellen, unbekannte Direktiven oder
  ein `##`-Ergebnis, das kein einzelnes Token ist, führen zu einer Diagnose.
- **Zeilentreue statt kompakter Ausgabe.** Ausgelassene Zeilen werden durch
  dieselbe Anzahl Zeilenumbrüche ersetzt. `-min` schaltet dies ab.
- **`__DATE__` und `__TIME__` sind festgelegt.** `-fdate=` und `-ftime=` machen
  Bootstrap-Ergebnisse byteweise vergleichbar.

## Bekannte Grenzen

- `#if` rechnet mit 32 Bit, der Zielbreite von Q9/68k.
- **Variadische Makros nach C99** – `...`/`__VA_ARGS__`, Stringification und
  Token-Pasting werden unterstützt. Das GNU-Verhalten `, ##__VA_ARGS__`
  entfernt außerdem das Komma bei leerem variadischem Argument.
- `-Dx=a+b` wird als ein Token behandelt.
- Ein Makroaufruf, dessen öffnende Klammer erst hinter der Argumentgrenze
  folgt, wird abgebrochen.
- Keine Trigraphen (`??=` → `#`).
- Tiefe Verschachtelung bricht mit Diagnose statt mit einem Absturz ab.
- Nach einem Include verschiebt sich die Zeilenzählung des einschließenden
  Textes; `-lines` gibt die genaue Zuordnung aus.

## Tests

```
make test                 # Regressionstests
tools/bootstrap.sh         # qcpp + QCC übersetzen qcc_p.c
```
