/*-------------------------------------------------------------------------------------------------
 * File:        varargs.c
 *
 * Description: Exercise the variadic functions of qclib with one and with two named parameters:
 *              printf, fprintf and sprintf with up to eleven values (more than fit in the old
 *              32-byte scratch area of CALLEXT), "*" widths, int and double mixed in any order,
 *              and sscanf with int, string, char and double targets. Every "..." argument has to
 *              travel on the stack (docs/ABI_68K.md section 5), also when d1 is free. The output
 *              lines start with "CASE" so that tests/libc68k.sh can compare them with the host
 *              libc.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version (register convention step 5)                             | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the cases and print one "CASE" line per result.
 * Parameter:   void
 * Return:      int                                   0
 *-------------------------------------------------------------------------------------------------*/
int main(void)
{
    char buf[200];
    char word[40];
    int a;
    int b;
    int n;
    char c;
    double d;
    double e;

    printf("CASE p1 %d\n", 7);
    printf("CASE p2 %d %d\n", 1, 2);
    printf("CASE p11 %d %d %d %d %d %d %d %d %d %d %d\n", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11);
    printf("CASE pw [%*d] [%-*d] [%.*s]\n", 5, 42, 4, 7, 3, "abcdef");
    printf("CASE pf %f\n", 2.5);
    printf("CASE pfi %f %d\n", 0.125, 9);
    printf("CASE pif %d %f %d\n", 3, 1.75, 4);
    printf("CASE ps %s %c %x %u\n", "str", 'Q', 255, 4000000000U);
    fprintf(stdout, "CASE fp %d %s %d\n", 11, "mid", 22);
    fprintf(stdout, "CASE fpf %f %f\n", 1.5, -0.25);

    n = sprintf(buf, "%d-%d-%d %s", 10, 20, 30, "end");
    printf("CASE sp %d [%s]\n", n, buf);
    n = sprintf(buf, "%f|%d|%f", 6.5, 77, 0.5);
    printf("CASE spf %d [%s]\n", n, buf);
    n = sprintf(buf, "%d %d %d %d %d %d %d %d %d %d", 9, 8, 7, 6, 5, 4, 3, 2, 1, 0);
    printf("CASE sp10 %d [%s]\n", n, buf);

    a = 0; b = 0;
    n = sscanf("12 34", "%d %d", &a, &b);
    printf("CASE ss1 %d %d %d\n", n, a, b);
    a = 0; word[0] = 0; c = 0;
    n = sscanf("  -56 hello Zrest", "%d %s %c", &a, word, &c);
    printf("CASE ss2 %d %d %s %c\n", n, a, word, c);
    d = 0.0; e = 0.0; a = 0;
    n = sscanf("3.25 7 -0.5", "%lf %d %lf", &d, &a, &e);
    printf("CASE ss3 %d %f %d %f\n", n, d, a, e);
    a = 0;
    n = sscanf("x", "%d", &a);
    printf("CASE ss4 %d %d\n", n, a);
    n = sscanf("", "%d", &a);
    printf("CASE ss5 %d\n", n);

    printf("CASE done\n");
    return 0;
}
