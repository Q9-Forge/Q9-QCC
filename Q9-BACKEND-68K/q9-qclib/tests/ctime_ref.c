/*****************************************************************************
 * File:        ctime_ref.c
 * Description: Reference side of the calendar test: the same output from the host C library (gmtime, timegm, strftime).
 * Owner:       afoe, cla
 * Version:     1.0
 * Date:        2026-11-15
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-15  cla   Created (qclib time functions, plan K2).
 *****************************************************************************/
#include <stdio.h>
#include <time.h>
static long T[] = {0, 59, 86399, 86400, 951782400, 951868800, 951955199, 4107542400, 4107628800, 63071999, 1700000000, 2147483647, 1234567890, 978307200, 1009843199};
int main(void)
{
    int i; time_t t; struct tm *tm, w; char buf[300];
    for (i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        t = T[i]; tm = gmtime(&t);
        printf("%ld: %d-%02d-%02d %02d:%02d:%02d wd=%d yd=%d\n", (long)t, tm->tm_year+1900, tm->tm_mon+1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, tm->tm_wday, tm->tm_yday);
        printf("  asc=%s", asctime(tm));
        strftime(buf, 300, "%a %A %b %B %d %H %I %j %m %M %p %S %w %x %X %y %Y %% %c", tm); printf("  str=%s\n", buf);
    }
    for (t = 0; t < 4200000000L; t += 86400L * 37 + 3601) {
        tm = gmtime(&t);
        printf("S %ld %d %d %d %d %d\n", (long)t, tm->tm_year, tm->tm_mon, tm->tm_mday, tm->tm_wday, tm->tm_yday);
    }
    w.tm_year = 125; w.tm_mon = 13; w.tm_mday = 31; w.tm_hour = 25; w.tm_min = 61; w.tm_sec = 61; w.tm_isdst = 0;
    t = timegm(&w); printf("NORM %ld %d-%d-%d %d:%d:%d\n", (long)t, w.tm_year, w.tm_mon, w.tm_mday, w.tm_hour, w.tm_min, w.tm_sec);
    w.tm_year = 125; w.tm_mon = -1; w.tm_mday = 1; w.tm_hour = 0; w.tm_min = 0; w.tm_sec = 0;
    t = timegm(&w); printf("NORM %ld %d-%d-%d\n", (long)t, w.tm_year, w.tm_mon, w.tm_mday);
    printf("TIME %ld %ld\n", 1763210096L, 1763210096L);
    printf("STIME %06lx %08lx\n", 0x0c2238L, 0x07e90b0fL);
    return 0;
}
