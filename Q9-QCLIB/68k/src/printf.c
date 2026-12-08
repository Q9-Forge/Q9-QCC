/*-------------------------------------------------------------------------------------------------
 * File:        printf.c
 *
 * Description: Formatted output (printf, fprintf, sprintf) for the Q9 68k runtime without relying on
 *              compiler varargs support.
 * Owner:       afoe / cla
 * Version:     0.45
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.10| Initial version                                                          | afoe
 * 26-11-15| 0.20| Flags, field width and number precision; output through qf_out           | cla
 * 26-11-18| 0.25| %f with precision and field width, rounding half to even                 | cla
 * 26-12-02| 0.30| Port into the cleaned tree: English comments, neutral wording            | cla
 * 26-12-06| 0.40| Built with -regabi: printf, fprintf and sprintf are variadic functions   | ada
 *         |     | of their own, printf.a removed; the "..." arguments are always on the    |
 *         |     | stack, so the special case of a double as first argument is gone        |
 * 26-12-06| 0.41| Comments: -regabi is gone, the register convention is the only mode      | cla
 * 26-12-07| 0.42| Add bounded snprintf and vsnprintf output                         | lucy
 * 26-12-07| 0.43| C99 length modifiers: hh and h narrow the value, ll and j read a 64-bit  | ada
 *         |     | long long (two cells), z and t are 32 bits like l                       |
 * 26-12-08| 0.44| j: two cells only for d and i (intmax_t); u, o, x, X read one cell,       | ada
 *         |     | because uintmax_t has 32 bits on 68k (stdint.h)                          |
 * 26-12-08| 0.45| j reads two cells again for every conversion: uintmax_t is now unsigned  | ada
 *         |     | long long (package 2)                                                    |
 *---------+-----+--------------------------------------------------------------------------+------
 */
/* printf, fprintf, and sprintf implementation for qclib.
 *
 * The file is built with the register convention (docs/ABI_68K.md section 5): the named
 * parameters of a variadic function come in d0/d1, every "..." argument lies on the stack,
 * ascending from 8(a5), a double as 8 bytes (high long first). The formatter does not use va_arg: QCC's va_arg expects a double
 * in its boxed form, while callers through CALLEXT pass the real 8 bytes. It walks the stack
 * area as an int array instead, which QP_VA_FIRST locates (see there).
 *
 * The output sink is global state: qp_sink selects buffered system output via
 * _os_write or direct output to a string buffer. This keeps the call surface
 * compatible with the restricted compiler subset.
 *
 * _os_write(path, buffer, &count) uses path 1 for standard output and path 2
 * for diagnostics. QCC emits the first-arguments-in-registers calling convention directly.
 *
 * Format characters are represented as numeric constants rather than
 * character literals to keep the generated source within the bootstrap subset.
 *
 * The source remains within the QCC subset: no string concatenation, nested
 * indexing through pointer fields, or function-local static storage. */

#include <stddef.h>

/* Output and FILE resolution live in file.c (terminal LF handling). */
extern int qf_out(int p, char *buf, int n);
extern int qf_pathof(int fp);
extern int *q9_standard_stream(int n);

/* Address of the first "..." argument of a variadic function (register convention) whose named
 * parameters all came in registers (at most two 4-byte parameters). The backend stores the
 * first named parameter at -4(a5), and the "..." arguments start at 8(a5), behind the saved a5
 * and the return address: 12 bytes, three ints, above the address of the first parameter.
 * "first" must be the FIRST named parameter of the function. */
#define QP_VA_FIRST(first) ((int *) &first + 3)

#define QP_BUF 128

int qp_sink;                    /* 0 = system path, 1 = string buffer. */
int qp_path;                    /* Destination path when qp_sink == 0. */
char *qp_dst;                   /* Write position when qp_sink == 1. */
int qp_cnt;                     /* Emitted characters; the return value. */
int qp_bounded;                 /* 1 when the string sink has a size limit. */
size_t qp_limit;                /* Maximum characters before the terminating NUL. */
size_t qp_stored;               /* Characters stored in the destination buffer. */

char qp_buf[QP_BUF];            /* Buffer for pending output. */
int qp_len;                     /* Bytes currently used. */

/* Flush and clear the output buffer. A string sink has nothing to flush;
   qp_putc writes directly to its destination. */
/* Function: qp_flush
 * Flushes the active output sink.
 * Parameters: None.
 * Returns: Nothing. */
