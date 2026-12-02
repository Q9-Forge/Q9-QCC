/*-------------------------------------------------------------------------------------------------
 * File:        strtol.c
 *
 * Description: Exercise strtol, strtoul, atoi, atol, abs and labs: bases, prefixes, white space,
 *              signs, the end pointer and inputs without digits. Only values that fit in 32 bits
 *              are used, because the host long is wider. The output lines start with "CASE" so
 *              that tests/libc68k.sh can compare them with the host libc.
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
#include <stdlib.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    show
 * Description: Print an input string, control characters as '?' (host and target print line
 *              ends differently).
 * Parameter:   char *s                               input
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void show(char *s)
{
    while (*s != 0) {
        if ((*s & 255) < 32)
            putchar('?');
        else
            putchar(*s);
        s++;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:    one
 * Description: Convert with strtol and print value and the number of characters used.
 * Parameter:   char *s                               input
 *              int base                              base
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void one(char *s, int base)
{
    char *end;
    long v;

    v = strtol(s, &end, base);
    printf("CASE strtol [");
    show(s);
    printf("] %d -> %ld used %d\n", base, v, (int) (end - s));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    uone
 * Description: Convert with strtoul and print value and the number of characters used.
 * Parameter:   char *s                               input
 *              int base                              base
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void uone(char *s, int base)
{
    char *end;
    unsigned long v;

    v = strtoul(s, &end, base);
    printf("CASE strtoul [");
    show(s);
    printf("] %d -> %lu used %d\n", base, v, (int) (end - s));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the conversion cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    one("12345", 10);
    one("   -42xyz", 10);
    one("+17", 10);
    one("0x1F", 0);
    one("0X1f", 16);
    one("1f", 16);
    one("0755", 0);
    one("0", 0);
    one("z", 36);
    one("101101", 2);
    one("  \t\v\f\r\n99", 10);
    one("abc", 10);
    one("", 10);
    one("-", 10);
    one("2147483647", 10);
    one("-2147483647", 10);
    one("789", 8);
    uone("4294967295", 10);
    uone("0xFFFFFFFF", 0);
    uone("123abc", 10);
    uone("  +8", 10);
    uone("none", 10);
    printf("CASE atoi %d %d %d\n", atoi("  -123abc"), atoi("0"), atoi("+77"));
    printf("CASE atol %ld %ld\n", atol("2000000000"), atol("-5"));
    printf("CASE abs %d %d %d\n", abs(-5), abs(0), abs(7));
    printf("CASE labs %ld %ld\n", labs(-100000L), labs(3L));
    printf("CASE done\n");
    return 0;
}
