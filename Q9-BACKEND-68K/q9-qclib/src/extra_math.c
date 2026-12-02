/*****************************************************************************
 * File:        extra_math.c
 * Description: C89 math functions in software on the basic FPU operations:
 *              exp, log, log10, sin, cos, tan, asin, acos, atan, atan2,
 *              sinh, cosh, tanh, pow, fmod, frexp, ldexp, modf, strtod/atof.
 * Owner:       afoe, cla
 * Version:     1.0
 * Date:        2026-11-18
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-18  cla   Created (plan K4); before, extra_unavailable.a
 *                         returned zero for all of them. errno EDOM/ERANGE.
 *
 * Notes:
 *   - Only +, -, *, /, compare and truncation of the FPU are used (plus
 *     fsqrt through _qm_sqrt): the emulator has no FETOX/FLOGN/FATAN/FTAN,
 *     and neither has a 68040.
 *   - Every double is passed by pointer and results are written through a
 *     pointer: QCC returns doubles and passes double arguments through
 *     module globals (tc_g___dblRet, tc_g___dblArg_n), which all processes
 *     of a program share. With pointers the code is reentrant.
 *   - Methods: argument reduction (Cody-Waite split constants for ln 2 and
 *     pi/2) and Taylor / atanh series with enough terms for about 1 ulp
 *     on the reduced range. sin/cos/tan lose accuracy for |x| > 1e5
 *     (single-step reduction). pow uses repeated squaring for integer
 *     exponents and exp(y*log x) otherwise (relative error grows with
 *     |y*log x|, up to about 1e-13 near the overflow limit).
 *   - strtod: up to 18 significant digits, scaled by the power of ten in
 *     extended precision with one final rounding (_qm_dec): correct for
 *     all but rare halfway cases; further digits are ignored.
 *   - errno: EDOM for arguments outside the domain (log of a negative
 *     number, asin/acos beyond 1, pow of a negative base with a fraction
 *     exponent), ERANGE for overflow (exp, sinh, cosh, pow, strtod) and
 *     for log(0) (ed. 1, 18.11.).
 *   - Entry points with the Microware ABI: extra_math.a.
 *****************************************************************************/

/* extra_math.a */
extern void _qm_sqrt(double *x, double *r);
extern void _qm_dec(long *dig, long ex, double *r);
/* extra_perror.a */
extern void _q9_seterrno(int e);

#define QM_EDOM     33
#define QM_ERANGE   34

#define QM_LN2HI    6.93147180369123816490e-01  /* ln 2, upper bits */
#define QM_LN2LO    1.90821492927058770002e-10  /* ln 2 - QM_LN2HI */
#define QM_INVLN2   1.44269504088896338700e+00
#define QM_PIO2_1   1.57079632673412561417e+00  /* pi/2, upper bits */
#define QM_PIO2_1T  6.07710050650619224932e-11  /* pi/2 - QM_PIO2_1 */
#define QM_INVPIO2  6.36619772367581382433e-01
#define QM_PI       3.14159265358979311600e+00
#define QM_PIO2     1.57079632679489655800e+00
#define QM_PIO6     5.23598775598298815659e-01
#define QM_SQRT3    1.73205080756887719318e+00
#define QM_TAN15    2.67949192431122695630e-01  /* tan(pi/12) */
#define QM_SQRTH    7.07106781186547524401e-01  /* sqrt(1/2) */
#define QM_LOG10E   4.34294481903251827651e-01
#define QM_TWO54    1.80143985094819840000e+16

/*===========================================================================
 * IEEE helpers
 *===========================================================================*/

/* Function: qm_hi
 * High word (sign, exponent, upper mantissa) of a double.
 * Parameters: x the double.
 * Returns: The word. */
unsigned long qm_hi(double *x)
{
	unsigned long *p;

	p = (unsigned long *)x;
	return p[0];
}

/* Function: qm_set
 * Builds a double from two words.
 * Parameters: r result; hi, lo the words.
 * Returns: Nothing. */
void qm_set(double *r, unsigned long hi, unsigned long lo)
{
	unsigned long *p;

	p = (unsigned long *)r;
	p[0] = hi;
	p[1] = lo;
}

/* Function: qm_isbad
 * Is x infinite or NaN?
 * Parameters: x the double.
 * Returns: 1 if so, 0 if finite. */
