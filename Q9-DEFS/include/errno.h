/*-------------------------------------------------------------------------------------------------
 * File:        errno.h
 *
 * Description: Declare the error status used by the toolchain and the C error numbers EDOM and
 *              ERANGE. On 68k errno reads the per-process variable through the library.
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
 * 26-12-07| 0.11| EDOM and ERANGE (C89 4.1.3); the values the library already sets. 68k:   | ada
 *         |     | errno through _q9_errnop, so that a program including this header links |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_ERRNO_H
#define Q9_ERRNO_H

#if defined(__Q9_ARM64__) || defined(__Q9_X86__)
extern int errno;
#else
/* 68k: errno is a per-process variable of the startup code, which QCC code cannot address
   directly; the library returns its address. The macro has no parentheses because QCC does not
   accept a parenthesized assignment target, so "errno = 0;" works but "errno++" does not: write
   "errno += 1;" instead. */
extern int *_q9_errnop(void);
#define errno *_q9_errnop()
#endif

/* C error numbers (C89 4.1.3). The library sets these values (math functions, strtod,
   strtoll); strerror and perror know their texts. */
#define EDOM   33
#define ERANGE 34

#endif
