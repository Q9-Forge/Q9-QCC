/*-------------------------------------------------------------------------------------------------
 * File:        stdint.h
 *
 * Description: Exact-width integer types for QCC on every CPU. QCC sizes: char 1, short 2,
 *              int and long 4, long long 8 bytes. uint64_t and the pointer-sized types are not
 *              defined yet: QCC has no unsigned long long (KNOWN_BUGS 20), and a pointer is
 *              4 bytes on 68k and x86 but 8 bytes on ARM64.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version: 8, 16, 32-bit types and int64_t                         | ada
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

#endif /* Q9_STDINT_H */