int qm_isbad(double *x)
{
	return ((qm_hi(x) >> 20) & 0x7ff) == 0x7ff;
}

/* Function: qm_nan
 * Sets a quiet NaN.
 * Parameters: r result.
 * Returns: Nothing. */
void qm_nan(double *r)
{
	qm_set(r, 0x7ff80000UL, 0UL);
}

/* Function: qm_inf
 * Sets an infinity.
 * Parameters: r result; neg 1 for -inf.
 * Returns: Nothing. */
void qm_inf(double *r, int neg)
{
	if (neg != 0)
		qm_set(r, 0xfff00000UL, 0UL);
	else
		qm_set(r, 0x7ff00000UL, 0UL);
}

/*===========================================================================
 * frexp, ldexp, modf
 *===========================================================================*/

/* Function: qm_ldexp
 * x * 2^n.
 * Parameters: x value; n exponent; r result.
 * Returns: Nothing. */
void qm_ldexp(double *x, long n, double *r)
{
	unsigned long *p;
	unsigned long hi;
	double v;
	double s;
	long e;

	v = *x;
	if (v == 0.0 || qm_isbad(&v) != 0) {
		*r = v;
		return;
	}
	e = (long)((qm_hi(&v) >> 20) & 0x7ff);
	if (e == 0) {                   /* subnormal: normalise first */
		v = v * QM_TWO54;
		n = n - 54;
		e = (long)((qm_hi(&v) >> 20) & 0x7ff);
	}
	e = e + n;
	if (e >= 0x7ff) {
		qm_inf(r, (qm_hi(&v) & 0x80000000UL) != 0);
		return;
	}
	p = (unsigned long *)&v;
	hi = p[0] & 0x800fffffUL;
	if (e > 0) {
		p[0] = hi | ((unsigned long)e << 20);
		*r = v;
		return;
	}
	if (e <= -54) {                 /* underflow to a signed zero */
		qm_set(r, hi & 0x80000000UL, 0UL);
		return;
	}
	p[0] = hi | ((unsigned long)(e + 54) << 20);
	s = 1.0 / QM_TWO54;
	*r = v * s;
}

/* Function: qm_frexp
 * Splits x into a mantissa in [0.5, 1) and a power of two.
 * Parameters: x value; e result exponent; r result mantissa.
 * Returns: Nothing. */
void qm_frexp(double *x, long *e, double *r)
{
	unsigned long *p;
	double v;
	long adj;
	long k;

	v = *x;
	*e = 0;
	if (v == 0.0 || qm_isbad(&v) != 0) {
		*r = v;
		return;
	}
	adj = 0;
	k = (long)((qm_hi(&v) >> 20) & 0x7ff);
	if (k == 0) {
		v = v * QM_TWO54;
		adj = -54;
		k = (long)((qm_hi(&v) >> 20) & 0x7ff);
	}
	*e = k - 1022 + adj;
	p = (unsigned long *)&v;
	p[0] = (p[0] & 0x800fffffUL) | (1022UL << 20);
	*r = v;
}

/* Function: qm_trunc
 * Integer part of x (toward zero), also for |x| >= 2^31.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_trunc(double *x, double *r)
{
	unsigned long *p;
	double v;
	long e;
	long k;

	v = *x;
	if (qm_isbad(&v) != 0) {
		*r = v;
		return;
	}
	if (v < 2147483647.0 && v > -2147483647.0) {
		*r = (double)(long)v;
		if (*r == 0.0 && v < 0.0)
			qm_set(r, 0x80000000UL, 0UL);
		return;
	}
	e = (long)((qm_hi(&v) >> 20) & 0x7ff) - 1023;
	if (e >= 52) {
		*r = v;
		return;
	}
	/* clear the fraction bits below the binary point (e is 31..51) */
	p = (unsigned long *)&v;
	k = 52 - e;                     /* fraction bits to clear: 1..21 */
	if (k > 32) {
		p[1] = 0;
		p[0] = p[0] & ~((1UL << (k - 32)) - 1);
	} else if (k == 32) {
		p[1] = 0;
	} else {
		p[1] = p[1] & ~((1UL << k) - 1);
	}
	*r = v;
}

/* Function: qm_modf
 * Splits x into integer and fraction part (same sign).
 * Parameters: x value; ip integer part; r fraction.
 * Returns: Nothing. */
