/*-------------------------------------------------------------------------------------------------
 * File:        funcptr.c
 *
 * Description: Call library functions through function pointers (1, 2 and 3 arguments) and an own
 *              function through the same pointer. A library function has the register ABI, so the
 *              indirect call must also pass the first arguments in d0/d1, and the address of an
 *              external function must be PC-relative. The output lines start with "CASE" so that
 *              tests/libc68k.sh can compare them with the host libc.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
typedef int (*f1)(char *);
typedef int (*f2)(char *, char *);
typedef int (*f3)(char *, char *, int);
int mine2(char *a, char *b) { return a[0] - b[0]; }
int main()
{
    f1 len;
    f2 cmp;
    f3 ncmp;
    len = (f1) strlen;
    cmp = (f2) strcmp;
    ncmp = (f3) strncmp;
    printf("CASE len %d\n", len("hello"));
    printf("CASE cmp %d %d\n", cmp("abc", "abd") < 0, cmp("x", "x") == 0);
    printf("CASE ncmp %d %d\n", ncmp("abcX", "abcY", 3) == 0, ncmp("abcX", "abcY", 4) < 0);
    cmp = mine2;
    printf("CASE mine %d\n", cmp("b", "a") > 0);
    printf("CASE done\n");
    return 0;
}
