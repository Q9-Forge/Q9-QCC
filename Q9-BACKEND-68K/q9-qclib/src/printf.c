/*-------------------------------------------------------------------------------------------------
 * File:        printf.c
 *
 * Description: Formatted output (printf, fprintf, sprintf) for the Q9 68k runtime without relying on
 *              compiler varargs support.
 * Owner:       afoe / cla
 * Version:     0.30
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
 *---------+-----+--------------------------------------------------------------------------+------
 */
/* printf, fprintf, and sprintf implementation for qclib.
 *
 * The printf.a adapter packs arguments into one contiguous field:
 *
 *     args[0] = first argument, args[1] = second, ...
 *
 * This avoids varargs and parameter-address handling in the bootstrap subset.
 * The format string is args[0] for printf and args[1] for fprintf/sprintf.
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

/* Output and FILE resolution live in file.c (terminal LF handling). */
int qf_out(int p, char *buf, int n);
int qf_pathof(int fp);
int *qf_std(int n);

#define QP_BUF 128

int qp_sink;                    /* 0 = system path, 1 = string buffer. */
int qp_path;                    /* Destination path when qp_sink == 0. */
char *qp_dst;                   /* Write position when qp_sink == 1. */
int qp_cnt;                     /* Emitted characters; the return value. */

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
		*qp_dst = c;
		qp_dst++;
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

/* Function: qp_digits
 * Converts an unsigned value to digits in REVERSE order.
 * Parameters: v value; b base (8, 10, 16); up 1 for upper-case hex;
 *             d buffer (at least 12 bytes).
 * Returns: Number of digits (at least 1, "0" for v == 0). */
static int qp_digits(unsigned int v, int b, int up, char *d)
{
	int i;
	int r;

	i = 0;
	if (v == 0) {
		d[0] = 48;                      /* 0 */
		return 1;
	}
	while (v != 0) {
		r = v % b;
		if (r < 10)
			d[i] = 48 + r;          /* 0 */
		else if (up)
			d[i] = 65 + (r - 10);   /* A */
		else
			d[i] = 97 + (r - 10);   /* a */
		v = v / b;
		i = i + 1;
	}
	return i;
}

/* Function: qp_conv
 * Emits one integer conversion with C89 flags, width and precision.
 * Parameters: v value (bit pattern); c conversion (d i u x X o p);
 *             fl flags (1 '-', 2 '0', 4 '+', 8 ' ', 16 '#');
 *             width minimum field width (-1 none); prec minimum digits
 *             (-1 none).
 * Returns: Nothing. */
