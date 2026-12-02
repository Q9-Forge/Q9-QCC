/*-------------------------------------------------------------------------------------------------
 * File:        time.c
 *
 * Description: C89 time conversion shared by all CPUs: gmtime, localtime, mktime, asctime, ctime,
 *              strftime, and the calendar helpers q9_time_days and q9_time_fill. time() and setting
 *              the clock depend on the system and are in the CPU directories.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version, from the 68k extra_ctime.c with ordinary prototypes     | cla
 *---------+-----+--------------------------------------------------------------------------+------
 *
 * Notes:
 *   - time_t counts seconds since 1970-01-01 00:00:00.
 *   - The system has no time zone: localtime() equals gmtime(), tm_isdst is 0.
 *   - Calendar conversion: civil date <-> day number with the 400-year cycle, all intermediate
 *     values positive for dates after 0000-03-01.
 *   - The results of gmtime/localtime/asctime/ctime are globals (one static result, as in C89);
 *     on 68k the library is built with -remotedata, so they are per process.
 */
#include <time.h>

struct tm q9_time_tm;           /* result of gmtime/localtime */
char q9_time_text[32];          /* result of asctime/ctime */

/* Function: q9_time_days
 * Day number since 1970-01-01 of a civil date.
 * Parameters: y year; m month 1..12; d day 1..31.
 * Returns: Day number (negative before 1970). */
long q9_time_days(long y, long m, long d)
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

/* Function: q9_time_fill
 * Fills a struct tm from seconds since 1970 (t >= 0).
 * Parameters: t time; tm result.
 * Returns: Nothing. */
void q9_time_fill(long t, struct tm *tm)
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
	tm->tm_yday = days - q9_time_days(y, 1, 1);
	tm->tm_isdst = 0;
}

/* Function: qt_gmtime
 * gmtime()/localtime(): broken-down time of a time_t.
 * Parameters: p time.
 * Returns: Pointer to the static result, or 0 for a null or negative time. */
struct tm *gmtime(const time_t *p)
{
	if (p == 0 || *p < 0)
		return 0;
	q9_time_fill(*p, &q9_time_tm);
	return &q9_time_tm;
}

/* Function: qt_mktime
 * mktime(): normalises a struct tm and converts it to a time_t.
 * Parameters: tm broken-down time (normalised in place).
 * Returns: Seconds since 1970, or -1 before 1970. */
time_t mktime(struct tm *tm)
{
	long y;
	long m;
	long t;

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
	t = q9_time_days(y, m + 1, 1) + tm->tm_mday - 1;
	t = t * 86400 + tm->tm_hour * 3600L + tm->tm_min * 60L + tm->tm_sec;
	if (t < 0)
		return -1;
	q9_time_fill(t, tm);
	return t;
}

/* Function: q9_time_put2
 * Writes a number with at least two digits (zero filled).
 * Parameters: s buffer; v value 0..99 (larger values keep all digits).
 * Returns: Pointer behind the digits. */
char *q9_time_put2(char *s, int v)
{
	if (v >= 100) {
		s = q9_time_put2(s, v / 100);
		v = v % 100;
	}
	s[0] = 48 + v / 10;
	s[1] = 48 + v % 10;
	return s + 2;
}

/* Function: q9_time_name
 * Copies a name out of a table of fixed-width, blank-padded names.
 * Parameters: s buffer; tab table; i index; w entry width; n chars to copy
 *             (0 = up to the padding).
 * Returns: Pointer behind the copied name. */
char *q9_time_name(char *s, char *tab, int i, int w, int n)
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

char *q9_time_wdays = "Sunday   Monday   Tuesday  WednesdayThursday Friday   Saturday ";
char *q9_time_months = "January  February March    April    May      June     July     August   SeptemberOctober  November December ";

/* Function: qt_asctime
 * asctime(): "Sun Sep 16 01:03:52 1973\n" for a struct tm.
 * Parameters: tm broken-down time.
 * Returns: Pointer to the static result, or 0 for a null pointer. */
