/*-------------------------------------------------------------------------------------------------
 * File:        printf.c
 *
 * Description: printf, fprintf and sprintf formatting for the Q9 68k runtime, without compiler
 *              varargs support.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-05| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.11| English source header                                                    | cla
 * 26-09-17| 0.12| printf %f for binary64 values                                            | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/* The printf.a adapter packs the arguments into one contiguous field:
 *     args[0] = first argument, args[1] = second, ...
 * This avoids varargs and parameter-address handling in the bootstrap subset. The format string is
 * args[0] for printf and args[1] for fprintf/sprintf.
 *
 * The output sink is global state: qp_sink selects buffered output to a path via _os_write or
 * direct output to a string buffer. This keeps the call surface compatible with the restricted
 * compiler subset.
 *
 * _os_write(path, buffer, &count) uses path 1 for standard output and path 2 for diagnostics. QCC
 * emits this calling convention directly.
 *
 * Format characters are written as numeric constants rather than character literals to keep the
 * source within the bootstrap subset. The source remains within the QCC subset: no string
 * concatenation, nested indexing through pointer fields, or function-local static storage.
 */

extern int _os_write(int path, char *buf, int *count);

#define QP_BUF 128

int qp_sink;                    /* 0 = path output, 1 = string buffer. */
int qp_path;                    /* Destination path when qp_sink == 0. */
char *qp_dst;                   /* Write position when qp_sink == 1. */
int qp_cnt;                     /* Emitted characters; the return value. */

