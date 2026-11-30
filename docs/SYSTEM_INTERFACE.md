# Q9 system interfaces, driver extension and calling conventions

Implementation and design notes, updated 2026-11-30.
Native 68k output currently handles driver and file-manager modules.
The bare-metal and placement examples below describe planned work.

---

## 1. Overview and motivation

This document describes the extension of the compiler (Q9-QCC for C and
Quant9) by:

1. **Native module generation:** directives for producing any Q9 module type
   (`#DEFMODUL`).
2. **Dedicated calling conventions:** language keywords for drivers,
   interrupts and system calls (`modul driver`, `modul interrupt`,
   `modul trap`, `modul syscall`).
3. **Universal system call archetypes:** reduction of more than 100 system
   calls to 3 generic register patterns via prefix sharing -- entirely without
   hand-written assembler wrappers (`q9call.a`).
4. **Hardware-near inline assembler:** `#ASM ... #ENDASM` for direct register
   and hardware manipulation.
5. **Complete platform independence:** all concepts are transported through
   neutral stack IR opcodes. The frontend stays free of 68k specifics.
6. **Self-contained module generation:** the root `psect` moves directly into
   the compiler/the IR; drivers and modules no longer need a rigid external
   `cstart.r`.

---

## 2. Module definition (`#DEFMODUL`)

The target module is configured with the `#DEFMODUL` directive at the start
of the source file. The format follows the `#define` pattern with
subcommands:

```c
#DEFMODUL NAME cfide           // optional: internal module name (default: file name)
#DEFMODUL EDITION 55          // optional: module edition (default: 1)
#DEFMODUL STACK 65536         // optional: stack size in bytes (default: PROG=4096, DRIVER=0)
#DEFMODUL ATTR 0x8000         // optional: module attributes (default: 0x8000 = reentrant)
#DEFMODUL TYPE DRIVER rbf     // module type and subsystem
```

### 2.1 Defaults and conventions

- **Module name (`NAME`):** if `#DEFMODUL NAME` is missing, the base name of
  the source file (e.g. `cfide` for `cfide.c`) or the `-O=` parameter of the
  linker is used automatically.
- **Entry names for `DRIVER`:** if `#DEFMODUL TYPE DRIVER <subsystem>` is
  given without explicit entry directives, the compiler inserts seven
  standard entries automatically:
  1. `drv_init`
  2. `drv_read`
  3. `drv_write`
  4. `drv_getstat`
  5. `drv_setstat`
  6. `drv_term`
  7. `drv_trap`

  To supply different names, list entries separately in dispatch-table order.
  A symbol of `0` reserves a null slot.
  ```c
  #DEFMODUL TYPE DRIVER rbf
  #DEFMODUL ENTRY init my_init
  #DEFMODUL ENTRY read my_read
  #DEFMODUL ENTRY write my_write
  #DEFMODUL ENTRY getstat my_getstat
  #DEFMODUL ENTRY setstat my_setstat
  #DEFMODUL ENTRY term my_term
  #DEFMODUL ENTRY trap 0
  ```

  The frontend reports `ORG` and `ALIGN` as unimplemented. The current
  compiler emits no corresponding IR instructions.

### 2.2 Module types (`TYPE`)

The frontend recognizes the types below. The native backend builds
`DRIVER` and `MANAGER` modules from the header and dispatch metadata.
`SYSTEM`, `NOOS` and `TRAPHANDLER` describe intended output formats.

* **Normal program (default):**
  ```c
  #DEFMODUL TYPE PROG main
  ```
  An explicit `TYPE PROG` takes an entry name. The current 68k backend
  accepts the resulting `ENTRY` record and still uses its normal `main` path.

* **Device driver (RBF, SCF, pipe etc. — module type $0E):**
  ```c
  #DEFMODUL TYPE DRIVER rbf
  ```
  The compiler generates the seven-entry dispatch table by default.

* **System manager / file manager (module type $0D):**
  ```c
  #DEFMODUL TYPE MANAGER fscs
  #DEFMODUL ENTRY open mgr_open
  #DEFMODUL ENTRY read mgr_read
  ```

* **System module / kernel (module type $0C):**
  ```c
  #DEFMODUL TYPE SYSTEM
  #DEFMODUL ATTR 0xA000        // supervisor state ($20) + reentrant ($80)
  ```

