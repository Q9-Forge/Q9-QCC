/*-------------------------------------------------------------------------------------------------
 * File:        longlong68k.c
 *
 * Description: long long from C, compiled with QCC and computed on a real 68030 (run by
 *              tests/longlong68k.sh). The whole chain is the own one: qcpp, qcir, qir68k, qr68k,
 *              ql68k.
 *              As in double68k.c every expected value is chosen to discriminate a REAL
 *              calculation error. long long adds a trap that double does not have: "(int)x" for
 *              a value outside [-2^31, 2^31-1] is NOT a Python int() (the VM oracle treats Q2I
 *              as a plain no-op), but on the 68k a "move.l" of the LOWER 32 bits, that is a real
 *              two's complement truncation. Every expected value here that applies (int) to a
 *              value outside that range is therefore the TRUNCATED number, not the raw one --
 *              exactly what the hardware delivers, and exactly what the VM oracle does NOT show
 *              for this form of query.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-23| 0.10| Initial version                                                          | afoe
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int printf(char*, ...);

/*-------------------------------------------------------------------------------------------------
 * Function:    check
 * Description: Compare one result with its expected value and print "ok" or "WRONG".
 * Parameter:   name                                  name of the case
 *              actual                                computed value
 *              expected                              expected value
 * Return:      0 if equal, 1 otherwise
 *-------------------------------------------------------------------------------------------------
 */
int check(char* name, int actual, int expected)
{
	if (actual == expected) {
		printf("ok %s\n", name);
		return 0;
	}
	printf("WRONG %s (actual %d, expected %d)\n", name, actual, expected);
	return 1;
}

long long g;
long long garr[3];

struct Rec { long long value; int tag; };

/*-------------------------------------------------------------------------------------------------
 * Function:    ll_square
 * Description: Square a long long (long long as argument and return value).
 * Parameter:   x                                     value
 * Return:      x * x
 *-------------------------------------------------------------------------------------------------
 */