char qp_buf[QP_BUF];            /* Buffer for pending output. */
int qp_len;                     /* Bytes currently used. */

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_flush
 * Description: Flush and clear the output buffer. A string sink has nothing to flush; qp_putc
 *              writes directly to its destination.
 * Parameter:   none
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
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
	n = qp_len;
	/* Handle partial writes: _os_write updates n with number of bytes written. */
	_os_write(qp_path, qp_buf, &n);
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

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_putc
 * Description: Send one character to the active output sink.
 * Parameter:   int c                                 character
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
void qp_putc(int c)
{
	qp_cnt = qp_cnt + 1;
	if (qp_sink != 0) {
		*qp_dst = c;
		qp_dst++;
		return;
	}
	if (qp_len >= QP_BUF)
		qp_flush();
	qp_buf[qp_len] = c;
	qp_len = qp_len + 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_putn
 * Description: Emit at most prec characters of a string; prec < 0 means unlimited. This handles
 *              both %s and %.*s; NULL prints "(null)".
 * Parameter:   char *s                               string
 *              int prec                              maximum character count, < 0 = unlimited
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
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

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_num
 * Description: Emit an unsigned value in base b. The digits are generated backwards, stored in a
 *              small buffer and output in reverse order.
 * Parameter:   unsigned int v                        value
 *              int b                                 base (10 or 16)
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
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

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_int
 * Description: Emit a signed decimal integer. The smallest int has no positive counterpart: -v
 *              keeps the same bit pattern, which still works because qp_num reads its argument
 *              unsigned ($80000000 becomes 2147483648).
 * Parameter:   int v                                 value
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
void qp_int(int v)
{
	if (v < 0) {
		qp_putc(45);                    /* - */
		qp_num(-v, 10);
		return;
	}
	qp_num(v, 10);
}

/* IEEE-754 binary64 to decimal text for printf("%f").
 *
 * This is the inverse of tools/dec2ieee.c: there text is converted to a bit pattern with an
 * integer bignum (no floating point is available during self-compilation), here the bit pattern is
 * converted to text for the same reason. The code MUST stay in this file: a call across
 * translation units does not find its target (see qp_pathof below, same restriction).
 *
 * %f requires a FIXED number of fraction digits (six, the C89 default) instead of a shortest
 * round-trip representation as for %g, which is a simpler problem: the result is the integer
 * round(value * 10^6).
 *
 * value = M * 2^E, M an integer (53 bits including the implicit bit for normal numbers, 52 bits
 * without it for subnormal numbers), E in [-1074, 971] (binary64 limits).
 *
 *   E >= 0: M * 2^E * 10^6 is an EXACT integer, no rounding needed.
 *   E <  0: M * 10^6 must be divided by 2^(-E). The divisor is a power of two, so a right shift
 *   with a check of the highest shifted-out bit (round half up) is enough; no general bignum
 *   division is needed.
 *
 * Buffer as in dec2ieee.c: 260 limbs of 16 bits (4160 bits) are far more than the binary64 range
 * needs, but the same value avoids a second estimate. The intermediate result lives at FILE scope,
 * not on the stack: it is about one kilobyte, and the stack of a target module is small.
 */
typedef struct {
	int n;
	unsigned long d[260];
} IBig;

static IBig i2dM;

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigZero
 * Description: Set a big integer to zero.
 * Parameter:   IBig *a                               big integer
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
static void ibigZero(IBig *a)
{
	a->n = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigTrim
 * Description: Remove leading zero limbs.
 * Parameter:   IBig *a                               big integer
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
static void ibigTrim(IBig *a)
{
	while (a->n > 0 && a->d[a->n - 1] == 0UL)
		a->n--;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigIsZero
 * Description: Test a big integer for zero.
 * Parameter:   const IBig *a                         big integer
 * Return:      int                                   nonzero if the value is zero
 *-------------------------------------------------------------------------------------------------*/
static int ibigIsZero(const IBig *a)
{
	return a->n == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigSetSmall
 * Description: Set a big integer from an unsigned long.
 * Parameter:   IBig *a                               big integer
 *              unsigned long v                       value
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
static void ibigSetSmall(IBig *a, unsigned long v)
{
	ibigZero(a);
	while (v != 0UL && a->n < 260) {
		a->d[a->n] = v & 0xFFFFUL;
		a->n = a->n + 1;
		v = v >> 16;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigMulAddSmall
 * Description: Compute a = a * m + add (m, add < 2^16).
 * Parameter:   IBig *a                               big integer
 *              unsigned long m                       factor
 *              unsigned long add                     addend
 * Return:      int                                   1 on success, 0 on overflow of the limb
 *                                                    buffer
 *-------------------------------------------------------------------------------------------------*/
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

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigShiftLeft
 * Description: Shift a big integer left by a number of bits.
 * Parameter:   IBig *a                               big integer
 *              long bits                             shift count
 * Return:      int                                   1 on success, 0 on overflow of the limb
 *                                                    buffer
 *-------------------------------------------------------------------------------------------------*/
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

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigGetBit
 * Description: Read one bit (0 = least significant).
 * Parameter:   const IBig *a                         big integer
 *              long bit                              bit position
 * Return:      int                                   the bit, 0 outside the range
 *-------------------------------------------------------------------------------------------------*/
static int ibigGetBit(const IBig *a, long bit)
{
	long limb;

	limb = bit / 16L;
	if (bit < 0L || limb >= (long) a->n)
		return 0;
	return (int) ((a->d[limb] >> (bit % 16L)) & 1UL);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigShiftRight
 * Description: Compute a >>= bits WITHOUT rounding; the caller reads the shifted-out bit with
 *              ibigGetBit beforehand.
 * Parameter:   IBig *a                               big integer
 *              long bits                             shift count
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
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

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigDivSmall
 * Description: Divide by a small divisor (<= 65535), from the most significant limb down, in one
 *              pass. Used only for the decimal output (divisor 10), not for the rounding, which
 *              uses ibigShiftRight because the binary64 divisor is always a power of two.
 * Parameter:   IBig *a                               big integer, replaced by the quotient
 *              unsigned long dv                      divisor
 * Return:      unsigned long                         remainder
 *-------------------------------------------------------------------------------------------------*/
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

/*-------------------------------------------------------------------------------------------------
 * Function:    ibigSetMantissa
 * Description: Build the mantissa M (up to 53 bits) directly from the bit fields: four 16-bit
 *              digits in base 65536, most significant first.
 * Parameter:   IBig *m                               result
 *              unsigned long hi                      upper 32 bits of the double
 *              unsigned long lo                      lower 32 bits of the double
 *              int implicit                          1 for normal numbers (implicit leading bit),
 *                                                    0 for subnormal numbers
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
static void ibigSetMantissa(IBig *m, unsigned long hi, unsigned long lo, int implicit)
{
	unsigned long mhi20;

	mhi20 = hi & 0xFFFFFUL;                 /* mantissa bits 32..51 */
	ibigSetSmall(m, (unsigned long) ((implicit << 4) | ((mhi20 >> 16) & 0xFUL)));
	ibigMulAddSmall(m, 65536UL, mhi20 & 0xFFFFUL);
	ibigMulAddSmall(m, 65536UL, (lo >> 16) & 0xFFFFUL);
	ibigMulAddSmall(m, 65536UL, lo & 0xFFFFUL);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_double
 * Description: Format a binary64 bit pattern as decimal text with six fraction digits
 *              (printf("%f", x) and related forms).
 * Parameter:   unsigned long hi                      upper 32 bits (sign, exponent, upper mantissa
 *                                                    bits)
 *              unsigned long lo                      lower 32 bits of the mantissa
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
void qp_double(unsigned long hi, unsigned long lo)
{
	int sign;
	int biased;
	long e;
	char digits[340];
	int ndig;
	unsigned long r;

	sign = (int) ((hi >> 31) & 1UL);
	biased = (int) ((hi >> 20) & 0x7FFUL);

	if (biased == 0x7FF) {
		/* Infinity or NaN: not used by the tool chain, but silently
		   wrong digits would be worse than this text. */
		if (sign)
			qp_putc(45);            /* - */
		if ((hi & 0xFFFFFUL) == 0UL && lo == 0UL)
			qp_putn("inf", -1);
		else
			qp_putn("nan", -1);
		return;
	}

	if (sign)
		qp_putc(45);                    /* - */

	if (biased == 0 && (hi & 0xFFFFFUL) == 0UL && lo == 0UL) {
		/* Zero (also -0.0: the sign has already been printed). */
		qp_putn("0.000000", -1);
		return;
	}

	ibigSetMantissa(&i2dM, hi, lo, biased != 0);
	/* e is the binary exponent of M: value = M * 2^e. The 52 fraction bits
	   are already part of the integer M, hence minus 52. Subnormal numbers
	   have NO bias adjustment (biased is 0; the real exponent is that of
	   the smallest normal number: 1-1023). */
	e = (biased != 0 ? (long) biased - 1023L : 1L - 1023L) - 52L;

	if (e >= 0L) {
		/* M * 2^e * 10^6 is exact: no rounding. */
		if (!ibigShiftLeft(&i2dM, e)) {
			qp_putn("ovfl", -1);
			return;
		}
		/* Multiplying by 1000000 in one step would need up to 36 bits for
		   d[i]*m with full 16-bit limbs; unsigned long is 32 bits here and
		   the carry would be lost. 100^3 = 1000000 and 65535*100 fits into
		   32 bits, so multiply three times by the small factor. */
		ibigMulAddSmall(&i2dM, 100UL, 0UL);
		ibigMulAddSmall(&i2dM, 100UL, 0UL);
		ibigMulAddSmall(&i2dM, 100UL, 0UL);
	} else {
		int roundUp;

		/* Multiplying by 1000000 in one step would need up to 36 bits for
		   d[i]*m with full 16-bit limbs; unsigned long is 32 bits here and
		   the carry would be lost. 100^3 = 1000000 and 65535*100 fits into
		   32 bits, so multiply three times by the small factor. */
		ibigMulAddSmall(&i2dM, 100UL, 0UL);
		ibigMulAddSmall(&i2dM, 100UL, 0UL);
		ibigMulAddSmall(&i2dM, 100UL, 0UL);
		/* Divide by 2^(-e): the highest shifted-out bit decides about
		   rounding up (round half up; C89 prescribes no rounding direction
		   for %f, and the bit patterns themselves were produced with
		   round-to-even when the input was read, see dec2ieee.c). */
		roundUp = ibigGetBit(&i2dM, -e - 1L);
		ibigShiftRight(&i2dM, -e);
		if (roundUp)
			ibigMulAddSmall(&i2dM, 1UL, 1UL);
	}

	/* Collect the decimal digits backwards (as in qp_num), at least seven
	   (one before and six after the decimal point); shorter values are
	   padded with zeros on the left. */
	ndig = 0;
	while (!ibigIsZero(&i2dM) && ndig < 340) {
		r = ibigDivSmall(&i2dM, 10UL);
		digits[ndig] = (char) (48 + r);
		ndig = ndig + 1;
	}
	while (ndig < 7) {
		digits[ndig] = 48;
		ndig = ndig + 1;
	}
	while (ndig > 0) {
		ndig = ndig - 1;
		if (ndig == 5)
			qp_putc(46);             /* . */
		qp_putc(digits[ndig]);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_run
 * Description: Shared formatter. fi is the index of the format string; the variadic arguments
 *              start at fi+1. Supported forms are %d %i %u %x %c %s %f %F %%, the length modifier
 *              l, and the precision .number or .* (for %s). The l modifier is ignored: on the 68k,
 *              int and long are both 32 bits, so %ld and %d are identical. Everything else is
 *              passed through UNCHANGED; a width such as %20s remains text instead of being
 *              silently misaligned, and a precision on a number (%.3d) also takes this branch.
 * Parameter:   int *args                             argument frame
 *              int fi                                index of the format string
 * Return:      int                                   number of characters emitted
 *-------------------------------------------------------------------------------------------------*/
int qp_run(int *args, int fi)
{
	char *f;
	char *spec;
	int ai;
	int c;
	int prec;
	int firstArg;

	f = (char *) args[fi];
	ai = fi + 1;
	/* DOUBLE ARGUMENTS (2026-09-17): printf.a copies d0/d1/stack
	   MECHANICALLY into this field and knows nothing about types. For all
	   arguments except the FIRST this is enough: once an argument no longer
	   fits into a register (whatever its type), all following arguments are
	   passed on the stack as well, one after the other; a double occupies
	   two consecutive args[] cells (hi, lo). ONLY the FIRST variadic
	   argument is special: a 4-byte value is in d1 (args[fi+1]), but a
	   double no longer fits next to the format in d0 and goes COMPLETELY
	   onto the stack, leaving d1 unused. Its two halves are then where the
	   stack part lands anyway: args[fi+2]/args[fi+3] (fi+1 is the unused d1
	   slot and is skipped). */
	firstArg = 1;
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
		prec = -1;
		while (*f != 0) {
			if (*f == 108) {        /* l */
				f++;
				continue;
			}
			if (*f == 46) {         /* . */
				f++;
				if (*f == 42) {                 /* * */
					prec = args[ai];
					ai = ai + 1;
					firstArg = 0;
					f++;
				} else {
					prec = 0;
					while (*f >= 48 && *f <= 57) {
						prec = prec * 10 + (*f - 48);
						f++;
					}
				}
				continue;
			}
			break;
		}
		c = *f;
		if (c == 0)
			break;
		f++;
		if (prec >= 0 && c != 115) {
			/* Precision on anything other than %s: pass it through unchanged. */
			while (spec < f) {
				qp_putc(*spec);
				spec++;
			}
		} else if (c == 37) {                   /* % */
			qp_putc(37);
		} else if (c == 100 || c == 105) {      /* d i */
			qp_int(args[ai]);
			ai = ai + 1;
			firstArg = 0;
		} else if (c == 117) {                  /* u */
			qp_num(args[ai], 10);
			ai = ai + 1;
			firstArg = 0;
		} else if (c == 120) {                  /* x */
			qp_num(args[ai], 16);
			ai = ai + 1;
			firstArg = 0;
		} else if (c == 99) {                   /* c */
			qp_putc(args[ai]);
			ai = ai + 1;
			firstArg = 0;
		} else if (c == 115) {                  /* s */
			qp_putn((char *) args[ai], prec);
			ai = ai + 1;
			firstArg = 0;
		} else if (c == 102 || c == 70) {       /* f F, see above */
			if (firstArg) {
				qp_double((unsigned long) args[ai + 1], (unsigned long) args[ai + 2]);
				ai = ai + 3;
			} else {
				qp_double((unsigned long) args[ai], (unsigned long) args[ai + 1]);
				ai = ai + 2;
			}
			firstArg = 0;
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

/*-------------------------------------------------------------------------------------------------
 * Function:    qp_pathof
 * Description: Return the path number represented by a FILE*. A FILE* is the address of a table
 *              entry containing the path number (see file.c). FILE* == 0 maps to path 2, the error
 *              channel: the QCC bootstrap source declares stderr as an unassigned pointer and
 *              calls fprintf(stderr, ...), so diagnostics are at least readable on path 2. An
 *              entry containing 0 represents a CLOSED file; it returns -1, and qp_flush discards
 *              the bytes instead of writing to path 0. The same logic exists in file.c and is
 *              duplicated on purpose: QCC names definitions "tc_<name>" while a call searches for
 *              the plain name, so a call across translation units cannot find its target.
 * Parameter:   int fp                                FILE handle
 * Return:      int                                   path number, or -1 for a closed file
 *-------------------------------------------------------------------------------------------------*/
int qp_pathof(int fp)
{
	int *slot;

	if (fp == 0)
		return 2;
	slot = (int *) fp;
	if (*slot == 0)
		return -1;
	return *slot;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    printf_a
 * Description: Format output to standard output.
 * Parameter:   int *args                             argument frame: format, arguments
 * Return:      int                                   number of characters written
 *-------------------------------------------------------------------------------------------------*/
int printf_a(int *args)
{
	qp_sink = 0;
	qp_path = 1;
	return qp_run(args, 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fprintf_a
 * Description: Format output to a stream. A closed stream is never written and reports -1, as C89
 *              requires a negative result on error.
 * Parameter:   int *args                             argument frame: stream, format, arguments
 * Return:      int                                   number of characters written, or -1
 *-------------------------------------------------------------------------------------------------*/
int fprintf_a(int *args)
{
	int p;

	p = qp_pathof(args[0]);
	if (p < 0)
		return -1;
	qp_sink = 0;
	qp_path = p;
	return qp_run(args, 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sprintf_a
 * Description: Format output into a caller buffer and append the terminating NUL, which is not
 *              counted in the result (C89).
 * Parameter:   int *args                             argument frame: buffer, format, arguments
 * Return:      int                                   number of characters stored
 *-------------------------------------------------------------------------------------------------*/
int sprintf_a(int *args)
{
	int n;

	qp_dst = (char *) args[0];
	if (qp_dst == 0)
		return 0;
	qp_sink = 1;
	n = qp_run(args, 1);
	*qp_dst = 0;
	qp_sink = 0;
	return n;
}