void qp_flush(void)
{
	int n;

	if (qp_sink != 0)
		return;
	if (qp_len <= 0) {
		qp_len = 0;
		return;
	}
	if (qp_path < 0) {
		/* Invalid path (closed file): discard bytes rather than writing to
		   an unrelated path. */
		qp_len = 0;
		return;
	}
	n = qf_out(qp_path, qp_buf, qp_len);
	if (n <= 0) {
		/* nothing written or error: drop buffer to avoid infinite loop */
		qp_len = 0;
		return;
	}
	/* If only part was written, move remaining bytes to start of buffer. */
	if (n < qp_len) {
		int i = 0;
		while (n + i < qp_len) {
			qp_buf[i] = qp_buf[n + i];
			i++;
		}
		qp_len = qp_len - n;
	} else {
		qp_len = 0;
	}
}

/* Function: qp_putc
 * Sends one character to the active output sink.
 * Parameters: c Character value.
 * Returns: Nothing. */
void qp_putc(int c)
{
	qp_cnt = qp_cnt + 1;
	if (qp_sink != 0) {
		if (qp_bounded && qp_stored >= qp_limit)
			return;
		*qp_dst = c;
		qp_dst++;
		qp_stored = qp_stored + 1;
		return;
	}
	if (qp_len >= QP_BUF)
		qp_flush();
	qp_buf[qp_len] = c;
	qp_len = qp_len + 1;
}

/* Emit at most prec characters of a string; prec < 0 means unlimited. This
   handles both %s and %.*s. */
/* Function: qp_putn
 * Emits a bounded string segment.
 * Parameters: s String; prec Maximum character count.
 * Returns: Nothing. */
void qp_putn(char *s, int prec)
{
	int i;

	if (s == 0) {
		qp_putn("(null)", -1);
		return;
	}
	i = 0;
	while (s[i] != 0) {
		if (prec >= 0 && i >= prec)
			return;
		qp_putc(s[i]);
		i++;
	}
}

/* Emit an unsigned value in base b. Digits are generated backwards, so
   store them in a small buffer and output them in reverse order. */
/* Function: qp_num
 * Emits an unsigned integer in the requested base.
 * Parameters: v Value; b Base.
 * Returns: Nothing. */
void qp_num(unsigned int v, int b)
{
	char d[12];
	int i;
	int r;

	i = 0;
	if (v == 0) {
		qp_putc(48);                    /* 0 */
		return;
	}
	while (v != 0) {
		r = v % b;
		if (r < 10)
			d[i] = 48 + r;          /* 0 */
		else
			d[i] = 97 + (r - 10);   /* a */
		v = v / b;
		i = i + 1;
	}
	while (i > 0) {
		i = i - 1;
		qp_putc(d[i]);
	}
}

/* The smallest int has no positive counterpart: -v keeps the same bit
   pattern. This still works because qp_num reads its argument unsigned;
   $80000000 becomes 2147483648. */
/* Function: qp_int
 * Emits a signed decimal integer.
 * Parameters: v Value.
 * Returns: Nothing. */
void qp_int(int v)
{
	if (v < 0) {
		qp_putc(45);                    /* - */
		qp_num(-v, 10);
		return;
	}
	qp_num(v, 10);
}

/* IEEE-754 binary64 to decimal text, for printf("%f") (2026-09-17).
 *
 * The inverse of tools/dec2ieee.c: that file converts text to the bit pattern with an integer
 * bignum (no floating point is available while the compiler compiles itself), this one converts
 * the bit pattern to text for the same reason. It MUST stay in this file, not in a separate one:
 * a call across translation units does not find its target (see qp_pathof below -- the same
 * restriction, documented there).
 *
 * %f asks for a FIXED number of fraction digits (six by default in C89) instead of the shortest
 * round-trip representation of %g, which is a simpler problem: the integer round(value * 10^6)
 * is needed.
 *
 * value = M * 2^E, M an integer (53 bits including the implicit bit for normal numbers, 52 bits
 * for subnormal ones), E from [-1074, 971] (the binary64 limits).
 *
 *   E >= 0: M * 2^E * 10^6 is an EXACT integer -- no rounding needed.
 *   E <  0: M * 10^6 must be divided by 2^(-E). The divisor is a power of two, so a right shift
 *           with a check of the highest bit that falls out is enough (round half up) -- no general
 *           bignum division is needed.
 *
 * Buffer as in dec2ieee.c: 260 limbs of 16 bits (4160 bits) are far more than the binary64 range
 * needs, but the same value saves a second estimate. The intermediate result lives at FILE level,
 * not on the stack -- a little over a kilobyte, and the stack of a module is small. */

