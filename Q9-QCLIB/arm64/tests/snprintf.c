/*-------------------------------------------------------------------------------------------------
 * File:        snprintf.c
 *
 * Description: ARM64 runtime checks for snprintf and vsnprintf bounds and return values.
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Add snprintf and vsnprintf boundary checks                                | lucy
 * 26-12-07| 0.11| Include stdarg.h, so the host oracle of tests/run_qemu.py builds it      | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stddef.h>
#include <string.h>
#include <stdarg.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    check_vsnprintf
 * Description: Call vsnprintf with a va_list created by a variadic function.
 * Parameter:   char *buf                             destination buffer
 *              size_t size                           destination size
 *              const char *fmt                       format string
 *              ...                                   conversion arguments
 * Return:      int                                    total formatted length
 *-------------------------------------------------------------------------------------------------*/
static int check_vsnprintf(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Verify format length, truncation, terminators and canary bytes.
 * Parameter:   void
 * Return:      int                                    zero on success
 *-------------------------------------------------------------------------------------------------*/
int main(void)
{
	char guard[5];
	char one[2];
	char full[32];
	char out[32];
	int ok;
	int n;

	ok = 1;
	n = snprintf((char *)0, 0, "%d-%u-%x-%s-%c-%%", -7, 9u, 42u, "ok", 'Z');
	if (n != 14)
		ok = 0;
	n = snprintf(full, sizeof(full), "%d-%u-%x-%s-%c-%%", -7, 9u, 42u, "ok", 'Z');
	if (n != 14 || strcmp(full, "-7-9-2a-ok-Z-%") != 0)
		ok = 0;
	guard[4] = '#';
	n = snprintf(guard, 4, "abcdef");
	if (n != 6 || guard[0] != 'a' || guard[1] != 'b' || guard[2] != 'c' ||
	    guard[3] != 0 || guard[4] != '#')
		ok = 0;
	one[0] = 'x';
	one[1] = '#';
	n = snprintf(one, 1, "abc");
	if (n != 3 || one[0] != 0 || one[1] != '#')
		ok = 0;
	n = check_vsnprintf(out, sizeof(out), "%d-%u-%x-%s-%c-%%",
			    -7, 9u, 42u, "ok", 'Z');
	if (n != 14 || strcmp(out, "-7-9-2a-ok-Z-%") != 0)
		ok = 0;
	n = check_vsnprintf((char *)0, 0, "%d", 42);
	if (n != 2)
		ok = 0;
	guard[4] = '#';
	n = check_vsnprintf(guard, 4, "value=%d", 42);
	if (n != 8 || guard[0] != 'v' || guard[1] != 'a' || guard[2] != 'l' ||
	    guard[3] != 0 || guard[4] != '#')
		ok = 0;
	one[0] = 'x';
	one[1] = '#';
	n = check_vsnprintf(one, 1, "%d", 42);
	if (n != 2 || one[0] != 0 || one[1] != '#')
		ok = 0;
	if (ok)
		puts("SNPRINTF PASS");
	else
		puts("SNPRINTF FAIL");
	return ok ? 0 : 1;
}
