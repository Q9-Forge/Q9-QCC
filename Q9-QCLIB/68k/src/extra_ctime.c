/*****************************************************************************
 * File:        extra_ctime.c
 * Description: The system-dependent time functions of the 68k library: time()
 *              and _os_setime on the Q9 system clock. The conversions (gmtime,
 *              mktime, asctime, strftime, ...) are in ../../common/time.c.
 * Owner:       afoe, cla
 * Version:     1.3
 * Date:        2026-12-06
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-15  cla   Created (plan K2; before, extra_unavailable.a
 *                         returned -1/0 for all of them).
 *   2   2026-12-02  cla   Conversions moved to ../../common/time.c; only
 *                         time() and _os_setime remain here.
 *   3   2026-12-06  ada   Built with -regabi: time and _os_setime with
 *                         ordinary prototypes, extra_ctime.a removed.
 *   4   2026-12-06  cla   Note on the convention updated: -regabi is gone,
 *                         the register convention is the only mode.
 *
 * Notes:
 *   - time_t counts seconds since 1970-01-01 00:00:00. The clock comes
 *     from F$Time in Julian form (seconds since midnight, Julian day;
 *     day 2440587 is 1970-01-01).
 *   - Register convention: programs call time and _os_setime directly.
 *****************************************************************************/
#include <time.h>

/* in q9call.a */
extern int _q9_julnow(long *secs, long *day);
extern int _q9_stime(long hms, long ymd);

/* in ../../common/time.c */
extern void q9_time_fill(long t, struct tm *tm);

#define QT_JUL1970 2440587L     /* Julian day of 1970-01-01 */

/*-------------------------------------------------------------------------------------------------
 * Function:    time
 * Description: Current time, also stored through the pointer if it is not 0.
 * Parameter:   time_t *p                             receives the time, or 0
 * Return:      time_t                                seconds since 1970, or -1 when the clock cannot be read
 *-------------------------------------------------------------------------------------------------*/
time_t time(time_t *p)
{
	long secs;
	long day;
	long t;

	if (_q9_julnow(&secs, &day) != 0)
		return -1;
	t = (day - QT_JUL1970) * 86400 + secs;
	if (p != 0)
		*p = t;
	return t;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_setime
 * Description: Set the system clock (F$STime) from a time_t.
 * Parameter:   u_int32 t                             seconds since 1970; values from 2^31 up are rejected
 * Return:      error_code                            0, or a system error code
 *-------------------------------------------------------------------------------------------------*/
error_code _os_setime(u_int32 t)
{
	struct tm tm;
	long hms;
	long ymd;

	if ((long) t < 0)
		return 187;                     /* E$IllArg */
	q9_time_fill((long) t, &tm);
	hms = (tm.tm_hour * 65536L) + (tm.tm_min * 256L) + tm.tm_sec;
	ymd = ((tm.tm_year + 1900) * 65536L) + ((tm.tm_mon + 1) * 256L) + tm.tm_mday;
	return _q9_stime(hms, ymd);
}