typedef struct {
	int n;
	unsigned long d[260];
} IBig;

static IBig i2dM;

static void ibigZero(IBig *a)
{
	a->n = 0;
}

static void ibigTrim(IBig *a)
{
	while (a->n > 0 && a->d[a->n - 1] == 0UL)
		a->n--;
}

static int ibigIsZero(const IBig *a)
{
	return a->n == 0;
}

static void ibigSetSmall(IBig *a, unsigned long v)
{
	ibigZero(a);
	while (v != 0UL && a->n < 260) {
		a->d[a->n] = v & 0xFFFFUL;
		a->n = a->n + 1;
		v = v >> 16;
	}
}

/* a = a * m + add (m, add < 2^16). */
static int ibigMulAddSmall(IBig *a, unsigned long m, unsigned long add)
{
	unsigned long carry;
	int i;

	carry = add;
	for (i = 0; i < a->n; i++) {
		unsigned long t;

		t = a->d[i] * m + carry;
		a->d[i] = t & 0xFFFFUL;
		carry = t >> 16;
	}
	while (carry != 0UL) {
		if (a->n >= 260)
			return 0;
		a->d[a->n] = carry & 0xFFFFUL;
		a->n = a->n + 1;
		carry = carry >> 16;
	}
	return 1;
}

static int ibigShiftLeft(IBig *a, long bits)
{
	long limbShift;
	int bitShift;
	long i;

	limbShift = bits / 16L;
	bitShift = (int) (bits % 16L);
	if (ibigIsZero(a) || bits <= 0L)
		return 1;
	if (a->n + limbShift + 1L > 260L)
		return 0;
	if (limbShift > 0L) {
		for (i = (long) a->n - 1L; i >= 0L; i--)
			a->d[i + limbShift] = a->d[i];
		for (i = 0L; i < limbShift; i++)
			a->d[i] = 0UL;
		a->n = a->n + (int) limbShift;
	}
	if (bitShift > 0) {
		unsigned long carry;

		carry = 0UL;
		for (i = limbShift; i < (long) a->n; i++) {
			unsigned long t;

			t = (a->d[i] << bitShift) | carry;
			a->d[i] = t & 0xFFFFUL;
			carry = t >> 16;
		}
		if (carry != 0UL) {
			if (a->n >= 260)
				return 0;
			a->d[a->n] = carry;
			a->n = a->n + 1;
		}
	}
	return 1;
}

/* Bit at position `bit` (0 = least significant), 0 outside the range. */
static int ibigGetBit(const IBig *a, long bit)
{
	long limb;

	limb = bit / 16L;
	if (bit < 0L || limb >= (long) a->n)
		return 0;
	return (int) ((a->d[limb] >> (bit % 16L)) & 1UL);
}

/* a >>= bits, WITHOUT rounding -- the caller has already read the bit that falls out with
   ibigGetBit. */
static void ibigShiftRight(IBig *a, long bits)
{
	long limbShift;
	int bitShift;
	long i;

	limbShift = bits / 16L;
	bitShift = (int) (bits % 16L);
	if (ibigIsZero(a) || bits <= 0L)
		return;
	if (limbShift >= (long) a->n) {
		ibigZero(a);
		return;
	}
	if (limbShift > 0L) {
		for (i = 0L; i + limbShift < (long) a->n; i++)
			a->d[i] = a->d[i + limbShift];
		a->n = a->n - (int) limbShift;
	}
	if (bitShift > 0) {
		for (i = 0L; i < (long) a->n; i++) {
			unsigned long lo;
			unsigned long hiw;

			lo = a->d[i] >> bitShift;
			hiw = (i + 1L < (long) a->n) ? a->d[i + 1L] : 0UL;
			a->d[i] = (lo | (hiw << (16 - bitShift))) & 0xFFFFUL;
		}
	}
	ibigTrim(a);
}

/* Division by a SMALL divisor (<= 65535), from the most significant limbs down -- one pass
   instead of bitwise long division. Needed only for the decimal output (divisor 10), NOT for
   the rounding itself: that goes through ibigShiftRight, because the binary64 divisor is always
   a power of two there. */
static unsigned long ibigDivSmall(IBig *a, unsigned long dv)
{
	unsigned long rem;
	int i;

	rem = 0UL;
	for (i = a->n - 1; i >= 0; i--) {
		unsigned long cur;

		cur = (rem << 16) | a->d[i];
		a->d[i] = cur / dv;
		rem = cur % dv;
	}
	ibigTrim(a);
	return rem;
}

