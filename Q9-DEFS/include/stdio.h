/*-------------------------------------------------------------------------------------------------
 * File:        stdio.h
 *
 * Description: Declare the standard input and output interfaces.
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
 * 26-12-03| 0.11| stdin/stdout/stderr from q9_standard_stream on every CPU (68k too)       | ada
 * 26-12-05| 0.12| ARM64: vprintf, vfprintf, vsprintf take va_list                          | cla
 * 26-12-07| 0.13| Add snprintf and vsnprintf                                             | lucy
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_STDIO_H
#define Q9_STDIO_H

#include <stddef.h>

#define EOF (-1)
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

/* FILE is opaque to the compiler subset. */
typedef int FILE;

/* The C library owns the process-local table of the standard streams; a call returns the handle of
   stream 0 (stdin), 1 (stdout) or 2 (stderr). */
extern FILE* q9_standard_stream(int);
#define stdin  q9_standard_stream(0)
#define stdout q9_standard_stream(1)
#define stderr q9_standard_stream(2)

extern FILE* fopen(const char*, const char*);
extern size_t fread(void*, size_t, size_t, FILE*);
extern size_t fwrite(const void*, size_t, size_t, FILE*);
extern int fclose(FILE*);
extern int fprintf(FILE*, const char*, ...);
extern int printf(const char*, ...);
extern int puts(const char*);
extern int fputc(int, FILE*);
extern int fputs(const char*, FILE*);
extern int sprintf(char*, const char*, ...);
extern int snprintf(char*, size_t, const char*, ...);
/* fgets is needed by the backend for IR input (one instruction per line), and
   ferror checks the result after writing. */
extern char* fgets(char*, int, FILE*);
extern int ferror(FILE*);
extern int feof(FILE*);
extern void clearerr(FILE*);
extern int fflush(FILE*);
extern int getchar(void);
extern int getc(FILE*);
extern int fgetc(FILE*);
extern FILE* freopen(const char*, const char*, FILE*);
extern int ungetc(int, FILE*);
extern FILE* tmpfile(void);
extern char* tmpnam(char*);
extern int fgetpos(FILE*, void*);
extern int fsetpos(FILE*, const void*);
extern int scanf(const char*, ...);
extern int fscanf(FILE*, const char*, ...);
#ifdef __Q9_ARM64__
/* ARM64: va_list is the address of an AAPCS64 va_list block (see qirarm64). */
extern int vprintf(const char*, va_list);
extern int vfprintf(FILE*, const char*, va_list);
extern int vsprintf(char*, const char*, va_list);
extern int vsnprintf(char*, size_t, const char*, va_list);
#else
extern int vprintf(const char*, int*);
extern int vfprintf(FILE*, const char*, int*);
extern int vsprintf(char*, const char*, int*);
extern int vsnprintf(char*, size_t, const char*, int*);
#endif
extern int putchar(int);
extern int putc(int, FILE*);
extern char* gets(char*);
extern void setbuf(FILE*, char*);
extern int setvbuf(FILE*, char*, int, size_t);
extern int fseek(FILE*, long, int);
extern long ftell(FILE*);
extern void rewind(FILE*);
extern int remove(const char*);
extern int rename(const char*, const char*);
extern void perror(const char*);

/* C89 formatted input; implemented by the target runtime. */
extern int sscanf(const char*, const char*, ...);

#endif
