/*-------------------------------------------------------------------------------------------------
 * File:        format.c
 *
 * Description: printf core of the x86 C library for integers and strings: C89 flags, width and
 *              precision (also *), the length modifiers hh, h, l, ll, j, z and t, and the
 *              bounded output of snprintf/vsnprintf. Floating point and %n are refused with -1,
 *              so no argument is skipped silently.
 * Owner:       afoe / cla
 * Version:     0.31
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 * 26-12-07| 0.30| C99: snprintf (adapter kind 3) and vsnprintf, length modifiers hh, ll,   | ada
 *         |     | j (64 bits as two cells, low word first), z and t (32 bits)              |
 * 26-12-08| 0.31| j: two cells only for d and i (intmax_t); u, o, x, X read one cell,       | ada
 *         |     | because uintmax_t has 32 bits on x86 (stdint.h)                          |
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int fputc(int, int *);
extern int *q9_standard_stream(int);
int vsnprintf(char *dst, unsigned int size, const char *fmt, int *args);

/* Length modifiers (C99 7.19.6.1). int, long, size_t and ptrdiff_t have 32 bits on x86; long
   long and intmax_t have 64 bits and take two argument cells, the low word first (cdecl).
   uintmax_t has only 32 bits until QCC has unsigned long long (stdint.h), so j takes two
   cells for d and i only (Q9_FMT_JMAX). */
#define Q9_FMT_INT    0                 /* none, l, z, t */
#define Q9_FMT_CHAR   1                 /* hh */
#define Q9_FMT_SHORT  2                 /* h */
#define Q9_FMT_LLONG  3                 /* ll */
#define Q9_FMT_JMAX   4                 /* j */
#define Q9_FMT_NOLIMIT 0xffffffffU      /* no buffer limit (sprintf) */

/* Kinds of q9_format: which cells come before the format in the argument array. */
#define Q9_FMT_PRINTF   0               /* format, ... */
#define Q9_FMT_FPRINTF  1               /* stream, format, ... */
#define Q9_FMT_SPRINTF  2               /* buffer, format, ... */
#define Q9_FMT_SNPRINTF 3               /* buffer, size, format, ... */

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_fmt_put
 * Description: Emit one character to a string buffer or a stream. A buffer takes characters only
 *              below its limit; the caller counts every character anyway (snprintf).
 * Parameter:   int *stream                           output stream (used if dest is 0)
 *              char *dest                            string buffer, or 0
 *              int offset                            position in dest
 *              unsigned int limit                    number of characters dest can take
 *              int c                                 character
 * Return:      int                                   0, or -1 on a write error
 *-------------------------------------------------------------------------------------------------*/