/* Builds M (up to 53 bits) directly from the bit fields -- four 16-bit digits in base 65536,
   most significant first (the same pattern that ibigMulAddSmall uses for decimal literals in
   dec2ieee.c, with base 65536 instead of 10000). */
static void ibigSetMantissa(IBig *m, unsigned long hi, unsigned long lo, int implicit)
{
	unsigned long mhi20;

	mhi20 = hi & 0xFFFFFUL;                 /* Mantissenbits 32..51 */
	ibigSetSmall(m, (unsigned long) ((implicit << 4) | ((mhi20 >> 16) & 0xFUL)));
	ibigMulAddSmall(m, 65536UL, mhi20 & 0xFFFFUL);
	ibigMulAddSmall(m, 65536UL, (lo >> 16) & 0xFFFFUL);
	ibigMulAddSmall(m, 65536UL, lo & 0xFFFFUL);
}

static void qp_pad(int c, int n);

/* Function: qp_double
 * Formats a binary64 bit pattern as decimal text with prec fraction
 * digits (printf "%f"), exact integer arithmetic, round half to even.
 * 2026-11-18 cla: precision instead of fixed six digits, text into a
 * buffer so the caller can pad to a field width.
 * Parameters: hi upper 32 bits (sign, exponent, top of the mantissa);
 *             lo lower 32 bits; prec fraction digits (0..40); alt 1 keeps
 *             the point at prec 0 ("#"); out buffer (>= 400 bytes).
 * Returns: Length of the text in out (with a leading "-" if negative). */
int qp_double(unsigned long hi, unsigned long lo, int prec, int alt, char *out)
{
	int sign;
	int biased;
	long e;
	char digits[360];
	int ndig;
	int n;
	int k;
	unsigned long r;

	sign = (int) ((hi >> 31) & 1UL);
	biased = (int) ((hi >> 20) & 0x7FFUL);
	if (prec < 0)
		prec = 6;
	if (prec > 40)
		prec = 40;
	n = 0;
	if (sign) {
		out[n] = 45;                    /* - */
		n = n + 1;
	}
	if (biased == 0x7FF) {
		if ((hi & 0xFFFFFUL) == 0UL && lo == 0UL) {
			out[n] = 'i';
			out[n + 1] = 'n';
			out[n + 2] = 'f';
		} else {
			out[n] = 'n';
			out[n + 1] = 'a';
			out[n + 2] = 'n';
		}
		n = n + 3;
		out[n] = 0;
		return n;
	}

	if (biased == 0 && (hi & 0xFFFFFUL) == 0UL && lo == 0UL) {
		ndig = 0;
	} else {
		ibigSetMantissa(&i2dM, hi, lo, biased != 0);
		/* value = M * 2^e; the 52 fraction bits are part of M */
		e = (biased != 0 ? (long) biased - 1023L : 1L - 1023L) - 52L;
		/* times 10^prec, one small factor at a time (16-bit limbs) */
		for (k = 0; k < prec; k = k + 1)
			ibigMulAddSmall(&i2dM, 10UL, 0UL);
		if (e >= 0L) {
			if (!ibigShiftLeft(&i2dM, e)) {
				out[n] = 'o';
				out[n + 1] = 'v';
				out[n + 2] = 'f';
				out[n + 3] = 'l';
				n = n + 4;
				out[n] = 0;
				return n;
			}
		} else {
			int roundUp;
			int sticky;
			long b;

			/* divide by 2^(-e), round half to even like the host C
			   libraries: up if the highest dropped bit is set and either
			   a lower dropped bit is set or the kept value is odd */
			roundUp = ibigGetBit(&i2dM, -e - 1L);
			sticky = 0;
			for (b = 0L; b < -e - 1L && sticky == 0; b = b + 1L)
				sticky = ibigGetBit(&i2dM, b);
			ibigShiftRight(&i2dM, -e);
			if (roundUp && (sticky || ibigGetBit(&i2dM, 0L)))
				ibigMulAddSmall(&i2dM, 1UL, 1UL);
		}
		ndig = 0;
		while (!ibigIsZero(&i2dM) && ndig < 359) {
			r = ibigDivSmall(&i2dM, 10UL);
			digits[ndig] = (char) (48 + r);
			ndig = ndig + 1;
		}
	}
	/* at least one digit before the point */
	while (ndig < prec + 1) {
		digits[ndig] = 48;
		ndig = ndig + 1;
	}
	while (ndig > 0) {
		ndig = ndig - 1;
		out[n] = digits[ndig];
		n = n + 1;
		if (ndig == prec && (prec > 0 || alt != 0)) {
			out[n] = 46;                /* . */
			n = n + 1;
		}
	}
	out[n] = 0;
	return n;
}