char *asctime(const struct tm *tm)
{
	char *s;

	if (tm == 0)
		return 0;
	s = q9_time_text;
	s = q9_time_name(s, q9_time_wdays, (tm->tm_wday % 7 + 7) % 7, 9, 3);
	*s++ = 32;
	s = q9_time_name(s, q9_time_months, (tm->tm_mon % 12 + 12) % 12, 9, 3);
	*s++ = 32;
	if (tm->tm_mday < 10) {
		*s++ = 32;
		*s++ = 48 + tm->tm_mday;
	} else {
		s = q9_time_put2(s, tm->tm_mday);
	}
	*s++ = 32;
	s = q9_time_put2(s, tm->tm_hour);
	*s++ = 58;
	s = q9_time_put2(s, tm->tm_min);
	*s++ = 58;
	s = q9_time_put2(s, tm->tm_sec);
	*s++ = 32;
	s = q9_time_put2(s, (tm->tm_year + 1900) / 100);
	s = q9_time_put2(s, (tm->tm_year + 1900) % 100);
	*s++ = 10;
	*s = 0;
	return q9_time_text;
}

/* Function: qt_ctime
 * ctime(): asctime(localtime(t)).
 * Parameters: p time.
 * Returns: Pointer to the static result, or 0. */
char *ctime(const time_t *p)
{
	if (gmtime(p) == 0)
		return 0;
	return asctime(&q9_time_tm);
}

/* Function: qt_strftime
 * strftime(): formats a struct tm. Conversions: %a %A %b %B %c %d %H %I %j
 * %m %M %p %S %w %x %X %y %Y %% (C locale); others are copied unchanged.
 * Parameters: out buffer; max its size; f format; tm broken-down time.
 * Returns: Characters written without the NUL, or 0 when they do not fit. */
size_t strftime(char *out, size_t max, const char *f, const struct tm *tm)
{
	char tmp[40];
	char *t;
	char *e;
	long n;
	int c;
	int h;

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
				e = q9_time_name(e, q9_time_wdays, tm->tm_wday % 7, 9, 3);
			else if (c == 65)               /* A */
				e = q9_time_name(e, q9_time_wdays, tm->tm_wday % 7, 9, 0);
			else if (c == 98)               /* b */
				e = q9_time_name(e, q9_time_months, tm->tm_mon % 12, 9, 3);
			else if (c == 66)               /* B */
				e = q9_time_name(e, q9_time_months, tm->tm_mon % 12, 9, 0);
			else if (c == 100)              /* d */
				e = q9_time_put2(e, tm->tm_mday);
			else if (c == 72)               /* H */
				e = q9_time_put2(e, tm->tm_hour);
			else if (c == 73)               /* I */
				e = q9_time_put2(e, h);
			else if (c == 106) {            /* j */
				*e++ = 48 + (tm->tm_yday + 1) / 100;
				e = q9_time_put2(e, (tm->tm_yday + 1) % 100);
			} else if (c == 109)            /* m */
				e = q9_time_put2(e, tm->tm_mon + 1);
			else if (c == 77)               /* M */
				e = q9_time_put2(e, tm->tm_min);
			else if (c == 112) {            /* p */
				*e++ = tm->tm_hour < 12 ? 65 : 80;
				*e++ = 77;
			} else if (c == 83)             /* S */
				e = q9_time_put2(e, tm->tm_sec);
			else if (c == 119)              /* w */
				*e++ = 48 + tm->tm_wday % 7;
			else if (c == 121)              /* y */
				e = q9_time_put2(e, tm->tm_year % 100);
			else if (c == 89)               /* Y */
				e = q9_time_put2(e, tm->tm_year + 1900);
			else if (c == 120) {            /* x: mm/dd/yy */
				e = q9_time_put2(e, tm->tm_mon + 1);
				*e++ = 47;
				e = q9_time_put2(e, tm->tm_mday);
				*e++ = 47;
				e = q9_time_put2(e, tm->tm_year % 100);
			} else if (c == 88) {           /* X: HH:MM:SS */
				e = q9_time_put2(e, tm->tm_hour);
				*e++ = 58;
				e = q9_time_put2(e, tm->tm_min);
				*e++ = 58;
				e = q9_time_put2(e, tm->tm_sec);
			} else if (c == 99) {           /* c: asctime without newline */
				t = asctime(tm);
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

/* Function: localtime
 * localtime(): the same as gmtime, the system has no time zone.
 * Parameters: p time.
 * Returns: Pointer to the static result, or 0 for a null or negative time. */
struct tm *localtime(const time_t *p)
{
	return gmtime(p);
}
