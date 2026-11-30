# IR-Optimierung – Entwurf

Status: **Entwurf, nichts davon ist umgesetzt** (Stand 2026-11-30, ursprünglich 2026-09-19).

Ziel: kompakterer und schnellerer Zielcode aus der bestehenden Stack-IR
([IR_OPCODES_de.md](IR_OPCODES_de.md)), ohne die Werkzeugkette umzubauen.

## Ausgangslage

Die Stack-IR ist vollständig und auf Korrektheit ausgelegt: Jeder Zwischenwert geht über den
Operandenstapel. Das kostet Speicherzugriffe und verschenkt Register. Heute gibt es zwei
Optimierungsstufen:

- `qost` (`Q9-OPTIMIZER/q9-qost`): faltet benachbarte Konstantenoperationen in der IR.
- Peephole der Backends (`-peephole`): fasst Verkehr auf dem Auswertungsstapel zusammen,
  nicht aber Variablenzugriffe.

## Grundsätze

1. Kleine, zielfreundliche Erweiterungen der IR bringen viel bei wenig Aufwand.
2. Eine leichte Schicht mit virtuellen Registern (noch keine SSA) hält zusammenhängende
   Ausdrucksketten in Registern.
3. Die Peephole-Regeln der Backends profitieren, wenn die IR mehr Registersemantik trägt.
4. Mittelfristig ist eine SSA-Phase der größte Hebel; sie wird schrittweise eingeführt.

## Vorgeschlagene IR-Erweiterungen

| Opcode | Bedeutung |
|---|---|
| `ADDI`/`SUBI`/`ANDI`/`ORI`/`XORI` | Arithmetik mit Direktwert |
| `SHL_IMM`/`SHR_IMM` | Schieben um einen Direktwert |
| `LEA`/`OFFSET_IMM` | Adressrechnung Basis + Direktwert |
| `SELECT` | Auswahl ohne Sprung: `cond ? a : b` |
| optional `MULH`/`UMULH`/`MAD` | hoher Teil der Multiplikation, Multiplizieren und Addieren |
| optional `MEMCPY`/`MEMSET` | Blockkopie und -füllung (auf die Laufzeit abgebildet) |

Diese Opcodes lassen sich durch Mustererkennung im Lowering oder im Backend erzeugen und
direkt auf Zielbefehle abbilden. Jeder neue Opcode muss aber in jedem Backend und in
`qccvm.py` umgesetzt und getestet werden.

## Virtuelle Register

Eine dreiadressige Form ergänzt die Stack-IR:

```
r2 = ADD r0, r1        statt   LOAD x / LOAD y / ADD / STORE z
```

Schritte:
1. Das Lowering erkennt häufige Ausdrucksfolgen und erzeugt dafür die Registerform.
2. Eine einfache Linear-Scan-Registerzuteilung bildet virtuelle auf echte Register ab;
   reichen die Register nicht, wird in lokale Slots ausgelagert.
3. Die Backends behalten die Stack-Ausgabe als Rückfall.

Beispiele:

```
z = x + y   LOAD x; LOAD y; ADD; STORE z
            → r0 = LOAD x; r1 = LOAD y; r2 = ADD r0, r1; STORE z, r2
x += 5      LOAD x; PUSH 5; ADD; STORE x
            → ADDI x, 5
A && B      Sprungfolge; ohne Seiteneffekte → SELECT
```

## Mittelfristig: SSA

1. Stack-IR → einfache Registerform (ein Temporärwert je Zwischenergebnis)
2. SSA-Form (φ-Knoten nur, wo nötig)
3. einfache Optimierungen: Kopienfortpflanzung, GVN, CSE
4. Registerzuteilung (Linear Scan oder Graphfärbung)
5. Befehlsauswahl im Backend

## Tests

- Lowering: einfache Arithmetik, zusammengesetzte Zuweisung, Präfix/Postfix, Kurzschluss
- Backend: Peephole-Regeln (Eingabemuster → erwarteter Einzelbefehl)
- Orakel: `qccvm.py` für die funktionale Gleichheit

## Risiken

- Jeder Opcode vergrößert die Matrix Backend × Opcode.
- Echte Register brauchen eine einheitliche Aufrufkonvention.
- `volatile` verlangt, dass Variablenzugriffe nicht zusammengefasst werden; die Suite prüft das
  am erzeugten Assembler.

## Nächster konkreter Schritt

1. `ADDI`, `LEA`, `SHL_IMM` und `SELECT` in IR, `qccvm.py` und das 68k-Backend aufnehmen.
2. Die Registerform an einigen häufigen Mustern als Beispiel erzeugen.
3. Linear-Scan-Zuteilung und 68k-Peephole für diese Form.
