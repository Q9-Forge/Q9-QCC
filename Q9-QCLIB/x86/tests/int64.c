/*-------------------------------------------------------------------------------------------------
 * File:        int64.c
 *
 * Description: 64-bit integers on x86 (long long and unsigned long long, C99): loads, stores,
 *              arithmetic, signed and unsigned division and remainder (also by a divisor of
 *              2^63 or more), shifts, comparisons, widening of unsigned int, a long long function
 *              result and an initialized global. Run by run_backend_semantics.py --int64 under
 *              QEMU; main returns 0, or the number of the failed check.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-08| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
long long ga = 5000000000LL;
unsigned long long gu = 18446744073709551615ULL;
long long arr[3];

/*-------------------------------------------------------------------------------------------------
 * Function:    square
 * Description: A long long parameter and result (through QCC's buffers on x86).
 * Parameter:   long long x                           value
 * Return:      long long                             x * x
 *-------------------------------------------------------------------------------------------------*/
static long long square(long long x)
{
	return x * x;
}

int main(void)
{
	long long a;
	long long b;
	unsigned long long u;
	unsigned int ui;

	a = ga;
	if (a != 5000000000LL)
		return 1;
	b = a + a;
	if (b != 10000000000LL)
		return 2;
	b = a - 7000000000LL;
	if (b != -2000000000LL)
		return 3;
	b = a * 3;
	if (b != 15000000000LL)
		return 4;
	b = -a / 3;
	if (b != -1666666666LL)
		return 5;
	b = -a % 3;
	if (b != -2)
		return 6;
	u = gu;
	if (u / 3 != 6148914691236517205ULL)
		return 7;
	if (u % 10 != 5)
		return 8;
	if (!(u > 5))
		return 9;
	if ((long long)u >= 0)
		return 10;
	if ((u >> 60) != 15)
		return 11;
	b = -8;
	if ((b >> 1) != -4)
		return 12;
	if ((b << 2) != -32)
		return 13;
	ui = 4000000000U;
	b = ui;
	if (b != 4000000000LL)
		return 14;
	u = 0x8000000000000001ULL;
	if (gu / u != 1)
		return 15;
	if (gu % u != 0x7FFFFFFFFFFFFFFEULL)
		return 16;
	if (square(100000) != 10000000000LL)
		return 17;
	arr[1] = -5;
	if (arr[1] * 2 != -10)
		return 18;
	if ((int)(a & 255) != 0)
		return 19;
	a = 1;
	a <<= 40;
	if (a != 1099511627776LL)
		return 20;
	if (~0LL != -1)
		return 21;
	if (-1 < 0ULL)
		return 22;
	return 0;
}
