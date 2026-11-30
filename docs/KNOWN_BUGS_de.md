# Bekannte Fehler und Lücken in QCC

*English version: [KNOWN_BUGS.md](KNOWN_BUGS.md)*

Stand: 2026-11-30. Jeder Eintrag wurde mit `qcir` und `tools/qccvm.py` nachgeprüft. **Still**
heißt: `qcir` endet mit `FAIL` oder liefert ein falsches Ergebnis ohne Meldung; diese Fälle
sind am dringendsten.

| # | Konstrukt | Testfall | Ergebnis | Art |
|---|---|---|---|---|
| 1 | Komma-Operator als Anweisung | `i = 1, j = 2;` | `FAIL` | **still** |
| 2 | Funktionszeiger als globale Variable | `int (*gfp)(int);` auf Dateiebene | `FAIL` | **still** |
| 3 | Funktionszeiger als Struct-Feld | `struct S { int (*fp)(int); };` | `FAIL` | **still** |
| 4 | Ganzzahl-Suffix `U` in Vergleichen | `-1 < 0U` | 1 statt 0 | **still, falsches Ergebnis** |
| 5 | Initialisiererliste an lokalem `static`-Array | `static int a[3] = {1,2,3};` in einer Funktion | `FAIL` | **still**, behoben durch die anstehende qcir-Erweiterung |
| 6 | `static struct` als lokale Variable | `static struct S s;` in einer Funktion | Meldung „static struct locals not yet supported“ | gemeldet |
| 7 | `++`/`--` auf ein Element über einen Zeiger | `p[1]++` mit `int *p` | Meldung | gemeldet |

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

**4 Ganzzahl-Suffixe.** `U`, `L`, `UL` und `LU` werden als Teil der Zahl gelesen, der Wert
behält aber den Typ `int`; die unsigned-Umwandlungsregeln von C greifen nicht.

**5 Lokale `static`-Arrays.** Ohne Initialisierer gehen sie. Die qcir-Erweiterung
(`++`/`--` im `for`-Init, `* const`, Initialisiererliste an lokalem `static`) ist geprüft
und wartet auf Freigabe.

## Regel

Ein Fehler gilt als behoben, wenn die ganze Kette läuft: QCC-Frontend → IR → `qccvm.py` →
Backend → Zielsystem, mit einem Test in `runtests.sh`, dessen Sollwert das richtige Ergebnis
vom typischen falschen unterscheidet.
