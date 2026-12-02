/*-------------------------------------------------------------------------------------------------
 * File:        string.h
 *
 * Description: Declare string and memory operations.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.01| Introduce the existing interface header                                   | -
 * 26-11-26| 0.10| Document the interface and update comments                                | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_STRING_H
#define Q9_STRING_H

#include <stddef.h>

extern size_t strlen(const char*);
extern char* strchr(const char*, int);
extern int strncmp(const char*, const char*, size_t);
extern char* strstr(const char*, const char*);

/* Additional string and memory operations used by the backend. */
extern int strcmp(const char*, const char*);
extern char* strcat(char*, const char*);
extern char* strncpy(char*, const char*, size_t);
extern char* strrchr(const char*, int);
extern char* strtok(char*, const char*);
extern void* memset(void*, int, size_t);
extern void* memcpy(void*, const void*, size_t);
extern int memcmp(const void*, const void*, size_t);
extern void* memmove(void*, const void*, size_t);
extern void* memchr(const void*, int, size_t);
extern char* strncat(char*, const char*, size_t);
extern size_t strspn(const char*, const char*);
extern size_t strcspn(const char*, const char*);
extern char* strpbrk(const char*, const char*);
extern int strcoll(const char*, const char*);
extern size_t strxfrm(char*, const char*, size_t);
extern char* strerror(int);

/* Added 2026-09-18 for the qclib STATUS.md gap-closing test. */
extern char* strcpy(char*, const char*);

#endif