void qm_modf(double *x, double *ip, double *r)
{
	double v;
	double t;

	v = *x;
	qm_trunc(&v, &t);
	*ip = t;
	if (qm_isbad(&v) != 0) {
		if (v != v)
			*r = v;
		else
			*r = 0.0;
		return;
	}
	*r = v - t;
}

/* Function: qm_fmod
 * Remainder of x / y with the quotient truncated (C fmod), exact: the
 * scaled divisor is subtracted bit by bit; each step is exact because
 * t <= r < 2t (Sterbenz).
 * Parameters: x, y values; r result (sign of x).
 * Returns: Nothing. */
void qm_fmod(double *x, double *y, double *r)
{
	double a;
	double b;
	double m;
	double t;
	long ea;
	long eb;

	a = *x;
	b = *y;
	if (a != a || b != b || b == 0.0 || qm_isbad(&a) != 0) {
		qm_nan(r);
		return;
	}
	if (qm_isbad(&b) != 0) {        /* y = +-inf */
		*r = a;
		return;
	}
	if (a < 0.0)
		a = -a;
	if (b < 0.0)
		b = -b;
	while (a >= b) {
		qm_frexp(&a, &ea, &m);
		qm_frexp(&b, &eb, &m);
		qm_ldexp(&b, ea - eb, &t);
		if (t > a)
			qm_ldexp(&b, ea - eb - 1, &t);
		a = a - t;
	}
	if (*x < 0.0)
		a = -a;
	*r = a;
}

/*===========================================================================
 * exp, log
 *===========================================================================*/

/* Function: qm_exp
 * e^x.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_exp(double *x, double *r)
{
	double v;
	double t;
	double p;
	long k;

	v = *x;
	if (v != v) {
		*r = v;
		return;
	}
	if (v > 709.782712893384) {
		_q9_seterrno(QM_ERANGE);
		qm_inf(r, 0);
		return;
	}
	if (v < -745.1332191019412) {
		*r = 0.0;
		return;
	}
	if (v < 0.0)
		k = (long)(v * QM_INVLN2 - 0.5);
	else
		k = (long)(v * QM_INVLN2 + 0.5);
	t = (v - (double)k * QM_LN2HI) - (double)k * QM_LN2LO;
	/* Taylor to t^14/14!, |t| <= 0.347 */
	p = 1.0 + t / 14.0;
	p = 1.0 + t / 13.0 * p;
	p = 1.0 + t / 12.0 * p;
	p = 1.0 + t / 11.0 * p;
	p = 1.0 + t / 10.0 * p;
	p = 1.0 + t / 9.0 * p;
	p = 1.0 + t / 8.0 * p;
	p = 1.0 + t / 7.0 * p;
	p = 1.0 + t / 6.0 * p;
	p = 1.0 + t / 5.0 * p;
	p = 1.0 + t / 4.0 * p;
	p = 1.0 + t / 3.0 * p;
	p = 1.0 + t / 2.0 * p;
	p = 1.0 + t * p;
	qm_ldexp(&p, k, r);
}

/* Function: qm_log
 * Natural logarithm.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_log(double *x, double *r)
{
	double v;
	double m;
	double f;
	double s;
	double q;
	double de;
	long e;

	v = *x;
	if (v != v) {
		*r = v;
		return;
	}
	if (v < 0.0) {
		_q9_seterrno(QM_EDOM);
		qm_nan(r);
		return;
	}
	if (v == 0.0) {
		_q9_seterrno(QM_ERANGE);
		qm_inf(r, 1);
		return;
	}
	if (qm_isbad(&v) != 0) {
		*r = v;
		return;
	}
	qm_frexp(&v, &e, &m);
	if (m < QM_SQRTH) {
		m = m * 2.0;
		e = e - 1;
	}
	f = (m - 1.0) / (m + 1.0);
	s = f * f;
	/* 2 atanh(f) = 2f (1 + s/3 + s^2/5 + ... + s^12/25), s <= 0.0295 */
	q = 1.0 / 25.0;
	q = 1.0 / 23.0 + s * q;
	q = 1.0 / 21.0 + s * q;
	q = 1.0 / 19.0 + s * q;
	q = 1.0 / 17.0 + s * q;
	q = 1.0 / 15.0 + s * q;
	q = 1.0 / 13.0 + s * q;
	q = 1.0 / 11.0 + s * q;
	q = 1.0 / 9.0 + s * q;
	q = 1.0 / 7.0 + s * q;
	q = 1.0 / 5.0 + s * q;
	q = 1.0 / 3.0 + s * q;
	q = 2.0 * f * s * q;            /* all but the leading 2f */
	de = (double)e;
	*r = de * QM_LN2HI + ((2.0 * f + (q + de * QM_LN2LO)));
}

