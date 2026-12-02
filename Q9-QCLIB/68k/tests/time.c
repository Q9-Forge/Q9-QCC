/*-------------------------------------------------------------------------------------------------
 * File:        time.c
 *
 * Description: Exercise gmtime, localtime, mktime, asctime, ctime and strftime on fixed times
 *              (no clock reading, no time zone). The output lines start with "CASE" so that
 *              tests/libc68k.sh can compare them with the host libc in UTC.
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
#include <time.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    show
 * Description: Print the broken-down time, asctime and strftime of a time value.
 * Parameter:   long v                                seconds since 1970
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void show(long v)
{
    time_t t;
    struct tm *tm;
    char buf[120];
    char *a;
    int i;

    t = v;
    tm = gmtime(&t);
    printf("CASE %ld %d-%d-%d %d:%d:%d wd=%d yd=%d\n", v, tm->tm_year + 1900, tm->tm_mon + 1,
           tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, tm->tm_wday, tm->tm_yday);
    a = asctime(tm);
    printf("CASE asc ");
    for (i = 0; a[i] != 0 && a[i] != 10; i++)
        putchar(a[i]);
    printf("\n");
    strftime(buf, 120, "%a %A %b %B %d %H %I %j %m %M %p %S %w %x %X %y %Y %%", tm);
    printf("CASE str %s\n", buf);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the time cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    struct tm w;
    time_t t;
    char small[5];

    show(0L);
    show(951782400L);
    show(951868800L);
    show(1234567890L);
    show(2147483647L);
    w.tm_year = 125; w.tm_mon = 13; w.tm_mday = 31; w.tm_hour = 25; w.tm_min = 61;
    w.tm_sec = 61; w.tm_isdst = 0;
    t = mktime(&w);
    printf("CASE mktime %ld %d-%d-%d %d:%d:%d\n", (long) t, w.tm_year, w.tm_mon, w.tm_mday,
           w.tm_hour, w.tm_min, w.tm_sec);
    t = 1700000000L;
    printf("CASE localtime %d\n", localtime(&t)->tm_hour);
    printf("CASE ctime %c%c%c\n", ctime(&t)[0], ctime(&t)[1], ctime(&t)[2]);
    printf("CASE small %d\n", (int) strftime(small, 5, "%Y-%m", gmtime(&t)));
    printf("CASE done\n");
    return 0;
}
