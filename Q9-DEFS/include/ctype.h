/*-------------------------------------------------------------------------------------------------
 * File:        ctype.h
 *
 * Description: Declare character classification and conversion functions.
 * Owner:       Q9-Forge
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.01| Introduce the existing interface header                                   | -
 * 26-11-26| 0.10| Document the interface and update comments                                | codex
 * 26-12-02| 0.11| isprint declared                                                         | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_CTYPE_H
#define Q9_CTYPE_H

extern int tolower(int c);
extern int isalpha(int c);
extern int isalnum(int c);
extern int isspace(int c);

/* Additional character classification and conversion functions. */
extern int isdigit(int c);
extern int isupper(int c);
extern int islower(int c);
extern int isxdigit(int c);
extern int iscntrl(int c);
extern int isgraph(int c);
extern int isprint(int c);
extern int ispunct(int c);
extern int toupper(int c);

#endif
