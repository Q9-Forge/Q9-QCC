/*-------------------------------------------------------------------------------------------------
 * File:        stdint.h
 *
 * Description: Exact-width integer types for QCC on every CPU. QCC sizes: char 1, short 2,
 *              int and long 4, long long 8 bytes. uint64_t and the pointer-sized types are not
 *              defined yet: QCC has no unsigned long long (KNOWN_BUGS 20), and a pointer is
 *              4 bytes on 68k and x86 but 8 bytes on ARM64.
 * Owner:       Q9-Forge
 * Version:     0.21
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version: 8, 16, 32-bit types and int64_t                         | ada
 * 26-12-05| 0.11| LP64 types for ARM64 (__Q9_ARM64__): size_t, ptrdiff_t, intptr_t,        | cla
 *         |     | uintptr_t, uint64_t, LONG limits                                         |
 * 26-12-06| 0.21| Limits INT*_MAX, UINT*_MAX, INT8_MIN, INT16_MIN and the macros INT*_C,   | cla
 *         |     | UINT*_C for 8, 16 and 32 bits                                            |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_STDINT_H
#define Q9_STDINT_H

typedef signed char int8_t;
typedef unsigned char uint8_t;
typedef short int16_t;
typedef unsigned short uint16_t;
typedef int int32_t;
typedef unsigned int uint32_t;
typedef long long int64_t;
/* Integers that hold a pointer: 32 bits on 68k and x86, 64 bits on ARM64 (LP64). */
#ifdef __Q9_ARM64__
typedef long intptr_t;
typedef unsigned long uintptr_t;
/* QCC has no unsigned long long yet (KNOWN_BUGS 20); on ARM64 unsigned long has 64 bits. */
typedef unsigned long uint64_t;
#else
typedef int intptr_t;
typedef unsigned int uintptr_t;
#endif

/* Limits of the exact-width types. Every value is a single literal: QCC does not accept a
   parenthesized expression in the initializer of a global (KNOWN_BUGS 12/17), so INT32_MIN,
   whose portable spelling (-2147483647 - 1) needs one, is not defined yet. */
#define INT8_MIN    -128
#define INT8_MAX    127
#define UINT8_MAX   255
#define INT16_MIN   -32768
#define INT16_MAX   32767
#define UINT16_MAX  65535
#define INT32_MAX   2147483647
#define UINT32_MAX  4294967295U

/* Integer constants of at least the given width. */
#define INT8_C(value)   value
#define UINT8_C(value)  value
#define INT16_C(value)  value
#define UINT16_C(value) value
#define INT32_C(value)  value
#define UINT32_C(value) value ## U

#endif /* Q9_STDINT_H */
