/*-------------------------------------------------------------------------------------------------
 * File:        stdlib.h
 *
 * Description: Declare general-purpose runtime interfaces.
 * Owner:       Q9-Forge
 * Version:     0.13
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.01| Introduce the existing interface header                                   | -
 * 26-11-26| 0.10| Document the interface and update comments                                | codex
 * 26-12-07| 0.11| C99 llabs and strtoll (68k and ARM64)                                    | ada
 * 26-12-08| 0.12| strtoull                                                                 | ada
 * 26-12-08| 0.13| Comment: long long by value on 68k as well (KNOWN_BUGS 32)               | ada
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

/* C99 long long functions (llabs, strtoll, strtoull). The x86 library does not offer them yet
   (it has no errno for the ERANGE of strtoll). On 68k they are declared without "extern" on
   purpose: QCC then calls them as functions of its own, which pass a long long by value in
   d0:d1 or on the stack and return it in d0:d1 (since 2026-12-08, KNOWN_BUGS 32); an "extern"
   call would read an eight-byte result as the address of a buffer. */
#ifdef __Q9_ARM64__
extern long long llabs(long long);
extern long long strtoll(const char*, char**, int);
extern unsigned long long strtoull(const char*, char**, int);
#else
#ifndef __Q9_X86__
long long llabs(long long);
long long strtoll(const char*, char**, int);
unsigned long long strtoull(const char*, char**, int);
#endif
#endif

#ifndef __Q9_X86__
/* _environ, the environment strings of the process. The variable is per process (startup
 * storage), which QCC programs cannot address directly, so the name reads it through the
 * library. Declare it by including this header, not with an own extern declaration. */
extern char ***_q9_environp(void);
#define _environ (*_q9_environp())
#endif

#endif