/* Function: qp_fdouble
 * One "%f" conversion with flags and field width.
 * Parameters: hi, lo the double; fl flags (1 -, 2 0, 4 +, 8 space,
 *             16 #); width field width (-1: none); prec precision.
 * Returns: Nothing. */
void qp_fdouble(unsigned long hi, unsigned long lo, int fl, int width,
                int prec)
{
	char txt[400];
	char *t;
	int n;
	int neg;
	int sc;

	n = qp_double(hi, lo, prec, (fl & 16) != 0 ? 1 : 0, txt);
	t = txt;
	neg = (txt[0] == 45) ? 1 : 0;
	sc = 0;                             /* sign character */
	if (neg != 0) {
		sc = 45;
		t = t + 1;
		n = n - 1;
	} else if ((fl & 4) != 0) {
		sc = 43;
	} else if ((fl & 8) != 0) {
		sc = 32;
	}
	if (sc != 0)
		width = width - 1;
	if ((fl & 1) == 0 && (fl & 2) == 0)
		qp_pad(32, width - n);
	if (sc != 0)
		qp_putc(sc);
	if ((fl & 1) == 0 && (fl & 2) != 0)
		qp_pad(48, width - n);
	qp_putn(t, -1);
	if ((fl & 1) != 0)
		qp_pad(32, width - n);
}

/* Function: qp_pad
 * Emits a fill character n times (n <= 0: nothing).
 * Parameters: c fill character; n count.
 * Returns: Nothing. */
static void qp_pad(int c, int n)
{
	while (n > 0) {
		qp_putc(c);
		n = n - 1;
	}
}

/* Length modifiers of an integer conversion (C99 7.19.6.1). On 68k int, long, size_t and
   ptrdiff_t have 32 bits; long long and intmax_t have 64 bits and take two argument cells,
   the high long first. intmax_t and uintmax_t are long long and unsigned long long, so j
   takes two cells like ll. */
#define QP_LEN_INT   0                  /* none, l, z, t */
#define QP_LEN_CHAR  1                  /* hh */
#define QP_LEN_SHORT 2                  /* h */
#define QP_LEN_LLONG 3                  /* ll, j */
#define QP_DIGITS_MAX 24                /* 22 octal digits of 64 bits, rounded up */

/* Function: qp_digits
 * Converts an unsigned 64-bit value, given as two 32-bit halves, to digits in REVERSE order.
 * The value is divided by the base in 16-bit steps, so only 32-bit arithmetic is needed.
 * Parameters: hi high half; lo low half; b base (8, 10, 16); up 1 for upper-case hex;
 *             d buffer (at least QP_DIGITS_MAX bytes).
 * Returns: Number of digits (at least 1, "0" for a zero value). */
static int qp_digits(unsigned int hi, unsigned int lo, int b, int up, char *d)
{
	int i;
	unsigned int r;
	unsigned int t;
	unsigned int q1;
	unsigned int ub;

	i = 0;
	if (hi == 0 && lo == 0) {
		d[0] = 48;                      /* 0 */
		return 1;
	}
	ub = b;
	while (hi != 0 || lo != 0) {
		r = hi % ub;
		hi = hi / ub;
		t = (r << 16) | (lo >> 16);
		q1 = t / ub;
		r = t % ub;
		t = (r << 16) | (lo & 65535);
		lo = (q1 << 16) | (t / ub);
		r = t % ub;
		if (r < 10)
			d[i] = 48 + r;          /* 0 */
		else if (up)
			d[i] = 65 + (r - 10);   /* A */
		else
			d[i] = 97 + (r - 10);   /* a */
		i = i + 1;
	}
	return i;
}

/* Function: qp_conv
 * Emits one integer conversion with C89 flags, width and precision.
 * Parameters: hi high half of the 64-bit value (sign extension for a 32-bit d/i, else 0);
 *             lo low half (the 32-bit value itself); c conversion (d i u x X o p);
 *             fl flags (1 '-', 2 '0', 4 '+', 8 ' ', 16 '#');
 *             width minimum field width (-1 none); prec minimum digits
 *             (-1 none).
 * Returns: Nothing. */
