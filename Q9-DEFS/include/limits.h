/*-------------------------------------------------------------------------------------------------
 * File:        limits.h
 *
 * Description: Define integer limits for the Q9 32-bit data model.
 * Owner:       Q9-Forge
 * Version:     0.13
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document file purpose and edition history                                 | codex
 * 26-12-05| 0.11| LP64 types for ARM64 (__Q9_ARM64__): size_t, ptrdiff_t, intptr_t,        | cla
 *         |     | uintptr_t, uint64_t, LONG limits                                         |
 * 26-12-07| 0.12| C99 LLONG_MIN and LLONG_MAX (ULLONG_MAX follows unsigned long long,      | ada
 *         |     | KNOWN_BUGS 20)                                                           |
 * 26-12-08| 0.13| ULLONG_MAX                                                               | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_LIMITS_H
#define Q9_LIMITS_H

#define CHAR_BIT 8
#define SCHAR_MIN (-127 - 1)
#define SCHAR_MAX 127
#define UCHAR_MAX 255
#define SHRT_MIN (-32767 - 1)
#define SHRT_MAX 32767
#define USHRT_MAX 65535U
#define INT_MIN (-2147483647 - 1)
#define INT_MAX 2147483647
#define UINT_MAX 4294967295U
#ifdef __Q9_ARM64__
/* LP64: long has 64 bits. */
#define LONG_MIN (-9223372036854775807L - 1L)
#define LONG_MAX 9223372036854775807L
#define ULONG_MAX 18446744073709551615UL
#else
#define LONG_MIN (-2147483647L - 1L)
#define LONG_MAX 2147483647L
#define ULONG_MAX 4294967295UL
#endif
/* long long and unsigned long long have 64 bits on every CPU (C99 5.2.4.2.1). */
#define LLONG_MIN (-9223372036854775807LL - 1LL)
#define LLONG_MAX 9223372036854775807LL
#define ULLONG_MAX 18446744073709551615ULL

#endif
