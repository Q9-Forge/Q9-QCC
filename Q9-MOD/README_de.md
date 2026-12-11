# Q9-MOD

`qmod` macht aus einer gelinkten ELF-Datei ein Q9-Modul: Es prüft, ob die Datei zum
Modulprofil ihres Ziels passt (Abschnitte, Relokationen), und setzt dann Größenfeld,
Kopf-Parität und CRC. Ein Host-Werkzeug für alle Ports, deren Compiler ELF schreibt, statt
eigener Skripte je Port. Es läuft auf den Entwicklungsrechnern und wird wie `qmake` nach
`DEVTOOLS/*/BIN` gestaged.

*English version: [README.md](README.md)*

## Aufruf

```sh
qmod [-t ziel] [optionen] [-q] -o modul datei.elf   # umwandeln
qmod --check [-t ziel] modul ...                    # fertige Module prüfen
```

Das Ziel ergibt sich aus der ELF-Maschine; `-t` nennt es ausdrücklich (`x86`, `arm64`,
`rv64`, `esp32`). `--check` erkennt das Ziel am Sync-Wort. Jedes umgewandelte oder geprüfte Modul gibt
eine Zeile aus (Name, Größe, Typ/Sprache, Einsprung, Parität); `-q` schweigt.

### Kopf aus Optionen

Jedes Kopffeld lässt sich für jedes Ziel als Option setzen; eine Option ersetzt den Wert aus der
Einsprungquelle oder die Vorgabe des Ziels:

| Option | Feld | Vorgabe |
|---|---|---|
| `--name NAME` | Modulname; wird ans Ende des Codeteils gehängt (ESP32: vor die QXR1-Tabelle) | `q9a_module_name` bzw. Kopf der Quelle |
| `--type T` | Typ: `program`, `subroutine`, `multi`, `data`, `trap`, `system`, `fileman`, `driver`, `descriptor` oder Zahl | `program` |
| `--lang L` | Sprache: `object` oder Zahl | `object` |
| `--attr N` | Attribute, z. B. `0x80` wiedereintrittsfähig, `0xA0` dazu Systemzustand | `0x80` |
| `--rev N` | Revision | 0 |
| `--edition N` | Edition | 1 |
| `--data N` | Größe der statischen Daten (ARM64/RV64: mindestens `.data`+`.bss`) | x86/ESP32 256, ARM64/RV64 berechnet |
| `-s`, `--stack N` | Stackgröße | x86 8192, ESP32 4096, ARM64 16384, RV64 32768 |
| `--entry SYMBOL` | Einsprung | ELF-Einsprung (reservierter Kopf), sonst Quelle bzw. `0x58` |
| `--tylan N` | Typ/Sprache als Wort, z. B. `0x0E01` (Treiber), `0x0D01` (Dateimanager) | `0x0101` |
| `--attrev N` | Attribute/Revision als Wort, z. B. `0xA000` | `0x8000` |
| `--data-bias N` | nur RV64: Bias des Datenfensters statt des berechneten | berechnet |
| `--resident` | nur ESP32: residentes Modul, auf seine Flash-Adresse gelinkt, ohne QXR1 | ladbar mit QXR1 |

Zahlen dezimal, oktal (`0…`) oder hexadezimal (`0x…`). `--tylan`/`--attrev` gelten vor
`--type`/`--lang`/`--attr`/`--rev`.

**Reservierter Kopf (x86, ESP32):** Beginnt `.text` mit 88 Nullbytes statt mit einem Modulkopf,
schreibt qmod den ganzen Kopf: Sync des Ziels, Revision 2, Zugriff `$555`, die Vorgaben oben,
Name aus `--name` oder dem Symbol `q9a_module_name`, Einsprung aus `--entry` oder dem
ELF-Einsprung (er muss hinter dem Kopf im Modul liegen). Bei residenten ESP32-Modulen kommt die
Datenbus-Adresse (`0x48`) aus `.rodata`. Eine Einsprungquelle braucht dann nur noch
`.space 88` statt der Kopf-Makros; mit denselben Werten entsteht byteweise dasselbe Modul. ARM64
und RV64 schreiben den Kopf ohnehin selbst.

## Ziele

| Ziel | Stand | Modulprofil |
|---|---|---|
| x86 | fertig | siehe unten |
| ARM64 | fertig | siehe unten |
| RV64 | fertig | siehe unten |
| ESP32 | fertig | siehe unten |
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

### Gemeinsam für ARM64 und RV64

