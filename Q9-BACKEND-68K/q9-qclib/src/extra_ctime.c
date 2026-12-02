/*****************************************************************************
 * File:        extra_ctime.c
 * Description: C89 time functions (time, gmtime, localtime, mktime, asctime,
 *              ctime, strftime) and _os_setime on the OS-9 system clock.
 * Owner:       afoe, cla
 * Version:     1.0
 * Date:        2026-11-15
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-15  cla   Created (plan K2; before, extra_unavailable.a
 *                         returned -1/0 for all of them).
 *
 * Notes:
 *   - time_t counts seconds since 1970-01-01 00:00:00. The clock comes
 *     from F$Time in Julian form (seconds since midnight, OS-9 Julian day;
 *     OS-9 day 2440587 is 1970-01-01).
 *   - OS-9 has no time zone: localtime() equals gmtime(), tm_isdst is 0.
 *   - Calendar conversion: civil date <-> day number with the 400-year
 *     cycle, all intermediate values positive for dates after 0000-03-01.
 *   - The public names are reached through extra_ctime.a, which passes a
 *     pointer to the argument frame (int *a).
 *   - Results of gmtime/localtime/asctime/ctime live in module globals
 *     (as in C89, one static result), shared by concurrent processes of
 *     the same program like every qclib global.
 *****************************************************************************/
#include <time.h>

/* in os9call.a */
extern int _os9_julnow(long *secs, long *day);
extern int _os9_stime(long hms, long ymd);

#define QT_JUL1970 2440587L     /* OS-9 Julian day of 1970-01-01 */

struct tm qt_tm;                /* result of gmtime/localtime */
char qt_asc[32];                /* result of asctime/ctime */

/* Function: qt_days
 * Day number since 1970-01-01 of a civil date.
 * Parameters: y year; m month 1..12; d day 1..31.
 * Returns: Day number (negative before 1970). */
long qt_days(long y, long m, long d)
{
	long era;
	long yoe;
	long doy;
	long doe;
	long mm;

	if (m <= 2)
		y = y - 1;
	era = y / 400;
	yoe = y - era * 400;
	if (m > 2)
		mm = m - 3;
	else
		mm = m + 9;
	doy = (153 * mm + 2) / 5 + d - 1;
	doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
	return era * 146097 + doe - 719468;
}

/* Function: qt_fill
 * Fills a struct tm from seconds since 1970 (t >= 0).
 * Parameters: t time; tm result.
 * Returns: Nothing. */
void qt_fill(long t, struct tm *tm)
{
	long days;
	long secs;
	long z;
	long era;
	long doe;
	long yoe;
	long y;
	long doy;
	long mp;
	long d;
	long m;

	days = t / 86400;
	secs = t - days * 86400;
	tm->tm_hour = secs / 3600;
	tm->tm_min = (secs / 60) % 60;
	tm->tm_sec = secs % 60;
	z = days + 719468;
	era = z / 146097;
	doe = z - era * 146097;
	yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	y = yoe + era * 400;
	doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	mp = (5 * doy + 2) / 153;
	d = doy - (153 * mp + 2) / 5 + 1;
	if (mp < 10)
		m = mp + 3;
	else
		m = mp - 9;
	if (m <= 2)
		y = y + 1;
	tm->tm_mday = d;
	tm->tm_mon = m - 1;
	tm->tm_year = y - 1900;
	tm->tm_wday = (days + 4) % 7;           /* 1970-01-01 was a Thursday */
	tm->tm_yday = days - qt_days(y, 1, 1);
	tm->tm_isdst = 0;
}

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

	if (_os9_julnow(&secs, &day) != 0)
		return -1;
	t = (day - QT_JUL1970) * 86400 + secs;
	p = (long *) a[0];
	if (p != 0)
		*p = t;
	return t;
}

/* Function: qt_gmtime
 * gmtime()/localtime(): broken-down time of a time_t.
 * Parameters: a argument frame: const time_t *.
 * Returns: Pointer to the static result, or 0 for a null or negative time. */
struct tm *qt_gmtime(int *a)
{
	long *p;

	p = (long *) a[0];
	if (p == 0 || *p < 0)
		return 0;
	qt_fill(*p, &qt_tm);
	return &qt_tm;
}

