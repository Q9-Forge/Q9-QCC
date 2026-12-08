/*-------------------------------------------------------------------------------------------------
 * File:        clit.c
 * Description: Compare C99 compound literals of QCC with the host compiler, for the cases of the
 *              review of the first version: integer and floating-point values for double, float
 *              and long long literals and fields, bit fields, unions, compound literals as cast
 *              operands, and members without an initializer (zero also for array and struct
 *              members, also when the literal is evaluated again in a loop over dirty stack).
 *              Usage: bash tests/libc68k.sh tests/clit.c (68k)
 *                     python3 ../arm64/tests/run_qemu.py tests/clit.c (ARM64)
 * Owner:       afoe / cla
 * Version:     0.12
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-08| 0.10| Initial version                                                          | ada
 * 26-12-08| 0.11| 64-bit values: long long, unsigned long long and double from wide        | ada
 *         |     | integer literals                                                         |
 * 26-12-08| 0.12| Run-time values in the items (expressions, calls, nested literals)       | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>

struct Real {
	int tag;
	double v;
	float w;
	long long big;
};

struct Bits {
	unsigned int a : 3;
	unsigned int b : 3;
	int c : 4;
};

union Word {
	int x;
	int y;
};

union Mixed {
	char c;
	int i;
};

struct Inner {
	int p;
	int q;
};

struct Outer {
	int x;
	int a[3];
	struct Inner in;
	char *s;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    scribble
 * Description: Leave non-zero values on the stack, below the frame of the next call.
 * Parameter:   int seed                              value to write
 * Return:      int                                   sum of the written values
 *-------------------------------------------------------------------------------------------------*/
int scribble(int seed)
{
	int junk[32];
	int i;
	int sum;

	sum = 0;
	for (i = 0; i < 32; i++) {
		junk[i] = seed + i;
		sum = sum + junk[i];
	}
	return sum;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    milli
 * Description: A double as an integer number of thousandths (no %f needed).
 * Parameter:   double d                              value
 * Return:      int                                   d * 1000, truncated
 *-------------------------------------------------------------------------------------------------*/
int milli(double d)
{
	return (int)(d * 1000.0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    zeros
 * Description: Evaluate a struct literal with only one member given, three times in a loop, and
 *              dirty the omitted members between the rounds.
 * Parameter:   void
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void zeros(void)
{
	struct Outer *o;
	int i;

	for (i = 0; i < 3; i++) {
		o = &(struct Outer){ .x = 5 };
		printf("CASE zero %d %d %d %d %d %d %d %d\n", o->x, o->a[0], o->a[1], o->a[2], o->in.p,
		       o->in.q, o->s == 0, i);
		o->a[1] = 99;
		o->in.q = 77;
		o->s = "dirty";
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    triple
 * Description: A call inside an item of a compound literal.
 * Parameter:   int v                                 value
 * Return:      int                                   3 * v
 *-------------------------------------------------------------------------------------------------*/
int triple(int v)
{
	return v * 3;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    runtime
 * Description: Items computed at run time, also in a loop and with a nested literal.
 * Parameter:   int base                              start value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void runtime(int base)
{
	struct Inner *in;
	struct Real *r;
	int *a;
	int k;

	for (k = 0; k < 3; k++) {
		in = &(struct Inner){ .q = base + k, .p = triple(k) };
		a = (int[]){ k, k * k, [4] = base - k };
		printf("CASE runtime %d %d %d %d %d %d %d\n", in->p, in->q, a[0], a[1], a[2], a[3], a[4]);
	}
	r = &(struct Real){ .v = base / 4.0, .big = (long long)base * 1000000000LL, .tag = triple(base) };
	printf("CASE runreal %d %d %d %d\n", r->tag, (int)(r->v * 100.0), (int)(r->big >> 32), (int)r->big);
	printf("CASE runscalar %d %d\n", (int){ base * 7 }, *(int *[]){ &base }[0]);
}

int main(void)
{
	double d;
	float f;
	long long ll;
	double *pd;
	struct Real *r;
	struct Bits *bt;
	union Word *uw;
	union Mixed *um;
	long l;
	int n;

	d = (double){ 42 };
	printf("CASE dint %d\n", milli(d));
	d = (double){ 1.5 };
	printf("CASE dflt %d\n", milli(d));
	d = (double){ -2.5e1 };
	printf("CASE dexp %d\n", milli(d));
	d = (double){ 0.125 };
	printf("CASE dfrac %d\n", milli(d));
	f = (float){ 3 };
	printf("CASE fint %d\n", milli(f));
	n = (int){ 2.9 };
	printf("CASE ifromd %d\n", n);
	ll = (long long){ -5 };
	printf("CASE ll %d %d\n", (int)ll, (int)(ll >> 32));
	ll = (long long){ 4294967296LL };
	printf("CASE llwide %d %d\n", (int)ll, (int)(ll >> 32));
	ll = (long long){ 0xFFFFFFFF };
	printf("CASE llhex %d %d\n", (int)ll, (int)(ll >> 32));
	ll = (long long){ -6000000000LL };
	printf("CASE llneg %d %d\n", (int)ll, (int)(ll >> 32));
	d = (double){ 4294967295U };
	printf("CASE dwide %d\n", (int)(d / 1000.0));
	r = &(struct Real){ .big = 1099511627776LL };
	printf("CASE bigfield %d %d %d\n", (int)r->big, (int)(r->big >> 32), r->tag);

	pd = (double[]){ 1, 2.5, -3 };
	printf("CASE darr %d %d %d\n", milli(pd[0]), milli(pd[1]), milli(pd[2]));

	r = &(struct Real){ .v = 7, .w = 0.25, .big = -2, .tag = 9 };
	printf("CASE real %d %d %d %d %d\n", r->tag, milli(r->v), milli(r->w), (int)r->big,
	       (int)(r->big >> 32));
	r = &(struct Real){ 1, 2.5 };
	printf("CASE realpos %d %d %d %d\n", r->tag, milli(r->v), milli(r->w), (int)r->big);

	bt = &(struct Bits){ .a = 1, .b = 2, .c = -3 };
	printf("CASE bits %d %d %d\n", bt->a, bt->b, bt->c);
	bt = &(struct Bits){ .b = 5 };
	printf("CASE bitsone %d %d %d\n", bt->a, bt->b, bt->c);

	uw = &(union Word){ .x = 42 };
	printf("CASE union %d %d\n", uw->x, uw->y);
	uw = &(union Word){ .y = 17 };
	printf("CASE uniony %d %d\n", uw->x, uw->y);
	um = &(union Mixed){ .i = 0 };
	printf("CASE unionmix %d %d\n", um->c, um->i);

	l = (long)(int){ 42 };
	printf("CASE cast %d\n", (int)l);
	n = (int)(double){ 2.75 };
	printf("CASE castd %d\n", n);
	n = (char)(int){ 321 };
	printf("CASE castc %d\n", n);
	n = (int)(double[]){ 4, 5 }[1];
	printf("CASE castidx %d\n", n);

	scribble(12345);
	zeros();
	runtime(10);
	printf("CASE done\n");
	return 0;
}
