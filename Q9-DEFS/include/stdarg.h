/*-------------------------------------------------------------------------------------------------
 * File:        stdarg.h
 *
 * Description: Variable arguments (C89 4.8, C99 7.15). va_list, va_start, va_arg and va_end are
 *              built into QCC, so this header only adds the C99 va_copy and lets portable
 *              source include <stdarg.h>.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version: va_copy                                                 | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_STDARG_H
#define Q9_STDARG_H

/* va_copy(dst, src) (C99 7.15.1.2) is a statement here: write "va_copy(dst, src);" as in
   standard C, not as part of an expression.
   68k and x86: a va_list is the position of the next argument in the frame of the function,
   so the copy is an assignment.
   ARM64: a va_list is the address of an AAPCS64 va_list block that va_arg advances in place.
   q9_va_copy copies the block into one of the library's copy blocks and returns its address;
   at most Q9_VA_COPIES copies can be in use at the same time (va_end does not release them,
   the blocks are reused in turn). */
#ifdef __Q9_ARM64__
#define Q9_VA_COPIES 16
extern va_list q9_va_copy(va_list src);
#define va_copy(dst, src) dst = q9_va_copy(src)
#else
#define va_copy(dst, src) dst = src
#endif
#define __va_copy(dst, src) va_copy(dst, src)

#endif /* Q9_STDARG_H */
