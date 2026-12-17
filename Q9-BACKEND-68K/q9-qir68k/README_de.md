# q9-qir68k – 68k-Backend

*English version: [README.md](README.md)*

`qir68k` übersetzt Q9-Stack-IR (`.ir`) in Motorola-68000-Assemblertext
(`.s68k`).

Optimierung, Assemblieren und Linken sind eigene Werkzeuge:

```text
.ir -> qir68k -> .s68k -> qo68k -> qr68k -> .r -> ql68k -> Modul
```

Die Quellen liegen unter `src/`; `qcc_backend_peephole.c` wird von
`qcc_backend_c.cpp` eingebunden.

Bau auf dem Host:

```sh
make -C Q9-BACKEND-68K/q9-qir68k
```

## Aufrufkonvention

Jede Funktion wird mit der Registerkonvention des Referenzsystems betreten,
derselben, die auch die C-Bibliothek `qclib` benutzt (`docs/ABI_68K_de.md`).
Sie ist der einzige Modus; die frühere Option `-regabi` und die alte
Stack-Konvention sind in Schritt 8 von `docs/PLAN_REGISTER_ABI_de.md`
entfallen.

- Die Argumente 1 und 2 kommen in `d0` und `d1`, jedes weitere auf dem Stack,
  aufsteigend ab `4(a7)` beim Eintritt. Der Aufrufer entfernt seine
  Stack-Argumente.
- Variadische Funktionen erhalten nur ihre benannten Parameter in `d0`/`d1`;
  jedes `...`-Argument liegt auf dem Stack, auch wenn `d1` noch frei ist.
- Das Ergebnis kommt in `d0` zurück (`d0:d1` bei einem `double` der
  Bibliothek).
- Die aufgerufene Funktion erhält jedes Register außer `d0`: Der Eintritt
  sichert `d1-d7/a0-a4` und, wenn der Rumpf die FPU benutzt, `fp0/fp1`.
- Eine Funktion trägt ihren C-Namen ohne Präfix, deshalb rufen sich
  QCC-Objekte und Objekte des Referenz-Compilers direkt gegenseitig auf;
  `main` betritt die C-Laufzeit wie jede andere Funktion. Eine Funktion darf
  nicht wie ein 68k-Register heißen (`d0`, `a7`, `sp`, ...); das Backend weist
  sie ab.
- Interrupt-, Trap- und Naked-Funktionen behalten ihren eigenen Einsprung.

Interne Symbole des Backends behalten ihr Präfix: Laufzeithelfer
(`tc_mul_i32`, `tc_div_i32`, ...), Globale (`tc_g_<name>`) und der Einsprung
einer Treiberfunktion (`tc_drv_<name>`).

## Ziel-CPU

`-cpu=<cpu>` wählt die Ziel-CPU: `68000` (Standard), `68010`, `68020`,
`68030`, `68040`, `68060` oder `cpu32`. Ab dem 68020 (und bei CPU32) benutzt
jeder Bezug auf einen Namen außerhalb der Datei die 32-Bit-Formen, damit ein
Programm oder Modul beliebiger Größe ohne Sprungtabelle linkt:

- Aufrufe von Funktionen anderer Dateien, von Laufzeithelfern eines anderen
  Teils (`-part` ohne `-runtime`), von externen Namen (`CALLEXT`) und von
  `main` eines anderen Teils werden zu `bsr.l`;
- Adressen solcher Funktionen und von Globalen anderer Dateien werden zu
  `(name,pc)` statt `name(pc)`.

Aufrufe und Adressen innerhalb der Datei behalten die kurzen Formen; `qr68k`
ab `-m2` macht einen zu weiten lokalen Sprung von selbst lang. Die Ausgabe wird
mit `qr68k -m<n>` assembliert (`-m3` für den 68030). Unterhalb des 68020
bleibt die Ausgabe unverändert. Das braucht der 68k-Kernel: rund 200 KB Code
als Systemmodul, ohne Datenbereich für die Sprungtabelle von `ql68k -a`.

## Tests

- `tests/test_regabi.sh`: C-Programme auf einem emulierten 68040 (Musashi),
  auch mit `-largedata` und `-peephole`; läuft in `Q9-PARSEC/runtests.sh` mit.
- `tests/test_regabi_interop.sh`: QCC- und Referenzobjekte zusammen gelinkt,
  Aufrufe in beide Richtungen auf dem 68030 des Q9-Flux-Emulators.
- `tests/test_cpu.sh`: `-cpu`: Ein Systemmodul aus drei Teilen mit 48 KB
  zwischen den Aufrufen und ihren Zielen linkt mit `-cpu=68030`
  (`qr68k -m3`) und scheitert mit `-cpu=68000`; die Standardausgabe bleibt
  unverändert.
- `tests/test_callwindow.sh`: Stack-Argumente externer und signierter Aufrufe
  liegen auf dem Maschinenstack, nie im statischen Puffer `tc_extcall_tmp`
  (Reentranz).
- `tests/test_streaming.sh`: Ausgabe des streamenden Funktionslesers gegen
  einen Vergleichs-`qir68k`.

---

Diese Datei gehört zum Q9-Forge-Repository. Siehe https://github.com/Q9-Forge.
