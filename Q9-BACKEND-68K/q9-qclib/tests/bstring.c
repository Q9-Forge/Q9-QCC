/*-------------------------------------------------------------------------------------------------
 * File:        bstring.c
 *
 * Description: Exercise bzero, bcopy (also with overlapping areas) and bcmp. The output lines
 *              start with "CASE" so that tests/libc68k.sh can compare them with the host libc.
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
#ifdef _Q9
#include <UNIX/os9def.h>
#else
#include <strings.h>
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:    show
 * Description: Print a buffer as numbers on one CASE line.
 * Parameter:   char *tag                             case name
 *              char *b                               buffer
 *              int n                                 number of bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void show(char *tag, char *b, int n)
{
    int i;

    printf("CASE %s", tag);
    i = 0;
    while (i < n) {
        printf(" %d", b[i] & 255);
        i++;
    }
    printf("\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fill
 * Description: Fill a buffer with the values 1, 2, 3, ...
 * Parameter:   char *b                               buffer
 *              int n                                 number of bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void fill(char *b, int n)
{
    int i;

    i = 0;
    while (i < n) {
        b[i] = i + 1;
        i++;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the byte string cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    char a[8];
    char b[8];

    fill(a, 8);
    bzero(a + 2, 3);
    show("bzero3", a, 8);
    fill(a, 8);
    bzero(a, 0);
    show("bzero0", a, 8);

    fill(a, 8);
    bzero(b, 8);
    bcopy(a, b + 1, 5);
    show("bcopy", b, 8);
    fill(a, 8);
    bcopy(a, a + 2, 5);
    show("bcopy-up", a, 8);
    fill(a, 8);
    bcopy(a + 2, a, 5);
    show("bcopy-down", a, 8);

    fill(a, 8);
    fill(b, 8);
    printf("CASE bcmp-same %d\n", bcmp(a, b, 8) == 0);
    b[6] = 99;
    printf("CASE bcmp-diff %d\n", bcmp(a, b, 8) == 0);
    printf("CASE bcmp-head %d\n", bcmp(a, b, 6) == 0);
    printf("CASE done\n");
    return 0;
}
