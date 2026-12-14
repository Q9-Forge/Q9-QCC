# qcpp

Verarbeitet C-Quelldateien mit dem Präprozessor der Q9-Toolchain vor.

## Aufruf

```text
qcpp [Optionen] <Eingabe.c> <Ausgabe.i>
qcpp -?
```

## Optionen

| Option | Bedeutung |
| --- | --- |
| `-D<name>[=<wert>]` | Makro vordefinieren (Standardwert: `1`) |
| `-U<name>` | Vordefiniertes oder früheres Makro entfernen |
| `-I<verzeichnis>` | Suchverzeichnis für `#include`-Dateien hinzufügen |
| `-ansi`, `-std=c89`, `-std=c90` | `__STDC__` auf `1` setzen |
| `-std=c99` | `__STDC__` auf `1` und `__STDC_VERSION__` auf `199901L` setzen |
| `-nopredef` | Zielspezifische Standardmakros nicht vordefinieren |
| `-lines` | `#line`-Markierungen zur Zeilenverfolgung ausgeben |
| `-min` | Übersprungene Zeilen nicht mit Leerzeilen auffüllen |
| `-asm-strip` | `#asm`- und `#endasm`-Markierungen aus der Ausgabe entfernen |
| `-v` | Anzahl der gelesenen und geschriebenen Bytes ausgeben |
| `-fdate=<text>` | Wert für `__DATE__` überschreiben |
| `-ftime=<text>` | Wert für `__TIME__` überschreiben |
| `-?`, `-h` | Aufrufhilfe anzeigen |

## Beschreibung

`qcpp` ist der selbstkompilierbare ISO-C89-Präprozessor der Q9-Toolchain mit Unterstützung für variadische C99-Makros, `_Pragma`, `#asm`/`#endasm`-Blöcke sowie die Q9-Direktiven `#defos`, `#defmodul`, `#org` und `#section`.

Er löst `#include`-Direktiven auf, wertet bedingte Übersetzungsblöcke (`#if`, `#ifdef`, `#ifndef`, `#elif`, `#else`, `#endif`) aus, expandiert Makros und schreibt das Ergebnis nach `<Ausgabe.i>`.

## Beispiele

```text
qcpp -I/dd/DEFS/Q9 main.c main.i
qcpp -std=c99 -DDEBUG=1 -lines app.c app.i
qcpp -nopredef -min -v module.c module.i
```