static void qp_conv(int v, int c, int fl, int width, int prec)
{
	char d[12];
	char pre[3];
	int npre;
	int nd;
	int zeros;
	int total;
	int neg;
	int k;
	unsigned int u;

	npre = 0;
	neg = 0;
	u = v;
	if (c == 100 || c == 105) {             /* d i */
		if (v < 0) {
			neg = 1;
			u = -v;
		}
		nd = qp_digits(u, 10, 0, d);
		if (neg)
			{ pre[npre] = 45; npre = npre + 1; }   /* - */
		else if (fl & 4)
			{ pre[npre] = 43; npre = npre + 1; }   /* + */
		else if (fl & 8)
			{ pre[npre] = 32; npre = npre + 1; }   /* space */
	} else if (c == 111) {                  /* o */
		nd = qp_digits(u, 8, 0, d);
		if ((fl & 16) && u != 0) {
			pre[0] = 48;                    /* 0 */
			npre = 1;
		}
	} else if (c == 120 || c == 88 || c == 112) {   /* x X p */
		nd = qp_digits(u, 16, c == 88, d);
		if (((fl & 16) && u != 0) || c == 112) {
			pre[0] = 48;                    /* 0 */
			pre[1] = c == 88 ? 88 : 120;    /* X x */
			npre = 2;
		}
	} else {                                /* u */
		nd = qp_digits(u, 10, 0, d);
	}
	if (prec == 0 && u == 0)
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

/* Shared formatter. fi is the format-string index; variadic arguments start
 * at fi+1.
 *
 * Supported: %d %i %u %x %X %o %p %c %s %f %%, flags - 0 + space #, a
 * field width (number or *), a precision (.number or .*; for numbers the
 * minimum digit count, for %s the maximum length), length modifiers l h L
 * (ignored: int and long are both 32 bit on 68k). 2026-11-15 cla: flags,
 * width and number precision added -- the Q9-Tools print "%08lx", "%3d",
 * "%03d" everywhere, before they came out literally. %f ignores width
 * and flags.
 *
 * Anything else is passed through unchanged instead of being dropped.
 */
/* Function: qp_run
 * Interprets one format string and its argument frame.
 * Parameters: args Runtime arguments; fi Format-string index.
 * Returns: Number of emitted characters, or a negative format error. */
int qp_run(int *args, int fi)
{
	char *f;
	char *spec;
	int ai;
	int c;
	int prec;
	int width;
	int fl;
	int n;
	char *str;
	int firstArg;

	f = (char *) args[fi];
	ai = fi + 1;
	/* SWITCH FOR double ARGUMENTS (2026-09-17): printf.a copies d0/d1/stack MECHANICALLY into
	   this array -- it knows nothing about types. For ALL arguments except the FIRST this is
	   enough: as soon as one argument no longer fits into a register (whatever its type), all
	   following ones spill as well, following the measured byte-offset model
	   (docs/FLOAT_PLAN_de.md) -- from then on everything simply lies one after the other on the
	   stack, and a double occupies two consecutive args[] cells (hi, lo) instead of one. Only the
	   FIRST variadic argument is a special case: a "normal" (4-byte) value lies in d1
	   (args[fi+1], the previous assumption), but a double no longer fits next to the format
	   string in d0 -- it goes COMPLETELY onto the stack, and d1 stays an unused garbage cell. The
	   two halves then lie where the stack part lands mechanically anyway: args[fi+2]/args[fi+3]
	   (fi+1 remains the unused d1 cell and is simply skipped). */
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
			firstArg = 0;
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
				firstArg = 0;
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
		while (*f == 108 || *f == 104 || *f == 76)      /* l h L */
			f++;
		c = *f;
		if (c == 0)
			break;
		f++;
		if (c == 37) {                          /* % */
			qp_putc(37);
		} else if (c == 100 || c == 105 || c == 117 || c == 120 ||
		           c == 88 || c == 111 || c == 112) {   /* d i u x X o p */
			qp_conv(args[ai], c, fl, width, prec);
			ai = ai + 1;
			firstArg = 0;
		} else if (c == 99) {                   /* c */
			if ((fl & 1) == 0)
				qp_pad(32, width - 1);
			qp_putc(args[ai]);
			if (fl & 1)
				qp_pad(32, width - 1);
			ai = ai + 1;
			firstArg = 0;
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
			firstArg = 0;
		} else if (c == 102 || c == 70) {       /* f F -- s.o., 2026-09-17 */
			if (firstArg) {
				qp_fdouble((unsigned long) args[ai + 1], (unsigned long) args[ai + 2],
				           fl, width, prec);
				ai = ai + 3;
			} else {
				qp_fdouble((unsigned long) args[ai], (unsigned long) args[ai + 1],
				           fl, width, prec);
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

/* Function: printf_a
 * Formats output to the standard output stream.
 * Parameters: args Runtime argument frame.
 * Returns: Formatted character count. */
int printf_a(int *args)
{
	qp_sink = 0;
	qp_path = qf_pathof((int) qf_std(1));
	return qp_run(args, 0);
}

/* Never write to a closed file, and report the failure: C89 requires a
   negative return value on error. Without this check fprintf would report
   a character count while qp_flush discarded the bytes. */
/* Function: fprintf_a
 * Formats output to a selected FILE stream.
 * Parameters: args Runtime argument frame.
 * Returns: Formatted character count. */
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

/* sprintf appends the terminating NUL, which is excluded from the return
   value as required by C89. */
/* Function: sprintf_a
 * Formats output into a caller-provided character buffer.
 * Parameters: args Runtime argument frame.
 * Returns: Formatted character count. */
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