/* Function: qm_log10
 * Base-10 logarithm.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_log10(double *x, double *r)
{
	double t;

	qm_log(x, &t);
	*r = t * QM_LOG10E;
}

/*===========================================================================
 * sin, cos, tan
 *===========================================================================*/

/* Function: qm_sinp
 * sin(t) for |t| <= pi/4 (Taylor to t^19).
 * Parameters: t value; r result.
 * Returns: Nothing. */
void qm_sinp(double *t, double *r)
{
	double x;
	double s;
	double p;

	x = *t;
	s = x * x;
	p = 1.0 - s / 342.0;            /* 18*19 */
	p = 1.0 - s / 272.0 * p;        /* 16*17 */
	p = 1.0 - s / 210.0 * p;        /* 14*15 */
	p = 1.0 - s / 156.0 * p;
	p = 1.0 - s / 110.0 * p;
	p = 1.0 - s / 72.0 * p;
	p = 1.0 - s / 42.0 * p;
	p = 1.0 - s / 20.0 * p;
	p = 1.0 - s / 6.0 * p;
	*r = x * p;
}

/* Function: qm_cosp
 * cos(t) for |t| <= pi/4 (Taylor to t^20).
 * Parameters: t value; r result.
 * Returns: Nothing. */
void qm_cosp(double *t, double *r)
{
	double x;
	double s;
	double p;

	x = *t;
	s = x * x;
	p = 1.0 - s / 380.0;            /* 19*20 */
	p = 1.0 - s / 306.0 * p;
	p = 1.0 - s / 240.0 * p;
	p = 1.0 - s / 182.0 * p;
	p = 1.0 - s / 132.0 * p;
	p = 1.0 - s / 90.0 * p;
	p = 1.0 - s / 56.0 * p;
	p = 1.0 - s / 30.0 * p;
	p = 1.0 - s / 12.0 * p;
	p = 1.0 - s / 2.0 * p;
	*r = p;
}

/* Function: qm_reduce
 * Reduces x by multiples of pi/2.
 * Parameters: x value; t reduced value (|t| <= ~pi/4).
 * Returns: Quadrant 0..3. */
long qm_reduce(double *x, double *t)
{
	double v;
	double n;
	long k;

	v = *x;
	if (v < 0.0)
		n = v * QM_INVPIO2 - 0.5;
	else
		n = v * QM_INVPIO2 + 0.5;
	qm_trunc(&n, &n);
	*t = (v - n * QM_PIO2_1) - n * QM_PIO2_1T;
	/* quadrant = n mod 4, also for huge n */
	v = n / 4.0;
	qm_trunc(&v, &v);
	k = (long)(n - v * 4.0);
	if (k < 0)
		k = k + 4;
	return k;
}

/* Function: qm_sin
 * Sine.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_sin(double *x, double *r)
{
	double t;
	double u;
	long q;

	if (qm_isbad(x) != 0) {
		qm_nan(r);
		return;
	}
	q = qm_reduce(x, &t);
	if ((q & 1) == 0)
		qm_sinp(&t, &u);
	else
		qm_cosp(&t, &u);
	if (q >= 2)
		u = -u;
	*r = u;
}

/* Function: qm_cos
 * Cosine.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_cos(double *x, double *r)
{
	double t;
	double u;
	long q;

	if (qm_isbad(x) != 0) {
		qm_nan(r);
		return;
	}
	q = qm_reduce(x, &t);
	if ((q & 1) == 0)
		qm_cosp(&t, &u);
	else
		qm_sinp(&t, &u);
	if (q == 1 || q == 2)
		u = -u;
	*r = u;
}

/* Function: qm_tan
 * Tangent.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_tan(double *x, double *r)
{
	double t;
	double s;
	double c;
	long q;

	if (qm_isbad(x) != 0) {
		qm_nan(r);
		return;
	}
	q = qm_reduce(x, &t);
	qm_sinp(&t, &s);
	qm_cosp(&t, &c);
	if ((q & 1) == 0)
		*r = s / c;
	else
		*r = -c / s;
}

/*===========================================================================
 * atan, atan2, asin, acos
 *===========================================================================*/

