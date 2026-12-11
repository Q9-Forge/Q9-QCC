/*-------------------------------------------------------------------------------------------------
 * File:        esp32_module.S
 *
 * Description: Minimal Q9/ESP32 module for tests/esp32_test.sh: the header of
 *              kernel_esp32/modules.py, an entry whose offset is a label difference (PDIFF32),
 *              and in .rodata a pointer to code and one to a constant (QXR1 entries).
 *              DATA adds a .data section, which must be refused.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
    .section .head, "ax"
    .global mod_start
mod_start:
    .short  0x5854, 2
    .long   0, 0, 88
    .short  0x555, 0x0101, 0x8000, 1
    .long   0, 0, 0, entry - mod_start, 0, 256, 4096, 0, 0, 0, 0, 0, 0
    .short  0
    .long   0, 0
    .short  0
    .asciz  "xttest"
    .balign 4
    .literal_position
    .global entry
entry:
    movi    a2, 0
    ret

    .section .rodata, "a"
    .balign 4
code_pointer:
    .long   entry
constant_pointer:
    .long   constant
constant:
    .long   5

#ifdef DATA
    .data
    .long   1
#endif
