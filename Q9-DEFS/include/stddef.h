/*-------------------------------------------------------------------------------------------------
 * File:        stddef.h
 *
 * Description: Define basic types and constants used by the toolchain.
 * Owner:       Q9-Forge
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document the interface and update comments                                | codex
 * 26-12-05| 0.11| LP64 types for ARM64 (__Q9_ARM64__): size_t, ptrdiff_t, intptr_t,        | cla
 *         |     | uintptr_t, uint64_t, LONG limits                                         |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_STDDEF_H
#define Q9_STDDEF_H

/* Sizes and pointer differences have the width of a pointer: 32 bits on 68k and x86, 64 bits
   on ARM64 (LP64). long is used here because the C library interface of LP64 prescribes it
   (the exception of CODING_RULES 4); clang uses the same types. */
#ifdef __Q9_ARM64__
typedef unsigned long size_t;
typedef long ptrdiff_t;
#else
typedef unsigned int size_t;
typedef int ptrdiff_t;
#endif

/* The compiler subset represents a null pointer with zero. */
#define NULL 0

#endif