/* Function: qm_atan
 * Arc tangent.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_atan(double *x, double *r)
{
	double v;
	double a;
	double off;
	double s;
	double p;
	int neg;
	int inv;

	v = *x;
	if (v != v) {
		*r = v;
		return;
	}
	neg = 0;
	if (v < 0.0) {
		neg = 1;
		v = -v;
	}
	inv = 0;
	if (v > 1.0) {
		inv = 1;
		v = 1.0 / v;            /* also for +inf: 0 */
	}
	off = 0.0;
	if (v > QM_TAN15) {
		v = (v * QM_SQRT3 - 1.0) / (v + QM_SQRT3);
		off = QM_PIO6;
	}
	/* atan(v) = v (1 - s/3 + s^2/5 - ... + s^14/29), |v| <= 0.268 */
	s = v * v;
	p = 1.0 / 29.0;
	p = 1.0 / 27.0 - s * p;
	p = 1.0 / 25.0 - s * p;
	p = 1.0 / 23.0 - s * p;
	p = 1.0 / 21.0 - s * p;
	p = 1.0 / 19.0 - s * p;
	p = 1.0 / 17.0 - s * p;
	p = 1.0 / 15.0 - s * p;
	p = 1.0 / 13.0 - s * p;
	p = 1.0 / 11.0 - s * p;
	p = 1.0 / 9.0 - s * p;
	p = 1.0 / 7.0 - s * p;
	p = 1.0 / 5.0 - s * p;
	p = 1.0 / 3.0 - s * p;
	a = off + (v - v * s * p);
	if (inv != 0)
		a = QM_PIO2 - a;
	if (neg != 0)
		a = -a;
	*r = a;
}

/* Function: qm_atan2
 * Angle of the point (x, y).
 * Parameters: y, x coordinates; r result in [-pi, pi].
 * Returns: Nothing. */
void qm_atan2(double *y, double *x, double *r)
{
	double a;
	double b;
	double q;

	a = *y;
	b = *x;
	if (a != a || b != b) {
		qm_nan(r);
		return;
	}
	if (b == 0.0) {
		if (a > 0.0)
			*r = QM_PIO2;
		else if (a < 0.0)
			*r = -QM_PIO2;
		else
			*r = a;         /* atan2(+-0, 0) = +-0 */
		return;
	}
	q = a / b;
	qm_atan(&q, &q);
	if (b < 0.0) {
		if (a < 0.0 || (a == 0.0 && (qm_hi(&a) & 0x80000000UL) != 0))
			q = q - QM_PI;
		else
			q = q + QM_PI;
	}
	*r = q;
}

/* Function: qm_asin
 * Arc sine.
 * Parameters: x value in [-1, 1]; r result.
 * Returns: Nothing. */
void qm_asin(double *x, double *r)
{
	double v;
	double c;

	v = *x;
	if (v != v || v > 1.0 || v < -1.0) {
		if (v == v)
			_q9_seterrno(QM_EDOM);
		qm_nan(r);
		return;
	}
	c = (1.0 - v) * (1.0 + v);
	_qm_sqrt(&c, &c);
	qm_atan2(&v, &c, r);
}

/* Function: qm_acos
 * Arc cosine.
 * Parameters: x value in [-1, 1]; r result.
 * Returns: Nothing. */
void qm_acos(double *x, double *r)
{
	double v;
	double c;

	v = *x;
	if (v != v || v > 1.0 || v < -1.0) {
		if (v == v)
			_q9_seterrno(QM_EDOM);
		qm_nan(r);
		return;
	}
	c = (1.0 - v) * (1.0 + v);
	_qm_sqrt(&c, &c);
	qm_atan2(&c, &v, r);
}

/*===========================================================================
 * sinh, cosh, tanh
 *===========================================================================*/

/* Function: qm_sinhp
 * sinh(t) for |t| <= 0.5 (Taylor to t^19).
 * Parameters: t value; r result.
 * Returns: Nothing. */
