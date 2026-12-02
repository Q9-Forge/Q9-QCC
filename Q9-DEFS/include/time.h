/*-------------------------------------------------------------------------------------------------
 * File:        time.h
 *
 * Description: Declare calendar and clock interfaces for the target runtime.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document file purpose and edition history                                 | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
/* On the target, time_t counts seconds since 1970. The x86 runtime uses UTC. */
#ifndef Q9_TIME_H
#define Q9_TIME_H

#include <stddef.h>
#include <types.h>

typedef long time_t;

struct tm {
	int tm_sec;
	int tm_min;
	int tm_hour;
	int tm_mday;
	int tm_mon;
	int tm_year;
	int tm_wday;
	int tm_yday;
	int tm_isdst;
};

extern error_code _os_getime(time_t *, u_int32 *);
extern error_code _os_setime(u_int32 time);
extern time_t time(time_t*);
extern long clock(void);
extern double difftime(time_t, time_t);
extern struct tm* localtime(const time_t*);
extern struct tm* gmtime(const time_t*);
extern time_t mktime(struct tm*);
extern char* asctime(const struct tm*);
extern char* ctime(const time_t*);
extern size_t strftime(char*, size_t, const char*, const struct tm*);

#endif