* **Bare metal / BIOS / boot ROM (no OS header, flat binary):**
  ```c
  #DEFMODUL TYPE NOOS reset_entry
  ```
  `BAREMETAL` is an alias accepted by the frontend. Flat-binary generation
  and explicit entry placement are planned.

* **Trap handler / library (module type $0B):**
  ```c
  #DEFMODUL TYPE TRAPHANDLER math
  #DEFMODUL ENTRY first trap_func1
  #DEFMODUL ENTRY second trap_func2
  ```

---

## 3. Memory layout for drivers and kernel code

1. **No private `a6` data segment:**
   - Drivers and kernel modules run in reentrant or supervisor mode
     (`$8000` / `$A000`).
   - In drivers `a6` points to the system globals of the kernel, **not** to a
     private program data segment.
   - **Rule:** writable global C variables (`static int count;`) are
     forbidden in drivers and kernel modules. The frontend reports a compiler
     error for declarations of writable global variables.
2. **Device static storage (`a1`):**
   - Driver data must live in the static storage passed by the system (first
     parameter of the driver functions). It is accessed type-safely through
     struct pointers.
3. **Constants (`const`):**
   - Read-only data (`const`, strings, lookup tables) lives legally in the
     `psect` and is addressed PC-relative.
4. **Local variables:**
   - Live on the CPU stack as usual (`link a5` / `unlk a5`).

---

## 4. Language extension: calling conventions and ABI modifiers

Functions can be declared with ABI keywords at the level of
`static`/`extern`:

### 4.1 `driver` (device drivers)

Driver routines are entered by the system through fixed CPU registers:

- **Input:**
  - `a1` = pointer to the device static storage (driver instance data)
  - `a2` = pointer to the path descriptor
  - `a4` = current process descriptor
  - `a6` = system globals
- **Return:**
  - `return 0;` → success: carry bit cleared, `rts`.
  - `return err;` → error: carry bit set, error code in `d1.w`, `rts`.

```c
#DEFMODUL TYPE DRIVER rbf

driver int32_t drv_read(void *dev_storage, void *path_desc) {
    if (!dev_storage) return 216; // E$PNNP (path not found / error)
    return 0;                     // success
}
```

### 4.2 `interrupt` (hardware interrupt service routines)

- **Prolog:** saves all volatile registers (`movem.l d0-d7/a0-a6,-(sp)`).
- **Epilog:** restores the registers and always ends with **`rte`** (return
  from exception) instead of `rts`.

```c
interrupt void my_timer_isr(void) {
    // handle the hardware tick
}
```

### 4.3 `naked` (bare metal / reset vector / zero overhead)

- **Prolog:** none (`link` and register saving are omitted completely; no
  stack access).
- **Epilog:** none (the developer controls the return or an endless loop via
  `#ASM`).
- **Use:** cold start/reset routines before RAM initialization or
  ultra-fast hardware entry points.

```c
naked void reset_entry(void) {
    #ASM
        move.w  #0x2700, sr
        lea     0x0007FF00, sp
        jmp     main
    #ENDASM
}
```

### 4.4 `trap` (exception and software trap handlers)

- Handles the CPU trap frame and ends with `rte`.

---

## 5. The 3 universal system call archetypes (prefix sharing)

So far every system call needed a hand-written assembler wrapper in
`q9call.a`. With the principle of **prefix sharing** (subsets of fixed
register assignments) more than 100 system calls can be mapped onto **only 3
universal basic conventions**:

### 1. `CALL_D` (plain values/handles: `d0` -> `d1` -> `d2`)

Values in data registers one after the other:

- 1 parameter (`d0`): `F$Sleep(ticks)`, `F$Exit(status)`, `F$Mem(size)`
- 2 parameters (`d0, d1`): `F$Send(pid, sig)`, `I$Close(path)`
- 3 parameters (`d0, d1, d2`): extended process/signal calls

### 2. `CALL_DA` (the workhorse: `d0` [int], `a0` [ptr], `d1` [int])

Standard for practically all I/O and file operations:

- 2 parameters (`d0, a0`): `I$Open(mode, name)`, `I$Create(mode, name)`,
  `F$Link(tylan, name)`, `I$ChgDir(mode, path)`
- 3 parameters (`d0, a0, d1`): `I$Read(path, buf, count)`,
  `I$Write(path, buf, count)`, `I$ReadLn(...)`, `I$WritLn(...)`

### 3. `CALL_FORK` (large kernel calls: `a0, a1, d0, d1, d2`)

For the few complex process calls:

