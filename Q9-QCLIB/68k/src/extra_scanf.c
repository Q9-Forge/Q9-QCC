/*****************************************************************************
 * File:        extra_scanf.c
 * Description: C89 formatted input: sscanf, fscanf, scanf.
 * Owner:       afoe, cla
 * Version:     1.3
 * Date:        2026-12-06
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-18  cla   Created; before, all three returned -1.
 *   2   2026-12-05  cla   %f/%e/%g store a 4-byte float, %lf/%Lf a double
 *                         (float is a 4-byte type now).
 *   3   2026-12-06  ada   Built with -regabi: sscanf, fscanf and scanf are
 *                         variadic functions of their own, extra_scanf.a
 *                         removed.
 *   4   2026-12-06  cla   Notes on the convention updated: -regabi is gone,
 *                         the register convention is the only mode.
 *
 * Notes:
 *   - Register convention: the named parameters come in d0/d1, the "..."
 *     arguments lie on the stack from 8(a5) up (QS_VA_FIRST). Every
 *     conversion target is a pointer, so each takes exactly one cell.
 *   - Conversions: d i u o x X c s [set] n % and e f g E G, with "*"
 *     (no assignment), a field width and the size letters h, l, L.
 *     %f/%e/%g store a float (4 bytes), %lf/%le/%lg and %Lf a double, as
 *     C89 requires (a float was eight bytes in QCC until 2026-12-05).
 *   - Input: a string, or a stream through fgetc/ungetc (one
 *     character of pushback, as C89 guarantees).
 *   - Returns the number of assigned conversions, or EOF (-1) if the
 *     input ended before the first conversion.
 *   - State is per process (qclib is built with -remotedata).
 *****************************************************************************/

/* file.c */
extern int fgetc(char *fp);
extern int ungetc(int c, char *fp);
extern int *q9_standard_stream(int n);
/* extra_math.c */
extern void qm_strtod(char *s, char **end, double *r);

/* Address of the first "..." argument of a variadic function (register convention) whose named
 * parameters all came in registers: the first named parameter is stored at -4(a5), the "..."
 * arguments start at 8(a5), three ints higher (the same rule as QP_VA_FIRST in printf.c).
 * "first" must be the FIRST named parameter of the function. */
#define QS_VA_FIRST(first) ((int *) &first + 3)

#define QS_FLD  128             /* longest numeric field */

char *qs_str;                   /* string input position (mode 0) */
int qs_fp;                      /* stream handle (mode 1) */
int qs_mode;
int qs_count;                   /* characters consumed (%n) */
int qs_eof;                     /* input ended */

/* Function: qs_get
 * Next input character.
 * Returns: Character 0..255, or -1 at the end. */
int qs_get(void)
{
	int c;

	if (qs_mode == 0) {
		c = *qs_str & 255;
		if (c == 0) {
			qs_eof = 1;
			return -1;
		}
		qs_str = qs_str + 1;
	} else {
		c = fgetc((char *) qs_fp);
		if (c < 0) {
			qs_eof = 1;
			return -1;
		}
	}
	qs_count = qs_count + 1;
	return c;
}

/* Function: qs_unget
 * Gives back the last character read (not after the end).
 * Parameters: c the character, or -1. */
void qs_unget(int c)
{
	if (c < 0)
		return;
	qs_count = qs_count - 1;
	if (qs_mode == 0) {
		qs_str = qs_str - 1;
	} else {
		ungetc(c, (char *) qs_fp);
	}
}

/* Function: qs_space
 * Is c white space?
 * Returns: 1 or 0. */
int qs_space(int c)
{
	return (c == ' ' || c == 9 || c == 10 || c == 11 || c == 12 ||
	        c == 13) ? 1 : 0;
}

/* Function: qs_skipws
 * Skips white space in the input.
 * Returns: The first other character (already read), or -1. */
int qs_skipws(void)
{
	int c;

	c = qs_get();
	while (c >= 0 && qs_space(c) != 0)
		c = qs_get();
	return c;
}

/* Function: qs_digit
 * Value of a digit in a base.
 * Returns: 0..base-1, or -1. */
int qs_digit(int c, int base)
{
	int v;

	if (c >= '0' && c <= '9')
		v = c - '0';
	else if (c >= 'a' && c <= 'z')
		v = c - 'a' + 10;
	else if (c >= 'A' && c <= 'Z')
		v = c - 'A' + 10;
	else
		return -1;
	return (v < base) ? v : -1;
}

/* Function: qs_int
 * Reads an integer field.
 * Parameters: base 8, 10, 16, or 0 (prefix decides); width field width
 *             (<= 0: no limit); out result.
 * Returns: 1 if a number was read, 0 on a matching failure, -1 at the end
 *          of the input. */
