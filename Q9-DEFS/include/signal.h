/*-------------------------------------------------------------------------------------------------
 * File:        signal.h
 *
 * Description: Declare signal and sleep interfaces.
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
#ifndef Q9_SIGNAL_H
#define Q9_SIGNAL_H

#include <types.h>

extern error_code _os9_sleep(u_int32 *ticks);
extern int signal(int, int);
extern int raise(int);

#endif
