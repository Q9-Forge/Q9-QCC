/*-------------------------------------------------------------------------------------------------
 * File:        snprintf.c
 *
 * Description: Compare bounded formatting results on the host and the Q9 68k runtime.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Add snprintf and vsnprintf boundary checks                                | lucy
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stddef.h>
#include <string.h>

#ifdef _Q9
static int check_vsnprintf(char *dst, size_t size, const char *fmt, int value,
			   unsigned int uvalue, unsigned int xvalue, char *text, int ch)
{
	int args[5];
	args[0] = value;
	args[1] = (int)uvalue;
	args[2] = (int)xvalue;
	args[3] = (int)text;
	args[4] = ch;
	return vsnprintf(dst, size, fmt, args);
}
#else
#include <stdarg.h>
static int check_vsnprintf(char *dst, size_t size, const char *fmt, ...)
{
	va_list args;
	int n;
	va_start(args, fmt);
	n = vsnprintf(dst, size, fmt, args);
	va_end(args);
	return n;
}
#endif

int main(void)
{
	char buf[32];
	char full[32];
	char guard[5];
	char one[2];
	int n;
	int ok;

	ok = 1;
	n = snprintf(0, 0, "%d-%u-%x-%s-%c-%%", -7, 9u, 42u, "ok", 'Z');
	if (n != 14)
		ok = 0;
	n = snprintf(full, sizeof(full), "%d-%u-%x-%s-%c-%%", -7, 9u, 42u, "ok", 'Z');
	if (n != 14 || strcmp(full, "-7-9-2a-ok-Z-%") != 0)
		ok = 0;
	n = snprintf(guard, 4, "abcdef");
	guard[4] = '#';
	if (n != 6 || guard[0] != 'a' || guard[1] != 'b' || guard[2] != 'c' ||
	    guard[3] != 0 || guard[4] != '#')
		ok = 0;
	one[0] = 'x';
	one[1] = '#';
	n = snprintf(one, 1, "abc");
	if (n != 3 || one[0] != 0 || one[1] != '#')
		ok = 0;
	n = snprintf(0, 0, "%s", "length");
	if (n != 6)
		ok = 0;
	n = check_vsnprintf(buf, sizeof(buf), "%d-%u-%x-%s-%c-%%",
			    -7, 9u, 42u, "ok", 'Z');
	if (n != 14 || strcmp(buf, "-7-9-2a-ok-Z-%") != 0)
		ok = 0;
	n = check_vsnprintf(0, 0, "%d", 42, 0u, 0u, "", 0);
	if (n != 2)
		ok = 0;
	guard[4] = '#';
	n = check_vsnprintf(guard, 4, "value=%d", 42, 0u, 0u, "", 0);
	if (n != 8 || guard[0] != 'v' || guard[1] != 'a' || guard[2] != 'l' ||
	    guard[3] != 0 || guard[4] != '#')
		ok = 0;
	one[0] = 'x';
	one[1] = '#';
	n = check_vsnprintf(one, 1, "%d", 42, 0u, 0u, "", 0);
	if (n != 2 || one[0] != 0 || one[1] != '#')
		ok = 0;
	printf("CASE snprintf %d %d %d %d\n", ok, guard[3] == 0, one[0] == 0,
	       guard[4] == '#' && one[1] == '#');
	printf("CASE done\n");
	return ok ? 0 : 1;
}
