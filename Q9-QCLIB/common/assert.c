/*-------------------------------------------------------------------------------------------------
 * File:        assert.c
 *
 * Description: Failure handler of the assert macro (assert.h), shared by all CPUs.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    _q9_assert_fail
 * Description: Report a failed assertion on stderr ("Assertion failed: <condition>, file <file>,
 *              line <line>") and end the program abnormally with abort().
 * Parameter:   const char *expression                text of the condition
 *              const char *file                      source file (__FILE__)
 *              int line                              source line (__LINE__)
 * Return:      int                                   does not return (int for the macro only)
 *-------------------------------------------------------------------------------------------------*/
int _q9_assert_fail(const char *expression, const char *file, int line)
{
	fprintf(stderr, "Assertion failed: %s, file %s, line %d\n", expression, file, line);
	fflush(stderr);
	abort();
	return 0;
}