Der gemeinsame 88-Byte-Kopf (Sync ARM64 `$FF79`, RV64 `$5652`, Formatrevision 2, Einsprung
direkt hinter dem Kopf) und die initialisierten Daten nach OS-9-Art:

- `idata`: `u32 0`, `u32 Größe`, dann der Anfangsinhalt von `.data`. Initialisierte Zeiger
  (`ABS64`/`R_RISCV_64`, 8-Byte-ausgerichtet) werden zu Offsets: Zeiger auf Code relativ zum
  Modulanfang, Zeiger auf Daten relativ zur Datenbasis.
- `idref`: zwei Verweislisten (Code-Zeiger, dann Daten-Zeiger). Jede Liste besteht aus Gruppen
  (`u16` obere Hälfte des Offsets, `u16` Anzahl, Anzahl × `u16` untere Hälften, höchstens
  65535 je Gruppe) und endet mit vier Nullbytes. Der Kernel addiert beim Start Modul- bzw.
  Datenadresse.
- Die Größe der statischen Daten ist `.data` plus `.bss` (höchstens 16 MiB); das Modul wird
  einschließlich Endstück auf ein Vielfaches von 16 Bytes aufgefüllt.
- Der Modulname ist das Symbol `q9a_module_name` (genau einmal definiert).

Schreiber für Puffer, Offsetlisten, `idata`/`idref` und Kopf liegen in `src/idata.c`; ESP32
und x86 mit initialisierten Daten sollen sie mitbenutzen.

### ARM64

Ersetzt `kernel_arm64/shared_module.py` (Programme, Q9-Tools, Pi-400-Treiber):

- ELF64 AArch64, gelinkt mit `programs/shared_program.ld` und `--emit-relocs`: `.image`
  (ab `0x58`) und `.code` an ihren Linkadressen hinter dem Kopf, `.data`/`.bss` ab
  `0x10000000`. Andere belegte Abschnitte werden abgelehnt, `.data` ist Pflicht.
- Code erreicht die privaten Daten über `x28` (seitenausgerichtete Datenbasis): Jedes `ADRP`
  auf eine Datenadresse wird zu `ADD Xd,X28,#seite,LSL #12`, die zugehörige Low-12-Relokation
  bleibt. Erlaubt sind nur PC-relative Relokationen; GOT-Zugriffe werden mit Hinweis auf
  `-fvisibility=hidden` abgelehnt.
- Treiber: `--tylan 0x0E01 --attrev 0xA000` (Dateimanager `0x0D01`) statt des Nachpatchens in
  `tools_build_drivers.py`.

Die Systemmodule mit `programs/program.ld` (`pipeman`, `platform`, `ioman`, `scf`, …) haben
kein `.data` und einen eigenen Packweg in `tools_build_modules.py`; qmod lehnt sie ab.

### RV64

Ersetzt `kernel_riscv64/shared_program.py` (Programme, Shell, Q9-Tools):

- ELF64 RISC-V, gelinkt mit `program.ld` und `--emit-relocs`: `.image` ab `0x58`,
  `.data`/`.bss` ab `0x10000000`.
- Zwei Datenfenster von ±2 KiB: `s11` = Datenbasis + `dbias` (Kopf `0x44`), `gp` =
  Datenbasis + zweiter Bias (Kopf `0x48`). Passen alle Datenoffsets in ein Fenster, liegt
  `dbias` in ihrer Mitte; sonst wird an der größten Lücke geteilt, bei der beide Hälften
  passen. Jedes `AUIPC`/`PCREL_LO12_I/S`-Paar auf private Daten wird zu `addi rd,basis,0`
  plus Load/Store/`addi` mit dem Offset im Fenster.
- Relokationen in Debug-Abschnitten werden übergangen, in anderen Abschnitten abgelehnt;
  belegte Abschnitte außer `.image`, `.data`, `.bss` ebenfalls.
- Abweichend vom Python-Konverter (der diese Fälle ablehnt): Ein `AUIPC`, das mehrere
  Loads/Stores teilen, wird einmal umgeschrieben, und ein Fenster reicht bis −2048.

Für ARM64 und RV64 gilt: Eine Datei ganz ohne Relokationsabschnitt (gelinkt ohne
`--emit-relocs`) wird abgelehnt, weil die Datenzugriffe sonst nicht umgeschrieben werden
könnten. Ein Programm ohne eine einzige Relokation in Code und Daten (z. B. `spin`) braucht
dafür mindestens die Debug-Relokationen von `-g`.