long long ll_square(long long x)
{
	return x * x;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ll_sum
 * Description: Add two long long values (two long long arguments).
 * Parameter:   a                                     first value
 *              b                                     second value
 * Return:      a + b
 *-------------------------------------------------------------------------------------------------
 */
long long ll_sum(long long a, long long b)
{
	return a + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run all long long cases and print the number of wrong results.
 * Parameter:   none
 * Return:      0
 *-------------------------------------------------------------------------------------------------
 */
int main()
{
	long long a, b, r;
	int bad;

	bad = 0;

	/* QMUL: the product does not fit into 32 bits. */
	a = 1000000000; b = 5;
	r = a * b;
	bad = bad + check("1e9*5 hi", (int)(r >> 32), 1);
	bad = bad + check("1e9*5 lo (truncated to 32 bits)", (int)r, 705032704);

	/* QADD: the sum carries over the 32-bit word boundary (2e9+2e9=4e9 is < 2^32 but
	   > INT32_MAX -- the truncation wraps NEGATIVE, while the VM oracle would show the raw
	   positive number). */
	a = 2000000000; b = 2000000000;
	r = a + b;
	bad = bad + check("2e9+2e9 hi", (int)(r >> 32), 0);
	bad = bad + check("2e9+2e9 lo (truncated to 32 bits, negative)", (int)r, -294967296);

	/* QSUB: back into the 32-bit range -- checks that QSUB itself does not go wrong at the
	   word boundary. */
	r = r - a;
	bad = bad + check("(2e9+2e9)-2e9", (int)r, 2000000000);

	/* QDIV/QMOD, positive operand. */
	a = 1000000000; b = 7;
	r = a * b; /* 7e9 */
	b = 3;
	bad = bad + check("1e9*7 % 3", (int)(r % b), 1);
	r = r / b;
	bad = bad + check("1e9*7 / 3 (truncated to 32 bits)", (int)r, -1961633963);

	/* QDIV/QMOD, negative operand -- the software division works on the MAGNITUDE (long
	   division) and fixes the sign at the end; the riskiest part of the 68k implementation. */
	a = 1000000000; b = 7;
	r = a * b;
	r = -r;
	b = 3;
	bad = bad + check("-(1e9*7) / 3 (truncated to 32 bits)", (int)(r / b), 1961633963);
	bad = bad + check("-(1e9*7) % 3", (int)(r % b), -1);

	/* Shifts. QSHL over the word boundary, QSHR (arithmetic, also for a negative operand --
	   the VM oracle had a real bug in the QSHR/u64 masking here). */
	a = 1000000000;
	bad = bad + check("(1e9<<3)>>32", (int)((a << 3) >> 32), 1);
	bad = bad + check("1e9>>3", (int)(a >> 3), 125000000);
	a = -1000000000;
	bad = bad + check("(-1e9)>>3 (arithmetic, stays negative)", (int)(a >> 3), -125000000);

	/* Bit operations with a negative intermediate result (QNOT/QAND/QOR/QXOR must NOT mask
	   like unsigned, or the sign flips in a following operation -- also a VM oracle bug found
	   in the same round, checked here on real hardware). */
	a = 1000000000;
	r = ~a;
	bad = bad + check("~(1e9) hi (stays -1, no unsigned flip)", (int)(r >> 32), -1);
	bad = bad + check("~(1e9) lo", (int)r, -1000000001);

	/* Comparisons with negative values. */
	a = 5;
	if (a < 10) bad = bad + check("5 < 10", 1, 1); else bad = bad + check("5 < 10", 0, 1);
	if (a > 10) bad = bad + check("5 > 10", 1, 0); else bad = bad + check("5 > 10", 0, 0);
	a = -5;
	if (a < 0) bad = bad + check("-5 < 0", 1, 1); else bad = bad + check("-5 < 0", 0, 1);
	b = -3;
	if (a < b) bad = bad + check("-5 < -3", 1, 1); else bad = bad + check("-5 < -3", 0, 1);
	if (b > a) bad = bad + check("-3 > -5", 1, 1); else bad = bad + check("-3 > -5", 0, 1);

	/* Casts int<->long long, double<->long long (explicit). */
	{
		int i;
		double d;
		i = 12345;
		a = (long long)i;
		bad = bad + check("(long long)12345 back to int", (int)a, 12345);
		a = -12345;
		i = (int)a;
		bad = bad + check("(int) of a negative long long", i, -12345);
		d = 3.5;
		a = (long long)d;
		bad = bad + check("(long long)3.5", (int)a, 3);
		a = 7;
		d = (double)a;
		bad = bad + check("(double) of a long long *10", (int)(d * 10.0), 70);
	}

	/* long long as function argument AND return value (boxing through __llArg_N/__llRet).
	   Nested, as in double_twice(double_twice(x)): one buffer per CALL SITE, or the second
	   argument would overwrite the first. */
	a = 100000;
	r = ll_square(a);
	bad = bad + check("square(100000) hi", (int)(r >> 32), 2);
	bad = bad + check("square(100000) lo", (int)r, 1410065408);
	r = ll_sum(a, ll_square(a));
	bad = bad + check("sum(a, square(a)) without collision", (int)r, 1410165408);

	/* Global variable, overwritten several times. */
	g = 1000000000;
	g = g * 7;
	bad = bad + check("global g*7 hi", (int)(g >> 32), 1);
	bad = bad + check("global g*7 lo", (int)g, -1589934592);

	/* struct field (8-byte alignment -- the reference compiler aligns to at most 2 anyway;
	   what counts here is whether the field lands at the RIGHT byte offset on real hardware,
	   not only in the VM oracle, which knows no bytes). */
	{
		struct Rec s1;
		s1.value = g;
		s1.tag = 9;
		bad = bad + check("struct field long long: tag", s1.tag, 9);
		bad = bad + check("struct field long long: hi", (int)(s1.value >> 32), 1);
		bad = bad + check("struct field long long: lo", (int)s1.value, -1589934592);
	}

	/* Array element. */
	garr[1] = g;
	bad = bad + check("array element long long: hi", (int)(garr[1] >> 32), 1);
	bad = bad + check("array element long long: lo", (int)garr[1], -1589934592);

	/* sizeof. */
	bad = bad + check("sizeof(long long)", (int)sizeof(long long), 8);

	/* Plain variable ++/--: the ONLY ++/-- form supported for long long (the three address
	   forms are rejected on purpose). */
	a = 999999999;
	a++;
	bad = bad + check("a++ on 999999999 -> 1000000000", (int)a, 1000000000);
	b = a++;
	bad = bad + check("b = a++ yields the old value", (int)b, 1000000000);
	bad = bad + check("a++ has incremented", (int)a, 1000000001);

	printf("longlong68k done: %d wrong\n", bad);
	return 0;
}
