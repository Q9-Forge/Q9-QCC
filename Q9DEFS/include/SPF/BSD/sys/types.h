/*-------------------------------------------------------------------------------------------------
 * File:        types.h (SPF/BSD/sys)
 *
 * Description: BSD-style short type names (standard BSD names with the target's widths).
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
 * 26-11-30| 0.20| Migration: file and block headers                                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_SPF_BSD_SYS_TYPES_H
#define Q9_SPF_BSD_SYS_TYPES_H

/*-------------------------------------------------------------------------------------------------
 * Block:       BSD type names
 * Description: Unsigned short names and caddr_t, the pointer type for untyped data (char *).
 *-------------------------------------------------------------------------------------------------*/
typedef unsigned int   u_int;     /* 32 bit */
typedef unsigned char  u_char;
typedef unsigned short u_short;   /* 16 bit */
typedef unsigned long  u_long;    /* 32 bit on the target */

typedef char *caddr_t;

#endif /* Q9_SPF_BSD_SYS_TYPES_H */