Die Systemmodule aus der Gruppenliste von `build_modules.py` (`platform`, `tkvirt`, `ioman`,
`scf`, `sc16550`, `rfm`, `dwio`) werden ohne `shared_program.py` gepackt (eigenes `module.ld`,
kein `idata`, ohne `--emit-relocs`) und gehören nicht zu diesem Profil; qmod lehnt sie ab.

### ESP32

Ersetzt `kernel_esp32/relocations.py` und den Modulteil von `kernel_esp32/modules.py`
(`objcopy`, QXR1, `q9x86_modfix`, `seal.py`):

- ELF32 Xtensa, gelinkt mit dem Skript aus `modules.py` und `--emit-relocs`. Das Modul ist
  `.text` (beginnt mit dem Kopf aus `header.S`, Sync `$5854`), gefolgt von `.rodata`. Andere
  belegte Abschnitte (`.data`, `.bss`) werden abgelehnt: Zustand liegt im Bereich pro Instanz.
- Ladbare Module (Vorgabe, die Plattenbefehle in `/dd/CMDS`): Hinter den Konstanten folgt die
  Tabelle QXR1 (`u32` Anzahl, dann nach Ort sortierte Paare `(Ort, Ziel)`), Kopf `0x48` =
  `"QXR1"`, `0x4C` = Textgröße, `0x50` = Tabellenoffset. Jedes `R_XTENSA_32` auf Text oder
  Konstanten wird ein Paar; Bit 31 des Ziels wählt den Befehlsspeicher. Befehlsrelokationen
  (`SLOT*_OP`, `OP0`–`OP2`) müssen in `.text` bleiben; Relaxationsmarken (`ASM_EXPAND`,
  `ASM_SIMPLIFY`) und Label-Differenzen innerhalb eines Abschnitts (`DIFF*`, `PDIFF*`, `NDIFF*`)
  werden übergangen, `PLT` abgelehnt; absolute Linkerkonstanten (`SHN_ABS`) bleiben, wie sie
  sind.
- Residente Module (`--resident`, die Module in Q9Boot bis `sysgo`): auf ihre Flash-Adresse
  gelinkt und unverändert übernommen; beim Plattformmodul folgt noch `.platform_iram`.

**Abweichung von `modules.py`:** `modules.py` hängt 4 Nullbytes an, und `q9x86_modfix` hängt
seit Q9-OS `8217c86` (2026-12-09) das Endstück selbst noch einmal an. Ihre Module sind deshalb 4
Bytes länger, und `Q9E_LoadNative` lehnt die QXR1-Befehle ab (`table+4+count*8` muss
`size-4` sein). qmod schreibt das Layout, das der Lader erwartet.

## Bauen

```sh
make            # build/qmod
make test       # tests/x86_test.sh (braucht clang und ld.lld für i386)
sh tests/compare_modules.sh build/qmod <q9-os-bau> <arbeitsverz>   # ARM64/RV64, siehe Tests
qmake -P ACA    # ins SDK: $(HOST_OUTPUT_DIR)/qmod
```

Die Quellen sind ISO C89 ohne 64-Bit-Typ: 64-Bit-Felder im ELF werden angenommen, solange sie
in 32 Bit passen. QCC übersetzt sie für Q9/68k (eine Übersetzungseinheit, die alle Quellen
einbindet; deshalb tragen die `static`-Namen der Ziele die Präfixe `a64_`/`rv_`). Seit ARM64
und RV64 ist der Code größer als 32 KiB, dafür braucht es `qcc --largedata` (sonst
`branch too far` beim Aufruf von `tc_mul_i32`).

## Tests

`tests/rv64_test.sh` baut Module aus `tests/rv64_module.S` (clang für RISC-V, ld.lld) und prüft
ein gültiges Modul, ein geteiltes `AUIPC`, zwei Datenfenster, das Fensterende −2048 mit
`--data-bias`, initialisierte Zeiger und die Ablehnung eines eigenen Konstantenabschnitts und
einer Datei ohne `--emit-relocs`.

`tests/esp32_test.sh` baut ein Modul aus `tests/esp32_module.S` (`Q9E_CC` oder
`xtensa-esp32-elf-gcc`) und prüft die QXR1-Tabelle mit Code- und Konstantenzeiger, eine
Label-Differenz (`PDIFF32`) im Kopf, `--resident` und die Ablehnung von `.data` und einer Datei
ohne `--emit-relocs`.