static void qp_conv(unsigned int hi, unsigned int lo, int c, int fl, int width, int prec)
{
	char d[24];
	char pre[3];
	int npre;
	int nd;
	int zeros;
	int total;
	int neg;
	int k;

	npre = 0;
	neg = 0;
	if (c == 100 || c == 105) {             /* d i */
		if ((hi >> 31) != 0) {
			/* negate the 64-bit value: complement both halves, add one */
			neg = 1;
			hi = ~hi;
			lo = ~lo + 1;
			if (lo == 0)
				hi = hi + 1;
		}
		nd = qp_digits(hi, lo, 10, 0, d);
		if (neg)
			{ pre[npre] = 45; npre = npre + 1; }   /* - */
		else if (fl & 4)
			{ pre[npre] = 43; npre = npre + 1; }   /* + */
		else if (fl & 8)
			{ pre[npre] = 32; npre = npre + 1; }   /* space */
	} else if (c == 111) {                  /* o */
		nd = qp_digits(hi, lo, 8, 0, d);
		if ((fl & 16) && (hi != 0 || lo != 0)) {
			pre[0] = 48;                    /* 0 */
			npre = 1;
		}
	} else if (c == 120 || c == 88 || c == 112) {   /* x X p */
		nd = qp_digits(hi, lo, 16, c == 88, d);
		if (((fl & 16) && (hi != 0 || lo != 0)) || c == 112) {
			pre[0] = 48;                    /* 0 */
			pre[1] = c == 88 ? 88 : 120;    /* X x */
			npre = 2;
		}
	} else {                                /* u */
		nd = qp_digits(hi, lo, 10, 0, d);
	}
	if (prec == 0 && hi == 0 && lo == 0)
		nd = 0;                         /* C89: %.0d of 0 prints nothing */
	zeros = 0;
	if (prec > nd)
		zeros = prec - nd;
	total = npre + zeros + nd;
	if ((fl & 1) == 0 && (fl & 2) && prec < 0 && width > total) {
		zeros = zeros + width - total;
		total = width;
	}
	if ((fl & 1) == 0)
		qp_pad(32, width - total);
	nd = nd - 1;
	for (k = 0; k < npre; k++)
		qp_putc(pre[k]);
	qp_pad(48, zeros);
	while (nd >= 0) {
		qp_putc(d[nd]);
		nd = nd - 1;
	}
	if (fl & 1)
		qp_pad(32, width - total);
}

/* Shared formatter.
 *
 * Supported: %d %i %u %x %X %o %p %c %s %f %%, flags - 0 + space #, a
 * field width (number or *), a precision (.number or .*; for numbers the
 * minimum digit count, for %s the maximum length), length modifiers hh and h
 * (the value is narrowed to char or short), ll and j (64-bit long long in two
 * cells), l z t (32 bits like int on 68k) and L (ignored). 2026-11-15 cla: flags,
 * width and number precision added -- the Q9-Tools print "%08lx", "%3d",
 * "%03d" everywhere, before they came out literally. %f ignores width
 * and flags.
 *
 * Anything else is passed through unchanged instead of being dropped.
 */
/*-------------------------------------------------------------------------------------------------
 * Function:    qp_run
 * Description: Interpret one format string and its arguments.
 * Parameter:   char *f                               format string
 *              int *args                             the "..." arguments as ints; a double takes two (high, low)
 * Return:      int                                   number of characters written
 *-------------------------------------------------------------------------------------------------*/
