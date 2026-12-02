/*-------------------------------------------------------------------------------------------------
 * File:        stddef.h
 *
 * Description: Define basic types and constants used by the toolchain.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document the interface and update comments                                | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_STDDEF_H
#define Q9_STDDEF_H

/* The toolchain uses an unsigned integer for size values. */
typedef unsigned int size_t;

/* The compiler subset represents a null pointer with zero. */
#define NULL 0

#endif
