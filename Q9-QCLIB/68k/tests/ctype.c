/*-------------------------------------------------------------------------------------------------
 * File:        ctype.c
 *
 * Description: Exercise the classification and case functions of ctype.h on all 256 byte values.
 *              Per function one CASE line lists the classified ranges, so that tests/libc68k.sh
 *              can compare them with the host libc in the C locale.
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
#include <ctype.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    ranges
 * Description: Print the byte values for which a class test is true, as ranges.
 * Parameter:   char *name                            class name
 *              int which                             number of the class test
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void ranges(char *name, int which)
{
    int c;
    int on;
    int start;
    int r;

    printf("CASE %s", name);
    on = 0;
    start = 0;
    for (c = 0; c <= 256; c++) {
        r = 0;
        if (c < 256) {
            if (which == 0) r = isalpha(c);
            if (which == 1) r = isalnum(c);
            if (which == 2) r = isspace(c);
            if (which == 3) r = isprint(c);
            if (which == 4) r = isdigit(c);
            if (which == 5) r = isupper(c);
            if (which == 6) r = islower(c);
            if (which == 7) r = isxdigit(c);
            if (which == 8) r = iscntrl(c);
            if (which == 9) r = isgraph(c);
            if (which == 10) r = ispunct(c);
        }
        if (r != 0 && on == 0) {
            on = 1;
            start = c;
        }
        if (r == 0 && on != 0) {
            on = 0;
            printf(" %d-%d", start, c - 1);
        }
    }
    printf("\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the class tests and the case conversions.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    int c;
    long lower;
    long upper;

    ranges("isalpha", 0);
    ranges("isalnum", 1);
    ranges("isspace", 2);
    ranges("isprint", 3);
    ranges("isdigit", 4);
    ranges("isupper", 5);
    ranges("islower", 6);
    ranges("isxdigit", 7);
    ranges("iscntrl", 8);
    ranges("isgraph", 9);
    ranges("ispunct", 10);
    lower = 0;
    upper = 0;
    for (c = 0; c < 256; c++) {
        lower = lower * 3 + tolower(c);
        upper = upper * 3 + toupper(c);
        lower = lower % 1000003;
        upper = upper % 1000003;
    }
    printf("CASE tolower %ld %c%c\n", lower, tolower('Q'), tolower('q'));
    printf("CASE toupper %ld %c%c\n", upper, toupper('q'), toupper('Q'));
    printf("CASE done\n");
    return 0;
}
