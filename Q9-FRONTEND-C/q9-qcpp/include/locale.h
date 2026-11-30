/*-------------------------------------------------------------------------------------------------
 * File:        locale.h
 *
 * Description: Declare the minimal locale interface.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document file purpose and edition history                                 | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_LOCALE_H
#define Q9_LOCALE_H
extern char* setlocale(int, const char*);
extern void* localeconv(void);
#endif