int qp_run(const char *f, int *args)
{
	const char *spec;
	int ai;
	int c;
	int prec;
	int width;
	int fl;
	int n;
	int len;
	unsigned int hi;
	unsigned int lo;
	char *str;

	ai = 0;
	/* Every "..." argument lies on the stack (fixedCount window of CALLEXT, docs/ABI_68K.md
	   section 5), so a double always takes two consecutive cells (high, low), wherever it stands. */
	qp_cnt = 0;
	qp_len = 0;
	if (f == 0)
		return 0;
	while (*f != 0) {
		if (*f != 37) {                 /* % */
			qp_putc(*f);
			f++;
			continue;
		}
		spec = f;                       /* points to the percent sign */
		f++;
		fl = 0;
		width = -1;
		prec = -1;
		/* flags */
		while (*f == 45 || *f == 48 || *f == 43 || *f == 32 || *f == 35) {
			if (*f == 45)
				fl = fl | 1;            /* - */
			else if (*f == 48)
				fl = fl | 2;            /* 0 */
			else if (*f == 43)
				fl = fl | 4;            /* + */
			else if (*f == 32)
				fl = fl | 8;            /* space */
			else
				fl = fl | 16;           /* # */
			f++;
		}
		/* width */
		if (*f == 42) {                 /* * */
			width = args[ai];
			ai = ai + 1;
			if (width < 0) {
				fl = fl | 1;
				width = -width;
			}
			f++;
		} else if (*f >= 49 && *f <= 57) {
			width = 0;
			while (*f >= 48 && *f <= 57) {
				width = width * 10 + (*f - 48);
				f++;
			}
		}
		/* precision */
		if (*f == 46) {                 /* . */
			f++;
			if (*f == 42) {                 /* * */
				prec = args[ai];
				ai = ai + 1;
				f++;
			} else {
				prec = 0;
				while (*f >= 48 && *f <= 57) {
					prec = prec * 10 + (*f - 48);
					f++;
				}
			}
		}
		/* length modifiers */
		len = QP_LEN_INT;
		if (*f == 104) {                        /* h */
			len = QP_LEN_SHORT;
			f++;
			if (*f == 104) {                /* hh */
				len = QP_LEN_CHAR;
				f++;
			}
		} else if (*f == 108) {                 /* l */
			f++;
			if (*f == 108) {                /* ll */
				len = QP_LEN_LLONG;
				f++;
			}
		} else if (*f == 106) {                 /* j */
			len = QP_LEN_LLONG;
			f++;
		} else if (*f == 122 || *f == 116 || *f == 76) {   /* z t L */
			f++;
		}
		c = *f;
		if (c == 0)
			break;
		f++;
		if (c == 37) {                          /* % */
			qp_putc(37);
		} else if (c == 100 || c == 105 || c == 117 || c == 120 ||
		           c == 88 || c == 111 || c == 112) {   /* d i u x X o p */
			if (len == QP_LEN_LLONG && c != 112) {
				hi = args[ai];
				lo = args[ai + 1];
				ai = ai + 2;
			} else {
				lo = args[ai];
				ai = ai + 1;
				if (len == QP_LEN_CHAR && c != 112) {
					lo = lo & 255;
					if ((c == 100 || c == 105) && (lo & 128) != 0)
						lo = lo | 4294967040U;  /* sign-extend from 8 bits */
				} else if (len == QP_LEN_SHORT && c != 112) {
					lo = lo & 65535;
					if ((c == 100 || c == 105) && (lo & 32768) != 0)
						lo = lo | 4294901760U;  /* sign-extend from 16 bits */
				}
				hi = 0;
				if ((c == 100 || c == 105) && (lo >> 31) != 0)
					hi = 4294967295U;       /* sign extension of a 32-bit d/i */
			}
			qp_conv(hi, lo, c, fl, width, prec);
		} else if (c == 99) {                   /* c */
			if ((fl & 1) == 0)
				qp_pad(32, width - 1);
			qp_putc(args[ai]);
			if (fl & 1)
				qp_pad(32, width - 1);
			ai = ai + 1;
		} else if (c == 115) {                  /* s */
			str = (char *) args[ai];
			if (str == 0)
				str = "(null)";
			n = 0;
			while (str[n] != 0 && (prec < 0 || n < prec))
				n++;
			if ((fl & 1) == 0)
				qp_pad(32, width - n);
			qp_putn(str, prec);
			if (fl & 1)
				qp_pad(32, width - n);
			ai = ai + 1;
		} else if (c == 102 || c == 70) {       /* f F */
			qp_fdouble((unsigned long) args[ai], (unsigned long) args[ai + 1],
			           fl, width, prec);
			ai = ai + 2;
		} else {
			/* Pass unknown specifications through unchanged instead of
			   silently dropping them. */
			while (spec < f) {
				qp_putc(*spec);
				spec++;
			}
		}
	}
	qp_flush();
	return qp_cnt;
}

/* Path number represented by a FILE*.
 *
 * A FILE* is the address of a table entry containing the path number (see
 * file.c). There are two special cases:
 *
 * - FILE* == 0 maps to path 2, the error channel. QCC's bootstrap source
 *   declares stderr as an unassigned pointer and calls fprintf(stderr, ...),
 *   which is otherwise undefined against the reference clib. Diagnostics are
 *   at least readable on path 2.
 * - An entry containing 0 represents a CLOSED file. It returns -1, and
 *   qp_flush discards the bytes instead of writing to path 0.
 *
 * The same logic exists in file.c and is intentionally duplicated: QCC
 * names definitions "tc_<name>", while a call searches for the raw name, so
 * a call across translation units cannot find its target. A shared version
 * would have to be written in assembly and would be longer than this duplicate.
 */
