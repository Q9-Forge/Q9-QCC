/*-------------------------------------------------------------------------------------------------
 * File:        stdint.h
 *
 * Description: Exact-width integer types for QCC on every CPU. QCC sizes: char 1, short 2,
 *              int 4, long 4 (68k, x86) or 8 (ARM64), long long 8 bytes. uint64_t exists only
 *              on ARM64 (as unsigned long): QCC has no unsigned long long yet (KNOWN_BUGS 20).
 *              A pointer is 4 bytes on 68k and x86 but 8 bytes on ARM64.
 * Owner:       Q9-Forge
 * Version:     0.22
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
 * 26-12-07| 0.22| C99: intmax_t, uintmax_t, INT64_MAX, INT64_C, INTMAX_C, UINTMAX_C,       | ada
 *         |     | SIZE_MAX, INTPTR_MAX, UINTPTR_MAX, PTRDIFF_MAX                           |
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

/* Greatest-width integer types (C99 7.18.1.5). intmax_t is long long everywhere. uintmax_t
   needs unsigned long long, which QCC does not have yet (KNOWN_BUGS 20): on ARM64 it is the
   64-bit unsigned long, on 68k and x86 only 32 bits until unsigned long long exists. */
typedef int64_t intmax_t;
#ifdef __Q9_ARM64__
typedef uint64_t uintmax_t;
#else
typedef uint32_t uintmax_t;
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
#define INT64_MAX   9223372036854775807LL
#define INTMAX_MAX  9223372036854775807LL

/* Limits of the pointer-sized types (C99 7.18.2.4, 7.18.3). The minimum values are left out
   for the same reason as INT32_MIN. */
#ifdef __Q9_ARM64__
#define INTPTR_MAX  9223372036854775807L
#define UINTPTR_MAX 18446744073709551615UL
#define PTRDIFF_MAX 9223372036854775807L
#define SIZE_MAX    18446744073709551615UL
#define UINTMAX_MAX 18446744073709551615UL
#else
#define INTPTR_MAX  2147483647
#define UINTPTR_MAX 4294967295U
#define PTRDIFF_MAX 2147483647
#define SIZE_MAX    4294967295U
#define UINTMAX_MAX 4294967295U
#endif

/* Integer constants of at least the given width. */
#define INT8_C(value)   value
#define UINT8_C(value)  value
#define INT16_C(value)  value
#define UINT16_C(value) value
#define INT32_C(value)  value
#define UINT32_C(value) value ## U
#define INT64_C(value)  value ## LL
#define INTMAX_C(value) value ## LL
#ifdef __Q9_ARM64__
#define UINT64_C(value)  value ## UL
#define UINTMAX_C(value) value ## UL
#else
#define UINTMAX_C(value) value ## U
#endif

#endif /* Q9_STDINT_H */
