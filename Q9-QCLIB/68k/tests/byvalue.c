/*-------------------------------------------------------------------------------------------------
 * File:        byvalue.c
 * Description: Compare QCC with the host compiler for long long and double parameters and
 *              results, which QCC passes by value since KNOWN_BUGS 32 was fixed: every position
 *              of an 8-byte value in the d0:d1 window and on the stack, mixed with int arguments,
 *              recursion, nested calls, function pointers, float parameters, and a function
 *              without return statement.
 *              Usage: bash tests/libc68k.sh tests/byvalue.c (68k)
 *                     python3 ../arm64/tests/run_qemu.py tests/byvalue.c (ARM64)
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
#include <stdio.h>
#include <stdlib.h>

typedef double (*DblFn)(double);
typedef long long (*LlFn)(long long, int);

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

/*-------------------------------------------------------------------------------------------------
 * Function:    hi
 * Description: Upper 32 bits of a long long.
 * Parameter:   long long v                           value
 * Return:      int                                   upper half
 *-------------------------------------------------------------------------------------------------*/
static int hi(long long v)
{
	return (int)(v >> 32);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    lo
 * Description: Lower 32 bits of a long long.
 * Parameter:   long long v                           value
 * Return:      int                                   lower half
 *-------------------------------------------------------------------------------------------------*/
static int lo(long long v)
{
	return (int)(v & 0xFFFFFFFFLL);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q_only
 * Description: One long long in d0:d1 and back.
 * Parameter:   long long a                           value
 * Return:      long long                             a * 3 + 1
 *-------------------------------------------------------------------------------------------------*/
static long long q_only(long long a)
{
	return a * 3 + 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    i_q
 * Description: int in d0, the long long no longer fits and goes onto the stack.
 * Parameter:   int i                                 first
 *              long long a                           second
 * Return:      long long                             a - i
 *-------------------------------------------------------------------------------------------------*/
static long long i_q(int i, long long a)
{
	return a - i;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q_i
 * Description: long long in d0:d1, the int behind it on the stack.
 * Parameter:   long long a                           first
 *              int i                                 second
 * Return:      long long                             a * i
 *-------------------------------------------------------------------------------------------------*/
static long long q_i(long long a, int i)
{
	return a * i;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    i_i_q_i
 * Description: Two ints in d0/d1, then a long long and an int on the stack.
 * Parameter:   int a                                 first
 *              int b                                 second
 *              long long c                           third
 *              int d                                 fourth
 * Return:      long long                             a + b + c + d
 *-------------------------------------------------------------------------------------------------*/
static long long i_i_q_i(int a, int b, long long c, int d)
{
	return a + b + c + d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q_q_q
 * Description: Three long longs: the first in d0:d1, the others on the stack.
 * Parameter:   long long a                           first
 *              long long b                           second
 *              long long c                           third
 * Return:      long long                             a - b + c
 *-------------------------------------------------------------------------------------------------*/
static long long q_q_q(long long a, long long b, long long c)
{
	return a - b + c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_d
 * Description: Two doubles.
 * Parameter:   double x                              first
 *              double y                              second
 * Return:      double                                x / y
 *-------------------------------------------------------------------------------------------------*/
static double d_d(double x, double y)
{
	return x / y;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    i_d_i
 * Description: int in d0, double and int on the stack.
 * Parameter:   int a                                 first
 *              double x                              second
 *              int b                                 third
 * Return:      double                                a * x + b
 *-------------------------------------------------------------------------------------------------*/
static double i_d_i(int a, double x, int b)
{
	return a * x + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    mixed
 * Description: double, long long, int, double: only the first fits into d0:d1.
 * Parameter:   double x                              first
 *              long long q                           second
 *              int i                                 third
 *              double y                              fourth
 * Return:      double                                x + q + i + y
 *-------------------------------------------------------------------------------------------------*/
static double mixed(double x, long long q, int i, double y)
{
	return x + (double)q + i + y;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fact
 * Description: Recursive factorial in long long (each level has its own argument).
 * Parameter:   long long n                           argument
 * Return:      long long                             n!
 *-------------------------------------------------------------------------------------------------*/
static long long fact(long long n)
{
	if (n <= 1)
		return 1;
	return n * fact(n - 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    power
 * Description: Recursive power of a double.
 * Parameter:   double b                              base
 *              int e                                 exponent
 * Return:      double                                b to the power e
 *-------------------------------------------------------------------------------------------------*/
static double power(double b, int e)
{
	if (e == 0)
		return 1.0;
	return b * power(b, e - 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    half
 * Description: Target of a double function pointer.
 * Parameter:   double d                              value
 * Return:      double                                d / 2
 *-------------------------------------------------------------------------------------------------*/
static double half(double d)
{
	return d / 2.0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    shift
 * Description: Target of a long long function pointer.
 * Parameter:   long long v                           value
 *              int n                                 shift count
 * Return:      long long                             v << n
 *-------------------------------------------------------------------------------------------------*/
static long long shift(long long v, int n)
{
	return v << n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fsum
 * Description: float parameters (passed as double).
 * Parameter:   float a                               first
 *              float b                               second
 * Return:      float                                 a + b
 *-------------------------------------------------------------------------------------------------*/
static float fsum(float a, float b)
{
	return a + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    keep
 * Description: Change the parameter: the caller's value must stay unchanged.
 * Parameter:   long long v                           value
 * Return:      long long                             v after the change
 *-------------------------------------------------------------------------------------------------*/
static long long keep(long long v)
{
	v = v + 100;
	return v;
}

int main(void)
{
	long long q;
	long long big;
	double d;
	DblFn df;
	LlFn lf;

	big = 5000000000LL;
	q = q_only(big);
	printf("CASE q_only %d %d\n", hi(q), lo(q));
	q = i_q(7, big);
	printf("CASE i_q %d %d\n", hi(q), lo(q));
	q = q_i(big, 3);
	printf("CASE q_i %d %d\n", hi(q), lo(q));
	q = i_i_q_i(1, 2, big, 4);
	printf("CASE i_i_q_i %d %d\n", hi(q), lo(q));
	q = q_q_q(big, 3000000000LL, -7LL);
	printf("CASE q_q_q %d %d\n", hi(q), lo(q));
	printf("CASE d_d %d\n", milli(d_d(7.0, 4.0)));
	printf("CASE i_d_i %d\n", milli(i_d_i(3, 2.5, -1)));
	printf("CASE mixed %d\n", milli(mixed(0.5, 40LL, 2, 0.25)));
	q = fact(20);
	printf("CASE fact %d %d\n", hi(q), lo(q));
	printf("CASE power %d\n", milli(power(1.5, 6)));
	printf("CASE nested %d\n", milli(d_d(i_d_i(2, d_d(9.0, 2.0), 1), half(4.0))));
	df = half;
	printf("CASE dfnptr %d\n", milli(df(df(10.0))));
	lf = shift;
	q = lf(lf(3LL, 20), 20);
	printf("CASE llfnptr %d %d\n", hi(q), lo(q));
	printf("CASE float %d\n", milli(fsum((float)1.25, (float)2.5)));
	q = lf(5, 2);
	printf("CASE fnconv %d %d %d\n", milli(df(3)), hi(q), lo(q));
	q = keep(big);
	printf("CASE keep %d %d %d\n", hi(q), lo(q), lo(big));
	q = llabs(-big);
	printf("CASE llabs %d %d\n", hi(q), lo(q));
	q = strtoll("-123456789012", 0, 10);
	printf("CASE strtoll %d %d\n", hi(q), lo(q));
	d = 0.0;
	d = d + d_d(1.0, 8.0) * 8.0;
	printf("CASE expr %d\n", milli(d));
	printf("CASE done\n");
	return 0;
}