/* Function: qt_mktime
 * mktime(): normalises a struct tm and converts it to a time_t.
 * Parameters: a argument frame: struct tm *.
 * Returns: Seconds since 1970, or -1 before 1970. */
long qt_mktime(int *a)
{
	struct tm *tm;
	long y;
	long m;
	long t;

	tm = (struct tm *) a[0];
	if (tm == 0)
		return -1;
	y = tm->tm_year + 1900;
	m = tm->tm_mon;
	if (m >= 12) {
		y = y + m / 12;
		m = m % 12;
	} else if (m < 0) {
		y = y - (11 - m) / 12;
		m = 11 - (11 - m) % 12;
	}
	t = qt_days(y, m + 1, 1) + tm->tm_mday - 1;
	t = t * 86400 + tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec;
	if (t < 0)
		return -1;
	qt_fill(t, tm);
	return t;
}

/* Function: qt_put2
 * Writes a number with at least two digits (zero filled).
 * Parameters: s buffer; v value 0..99 (larger values keep all digits).
 * Returns: Pointer behind the digits. */
char *qt_put2(char *s, int v)
{
	if (v >= 100) {
		s = qt_put2(s, v / 100);
		v = v % 100;
	}
	s[0] = 48 + v / 10;
	s[1] = 48 + v % 10;
	return s + 2;
}

/* Function: qt_name
 * Copies a name out of a table of fixed-width, blank-padded names.
 * Parameters: s buffer; tab table; i index; w entry width; n chars to copy
 *             (0 = up to the padding).
 * Returns: Pointer behind the copied name. */
char *qt_name(char *s, char *tab, int i, int w, int n)
{
	int k;

	tab = tab + i * w;
	for (k = 0; k < w; k++) {
		if (n != 0 && k >= n)
			break;
		if (tab[k] == 32)
			break;
		*s = tab[k];
		s++;
	}
	return s;
}

char *qt_wdays = "Sunday   Monday   Tuesday  WednesdayThursday Friday   Saturday ";
char *qt_months = "January  February March    April    May      June     July     August   SeptemberOctober  November December ";

/* Function: qt_asctime
 * asctime(): "Sun Sep 16 01:03:52 1973\n" for a struct tm.
 * Parameters: a argument frame: const struct tm *.
 * Returns: Pointer to the static result, or 0 for a null pointer. */
char *qt_asctime(int *a)
{
	struct tm *tm;
	char *s;

	tm = (struct tm *) a[0];
	if (tm == 0)
		return 0;
	s = qt_asc;
	s = qt_name(s, qt_wdays, (tm->tm_wday % 7 + 7) % 7, 9, 3);
	*s++ = 32;
	s = qt_name(s, qt_months, (tm->tm_mon % 12 + 12) % 12, 9, 3);
	*s++ = 32;
	if (tm->tm_mday < 10) {
		*s++ = 32;
		*s++ = 48 + tm->tm_mday;
	} else {
		s = qt_put2(s, tm->tm_mday);
	}
	*s++ = 32;
	s = qt_put2(s, tm->tm_hour);
	*s++ = 58;
	s = qt_put2(s, tm->tm_min);
	*s++ = 58;
	s = qt_put2(s, tm->tm_sec);
	*s++ = 32;
	s = qt_put2(s, (tm->tm_year + 1900) / 100);
	s = qt_put2(s, (tm->tm_year + 1900) % 100);
	*s++ = 10;
	*s = 0;
	return qt_asc;
}

/* Function: qt_ctime
 * ctime(): asctime(localtime(t)).
 * Parameters: a argument frame: const time_t *.
 * Returns: Pointer to the static result, or 0. */
char *qt_ctime(int *a)
{
	int f[1];

	if (qt_gmtime(a) == 0)
		return 0;
	f[0] = (int) &qt_tm;
	return qt_asctime(f);
}

/* Function: qt_strftime
 * strftime(): formats a struct tm. Conversions: %a %A %b %B %c %d %H %I %j
 * %m %M %p %S %w %x %X %y %Y %% (C locale); others are copied unchanged.
 * Parameters: a argument frame: buffer, size, format, const struct tm *.
 * Returns: Characters written without the NUL, or 0 when they do not fit. */
