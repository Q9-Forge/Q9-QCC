# Gemischter ABI-Test QCC/clang (Q9 ARM64)

*English version: [README.md](README.md)*

Abnahmetest für LP64 und AAPCS64 in QCC: Code aus QCC und Code aus clang müssen sich
gegenseitig aufrufen und Datenstrukturen in einem Q9-ARM64-Modul gemeinsam nutzen können.

## Ablauf

- `abi_cases.c` und `abi_idref.c` werden zweimal übersetzt: von QCC mit `-DABI_SIDE_QCC`
  (Funktionen `q_*`) und von clang (Funktionen `c_*`).
- Der clang-Treiber `abi_driver.c` führt jeden Fall auf beiden Seiten mit denselben Argumenten
  aus und vergleicht die rohen 64-Bit-Ergebnisse; Gleitkomma-Ergebnisse werden Bit für Bit
  verglichen.
- Die `call_*`-Funktionen prüfen Aufrufe aus QCC-Code in clang-Code; die übrigen Fälle prüfen
  Aufrufe aus clang-Code in QCC-Code, Rückrufe in beide Richtungen, Struktur-Layout,
  variadische Funktionen, initialisierte private Daten und eine globale Variable, die beide
  Compiler gemeinsam nutzen.
- QCC-Code kommt über `qcc -S` ins Modul; clang assembliert ihn. Gebunden und verpackt wird das
  Modul wie die clang-Befehle des Kernel-Builds (`ld.lld`, `shared_program.ld`,
  `shared_module.build_shared` aus `Q9-OS/kernel/kernel_arm64`).
- `run_abi_mixed.py` baut den Kernel, startet ihn unter QEMU mit DriveWire-RFM und führt jeden
  Fall als eigenen Befehl aus, damit ein Absturz in einem Fall die anderen nicht verdeckt.
- Kann QCC `abi_idref.c` nicht übersetzen, springt `abi_idref_stub.c` ein, und der Fall
  `idref_data` wird als nicht gebaut gemeldet.

## Aufruf

```sh
python3 Q9-BACKEND-ARM64/tests/abi_mixed/run_abi_mixed.py            # alle Fälle
python3 Q9-BACKEND-ARM64/tests/abi_mixed/run_abi_mixed.py add_long   # ausgewählte Fälle
```

Braucht die gebauten QCC-Werkzeuge (`qcc`, `qcpp`, `qcir`, `qirarm64`, `qoarm64`), LLVM
(`clang`, `ld.lld`, `llvm-nm`, `llvm-objcopy`, `llvm-readelf`), `qemu-system-aarch64` und den
DriveWire-Server neben dem Q9-QCC-Checkout. `Q9_FORGE_ROOT` nennt den Workspace, wenn der
Checkout woanders liegt (zum Beispiel ein Worktree), `Q9_TOOLS_ROOT` den Q9-Tools-Checkout.
`--keep` behält das Arbeitsverzeichnis.

## Stand

05.12.2026, vor der Umstellung auf LP64/AAPCS64: 5 von 38 Fällen bestanden. Die Fehler
entsprachen den bekannten Unterschieden (`docs/KNOWN_BUGS.md` 22, 24, 27, 32, 33) und drei
neuen (34, 35, 36).

05.12.2026, Zweig `feature/arm64-lp64` (Datenmodell LP64, `char`/`short` mit und ohne
Vorzeichen, 4-Byte-`float` in s-Registern): alle 38 Fälle bestehen. Seitdem sind es mit
`rev_rgba`/`call_rev_rgba` (eine 4-Byte-Struktur aus chars als Wert) 40; `call_rev_rgba` stürzte
mit einem Alignment-Fehler ab, bis die Kopierpuffer für Strukturen auf 8 Byte aufgerundet wurden.

`Q9_QEMU_EXTRA` gibt zusätzliche QEMU-Optionen weiter, etwa `-d int,guest_errors -D qemu.log`,
um die Ausnahme eines abstürzenden Falls zu protokollieren (Fehleradresse, Ausnahmeklasse).
