/*****************************************************************************
 * File:        extra_ctime.c
 * Description: The system-dependent time functions of the 68k library: time()
 *              and _os_setime on the Q9 system clock. The conversions (gmtime,
 *              mktime, asctime, strftime, ...) are in ../../common/time.c.
 * Owner:       afoe, cla
 * Version:     1.1
 * Date:        2026-12-02
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-15  cla   Created (plan K2; before, extra_unavailable.a
 *                         returned -1/0 for all of them).
 *   2   2026-12-02  cla   Conversions moved to ../../common/time.c; only
 *                         time() and _os_setime remain here.
 *
 * Notes:
 *   - time_t counts seconds since 1970-01-01 00:00:00. The clock comes
 *     from F$Time in Julian form (seconds since midnight, Julian day;
 *     day 2440587 is 1970-01-01).
 *   - The public names are reached through extra_ctime.a, which passes a
 *     pointer to the argument frame (int *a).
 *****************************************************************************/
#include <time.h>

/* in q9call.a */
extern int _q9_julnow(long *secs, long *day);
extern int _q9_stime(long hms, long ymd);

/* in ../../common/time.c */
extern void q9_time_fill(long t, struct tm *tm);

#define QT_JUL1970 2440587L     /* Julian day of 1970-01-01 */

/* Function: qt_time
 * time(): current time, also stored through the pointer if not 0.
 * Parameters: a argument frame: time_t *.
 * Returns: Seconds since 1970, or -1 when the clock cannot be read. */
long qt_time(int *a)
{
	long secs;
	long day;
	long t;
	long *p;

	if (_q9_julnow(&secs, &day) != 0)
		return -1;
	t = (day - QT_JUL1970) * 86400 + secs;
	p = (long *) a[0];
	if (p != 0)
		*p = t;
	return t;
}

/* Function: qt_setime
 * _os_setime(): sets the system clock (F$STime) from a time_t.
 * Parameters: a argument frame: time_t.
 * Returns: 0, or an system error code. */
int qt_setime(int *a)
{
	struct tm tm;
	long hms;
	long ymd;

	if (a[0] < 0)
		return 187;                     /* E$IllArg */
	q9_time_fill(a[0], &tm);
	hms = (tm.tm_hour * 65536L) + (tm.tm_min * 256L) + tm.tm_sec;
	ymd = ((tm.tm_year + 1900) * 65536L) + ((tm.tm_mon + 1) * 256L) + tm.tm_mday;
	return _q9_stime(hms, ymd);
}