`tests/x86_test.sh` baut ein Minimalmodul aus `tests/x86_module.S` und prüft: Umwandlung und
`--check` eines gültigen Moduls, Modul = `.text` plus Endstück, und die Ablehnung einer
absoluten Adresse, eines privaten Datenabschnitts, einer ohne `--emit-relocs` gelinkten
Datei, einer Objektdatei, einer Nicht-ELF-Datei und eines beschädigten Moduls (CRC). Kopf aus
Optionen: Reservierter Kopf plus `--entry`/`--data`/`--stack` ergibt dasselbe Modul wie die
Kopf-Makros; `--name` hängt den Namen an; ein reservierter Kopf ohne Name oder Einsprung wird
abgelehnt; `--type`/`--lang`/`--attr`/`--rev`/`--edition`/`--data` setzen ihre Felder.
`rv64_test.sh` und `esp32_test.sh` prüfen Optionen und reservierten Kopf für ihre Ziele ebenso.

Geprüft gegen den x86-Bau von Q9-OS (2026-12-11): Alle 89 Module des Abbilds und des
Q9-Tools-Baus (Sitzungsprogramme, I/O-Manager, Dateimanager, Treiber, 39 Tools) sind
byte-gleich zur Ausgabe der Bauskripte; der QEMU-Abbildtest besteht mit qmod-Modulen wie mit
den alten. Seit Q9-OS #89 (kein zweites Endstück) sind alle 50 Module des Abbildtests direkt
byte-gleich (2026-12-11, qmod 0.40).

`tests/compare_modules.sh <qmod> <bau> <arbeitsverz>` wandelt jede `<name>.elf` eines
Q9-OS-Baus um, zu der es `<bau>/modules/<name>.mod` gibt, und vergleicht byteweise; Stack,
Typ/Sprache und Attribute/Revision kommen aus dem Referenzmodul, so wie die Bauskripte sie
übergeben. Stand 2026-12-11 (Q9-OS `f73e6ab`, Q9-Tools `0a7096b`):

| Bau | byte-gleich | abgelehnt (anderer Packweg) |
|---|---|---|
| ARM64 virt (`kernel_arm64/build.sh`) | 48 von 48 | 9 Systemmodule |
| ARM64 Pi 400 (`Q9A_BOARD=pi400`, mit 6 Treibern) | 58 von 58 | 9 Systemmodule |
| RV64 (`kernel_riscv64/build_modules.py`) | 41 von 41 | 7 Systemmodule |
| ESP32 (`kernel_esp32/build.py`, `modules.py`) | 58 von 58 (14 resident, 44 QXR1) | – |

Lauftest ESP32: Am letzten lauffähigen Stand (Q9-OS `4e9c39e`, Q9-Tools `6eec234`, vor der
4-Byte-Doppelung) sind alle 58 qmod-Module direkt byte-gleich, das daraus gepackte Flash-Abbild
ist bitgleich zum Original, und `kernel_esp32/tests/system_test.py` besteht in Espressifs QEMU
(`esp_develop_9.2.2_20250817`). Auf `main` (`f73e6ab`) bricht schon `pack.py` an der Doppelung
ab („boot modules must be contiguous“, der Kernel ist 4 Bytes zu lang); ohne sie hält der Kernel
in `Q9E_BindKernel` an (`Q9X_g.sched.idle` ist NULL), unabhängig von den Modulen.

`tests/compare_esp32.sh <qmod> <kernel_esp32/build> <arbeitsverz>` vergleicht entsprechend
für ESP32. Die 4 überzähligen Nullbytes der Referenz werden dabei geprüft, entfernt, und die
Referenz wird neu versiegelt. Die Toolchain ist Espressifs `xtensa-esp32-elf-gcc` 14.2
(`esp-14.2.0_20241119`); der gcc 8.4 aus PlatformIO kennt `-mabi=call0` nicht.

RV64 auf macOS: `riscv64-elf-gcc` aus Homebrew hat keine newlib-Header (der Kernel in
`build.sh` baut deshalb nicht), und `riscv64-elf-ld` 2.47 bricht beim Linken von `sysgo` mit
einer BFD-Assertion ab. Die Module baut
`Q9R_CC=riscv64-elf-gcc Q9R_LD=ld.lld Q9R_OBJCOPY=riscv64-elf-objcopy Q9R_NM=riscv64-elf-nm python3 kernel/kernel_riscv64/build_modules.py <bau>`.

## Nächste Schritte

1. Q9-OS-Bauskripte und qmake-Zielabschnitte benutzen qmod; Einsprungquellen mit
   reserviertem Kopf (`.space 88`) statt Kopf-Makros (mit Boisy abstimmen).
2. x86 mit initialisierten Daten: `idata`/`idref` und `EBX` als Zeiger auf die statischen
   Daten mit Daten-Bias, der Aufbau des Referenzsystems; dafür muss der Kernel `idata` beim
   Start kopieren.
