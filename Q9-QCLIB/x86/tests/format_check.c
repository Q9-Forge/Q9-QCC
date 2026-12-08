/*-------------------------------------------------------------------------------------------------
 * File:        format_check.c
 *
 * Description: Host check of the printf core in src/format.c: vsnprintf with argument cells as
 *              the x86 adapters pass them (a long long takes two cells, the low word first),
 *              bounded output and the C99 length modifiers hh, h, ll, j, z and t. Built with the
 *              names of the library renamed, so the host C library stays untouched:
 *                cc -std=c89 -Wall -Wextra -Werror -Wno-int-to-pointer-cast \
 *                   -Dvsnprintf=q9t_vsnprintf -Dfputc=q9t_fputc \
 *                   src/format.c tests/format_check.c -o /tmp/q9-format-check
 *              Arguments are numbers only: a pointer does not fit into an int cell on a 64-bit
 *              host (hence -Wno-int-to-pointer-cast for the cell-to-pointer casts of %s).
 * Owner:       afoe / cla
 * Version:     0.12
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version                                                          | ada
 * 26-12-08| 0.11| %ju, %jx and %jo read one cell (uintmax_t has 32 bits on x86)           | ada
 * 26-12-08| 0.12| %ju, %jx and %jo read two cells (uintmax_t is unsigned long long)        | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <string.h>

/* No <stdio.h>: the host header may define vsnprintf and fputc as macros or with other types. */
extern int printf(const char *, ...);

int vsnprintf(char *dst, unsigned int size, const char *fmt, int *args);

/*-------------------------------------------------------------------------------------------------
 * Function:    fputc
 * Description: Stream output of the library; vsnprintf never reaches it.
 * Parameter:   int c                                 character
 *              int *stream                           stream (unused)
 * Return:      int                                   -1: a call is an error of the check
 *-------------------------------------------------------------------------------------------------*/
int fputc(int c, int *stream)
{
	(void)c;
	(void)stream;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_standard_stream
 * Description: Standard stream of the library, replaced by a dummy.
 * Parameter:   int n                                 stream number
 * Return:      int *                                 dummy stream
 *-------------------------------------------------------------------------------------------------*/
int *q9_standard_stream(int n)
{
	static int dummy[3];

	return &dummy[n];
}

static int failures;

/*-------------------------------------------------------------------------------------------------
 * Function:    expect
 * Description: Compare one result with the expected text and length.
 * Parameter:   int line                              source line of the case
 *              int n                                 returned length
 *              const char *got                       produced text
 *              int want_n                            expected length
 *              const char *want                      expected text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void expect(int line, int n, const char *got, int want_n, const char *want)
{
	if (n != want_n || strcmp(got, want) != 0) {
		printf("FAIL line %d: %d [%s], expected %d [%s]\n", line, n, got, want_n, want);
		++failures;
	}
}

int main(void)
{
	char b[64];
	char guard[8];
	int a[8];
	int n;

	a[0] = 255; a[1] = 128; a[2] = 257; a[3] = 511; a[4] = 0x1AB; a[5] = 520;
	n = vsnprintf(b, sizeof(b), "%hhd %hhi %hhu %hhx %hhX %hho", a);
	expect(__LINE__, n, b, 18, "-1 -128 1 ff AB 10");

	a[0] = 65535; a[1] = 65537; a[2] = 0x2ABCD;
	n = vsnprintf(b, sizeof(b), "%hd %hu %hX", a);
	expect(__LINE__, n, b, 9, "-1 1 ABCD");

	a[0] = (int)4000000000U; a[1] = -5; a[2] = 48879;
	n = vsnprintf(b, sizeof(b), "%zu %td %08zx", a);
	expect(__LINE__, n, b, 22, "4000000000 -5 0000beef");

	/* -1234567890123 = 0xFFFFFEE08E04FB35: low word first */
	a[0] = (int)0x8E04FB35U; a[1] = (int)0xFFFFFEE0U; a[2] = 7;
	n = vsnprintf(b, sizeof(b), "%lld|%d", a);
	expect(__LINE__, n, b, 16, "-1234567890123|7");

	a[0] = 0; a[1] = (int)0x80000000U;
	n = vsnprintf(b, sizeof(b), "%lli", a);
	expect(__LINE__, n, b, 20, "-9223372036854775808");

	a[0] = -1; a[1] = 0x7FFFFFFF;
	n = vsnprintf(b, sizeof(b), "%jd", a);
	expect(__LINE__, n, b, 19, "9223372036854775807");

	/* uintmax_t is unsigned long long: two cells each, the low word first */
	a[0] = 42; a[1] = 0; a[2] = 255; a[3] = 0; a[4] = 8; a[5] = 0; a[6] = 7;
	n = vsnprintf(b, sizeof(b), "%ju|%jx|%jo|%u", a);
	expect(__LINE__, n, b, 10, "42|ff|10|7");

	a[0] = (int)0x89ABCDEFU; a[1] = 0x01234567;
	a[2] = (int)0x89ABCDEFU; a[3] = 0x01234567;
	n = vsnprintf(b, sizeof(b), "%llx %#llX", a);
	expect(__LINE__, n, b, 33, "123456789abcdef 0X123456789ABCDEF");

	a[0] = 705032704; a[1] = 1;           /* 5000000000 */
	a[2] = 0; a[3] = 16;                  /* 68719476736 = 2^36 */
	n = vsnprintf(b, sizeof(b), "%llu %llo", a);
	expect(__LINE__, n, b, 24, "5000000000 1000000000000");

	a[0] = -42; a[1] = -1;
	a[2] = -42; a[3] = -1;
	n = vsnprintf(b, sizeof(b), "[%8lld] [%-6lld]", a);
	expect(__LINE__, n, b, 19, "[     -42] [-42   ]");

	a[0] = 0; a[1] = 0;
	a[2] = 0; a[3] = 0;
	n = vsnprintf(b, sizeof(b), "%lld %.0lld|", a);
	expect(__LINE__, n, b, 3, "0 |");

	/* bounded output */
	a[0] = 1234567890;
	memset(guard, '#', sizeof(guard));
	n = vsnprintf(guard, 6, "%d", a);
	expect(__LINE__, n, guard, 10, "12345");
	if (guard[6] != '#')
		++failures;
	n = vsnprintf((char *)0, 0, "%d", a);
	expect(__LINE__, n, "", 10, "");
	guard[0] = 'x';
	n = vsnprintf(guard, 1, "%d", a);
	expect(__LINE__, n, guard, 10, "");
	n = vsnprintf(b, sizeof(b), "100%%", a);
	expect(__LINE__, n, b, 4, "100%");

	/* floating point is refused, so no argument is skipped silently */
	n = vsnprintf(b, sizeof(b), "%f", a);
	if (n != -1)
		++failures;

	if (failures) {
		printf("format_check: %d failures\n", failures);
		return 1;
	}
	printf("format_check: OK\n");
	return 0;
}
