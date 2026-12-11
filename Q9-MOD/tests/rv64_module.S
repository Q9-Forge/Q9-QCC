/*-------------------------------------------------------------------------------------------------
 * File:        rv64_module.S
 *
 * Description: Minimal RV64 shared program for tests/rv64_test.sh. Variants:
 *              SHARED  one AUIPC used by a load and a store (rewritten once)
 *              FAR     a second data reference 4096 bytes away (two windows, or -2048 with an
 *                      explicit bias of 6144)
 *              RODATA  a constant section of its own (must be refused)
 *              POINTER an initialised pointer to code and one to data (idref lists)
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
    .section .text.start, "ax"
    .globl q9a_program_entry
q9a_program_entry:
1:  auipc   a1, %pcrel_hi(value)
    lw      a0, %pcrel_lo(1b)(a1)
#ifdef SHARED
    sw      a0, %pcrel_lo(1b)(a1)
#endif
#ifdef FAR
2:  auipc   a2, %pcrel_hi(far)
    lw      a3, %pcrel_lo(2b)(a2)
#endif
#ifdef RODATA
3:  auipc   a4, %pcrel_hi(constant)
    lw      a5, %pcrel_lo(3b)(a4)
#endif
    ret
    .globl q9a_module_name
q9a_module_name:
    .asciz  "rvtest"

#ifdef RODATA
    .section .constants, "a"
constant:
    .word   7
#endif

    .data
    .balign 8
value:
    .word   1, 0
#ifdef POINTER
    .dword  q9a_program_entry
    .dword  value
#endif
#ifdef FAR
    .space  4096 - 8
far:
    .word   2
    .space  2044
#endif