void qm_sinhp(double *t, double *r)
{
	double x;
	double s;
	double p;

	x = *t;
	s = x * x;
	p = 1.0 + s / 342.0;
	p = 1.0 + s / 272.0 * p;
	p = 1.0 + s / 210.0 * p;
	p = 1.0 + s / 156.0 * p;
	p = 1.0 + s / 110.0 * p;
	p = 1.0 + s / 72.0 * p;
	p = 1.0 + s / 42.0 * p;
	p = 1.0 + s / 20.0 * p;
	p = 1.0 + s / 6.0 * p;
	*r = x * p;
}

/* Function: qm_sinh
 * Hyperbolic sine.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_sinh(double *x, double *r)
{
	double v;
	double a;
	double e;

	v = *x;
	if (v != v) {
		*r = v;
		return;
	}
	a = (v < 0.0) ? -v : v;
	if (a <= 0.5) {
		qm_sinhp(&v, r);
		return;
	}
	if (a > 710.4758600739439) {
		_q9_seterrno(QM_ERANGE);
		qm_inf(r, v < 0.0);
		return;
	}
	if (a > 709.0) {                /* e^a overflows: e^(a-ln2) */
		a = a - QM_LN2HI - QM_LN2LO;
		qm_exp(&a, &e);
	} else {
		qm_exp(&a, &e);
		e = (e - 1.0 / e) * 0.5;
	}
	*r = (v < 0.0) ? -e : e;
}

/* Function: qm_cosh
 * Hyperbolic cosine.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_cosh(double *x, double *r)
{
	double v;
	double a;
	double e;

	v = *x;
	if (v != v) {
		*r = v;
		return;
	}
	a = (v < 0.0) ? -v : v;
	if (a > 710.4758600739439) {
		_q9_seterrno(QM_ERANGE);
		qm_inf(r, 0);
		return;
	}
	if (a > 709.0) {
		a = a - QM_LN2HI - QM_LN2LO;
		qm_exp(&a, r);
		return;
	}
	qm_exp(&a, &e);
	*r = (e + 1.0 / e) * 0.5;
}

/* Function: qm_tanh
 * Hyperbolic tangent.
 * Parameters: x value; r result.
 * Returns: Nothing. */
void qm_tanh(double *x, double *r)
{
	double v;
	double a;
	double s;
	double c;
	double e;

	v = *x;
	if (v != v) {
		*r = v;
		return;
	}
	a = (v < 0.0) ? -v : v;
	if (a > 22.0) {
		*r = (v < 0.0) ? -1.0 : 1.0;
		return;
	}
	if (a <= 0.5) {
		qm_sinhp(&v, &s);
		c = 1.0 + s * s;            /* cosh^2 = 1 + sinh^2 */
		_qm_sqrt(&c, &c);
		*r = s / c;
		return;
	}
	a = 2.0 * a;
	qm_exp(&a, &e);
	e = 1.0 - 2.0 / (e + 1.0);
	*r = (v < 0.0) ? -e : e;
}

/*===========================================================================
 * pow
 *===========================================================================*/

/* Function: qm_ipow
 * x^n for an integer n by repeated squaring.
 * Parameters: x base; n exponent (|n| < 2^31); r result.
 * Returns: Nothing. */
void qm_ipow(double *x, long n, double *r)
{
	double b;
	double p;
	long k;

	b = *x;
	p = 1.0;
	k = (n < 0) ? -n : n;
	while (k > 0) {
		if ((k & 1) != 0)
			p = p * b;
		b = b * b;
		k = k >> 1;
	}
	if (n < 0)
		p = 1.0 / p;
	*r = p;
}

/* Function: qm_pow
 * x^y.
 * Parameters: x base; y exponent; r result.
 * Returns: Nothing. */
