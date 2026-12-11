//-------------------------------------------------------------------------------------------------
// File:         x86_module.S
//
// Description:  Smallest Q9/x86 program module for the qmod tests: module header, an entry that
//               reaches a constant through the GOT base (GOTPC/GOTOFF) and a call (PC32).
//               -DBAD_ABSOLUTE adds an absolute address, -DBAD_DATA a private data section.
// Owner:        afoe / cla
// Version:      0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-11| 0.10| Initial version                                                          | cla
//---------+-----+--------------------------------------------------------------------------+------

#define MOD_TYPE_LANG   0x0101      /* program, machine code */
#define MOD_ATTR_REV    0x8000      /* re-entrant */
#define MOD_ACCESS      0x0555
#define MOD_DATA        256
#define MOD_STACK       4096

    .section .text, "ax"
    .globl mod_start
mod_start:
#ifdef NOHEADER
    .space 88                           /* header written by qmod from options */
#else
    .word 0x4AFC                        /* 0x00 sync */
    .word 0x0002                        /* 0x02 system revision */
    .long 0                             /* 0x04 size (set by qmod) */
    .long 0                             /* 0x08 owner */
    .long mod_name - mod_start          /* 0x0C name */
    .word MOD_ACCESS                    /* 0x10 access */
    .word MOD_TYPE_LANG                 /* 0x12 type/language */
    .word MOD_ATTR_REV                  /* 0x14 attributes/revision */
    .word 1                             /* 0x16 edition */
    .long 0, 0, 0                       /* 0x18 needs, share, symbol */
    .long mod_entry - mod_start         /* 0x24 exec */
    .long 0                             /* 0x28 excpt */
    .long MOD_DATA                      /* 0x2C data */
    .long MOD_STACK                     /* 0x30 stack */
    .long 0, 0, 0, 0                    /* 0x34 idata, idref, init, term */
    .long 0, 0                          /* 0x44 data bias, code bias */
    .word 0                             /* 0x4C ident */
    .long 0, 0                          /* 0x4E spare */
    .word 0                             /* 0x56 parity (set by qmod) */
#endif
#ifndef NONAME
    .globl q9a_module_name
q9a_module_name:
mod_name:
    .asciz "qmodtest"
    .balign 4
#endif

mod_entry:
    call 1f
1:  popl %ecx
    addl $_GLOBAL_OFFSET_TABLE_+(.-1b), %ecx
    movl answer@GOTOFF(%ecx), %eax
    call helper
    ret
helper:
    ret
answer:
    .long 42
#ifdef BAD_ABSOLUTE
    .long mod_entry
#endif

#ifdef BAD_DATA
    .data
counter:
    .long 1
#endif
