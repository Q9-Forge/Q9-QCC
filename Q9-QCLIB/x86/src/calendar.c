/*-------------------------------------------------------------------------------------------------
 * File:        calendar.c
 *
 * Description: Gregorian calendar arithmetic for the x86 C library on a signed 32-bit time_t
 *              (seconds since 1970-01-01): gmtime, localtime (UTC until time zones exist),
 *              mktime.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <time.h>

#define Q9_DAY_SECONDS 86400L

struct tm q9_calendar_result;

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_is_leap
 * Description: Test for a leap year.
 * Parameter:   int year                              full year
 * Return:      int                                   nonzero for a leap year
 *-------------------------------------------------------------------------------------------------*/
static int q9_is_leap(int year)
{
	return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_month_days
 * Description: Number of days of a month.
 * Parameter:   int year                              full year
 *              int month                             0..11
 * Return:      int                                   28..31
 *-------------------------------------------------------------------------------------------------*/
static int q9_month_days(int year, int month)
{
	if (month == 1)
		return q9_is_leap(year) ? 29 : 28;
	if (month == 3 || month == 5 || month == 8 || month == 10)
		return 30;
	return 31;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    gmtime
 * Description: Convert a time value to calendar fields (UTC). Negative values count back from
 *              1970.
 * Parameter:   const time_t *value                   seconds since 1970-01-01
 * Return:      struct tm *                           static result, or 0
 *-------------------------------------------------------------------------------------------------*/
struct tm *gmtime(const time_t *value)
{
	long days, seconds, original;
	int year = 1970, month = 0, length, yday;

	if (!value)
		return (struct tm *)0;
	days = *value / Q9_DAY_SECONDS;
	seconds = *value % Q9_DAY_SECONDS;
	if (seconds < 0) {
		seconds += Q9_DAY_SECONDS;
		--days;
	}
	original = days;
	if (days < 0) {
		do {
			--year;
			days += q9_is_leap(year) ? 366 : 365;
		} while (days < 0);
	} else {
		length = q9_is_leap(year) ? 366 : 365;
		while (days >= length) {
			days -= length;
			++year;
			length = q9_is_leap(year) ? 366 : 365;
		}
	}
	yday = days;
	length = q9_month_days(year, month);
	while (days >= length) {
		days -= length;
		++month;
		length = q9_month_days(year, month);
	}
	q9_calendar_result.tm_year = year - 1900;
	q9_calendar_result.tm_mon = month;
	q9_calendar_result.tm_mday = days + 1;
	q9_calendar_result.tm_hour = seconds / 3600;
	q9_calendar_result.tm_min = (seconds % 3600) / 60;
	q9_calendar_result.tm_sec = seconds % 60;
	q9_calendar_result.tm_yday = yday;
	q9_calendar_result.tm_wday = (original + 4) % 7;
	if (q9_calendar_result.tm_wday < 0)
		q9_calendar_result.tm_wday += 7;
	q9_calendar_result.tm_isdst = 0;
	return &q9_calendar_result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    localtime
 * Description: Convert a time value to local calendar fields (currently UTC).
 * Parameter:   const time_t *value                   seconds since 1970-01-01
 * Return:      struct tm *                           static result, or 0
 *-------------------------------------------------------------------------------------------------*/
struct tm *localtime(const time_t *value)
{
	return gmtime(value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    mktime
 * Description: Convert calendar fields to a time value and normalize the fields. The input is
 *              bounded so
 *              the intermediate arithmetic cannot overflow; the result covers the full signed
 *              32-bit range.
 * Parameter:   struct tm *value                      calendar fields, normalized on return
 * Return:      time_t                                seconds since 1970-01-01, or -1 if out of range
 *-------------------------------------------------------------------------------------------------*/
time_t mktime(struct tm *value)
{
	int year, month, i;
	long days = 0, seconds;
	time_t result;
	struct tm *normalized;

	if (!value)
		return -1;
	if (value->tm_year < 0 || value->tm_year > 200 || value->tm_mon < -120 || value->tm_mon > 120 ||
	    value->tm_mday < -100000 || value->tm_mday > 100000 ||
	    value->tm_hour < -10000 || value->tm_hour > 10000 ||
	    value->tm_min < -1000000 || value->tm_min > 1000000 ||
	    value->tm_sec < -1000000 || value->tm_sec > 1000000)
		return -1;
	year = value->tm_year + 1900;
	month = value->tm_mon;
	while (month < 0) {
		month += 12;
		--year;
	}
	while (month > 11) {
		month -= 12;
		++year;
	}
	if (year >= 1970)
		for (i = 1970; i < year; ++i)
			days += q9_is_leap(i) ? 366 : 365;
	else
		for (i = year; i < 1970; ++i)
			days -= q9_is_leap(i) ? 366 : 365;
	for (i = 0; i < month; ++i)
		days += q9_month_days(year, i);
	days += value->tm_mday - 1;
	seconds = value->tm_hour * 3600L + value->tm_min * 60L + value->tm_sec;
	days += seconds / Q9_DAY_SECONDS;
	seconds %= Q9_DAY_SECONDS;
	if (seconds < 0) {
		seconds += Q9_DAY_SECONDS;
		--days;
	}
	/* Limits of the signed 32-bit range: 1901-12-13 20:45:52 .. 2038-01-19 03:14:07 */
	if (days < -24856L || days > 24855L)
		return -1;
	if (days == 24855L && seconds > 11647L)
		return -1;
	if (days == -24856L) {
		if (seconds < 74752L)
			return -1;
		result = (long)0x80000000U + (seconds - 74752L);
	} else
		result = days * Q9_DAY_SECONDS + seconds;
	normalized = gmtime(&result);
	/* Field by field: the frontend has no struct assignment. */
	value->tm_year = normalized->tm_year;
	value->tm_mon = normalized->tm_mon;
	value->tm_mday = normalized->tm_mday;
	value->tm_hour = normalized->tm_hour;
	value->tm_min = normalized->tm_min;
	value->tm_sec = normalized->tm_sec;
	value->tm_wday = normalized->tm_wday;
	value->tm_yday = normalized->tm_yday;
	value->tm_isdst = 0;
	return result;
}
