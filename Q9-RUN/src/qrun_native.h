/*-------------------------------------------------------------------------------------------------
 * File:        qrun_native.h
 *
 * Description: Declare the native runtime interfaces required by the interpreter.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-29| 0.10| Document the source and name the native interface                       | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef QRUN_NATIVE_H
#define QRUN_NATIVE_H
/* Native runtime declarations for the compiler subset. */
typedef int int32_t;
typedef unsigned int uint32_t;
typedef unsigned int size_t;
typedef int FILE;
#define NULL 0
static FILE* stderr;
extern FILE* fopen(const char*, const char*);
extern int fclose(FILE*);
extern char* fgets(char*, int, FILE*);
extern int fprintf(FILE*, const char*, ...);
extern int printf(const char*, ...);
extern int putchar(int);
extern int putint(int);
extern void* malloc(size_t);
extern void* calloc(size_t, size_t);
extern void* realloc(void*, size_t);
extern void free(void*);
extern int atoi(const char*);
extern size_t strlen(const char*);
/* Keep string comparison local to the native interpreter. */
/*-------------------------------------------------------------------------------------------------
 * Function:    strcmp
 * Description: Compare strings using unsigned byte values.
 * Parameter:   const char *a, *b: strings
 * Return:      int: signed comparison result
 *-------------------------------------------------------------------------------------------------*/
static int strcmp(const char* a, const char* b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
extern int strncmp(const char*, const char*, size_t);
extern char* strcpy(char*, const char*);
extern char* strchr(const char*, int);
extern char* strstr(const char*, const char*);
extern void* memset(void*, int, size_t);
/*-------------------------------------------------------------------------------------------------
 * Function:    isspace
 * Description: Check whether a character is whitespace.
 * Parameter:   int c: character value
 * Return:      int: nonzero if whitespace
 *-------------------------------------------------------------------------------------------------*/
static int isspace(int c)
{
    return c == 32 || c == 9 || c == 10 || c == 13 || c == 11 || c == 12;
}
#endif