int qs_int(int base, int width, long *out)
{
	int c;
	int neg;
	int n;
	int d;
	long v;

	if (width <= 0)
		width = 0x7fffffff;
	c = qs_skipws();
	if (c < 0)
		return -1;
	neg = 0;
	n = 0;
	if (c == '-' || c == '+') {
		neg = (c == '-') ? 1 : 0;
		n = n + 1;
		if (n >= width)
			return 0;
		c = qs_get();
	}
	if ((base == 0 || base == 16) && c == '0' && n + 1 < width) {
		n = n + 1;
		c = qs_get();
		if ((c == 'x' || c == 'X') && n + 1 < width) {
			base = 16;
			n = n + 1;
			c = qs_get();
		} else {
			if (base == 0)
				base = 8;
			qs_unget(c);
			c = '0';
			n = n - 1;
		}
	}
	if (base == 0)
		base = 10;
	v = 0;
	d = qs_digit(c, base);
	if (d < 0) {
		qs_unget(c);
		return 0;
	}
	while (d >= 0 && n < width) {
		v = v * base + d;
		n = n + 1;
		if (n >= width) {
			c = -2;             /* field full: nothing to give back */
			break;
		}
		c = qs_get();
		d = qs_digit(c, base);
	}
	if (c != -2)
		qs_unget(c);
	*out = (neg != 0) ? -v : v;
	return 1;
}

/* Function: qs_float
 * Reads a floating-point field: [sign] digits [. digits] [e [sign] digits].
 * Parameters: width field width (<= 0: no limit); out result.
 * Returns: 1, 0 (no number) or -1 (end of input). */
int qs_float(int width, double *out)
{
	char buf[QS_FLD];
	char *end;
	int c;
	int n;
	int dig;
	int lim;

	lim = (width <= 0 || width >= QS_FLD) ? QS_FLD - 1 : width;
	c = qs_skipws();
	if (c < 0)
		return -1;
	n = 0;
	dig = 0;
	if (c == '-' || c == '+') {
		buf[n] = (char)c;
		n = n + 1;
		c = (n < lim) ? qs_get() : -2;
	}
	while (c >= '0' && c <= '9' && n < lim) {
		buf[n] = (char)c;
		n = n + 1;
		dig = 1;
		c = (n < lim) ? qs_get() : -2;
	}
	if (c == '.' && n < lim) {
		buf[n] = '.';
		n = n + 1;
		c = (n < lim) ? qs_get() : -2;
		while (c >= '0' && c <= '9' && n < lim) {
			buf[n] = (char)c;
			n = n + 1;
			dig = 1;
			c = (n < lim) ? qs_get() : -2;
		}
	}
	if (dig != 0 && (c == 'e' || c == 'E') && n + 1 < lim) {
		buf[n] = 'e';
		n = n + 1;
		c = qs_get();
		if ((c == '-' || c == '+') && n < lim) {
			buf[n] = (char)c;
			n = n + 1;
			c = (n < lim) ? qs_get() : -2;
		}
		while (c >= '0' && c <= '9' && n < lim) {
			buf[n] = (char)c;
			n = n + 1;
			c = (n < lim) ? qs_get() : -2;
		}
	}
	if (c != -2)
		qs_unget(c);
	buf[n] = 0;
	if (dig == 0)
		return 0;
	qm_strtod(buf, &end, out);
	return 1;
}

/* Function: qs_inset
 * Is c in the scan set between s and e ("^" already handled)?
 * Parameters: s first set character; e one past the last one.
 * Returns: 1 or 0. */