- `F$Fork(name, params, tylan, mem, param_size)`
- `F$Chain(...)`

### Direct declaration in C (inline system call intrinsics)

```c
modul syscall(0x8a, CALL_DA) int32_t os_write(int32_t path, const void *buf, uint32_t count);
modul syscall(0x84, CALL_DA) int32_t os_open(int32_t mode, const char *name);
modul syscall(0x06, CALL_D)  void    os_exit(int32_t status);
```

These declarations illustrate the planned API. The frontend grammar
recognizes the modifier, but this version does not lower it to native
system-call instructions. The runtime's assembly wrappers remain in use.

---

## 6. Inline assembler (`#ASM`) and address placement (`#ORG`, `#SECTION`)

This section describes proposed source syntax and placement behavior.

### 6.1 Inline assembler (`#ASM ... #ENDASM`)

`#ASM` is valid both **globally** (at file level) and **locally** (inside
functions):

- **Global:** for fixed CPU vector tables, constants (`equ`) and hardware
  tables directly at offset 0.
- **Local:** for hardware-near 68k instructions (`moves`, `andi.w`, register
  manipulation) with access to C variables (`%val`).

```c
#ASM
    * MC68000 vector table directly at the start of the file:
    dc.l  0x00080000       * initial SSP
    dc.l  reset_entry      * reset PC
#ENDASM

int32_t read_hardware_port(void) {
    int32_t val = 0;

    #ASM
        move.w  0x4000, d0
        ext.l   d0
        move.l  d0, %val
    #ENDASM

    return val;
}
```

### 6.2 Address placement and multiple regions (`#ORG`, `#SECTION`)

For bare-metal/BIOS development, fixed target addresses can be defined
inside a C file:

1. **`#ORG <address>` (padding):** pads the binary image up to the target
   address (e.g. with `0xFF` for flash ROMs). Ideal for fixed jump tables or
   ROM end signatures.
   ```c
   #ORG 0xFFF81000
   void bios_jump_table(void) { ... }
   ```
2. **`#SECTION <name> [address]` (separate memory regions):** creates a
   `psect` of its own for another memory region (e.g. fast RAM `0x00001000`
   for routines that are copied from ROM to RAM).
   ```c
   #SECTION fast_ram 0x00001000
   void time_critical_code(void) { ... }
   ```

---

## 7. The neutral intermediate layer (stack IR `.qir`)

The frontend stays 100 % platform-independent. It emits only neutral IR
opcodes:

```text
; --- module header & dispatch table ---
MODHEADER name=cfide type=DRIVER subtype=rbf attr=0x8000 edition=1 stack=0
DISPATCHTAB drv_init drv_read drv_write drv_getstat drv_setstat drv_term drv_trap

; --- function definition with calling convention attribute ---
FUNC drv_read 2 0 8
    LOADL 0             ; dev_storage (loaded from a1)
    LOADL 1             ; path_desc (loaded from a2)
    PUSH 0
    RET                 ; backend emits carry clear + RTS
ENDFUNC

FUNC my_timer_isr 0 0 2
    ; body
    RET                 ; backend emits RTE
ENDFUNC
```

---

## 8. Code generation in the 68k backend (`q9-qir68k`) and linker (`ql68k`)

The backend translates the IR into Q9-conformant 68k assembly:

1. **`MODHEADER`:** for drivers and file managers, the native backend emits
   a `psect` whose entry points to `tc_dispatch`. A nonzero `stack` value
   reserves static storage for these module types.
2. **`DISPATCHTAB`:** emits ordered word entries at `tc_dispatch`.
   Driver entries use the generated driver-entry labels. `0` emits a null slot.
3. **Driver convention (`FUNC` attribute `8`):**
   - Prolog: `move.l a1,-4(a6)` and `move.l a2,-8(a6)`.
   - Epilog: test of `d0`, `andi #$FE,ccr` for 0, otherwise `move.w d0,d1` +
     `ori #$01,ccr`, then `unlk` and `rts`.
4. **Interrupt convention (`FUNC` attribute `2`):**
   - Prolog: `movem.l d0-d7/a0-a6,-(sp)`.
   - Epilog: `movem.l (sp)+,d0-d7/a0-a6` + `rte`.
5. **Linker `ql68k`:**
   - Computes the name offset, the header parity and the 24-bit module CRC
     (`$800063`) automatically.
   - For drivers (`isDrvr`): no `cstart.r` needed; the entry point lies
     directly on `dispatch_entry`.

---

This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
