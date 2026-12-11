# Q9-MOD

`qmod` macht aus einer gelinkten ELF-Datei ein Q9-Modul: Es prüft, ob die Datei zum
Modulprofil ihres Ziels passt (Abschnitte, Relokationen), und setzt dann Größenfeld,
Kopf-Parität und CRC. Ein Host-Werkzeug für alle Ports, deren Compiler ELF schreibt, statt
eigener Skripte je Port. Es läuft auf den Entwicklungsrechnern und wird wie `qmake` nach
`DEVTOOLS/*/BIN` gestaged.

*English version: [README.md](README.md)*

## Aufruf

```sh
qmod [-t ziel] [-q] -o modul datei.elf   # umwandeln
qmod --check [-t ziel] modul ...         # fertige Module prüfen
```

Das Ziel ergibt sich aus der ELF-Maschine; `-t` nennt es ausdrücklich. Jedes umgewandelte
oder geprüfte Modul gibt eine Zeile aus (Name, Größe, Typ/Sprache, Einsprung, Parität); `-q`
schweigt.

## Ziele

| Ziel | Stand | Modulprofil |
|---|---|---|
| x86 | fertig | siehe unten |
| ARM64, RV64 | geplant | initialisierte Daten mit Verweislisten (`idata`/`idref`), Datenzugriffe auf das Datenbasisregister umgeschrieben |
| ESP32 | geplant | Code und Konstanten, Tabelle absoluter Zeiger (`QXR1`) |
| RV32 | später | wie RV64, ELF32 |

68k-Module schreibt `ql68k` direkt; sie bleiben außerhalb von qmod.

### x86

Das Profil der heutigen x86-Module von Q9-OS:

- Die Datei ist auf Adresse 0 gelinkt (`ELF EXEC`, i386), mit `--emit-relocs`; das Modul ist
  der Abschnitt `.text`, der mit dem Modulkopf aus der Einsprungquelle beginnt (Sync `$4AFC`).
- Der Code ist positionsunabhängig: Nur `R_386_PC32`, `R_386_PLT32`, `R_386_GOTPC` und
  `R_386_GOTOFF` werden angenommen. Absolute Adressen und GOT/PLT-Einträge werden mit Stelle
  und Grund abgelehnt.
- Kein privater Datenabschnitt (`.data`, `.bss`): Programme bekommen ihren Bereich pro
  Instanz vom Kernel in `EBX`. Der reservierte Kopf der GOT (`.got.plt`, 12 Bytes) ist der
  einzige erlaubte Abschnitt außerhalb von `.text`; er liefert nur die Basisadresse für
  `GOTOFF`.
- Das Modul ist `.text` plus das 4-Byte-Endstück (Nullbyte, komplementierte CRC-24).

Damit ersetzt ein Schritt `llvm-objcopy`, die Relokationsprüfung mit `llvm-readelf` und
`q9x86_modfix` der x86-Bauskripte.

## Bauen

```sh
make            # build/qmod
make test       # tests/x86_test.sh (braucht clang und ld.lld für i386)
qmake -P ACA    # ins SDK: $(HOST_OUTPUT_DIR)/qmod
```

Die Quellen sind ISO C89 ohne 64-Bit-Typ: 64-Bit-Felder im ELF werden angenommen, solange sie
in 32 Bit passen. QCC übersetzt sie für Q9/68k (eine Übersetzungseinheit, die die vier
Quellen einbindet).

## Tests

`tests/x86_test.sh` baut ein Minimalmodul aus `tests/x86_module.S` und prüft: Umwandlung und
`--check` eines gültigen Moduls, Modul = `.text` plus Endstück, und die Ablehnung einer
absoluten Adresse, eines privaten Datenabschnitts, einer ohne `--emit-relocs` gelinkten
Datei, einer Objektdatei, einer Nicht-ELF-Datei und eines beschädigten Moduls (CRC).

Geprüft gegen den x86-Bau von Q9-OS (2026-12-11): Alle 89 Module des Abbilds und des
Q9-Tools-Baus (Sitzungsprogramme, I/O-Manager, Dateimanager, Treiber, 39 Tools) sind
byte-gleich zur Ausgabe der Bauskripte; der QEMU-Abbildtest besteht mit qmod-Modulen wie mit
den alten.

## Nächste Schritte

1. ARM64 und RV64: die Konverter aus Q9-OS (`kernel_arm64/shared_module.py`,
   `kernel_riscv64/shared_program.py`), byte-gleich.
2. ESP32 mit der Zeigertabelle `QXR1`.
3. Kopf aus Optionen (Name, Typ, Attribute, Edition, Daten, Stack, Einsprungsymbol) statt
   Kopf-Makros in den Einsprungquellen.
4. Q9-OS-Bauskripte und qmake-Zielabschnitte benutzen qmod.
5. x86 mit initialisierten Daten: `idata`/`idref` und `EBX` als Zeiger auf die statischen
   Daten mit Daten-Bias, der Aufbau des Referenzsystems; dafür muss der Kernel `idata` beim
   Start kopieren.