long qt_strftime(int *a)
{
	char *out;
	long max;
	char *f;
	struct tm *tm;
	char tmp[40];
	char *t;
	char *e;
	long n;
	int c;
	int h;
	int g[1];

	out = (char *) a[0];
	max = a[1];
	f = (char *) a[2];
	tm = (struct tm *) a[3];
	if (out == 0 || f == 0 || tm == 0 || max <= 0)
		return 0;
	n = 0;
	while (*f != 0) {
		e = tmp;
		if (*f != 37) {                 /* % */
			*e++ = *f;
			f++;
		} else {
			f++;
			c = *f;
			if (c == 0)
				break;
			f++;
			h = tm->tm_hour % 12;
			if (h == 0)
				h = 12;
			if (c == 97)                    /* a */
				e = qt_name(e, qt_wdays, tm->tm_wday % 7, 9, 3);
			else if (c == 65)               /* A */
				e = qt_name(e, qt_wdays, tm->tm_wday % 7, 9, 0);
			else if (c == 98)               /* b */
				e = qt_name(e, qt_months, tm->tm_mon % 12, 9, 3);
			else if (c == 66)               /* B */
				e = qt_name(e, qt_months, tm->tm_mon % 12, 9, 0);
			else if (c == 100)              /* d */
				e = qt_put2(e, tm->tm_mday);
			else if (c == 72)               /* H */
				e = qt_put2(e, tm->tm_hour);
			else if (c == 73)               /* I */
				e = qt_put2(e, h);
			else if (c == 106) {            /* j */
				*e++ = 48 + (tm->tm_yday + 1) / 100;
				e = qt_put2(e, (tm->tm_yday + 1) % 100);
			} else if (c == 109)            /* m */
				e = qt_put2(e, tm->tm_mon + 1);
			else if (c == 77)               /* M */
				e = qt_put2(e, tm->tm_min);
			else if (c == 112) {            /* p */
				*e++ = tm->tm_hour < 12 ? 65 : 80;
				*e++ = 77;
			} else if (c == 83)             /* S */
				e = qt_put2(e, tm->tm_sec);
			else if (c == 119)              /* w */
				*e++ = 48 + tm->tm_wday % 7;
			else if (c == 121)              /* y */
				e = qt_put2(e, tm->tm_year % 100);
			else if (c == 89)               /* Y */
				e = qt_put2(e, tm->tm_year + 1900);
			else if (c == 120) {            /* x: mm/dd/yy */
				e = qt_put2(e, tm->tm_mon + 1);
				*e++ = 47;
				e = qt_put2(e, tm->tm_mday);
				*e++ = 47;
				e = qt_put2(e, tm->tm_year % 100);
			} else if (c == 88) {           /* X: HH:MM:SS */
				e = qt_put2(e, tm->tm_hour);
				*e++ = 58;
				e = qt_put2(e, tm->tm_min);
				*e++ = 58;
				e = qt_put2(e, tm->tm_sec);
			} else if (c == 99) {           /* c: asctime without newline */
				g[0] = (int) tm;
				t = qt_asctime(g);
				while (*t != 0 && *t != 10)
					*e++ = *t++;
			} else if (c == 37)             /* %% */
				*e++ = 37;
			else {
				*e++ = 37;
				*e++ = c;
			}
		}
		t = tmp;
		while (t < e) {
			if (n + 1 >= max)
				return 0;
			out[n] = *t;
			n++;
			t++;
		}
	}
	out[n] = 0;
	return n;
}

/* Function: qt_setime
 * _os_setime(): sets the system clock (F$STime) from a time_t.
 * Parameters: a argument frame: time_t.
 * Returns: 0, or an OS-9 error code. */
int qt_setime(int *a)
{
	struct tm tm;
	long hms;
	long ymd;

	if (a[0] < 0)
		return 187;                     /* E$IllArg */
	qt_fill(a[0], &tm);
	hms = (tm.tm_hour * 65536L) + (tm.tm_min * 256L) + tm.tm_sec;
	ymd = ((tm.tm_year + 1900) * 65536L) + ((tm.tm_mon + 1) * 256L) + tm.tm_mday;
	return _os9_stime(hms, ymd);
}