void qm_pow(double *x, double *y, double *r)
{
	double a;
	double b;
	double t;
	double h;
	int yint;
	int yodd;

	a = *x;
	b = *y;
	if (b == 0.0 || a == 1.0) {
		*r = 1.0;
		return;
	}
	if (a != a || b != b) {
		qm_nan(r);
		return;
	}
	qm_trunc(&b, &t);
	yint = (t == b) ? 1 : 0;
	yodd = 0;
	if (yint != 0) {
		h = b * 0.5;
		qm_trunc(&h, &h);
		yodd = (h * 2.0 != b) ? 1 : 0;
	}
	if (a == 0.0) {
		if (b > 0.0) {
			*r = (yodd != 0) ? a : 0.0;
		} else {
			_q9_seterrno(QM_ERANGE);
			qm_inf(r, (yodd != 0 && (qm_hi(&a) & 0x80000000UL) != 0));
		}
		return;
	}
	if (qm_isbad(&b) != 0) {        /* y = +-inf */
		t = (a < 0.0) ? -a : a;
		if (t == 1.0)
			*r = 1.0;
		else if ((t > 1.0) == (b > 0.0))
			qm_inf(r, 0);
		else
			*r = 0.0;
		return;
	}
	if (yint != 0 && b < 2147483647.0 && b > -2147483647.0 &&
	    qm_isbad(&a) == 0) {
		qm_ipow(&a, (long)b, r);
		return;
	}
	if (a < 0.0) {
		if (yint == 0) {
			_q9_seterrno(QM_EDOM);
			qm_nan(r);
			return;
		}
		a = -a;
	}
	qm_log(&a, &t);
	t = t * b;
	qm_exp(&t, &h);
	if (*x < 0.0 && yodd != 0)
		h = -h;
	*r = h;
}

/*===========================================================================
 * strtod, atof
 *===========================================================================*/

/* Function: qm_strtod
 * Converts a decimal string: [blanks][sign]digits[.digits][e[sign]digits].
 * Parameters: s string; end receives the first unused character (may be
 *             0); r result.
 * Returns: Nothing. */
void qm_strtod(char *s, char **end, double *r)
{
	char *p;
	char *q;
	long dig[3];
	double m;
	long ex;
	long es;
	long nd;
	long sd;
	long d;
	int neg;
	int eneg;

	p = s;
	while (*p == ' ' || *p == 9 || *p == 10 || *p == 13)
		p = p + 1;
	neg = 0;
	if (*p == '-' || *p == '+') {
		neg = (*p == '-') ? 1 : 0;
		p = p + 1;
	}
	dig[0] = 0;
	dig[1] = 0;
	dig[2] = 0;
	ex = 0;
	nd = 0;                 /* digits seen */
	sd = 0;                 /* significant digits kept (max 18) */
	while (*p >= '0' && *p <= '9') {
		d = *p - '0';
		if (sd == 0 && d == 0) {
			/* leading zero */
		} else if (sd < 9) {
			dig[0] = dig[0] * 10 + d;
			sd = sd + 1;
		} else if (sd < 18) {
			dig[1] = dig[1] * 10 + d;
			dig[2] = dig[2] + 1;
			sd = sd + 1;
		} else {
			ex = ex + 1;
		}
		nd = nd + 1;
		p = p + 1;
	}
	if (*p == '.') {
		p = p + 1;
		while (*p >= '0' && *p <= '9') {
			d = *p - '0';
			if (sd == 0 && d == 0) {
				ex = ex - 1;
			} else if (sd < 9) {
				dig[0] = dig[0] * 10 + d;
				sd = sd + 1;
				ex = ex - 1;
			} else if (sd < 18) {
				dig[1] = dig[1] * 10 + d;
				dig[2] = dig[2] + 1;
				sd = sd + 1;
				ex = ex - 1;
			}
			nd = nd + 1;
			p = p + 1;
		}
	}
	if (nd == 0) {
		if (end != 0)
			*end = s;
		*r = 0.0;
		return;
	}
	if (*p == 'e' || *p == 'E') {
		q = p + 1;
		eneg = 0;
		if (*q == '-' || *q == '+') {
			eneg = (*q == '-') ? 1 : 0;
			q = q + 1;
		}
		if (*q >= '0' && *q <= '9') {
			es = 0;
			while (*q >= '0' && *q <= '9') {
				if (es < 10000)
					es = es * 10 + (*q - '0');
				q = q + 1;
			}
			ex = (eneg != 0) ? ex - es : ex + es;
			p = q;
		}
	}
	if (end != 0)
		*end = p;
	/* value = (dig[0] * 10^dig[2] + dig[1]) * 10^ex */
	if (sd == 0) {
		m = 0.0;
	} else if (ex + sd > 330) {
		_q9_seterrno(QM_ERANGE);
		qm_inf(&m, 0);
	} else if (ex + sd < -345) {
		m = 0.0;
	} else {
		_qm_dec(dig, ex, &m);
	}
	if (neg != 0)
		m = -m;
	*r = m;
}
