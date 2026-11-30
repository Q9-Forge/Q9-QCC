/*-------------------------------------------------------------------------------------------------
 * File:        time_native.c
 *
 * Description: x86 system time: read and set the clock (seconds since 1970-01-01 UTC) and time().
 *              Experimental: not yet validated on the target system.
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
 * 26-11-30| 0.20| Migration: English, neutral wording, headers, named constants            | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <time.h>
#include "q9_x86_svc.h"

extern int q9_trap_block(int *);
extern int errno;

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_getime
 * Description: Read the system time.
 * Parameter:   time_t *seconds                       receives the seconds since 1970-01-01 UTC
 *              unsigned int *ticks                   receives the ticks
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_getime(time_t *seconds, unsigned int *ticks)
{
	unsigned int block[5];
	int error;

	if (!seconds || !ticks)
		return -1;
	block[0] = Q9_HDR_TIME;
	block[1] = 0;
	block[2] = Q9_BLK_TIME;
	block[3] = 0;
	block[4] = 0;
	error = q9_trap_block((int *)block);
	if (!error) {
		*seconds = block[3];
		*ticks = block[4];
	}
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    time
 * Description: Return the current time.
 * Parameter:   time_t *output                        also receives the time if not 0
 * Return:      time_t                                seconds since 1970-01-01 UTC, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
time_t time(time_t *output)
{
	time_t seconds;
	unsigned int ticks;
	int error;

	error = _os_getime(&seconds, &ticks);
	if (error) {
		errno = error;
		return -1;
	}
	if (output)
		*output = seconds;
	return seconds;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_setime
 * Description: Set the system time.
 * Parameter:   unsigned int seconds                  seconds since 1970-01-01 UTC
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_setime(unsigned int seconds)
{
	unsigned int block[4];

	block[0] = Q9_HDR_STIME;
	block[1] = 0;
	block[2] = Q9_BLK_WORD;
	block[3] = seconds;
	return q9_trap_block((int *)block);
}