int qs_inset(int c, char *s, char *e)
{
	int a;
	int b;

	while (s < e) {
		a = *s & 255;
		if (s + 2 < e && s[1] == '-') {
			b = s[2] & 255;
			if (c >= a && c <= b)
				return 1;
			s = s + 3;
		} else {
			if (c == a)
				return 1;
			s = s + 1;
		}
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_run
 * Description: Interpret a format against the input.
 * Parameter:   char *f                               format string
 *              int *args                             the "..." arguments: one pointer per assigning conversion
 * Return:      int                                   assignment count, or -1 if the input ended before the first conversion
 *-------------------------------------------------------------------------------------------------*/
int qs_run(char *f, int *args)
{
	char *p;
	char *ss;
	char *se;
	int ai;
	int assigned;
	int skip;
	int width;
	int size;
	int c;
	int r;
	int neg;
	int k;
	long v;
	double d;

	ai = 0;
	assigned = 0;
	qs_count = 0;
	qs_eof = 0;
	if (f == 0)
		return -1;
	while (*f != 0) {
		if (qs_space(*f & 255) != 0) {
			while (qs_space(*f & 255) != 0)
				f = f + 1;
			c = qs_skipws();
			qs_unget(c);
			continue;
		}
		if (*f != '%') {
			c = qs_get();
			if (c != (*f & 255)) {
				qs_unget(c);
				break;
			}
			f = f + 1;
			continue;
		}
		f = f + 1;
		if (*f == '%') {
			c = qs_skipws();
			if (c != '%') {
				qs_unget(c);
				break;
			}
			f = f + 1;
			continue;
		}
		skip = 0;
		if (*f == '*') {
			skip = 1;
			f = f + 1;
		}
		width = 0;
		while (*f >= '0' && *f <= '9') {
			width = width * 10 + (*f - '0');
			f = f + 1;
		}
		size = 0;
		if (*f == 'h' || *f == 'l' || *f == 'L') {
			size = *f;
			f = f + 1;
		}
		c = *f;
		if (c == 0)
			break;
		f = f + 1;
		p = 0;
		if (skip == 0 && c != 'n')
			p = (char *) args[ai];
		if (c == 'n') {
			if (skip == 0) {
				p = (char *) args[ai];
				ai = ai + 1;
				if (size == 'h')
					*(short *) p = (short) qs_count;
				else
					*(int *) p = qs_count;
			}
			continue;
		}
		if (c == 'd' || c == 'i' || c == 'u' || c == 'o' || c == 'x' ||
		    c == 'X') {
			k = 10;
			if (c == 'i')
				k = 0;
			else if (c == 'o')
				k = 8;
			else if (c == 'x' || c == 'X')
				k = 16;
			r = qs_int(k, width, &v);
			if (r <= 0) {
				if (r < 0 && assigned == 0)
					return -1;
				break;
			}
			if (skip == 0) {
				if (size == 'h')
					*(short *) p = (short) v;
				else
					*(long *) p = v;
				ai = ai + 1;
				assigned = assigned + 1;
			}
		} else if (c == 'e' || c == 'f' || c == 'g' || c == 'E' ||
		           c == 'G') {
			r = qs_float(width, &d);
			if (r <= 0) {
				if (r < 0 && assigned == 0)
					return -1;
				break;
			}
			if (skip == 0) {
				if (size == 'l' || size == 'L')
					*(double *) p = d;
				else
					*(float *) p = d;
				ai = ai + 1;
				assigned = assigned + 1;
			}
		} else if (c == 'c') {
			if (width <= 0)
				width = 1;
			for (k = 0; k < width; k = k + 1) {
				r = qs_get();
				if (r < 0)
					break;
				if (skip == 0)
					p[k] = (char) r;
			}
			if (k == 0) {
				if (assigned == 0)
					return -1;
				break;
			}
			if (skip == 0) {
				ai = ai + 1;
				assigned = assigned + 1;
			}
			if (k < width)
				break;
		} else if (c == 's') {
			r = qs_skipws();
			if (r < 0) {
				if (assigned == 0)
					return -1;
				break;
			}
			k = 0;
			while (r >= 0 && qs_space(r) == 0 &&
			       (width <= 0 || k < width)) {
				if (skip == 0)
					p[k] = (char) r;
				k = k + 1;
				if (width > 0 && k >= width) {
					r = -2;
					break;
				}
				r = qs_get();
			}
			if (r != -2)
				qs_unget(r);
			if (skip == 0) {
				p[k] = 0;
				ai = ai + 1;
				assigned = assigned + 1;
			}
		} else if (c == '[') {
			neg = 0;
			if (*f == '^') {
				neg = 1;
				f = f + 1;
			}
			ss = f;
			if (*f == ']')
				f = f + 1;          /* "]" first is a member */
			while (*f != 0 && *f != ']')
				f = f + 1;
			se = f;
			if (*f == ']')
				f = f + 1;
			k = 0;
			r = qs_get();
			while (r >= 0 && (qs_inset(r, ss, se) != neg) &&
			       (width <= 0 || k < width)) {
				if (skip == 0)
					p[k] = (char) r;
				k = k + 1;
				if (width > 0 && k >= width) {
					r = -2;
					break;
				}
				r = qs_get();
			}
			if (r != -2)
				qs_unget(r);
			if (k == 0) {
				if (r == -1 && assigned == 0)
					return -1;
				break;
			}
			if (skip == 0) {
				p[k] = 0;
				ai = ai + 1;
				assigned = assigned + 1;
			}
		} else {
			break;                  /* unknown conversion */
		}
	}
	return assigned;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sscanf
 * Description: Formatted input from a string.
 * Parameter:   char *s                               input string
 *              char *fmt                             format string
 *              ...                                   pointers to the targets
 * Return:      int                                   assignment count, or -1 if the input ended before the first conversion
 *-------------------------------------------------------------------------------------------------*/
int sscanf(char *s, char *fmt, ...)
{
	qs_mode = 0;
	qs_str = s;
	if (qs_str == 0)
		return -1;
	return qs_run(fmt, QS_VA_FIRST(s));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fscanf
 * Description: Formatted input from a stream.
 * Parameter:   char *fp                              stream
 *              char *fmt                             format string
 *              ...                                   pointers to the targets
 * Return:      int                                   assignment count, or -1 if the input ended before the first conversion
 *-------------------------------------------------------------------------------------------------*/
int fscanf(char *fp, char *fmt, ...)
{
	qs_mode = 1;
	qs_fp = (int) fp;
	return qs_run(fmt, QS_VA_FIRST(fp));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    scanf
 * Description: Formatted input from stdin.
 * Parameter:   char *fmt                             format string
 *              ...                                   pointers to the targets
 * Return:      int                                   assignment count, or -1 if the input ended before the first conversion
 *-------------------------------------------------------------------------------------------------*/
int scanf(char *fmt, ...)
{
	qs_mode = 1;
	qs_fp = (int) q9_standard_stream(0);
	return qs_run(fmt, QS_VA_FIRST(fmt));
}
