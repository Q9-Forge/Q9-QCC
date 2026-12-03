# Plan: Speicherbedarf der 68k-Werkzeuge

*English version: [PLAN_MEMORY_68K.md](PLAN_MEMORY_68K.md)*

Stand: Plan, nicht begonnen (2026-12-03). Ziel: Die Werkzeuge der Kette laufen auf dem Q9 (68030,
16 MB RAM) auch bei großen Quelltexten, und ihr Speicher wächst mit der Eingabe statt beim Start
eine feste Höchstgröße zu belegen. Vorbild ist das ARM64-Backend (`qirarm64`, Q9-QCC 972d090):
zwei Durchläufe über die IR-Datei als Strom, eine dauerhafte Arena für Globale und Signaturen und
eine Arena für die Befehle **einer** Funktion, die nach jeder Funktion zurückgesetzt wird.

## 1. Ausgangslage (gemessen 2026-12-03)

Datenspeicher, den die selbst übersetzten Module beim Start anfordern (Modulkopf):

| Werkzeug | Datenspeicher | größte statische Felder (Host-Build) |
|---|---:|---|
| qcir | 0,5 MB | – |
| qcpp | 4,1 MB | `srcArena` 2 MB, `pool` 0,5 MB |
| ql68k | 7,6 MB | `inBuf`, `outBuf` (auf dem Host je 32 MB) |
| qir68k | 10,8 MB | `ir[163840]` (ganzer IR-Text, auf dem Host 15 MB) |
| qr68k | **42,1 MB** | `srcArena` 32 MB, `codeBuf` 16 MB, `idataBuf` 8 MB |

`qr68k` kann auf dem Q9 nicht starten, und von den übrigen passen nie zwei gleichzeitig in den
Speicher. Ursache sind überall feste Felder für den schlimmsten Fall.

## 2. Schritte

| # | Werkzeug | Änderung | erwarteter Bedarf |
|---|---|---|---|
| 1 | gemeinsam | kleiner Arena-Baustein (Blöcke von z. B. 32 KB aus `malloc`, Zurücksetzen, Freigeben), für Host und Q9 gleich | – |
| 2 | qir68k | Strom wie ARM64: Durchlauf 1 sammelt Globale und Funktionsköpfe, Durchlauf 2 liest Funktion für Funktion in eine Arena, die danach zurückgesetzt wird | größte Funktion plus Globale |
| 3 | qr68k | Quelltext nicht mehr im Speicher halten (für den zweiten Durchlauf die Datei erneut lesen), Code- und Datenpuffer wachsen mit der tatsächlichen Größe | Größe des erzeugten Moduls |
| 4 | ql68k | Ein- und Ausgabepuffer in der tatsächlichen Größe der Dateien | Summe der Eingaben plus Modul |
| 5 | qcpp | Quelltext-Arena wächst bei Bedarf | Größe des Quelltexts |

## 3. Methode

- **realloc mit Verdoppeln** für Puffer, die nur über Positionen angesprochen werden: Code- und
  Datenpuffer von qr68k, Ein- und Ausgabepuffer von ql68k, der Quelltext von qcpp. Klein anfangen,
  bei Bedarf verdoppeln.
- **Arena aus festen Blöcken**, wo Zeiger in den Speicher zeigen (die IR-Befehle von qir68k halten
  Zeiger auf ihre Argumenttexte): Ein voller Block bekommt einen Nachfolger, nichts wird verschoben,
  die Zeiger bleiben gültig. realloc würde den Puffer verschieben und die alten Zeiger ins Leere
  zeigen lassen.
- **Streaming je Funktion** zusätzlich in qir68k: Verdoppeln braucht kurz alten und neuen Block
  gleichzeitig (ein wachsender 8-MB-Puffer kurz 24 MB, und zusammenhängend); das scheitert bei
  16 MB und zersplittertem Speicher früh.
- **Der Stack bleibt fest:** Seine Größe steht beim Linken im Modulkopf (`-M=`) und kann nicht
  wachsen; passend wählen, messen (qcir hat wegen des rekursiven Parsers 1 MB) und einen Überlauf
  melden statt abzustürzen.

## 4. Prüfung

- Ausgaben byte-gleich zu vorher: `qcpp_68k.sh`, `ql68_68k.sh`, `qccb_68k.sh`, Selbstübersetzung,
  `Q9-PARSEC/runtests.sh`, Golden der Bibliothek.
- Speicher messen: Datenspeicher im Modulkopf vorher/nachher und Spitzenbedarf auf dem Host
  (`/usr/bin/time -l`) mit einer großen Eingabe (`qcc_p.c`, rund 162 000 IR-Zeilen).
- Auf dem Ziel: `qr68k` läuft auf dem Q9; die ganze Kette übersetzt eine große Datei.

## 5. Verhältnis zum Plan der Aufrufkonvention

Die beiden Vorhaben sind unabhängig (dieser Plan ändert die Werkzeuge, der andere die
Codeerzeugung). Vorschlag: diesen Plan zuerst, weil er klein ist, sofort auf dem Ziel wirkt und die
Prüfungen des größeren Umbaus auf dem Q9 erst möglich macht.

---

Diese Datei gehört zum Q9-Forge-Repository. Siehe https://github.com/Q9-Forge.