/* Function: qp_pathof
 * Resolves a FILE handle to an Q9 path number.
 * Parameters: fp FILE handle value.
 * Returns: Q9 path number. */
int qp_pathof(int fp)
{
	return qf_pathof(fp);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    printf
 * Description: Formatted output to stdout.
 * Parameter:   char *fmt                             format string
 *              ...                                   arguments of the conversions
 * Return:      int                                   number of characters written
 *-------------------------------------------------------------------------------------------------*/
int printf(char *fmt, ...)
{
	qp_sink = 0;
	qp_path = qf_pathof((int) q9_standard_stream(1));
	return qp_run(fmt, QP_VA_FIRST(fmt));
}

/* Never write to a closed file, and report the failure: C89 requires a
   negative return value on error. Without this check fprintf would report
   a character count while qp_flush discarded the bytes. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fprintf
 * Description: Formatted output to a stream; a null stream writes to path 2.
 * Parameter:   char *fp                              stream
 *              char *fmt                             format string
 *              ...                                   arguments of the conversions
 * Return:      int                                   number of characters written, or -1 for a closed stream
 *-------------------------------------------------------------------------------------------------*/
int fprintf(char *fp, char *fmt, ...)
{
	int p;

	p = qp_pathof((int) fp);
	if (p < 0)
		return -1;
	qp_sink = 0;
	qp_path = p;
	return qp_run(fmt, QP_VA_FIRST(fp));
}

/* sprintf appends the terminating NUL, which is excluded from the return
   value as required by C89. */
/*-------------------------------------------------------------------------------------------------
 * Function:    sprintf
 * Description: Formatted output into a caller buffer, terminated with a NUL.
 * Parameter:   char *dst                             buffer
 *              char *fmt                             format string
 *              ...                                   arguments of the conversions
 * Return:      int                                   number of characters stored, excluding the NUL
 *-------------------------------------------------------------------------------------------------*/
int sprintf(char *dst, char *fmt, ...)
{
	int n;

	qp_dst = dst;
	if (qp_dst == 0)
		return 0;
	qp_sink = 1;
	qp_bounded = 0;
	n = qp_run(fmt, QP_VA_FIRST(dst));
	*qp_dst = 0;
	qp_sink = 0;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vsnprintf
 * Description: Format into a size-limited buffer from a 68k stack argument list.
 * Parameter:   char *dst                             destination buffer
 *              size_t size                           buffer size
 *              char *fmt                              format string
 *              int *args                              variadic argument slots
 * Return:      int                                    total formatted length
 *-------------------------------------------------------------------------------------------------*/
int vsnprintf(char *dst, size_t size, const char *fmt, int *args)
{
	int n;

	qp_sink = 1;
	qp_bounded = 1;
	qp_limit = size > 0 ? size - 1 : 0;
	qp_stored = 0;
	qp_dst = dst;
	n = qp_run(fmt, args);
	if (size > 0)
		*qp_dst = 0;
	qp_sink = 0;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    snprintf
 * Description: Format variadic arguments into a size-limited buffer.
 * Parameter:   char *dst                             destination buffer
 *              size_t size                           buffer size
 *              char *fmt                              format string
 *              ...                                    conversion arguments
 * Return:      int                                    total formatted length
 *-------------------------------------------------------------------------------------------------*/
int snprintf(char *dst, size_t size, const char *fmt, ...)
{
	int n;

	qp_sink = 1;
	qp_bounded = 1;
	qp_limit = size > 0 ? size - 1 : 0;
	qp_stored = 0;
	qp_dst = dst;
	/* snprintf has a third named parameter on the stack before its variadic slots. */
	n = qp_run(fmt, QP_VA_FIRST(dst) + 1);
	if (size > 0)
		*qp_dst = 0;
	qp_sink = 0;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vsprintf
 * Description: Format an argument list into an unbounded destination buffer.
 * Parameter:   char *dst                             destination buffer
 *              const char *fmt                       format string
 *              int *args                              variadic argument slots
 * Return:      int                                    formatted length
 *-------------------------------------------------------------------------------------------------*/
int vsprintf(char *dst, const char *fmt, int *args)
{
	int n;

	qp_dst = dst;
	if (dst == 0)
		return 0;
	qp_sink = 1;
	qp_bounded = 0;
	n = qp_run(fmt, args);
	*qp_dst = 0;
	qp_sink = 0;
	return n;
}
