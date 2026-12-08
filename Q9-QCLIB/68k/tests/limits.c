/*-------------------------------------------------------------------------------------------------
 * File:        limits.c
 * Description: Compare QCC with the host compiler for forms that QCC rejected before 2026-12-08:
 *              floating-point literals with the suffixes f/F/l/L and with a leading dot, string
 *              literals longer than 256 bytes (global and local arrays, pointers, sizeof), and an
 *              array of pointers indexed twice ("u[i][j]", KNOWN_BUGS 37).
 *              Usage: bash tests/libc68k.sh tests/limits.c (68k)
 *                     python3 ../arm64/tests/run_qemu.py tests/limits.c (ARM64)
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-08| 0.10| Initial version                                                          | ada
 * 26-12-08| 0.11| u[i][j] as an assignment target, also with += and *=                     | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>

/* 600 characters, written as adjacent literals */
#define LONG600 \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz" \
	"abcdefghijklmnopqrstuvwxyzab"

double gdot = .25;
float gsuffix = 1.5f;
double gtab[3] = { .5, 2.5f, 1e1L };
char glong[700] = LONG600;
char gopen[] = LONG600;
const char *gwords[3] = { "alpha", "beta", "gamma" };
int grow0[2] = { 7, 8 };
int grow1[2] = { 9, 10 };
int *grows[2] = { grow0, grow1 };

/*-------------------------------------------------------------------------------------------------
 * Function:    milli
 * Description: A double as an integer number of thousandths (no %f needed).
 * Parameter:   double d                              value
 * Return:      int                                   d * 1000, truncated
 *-------------------------------------------------------------------------------------------------*/
static int milli(double d)
{
	return (int)(d * 1000.0);
}

int main(void)
{
	double d;
	float f;
	char llong[620] = LONG600;
	const char *plong;
	const char *u[2];
	int i;

	d = .125;
	f = 0.1f;
	printf("CASE floats %d %d %d %d %d\n", milli(d), milli(gdot), milli(gsuffix), milli(gtab[0]), milli(gtab[2]));
	d = d + 1.5e1f + 2.0L + .5e1;
	printf("CASE fexpr %d %d %d\n", milli(d), f == 0.1f, f == 0.1);
	plong = LONG600;
	printf("CASE strings %d %d %d %d %d %d\n", (int)sizeof(LONG600), (int)sizeof(gopen),
	       glong[599], llong[598], plong[597], glong[600]);
	printf("CASE strlen %d %d %d\n", (int)strlen(glong), (int)strlen(llong), (int)strlen(plong));
	u[0] = "xy";
	u[1] = "zw";
	i = 1;
	printf("CASE ptrarr %d %d %d %d %d\n", u[1][0], u[i][1], gwords[0][2], gwords[i + 1][4], grows[1][1] + grows[0][0]);
	{
		int la[2];
		int *lp[1];
		char cbuf[4];
		char *cp[1];

		lp[0] = la;
		la[1] = 0;
		cp[0] = cbuf;
		grows[1][0] = 5;
		grows[i][1] += 3;
		grows[0][1] *= 4;
		lp[0][1] = 9;
		lp[0][i] += 1;
		cp[0][2] = 65;
		printf("CASE ptrset %d %d %d %d %d\n", grow1[0], grow1[1], grow0[1], la[1], cbuf[2]);
	}
	printf("CASE done\n");
	return 0;
}
