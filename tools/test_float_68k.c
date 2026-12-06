/*-------------------------------------------------------------------------------------------------
 * File:        test_float_68k.c
 *
 * Description: float regression test for the REAL 68k target, run by tools/test_float_68k.sh.
 *              float is a 4-byte type (IEEE single); its values are computed as double. The cases
 *              check sizes, structure layout with float fields (offsets that only the real target
 *              shows), stores through pointers and array elements, rounding to single precision,
 *              initialized globals, parameters and returns, and sscanf %f/%lf (qclib).
 *              Output: one "<id>:<value>" line per case, then "float done".
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-05| 0.10| Initial version                                                          | cla
 * 26-12-06| 0.11| Cases 21-26 from the review of Q9-QCC #67: float ++/--, subnormal and    | cla
 *         |     | 64-bit initializers, float arguments for double and variadic parameters  |
 *---------+-----+--------------------------------------------------------------------------+------
 */

struct P { float x; float y; int k; };

extern int sscanf(const char *s, const char *format, ...);

static float g = 1.5;
static float ga[3] = { 0.1, 2.0, -3.25 };

static void mark(int id) { putint(id); putchar(58); }

static void val(int v)   { putint(v); putchar(10); }

static float twice(float a) { return a * 2.0; }

static double widen(float a, double b) { return a + b; }

/* Cases 21-26 (review of Q9-QCC #67) */
static float gi = 2.5;
static float gsub = 1e-40;
static float gmin = 1.401298464e-45;
static long long gq = 4294967296;
static long long gqn = -4294967297;

static double dtwice(double a) { return a * 2.0; }

/*-------------------------------------------------------------------------------------------------
 * Function:    vsum
 * Description: Sum of n variadic double arguments (float arguments arrive promoted).
 * Parameter:   int n                                 number of arguments
 * Return:      double                                sum
 *-------------------------------------------------------------------------------------------------*/
static double vsum(int n, ...) {
	va_list ap;
	double s;
	int i;
	s = 0.0;
	va_start(ap, n);
	for (i = 0; i < n; i = i + 1) s = s + va_arg(ap, double);
	va_end(ap);
	return s;
}

int main(void) {
	float f;
	float arr[4];
	float *p;
	struct P s;
	struct P *q;
	double d;
	int i;

	mark(1); val(sizeof(float));
	mark(2); val(sizeof(struct P));
	mark(3); val(sizeof(arr));

	f = 2.75;
	mark(4); val((int)(f * 100.0));

	d = 0.1;
	f = d;
	mark(5); val((int)((f - d) * 10000000000.0));
	mark(6); val((int)(((float)d) * 1000000000.0));

	for (i = 0; i < 4; i = i + 1) arr[i] = i * 0.5;
	mark(7); val((int)((arr[0] + arr[1] + arr[2] + arr[3]) * 10.0));

	p = &arr[2];
	*p = *p + 4.0;
	mark(8); val((int)(arr[2] * 10.0));
	mark(9); val((int)(arr[3] * 10.0));

	s.x = 1.25; s.y = -2.5; s.k = 7;
	q = &s;
	q->x = q->x + 1.0;
	mark(10); val((int)(s.x * 100.0));
	mark(11); val((int)(q->y * 100.0));
	mark(12); val(s.k);

	mark(13); val((int)(g * 10.0));
	mark(14); val((int)(ga[0] * 1000000000.0));
	mark(15); val((int)(ga[2] * 100.0));

	mark(16); val((int)(twice(3.5) * 10.0));
	mark(17); val((int)(widen(0.5, 0.25) * 100.0));

	f = 1.0;
	f = f / 3.0;
	mark(18); val((int)(f * 1000000000.0));

	/* sscanf: %f stores four bytes (the neighbour y keeps its value), %lf eight */
	s.x = 0.0; s.y = 9.0; d = 0.0;
	i = sscanf("1.25 2.5", "%f %lf", &s.x, &d);
	mark(19); val(i * 1000 + (int)(s.x * 100.0) + (int)(s.y * 1.0));
	mark(20); val((int)(d * 100.0));

	/* ++/-- on a float: four bytes (LOADF/STOREF), not eight */
	f = 1.5;
	f++;
	++f;
	arr[0] = f--;
	mark(21); val((int)(f * 10.0) * 1000 + (int)(arr[0] * 10.0));
	gi++;
	--gi;
	++gi;
	mark(22); val((int)(gi * 10.0) * 10 + (gsub > 0.0 ? 1 : 0));

	/* subnormal float initializers keep their bits */
	f = 1e-40;
	mark(23); val((gsub == f ? 10 : 0) + (gmin > 0.0 ? 1 : 0));

	/* float argument for a double parameter, float as a variadic argument */
	f = 1.25;
	mark(24); val((int)(dtwice(f) * 100.0));
	mark(25); val((int)(vsum(2, f, 0.5) * 100.0));

	/* 64-bit global initializers keep both halves */
	mark(26); val((int)(gq / 65536) + (int)(gqn / 65536) * 3);

	putchar(102); putchar(108); putchar(111); putchar(97); putchar(116);
	putchar(32); putchar(100); putchar(111); putchar(110); putchar(101); putchar(10);
	return 0;
}
