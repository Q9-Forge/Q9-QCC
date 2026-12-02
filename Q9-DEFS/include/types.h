/*-------------------------------------------------------------------------------------------------
 * File:        types.h
 *
 * Description: Fixed-size integer types and basic system typedefs of the target runtime. The type
 *              names follow the documented interface; the underlying C types follow from the
 *              documented widths (16 / 32 bit).
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-30| 0.10| Initial version                                                          | afoe
 * 26-11-26| 0.11| 32-bit path_id for the x86 runtime                                       | afoe
 * 26-11-30| 0.20| Migration: file and block headers, neutral wording                       | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_TYPES_H
#define Q9_TYPES_H

/* Callers reach the short BSD names (u_char, u_int, ...) through this header without including
   the BSD type header themselves, so it is pulled in here. */
#include <SPF/BSD/sys/types.h>

/*-------------------------------------------------------------------------------------------------
 * Block:       system types
 * Description: u_int16/u_int32 fixed-width integers, path_id (handle of an open path) and
 *              error_code (0 means success, any other value is an error code; a plain int).
 *              The x86 runtime passes 32-bit path identifiers in its service blocks; the 68k
 *              runtime keeps a 16-bit path_id.
 *-------------------------------------------------------------------------------------------------*/
typedef unsigned short u_int16;
typedef unsigned int u_int32;

#ifdef __Q9_X86__
typedef u_int32 path_id;
#else
typedef u_int16 path_id;
#endif

typedef int error_code;

#endif /* Q9_TYPES_H */