static int q9_fmt_put(int *stream, char *dest, int offset, unsigned int limit, int c)
{
	if (dest) {
		if ((unsigned int)offset < limit)
			dest[offset] = c;
		return 0;
	}
	return fputc(c, stream) < 0 ? -1 : 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_fmt_digits
 * Description: Digits of a 64-bit value given as two halves, most significant first. The value
 *              is divided by the base in 16-bit steps, so only 32-bit arithmetic is needed.
 * Parameter:   unsigned int hi                       high half
 *              unsigned int lo                       low half
 *              int base                              8, 10 or 16
 *              int upper                             1 for upper-case hexadecimal digits
 *              char *digits                          receives the digits (at least 22 bytes)
 * Return:      int                                   number of digits (0 for the value 0)
 *-------------------------------------------------------------------------------------------------*/
static int q9_fmt_digits(unsigned int hi, unsigned int lo, int base, int upper, char *digits)
{
	unsigned int r, t, q1, b;
	int len, i, c;

	b = (unsigned int)base;
	len = 0;
	while (hi || lo) {
		r = hi % b;
		hi = hi / b;
		t = (r << 16) | (lo >> 16);
		q1 = t / b;
		r = t % b;
		t = (r << 16) | (lo & 65535U);
		lo = (q1 << 16) | (t / b);
		r = t % b;
		digits[len++] = r < 10 ? '0' + r : (upper ? 'A' : 'a') + r - 10;
	}
	for (i = 0; i < len / 2; ++i) {
		c = digits[i];
		digits[i] = digits[len - 1 - i];
		digits[len - 1 - i] = c;
	}
	return len;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_format_core
 * Description: Format output from an argument array.
 * Parameter:   int *stream                           output stream (used if dest is 0)
 *              char *dest                            string buffer, or 0
 *              unsigned int size                     size of dest including the NUL
 *                                                    (Q9_FMT_NOLIMIT: unbounded)
 *              const char *format                    format string
 *              int *args                             the "..." arguments as cells
 * Return:      int                                   number of characters the full output has,
 *                                                    or -1
 *-------------------------------------------------------------------------------------------------*/
static int q9_format_core(int *stream, char *dest, unsigned int size, const char *format, int *args)
{
	const char *text;
	unsigned int limit, hi, lo;
	int ai, count = 0, width, precision, left, zero, plus, alternate, space;
	int c, len, pad, base, upper, numeric, zeros, sign, prefix, length, end;
	char digits[34];

	limit = Q9_FMT_NOLIMIT;
	if (dest && size != Q9_FMT_NOLIMIT)
		limit = size > 0 ? size - 1 : 0;
	if (!format)
		return -1;
	ai = 0;
	while (*format) {
		if (*format != '%') {
			if (q9_fmt_put(stream, dest, count, limit, *format++) < 0)
				return -1;
			++count;
			continue;
		}
		++format;

		/* flags */
		left = 0; zero = 0; plus = 0; alternate = 0; space = 0;
		while (*format == '-' || *format == '0' || *format == '+' || *format == '#' || *format == ' ') {
			if (*format == '-') left = 1;
			if (*format == '0') zero = 1;
			if (*format == '+') plus = 1;
			if (*format == '#') alternate = 1;
			if (*format == ' ') space = 1;
			++format;
		}

		/* width */
		width = 0;
		if (*format == '*') {
			width = args[ai++];
			++format;
			if (width < -1000000 || width > 1000000)
				return -1;
			if (width < 0) {
				left = 1;
				width = -width;
			}
		} else
			while (*format >= '0' && *format <= '9') {
				if (width > 100000)
					return -1;
				width = width * 10 + *format++ - '0';
			}

		/* precision */
		precision = -1;
		if (*format == '.') {
			++format;
			precision = 0;
			if (*format == '*') {
				precision = args[ai++];
				++format;
				if (precision > 1000000)
					return -1;
			} else
				while (*format >= '0' && *format <= '9') {
					if (precision > 100000)
						return -1;
					precision = precision * 10 + *format++ - '0';
				}
		}

		/* length modifier and conversion */
		length = Q9_FMT_INT;
		if (*format == 'h') {
			length = Q9_FMT_SHORT;
			++format;
			if (*format == 'h') {
				length = Q9_FMT_CHAR;
				++format;
			}
		} else if (*format == 'l') {
			++format;
			if (*format == 'l') {
				length = Q9_FMT_LLONG;
				++format;
			}
		} else if (*format == 'j') {
			length = Q9_FMT_JMAX;
			++format;
		} else if (*format == 'z' || *format == 't')
			++format;
		c = *format;
		if (!c)
			return -1;
		++format;
		len = 0; zeros = 0; sign = 0; prefix = 0; numeric = 0;
		if (c == 's') {
			text = (const char *)args[ai++];
			if (!text)
				text = "(null)";
			while (text[len] && (precision < 0 || len < precision))
				++len;
		} else if (c == 'c' || c == '%') {
			digits[0] = c == '%' ? '%' : args[ai++];
			text = digits;
			len = 1;
		} else {
			if (c != 'd' && c != 'i' && c != 'u' && c != 'o' && c != 'x' && c != 'X' && c != 'p')
				return -1;
			numeric = 1;
			base = c == 'o' ? 8 : (c == 'x' || c == 'X' || c == 'p' ? 16 : 10);
			if ((length == Q9_FMT_LLONG || (length == Q9_FMT_JMAX && (c == 'd' || c == 'i'))) &&
			    c != 'p') {
				lo = (unsigned int)args[ai++];
				hi = (unsigned int)args[ai++];
			} else {
				lo = (unsigned int)args[ai++];
				if (length == Q9_FMT_SHORT && c != 'p') {
					lo &= 65535U;
					if ((c == 'd' || c == 'i') && (lo & 32768U))
						lo |= 0xffff0000U;
				} else if (length == Q9_FMT_CHAR && c != 'p') {
					lo &= 255U;
					if ((c == 'd' || c == 'i') && (lo & 128U))
						lo |= 0xffffff00U;
				}
				hi = 0;
				if ((c == 'd' || c == 'i') && (lo & 0x80000000U))
					hi = 0xffffffffU;
			}
			if (c == 'd' || c == 'i') {
				if (hi & 0x80000000U) {
					/* negate the 64-bit value: complement both halves, add one */
					hi = ~hi;
					lo = ~lo + 1U;
					if (!lo)
						++hi;
					sign = '-';
				} else
					sign = plus ? '+' : (space ? ' ' : 0);
			}
			if (c == 'p' || (alternate && (c == 'x' || c == 'X') && (hi || lo)))
				prefix = 2;
			upper = c == 'X';
			if (hi || lo)
				len = q9_fmt_digits(hi, lo, base, upper, digits);
			else if (precision != 0) {
				digits[0] = '0';
				len = 1;
			}
			text = digits;
			if (precision > len)
				zeros = precision - len;
			if (alternate && c == 'o' && !zeros && (!len || text[0] != '0'))
				zeros = 1;
		}

		/* padding, sign, prefix, digits */
		if (!numeric || precision >= 0 || left)
			zero = 0;
		pad = width - len - zeros - prefix;
		if (sign)
			--pad;
		if (!left && !zero)
			while (pad-- > 0)
				if (q9_fmt_put(stream, dest, count++, limit, ' ') < 0)
					return -1;
		if (sign)
			if (q9_fmt_put(stream, dest, count++, limit, sign) < 0)
				return -1;
		if (prefix) {
			if (q9_fmt_put(stream, dest, count++, limit, '0') < 0 ||
			    q9_fmt_put(stream, dest, count++, limit, c == 'X' ? 'X' : 'x') < 0)
				return -1;
		}
		if (!left && zero)
			while (pad-- > 0)
				if (q9_fmt_put(stream, dest, count++, limit, '0') < 0)
					return -1;
		while (zeros-- > 0)
			if (q9_fmt_put(stream, dest, count++, limit, '0') < 0)
				return -1;
		for (end = 0; end < len; ++end)
			if (q9_fmt_put(stream, dest, count++, limit, text[end]) < 0)
				return -1;
		if (left)
			while (pad-- > 0)
				if (q9_fmt_put(stream, dest, count++, limit, ' ') < 0)
					return -1;
	}
	if (dest && (size == Q9_FMT_NOLIMIT || size > 0))
		dest[(unsigned int)count < limit ? (unsigned int)count : limit] = 0;
	return count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_format
 * Description: Format output. The assembler adapters (format_adapters.sx86) pass the caller's
 *              arguments as one contiguous array, see the Q9_FMT_* kinds.
 * Parameter:   int *args                             argument array
 *              int kind                              Q9_FMT_PRINTF, Q9_FMT_FPRINTF,
 *                                                    Q9_FMT_SPRINTF or Q9_FMT_SNPRINTF
 * Return:      int                                   number of characters of the full output, or
 *                                                    -1
 *-------------------------------------------------------------------------------------------------*/
int q9_format(int *args, int kind)
{
	if (kind == Q9_FMT_PRINTF)
		return q9_format_core(q9_standard_stream(1), (char *)0, Q9_FMT_NOLIMIT,
				      (const char *)args[0], args + 1);
	if (kind == Q9_FMT_FPRINTF)
		return q9_format_core((int *)args[0], (char *)0, Q9_FMT_NOLIMIT,
				      (const char *)args[1], args + 2);
	if (kind == Q9_FMT_SPRINTF) {
		if (!args[0])
			return -1;
		return q9_format_core((int *)0, (char *)args[0], Q9_FMT_NOLIMIT,
				      (const char *)args[1], args + 2);
	}
	if (kind == Q9_FMT_SNPRINTF)
		return vsnprintf((char *)args[0], (unsigned int)args[1], (const char *)args[2], args + 3);
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vsnprintf
 * Description: Formatted output into a size-limited buffer (C99 7.19.6.12): at most size - 1
 *              characters and a NUL are stored; with size 0 nothing is stored and the buffer may
 *              be 0.
 * Parameter:   char *dst                             destination buffer
 *              unsigned int size                     buffer size (size_t)
 *              const char *fmt                       format string
 *              int *args                             the arguments as cells (a long long takes
 *                                                    two, the low word first)
 * Return:      int                                   number of characters of the full output, or
 *                                                    -1
 *-------------------------------------------------------------------------------------------------*/
int vsnprintf(char *dst, unsigned int size, const char *fmt, int *args)
{
	char none;

	if (size == Q9_FMT_NOLIMIT)
		size = Q9_FMT_NOLIMIT - 1;      /* keep the unbounded marker for sprintf */
	if (size == 0)
		dst = &none;                    /* count only: a buffer that takes nothing */
	else if (!dst)
		return -1;
	return q9_format_core((int *)0, dst, size, fmt, args);
}
