/*****************************************************************************
 * File:        ctime_ours.c
 * Description: Host side of the calendar test: ../common/time.c and src/extra_ctime.c compiled for the host (int as long), prints dates, asctime, strftime, a 130-year sweep and mktime round trips.
 * Owner:       afoe, cla
 * Version:     1.1
 * Date:        2026-11-15
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-15  cla   Created (qclib time functions, plan K2).
 *   2   2026-12-02  cla   Conversions from ../common/time.c (ordinary calls).
 *****************************************************************************/
#include <stdio.h>
#define main dummy_main
int _q9_julnow(long *s, long *d) { *s = 45296; *d = 2440587 + 20407; return 0; } /* 2025-11-15 12:34:56 */
int _q9_stime(long hms, long ymd) { printf("STIME %06lx %08lx\n", hms, ymd); return 0; }
/* the library names would clash with the host C library */
#define gmtime t_gmtime
#define localtime t_localtime
#define mktime t_mktime
#define asctime t_asctime
#define ctime t_ctime
#define strftime t_strftime
#include "../../common/time.c"
#include "extra_ctime.c"
#undef main
static long T[] = {0, 59, 86399, 86400, 951782400, 951868800, 951955199, 4107542400, 4107628800, 63071999, 1700000000, 2147483647, 1234567890, 978307200, 1009843199};
int main(void)
{
    int i; long t; int f[4]; struct tm *tm; char buf[300]; struct tm w;
    for (i = 0; i < (int)(sizeof T / sizeof T[0]); i++) {
        t = T[i]; tm = t_gmtime(&t);
        printf("%ld: %d-%02d-%02d %02d:%02d:%02d wd=%d yd=%d\n", t, tm->tm_year+1900, tm->tm_mon+1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, tm->tm_wday, tm->tm_yday);
        printf("  asc=%s", t_asctime(tm));
        t_strftime(buf, 300, "%a %A %b %B %d %H %I %j %m %M %p %S %w %x %X %y %Y %% %c", tm); printf("  str=%s\n", buf);
    }
    for (t = 0; t < 4200000000L; t += 86400L * 37 + 3601) {  /* sweep ~130 years */
        tm = t_gmtime(&t); w = *tm;
        if (t_mktime(&w) != t) printf("MKTIME MISMATCH %ld\n", t);
        printf("S %ld %d %d %d %d %d\n", t, tm->tm_year, tm->tm_mon, tm->tm_mday, tm->tm_wday, tm->tm_yday);
    }
    w.tm_year = 125; w.tm_mon = 13; w.tm_mday = 31; w.tm_hour = 25; w.tm_min = 61; w.tm_sec = 61;
    printf("NORM %ld %d-%d-%d %d:%d:%d\n", t_mktime(&w), w.tm_year, w.tm_mon, w.tm_mday, w.tm_hour, w.tm_min, w.tm_sec);
    w.tm_year = 125; w.tm_mon = -1; w.tm_mday = 1; w.tm_hour = 0; w.tm_min = 0; w.tm_sec = 0;
    printf("NORM %ld %d-%d-%d\n", t_mktime(&w), w.tm_year, w.tm_mon, w.tm_mday);
    t = 0; f[0] = (long)&t; printf("TIME %ld %ld\n", qt_time(f), t);
    f[0] = 1763210096; qt_setime(f);
    return 0;
}
