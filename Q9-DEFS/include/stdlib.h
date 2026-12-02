/*-------------------------------------------------------------------------------------------------
 * File:        stdlib.h
 *
 * Description: Declare general-purpose runtime interfaces.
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
#ifndef Q9_STDLIB_H
#define Q9_STDLIB_H

extern void exit(int);
extern void abort(void);
/* A typedef keeps the callback declaration within the compiler subset. */
typedef void (*atexit_fn)(void);
extern int atexit(atexit_fn);
extern long strtol(const char*, char**, int);
extern char* malloc(int);
extern void free(char*);
extern char* calloc(int, int);
extern char* realloc(char*, int);
extern char* getenv(const char*);
extern int system(const char*);
extern int abs(int);
extern int atoi(const char*);
extern long atol(const char*);
extern long labs(long);
extern unsigned long strtoul(const char*, char**, int);
extern int mblen(const char*, int);
extern int mbtowc(int*, const char*, int);
extern int wctomb(char*, int);
extern int mbstowcs(int*, const char*, int);
extern int wcstombs(char*, const int*, int);
extern double atof(const char*);
extern double strtod(const char*, char**);
typedef int (*qsort_cmp)(const void*, const void*);
extern void* bsearch(const void*, const void*, int, int, qsort_cmp);
extern void qsort(void*, int, int, qsort_cmp);
extern int div(int, int);
extern long ldiv(long, long);
extern int rand(void);
extern void srand(unsigned int);

#ifndef __Q9_X86__
/* _environ, the environment strings of the process. The variable is per process (startup
 * storage), which QCC programs cannot address directly, so the name reads it through the
 * library. Declare it by including this header, not with an own extern declaration. */
extern char ***_q9_environp(void);
#define _environ (*_q9_environp())
#endif

#endif
