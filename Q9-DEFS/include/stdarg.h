/*-------------------------------------------------------------------------------------------------
 * File:        stdarg.h
 *
 * Description: Variable arguments (C89 4.8, C99 7.15). va_list, va_start, va_arg and va_end are
 *              built into QCC, so this header only adds the C99 va_copy and lets portable
 *              source include <stdarg.h>.
 * Owner:       Q9-Forge
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version: va_copy                                                 | ada
 * 26-12-08| 0.11| ARM64: va_end releases the copy block of va_copy (q9_va_end)            | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_STDARG_H
#define Q9_STDARG_H

/* va_copy(dst, src) (C99 7.15.1.2) is a statement here: write "va_copy(dst, src);" as in
   standard C, not as part of an expression.
   68k and x86: a va_list is the position of the next argument in the frame of the function,
   so the copy is an assignment.
   ARM64: a va_list is the address of an AAPCS64 va_list block that va_arg advances in place.
   q9_va_copy copies the block into a free copy block of the library and returns its address;
   va_end (q9_va_end) releases the block again, as C99 requires a va_end for every va_copy.
   At most Q9_VA_COPIES copies can be live at the same time; one more stops the program
   instead of overwriting a list in use. va_end of a list from va_start does nothing. */
#ifdef __Q9_ARM64__
#define Q9_VA_COPIES 16
extern va_list q9_va_copy(va_list src);
extern void q9_va_end(va_list ap);
#define va_copy(dst, src) dst = q9_va_copy(src)
#define va_end(ap) q9_va_end(ap)
#else
#define va_copy(dst, src) dst = src
#endif
#define __va_copy(dst, src) va_copy(dst, src)

#endif /* Q9_STDARG_H */
