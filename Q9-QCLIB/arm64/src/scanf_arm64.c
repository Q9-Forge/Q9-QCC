/*-------------------------------------------------------------------------------------------------
 * File:        scanf_arm64.c
 *
 * Description: C89 formatted input for Q9-QCLIB/arm64: sscanf, fscanf and scanf. The arguments
 *              arrive as standard AAPCS64 variable arguments, so the scanner takes them with
 *              va_arg; every conversion target is a pointer.
 *              Conversions: d i u o x X p c s [set] n % with "*" (no assignment), a field width
 *              and the size letters h and l. Floating-point conversions (e f g E G) are not
 *              supported yet and end the scan as a matching failure.
 *              The scanner state is per process and not reentrant.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version (integer, character, string and set conversions)        | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stddef.h>
#include <stdio.h>
#include <limits.h>

#define QS_NO_LIMIT   INT_MAX        /* field width when the format gives none */
#define QS_BASE_AUTO  0              /* %i: base from the prefix (0x hex, 0 octal, else decimal) */
#define QS_BASE_OCT   8
#define QS_BASE_DEC   10
#define QS_BASE_HEX   16
#define QS_DIGIT_TEN  10             /* value of the letter a/A as a digit */

static const char *qs_str;           /* string input position, or NULL for stream input */
static FILE *qs_fp;                  /* stream input, or NULL for string input */
static int qs_count;                 /* characters consumed so far (%n) */

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_get
 * Description: Take the next input character from the string or the stream.
 * Parameter:   void                                    no parameter
 * Return:      int                                     character 0..255, or EOF at the end
 *-------------------------------------------------------------------------------------------------*/
static int qs_get(void)
{
	int c;
	if (qs_fp != NULL) {
		c = fgetc(qs_fp);
	} else {
		c = *qs_str & 0xff;
		if (c == 0) c = EOF;
		else qs_str = qs_str + 1;
	}
	if (c != EOF) qs_count = qs_count + 1;
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_unget
 * Description: Give one character back to the input (one character of pushback, as C89 has).
 * Parameter:   int c                                   character from qs_get, EOF is ignored
 * Return:      void                                    no return
 *-------------------------------------------------------------------------------------------------*/
static void qs_unget(int c)
{
	if (c == EOF) return;
	qs_count = qs_count - 1;
	if (qs_fp != NULL) ungetc(c, qs_fp);
	else qs_str = qs_str - 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_space
 * Description: Tell whether a character is white space for the scanner.
 * Parameter:   int c                                   character
 * Return:      int                                     1 for white space, else 0
 *-------------------------------------------------------------------------------------------------*/
static int qs_space(int c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_skipws
 * Description: Skip white space in the input.
 * Parameter:   void                                    no parameter
 * Return:      int                                     next character (given back), or EOF
 *-------------------------------------------------------------------------------------------------*/
static int qs_skipws(void)
{
	int c = qs_get();
	while (c != EOF && qs_space(c) != 0) c = qs_get();
	qs_unget(c);
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_digit
 * Description: Value of a character as a digit of the given base.
 * Parameter:   int c                                   character
 *              int base                                8, 10 or 16
 * Return:      int                                     digit value, or -1 if not a digit
 *-------------------------------------------------------------------------------------------------*/
static int qs_digit(int c, int base)
{
	int d = -1;
	if (c >= '0' && c <= '9') d = c - '0';
	else if (c >= 'a' && c <= 'f') d = c - 'a' + QS_DIGIT_TEN;
	else if (c >= 'A' && c <= 'F') d = c - 'A' + QS_DIGIT_TEN;
	if (d >= base) d = -1;
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_int
 * Description: Read an integer field: optional sign, optional 0x prefix (base 16 or automatic),
 *              digits. The field ends at the first character that does not fit or at the width.
 * Parameter:   int base                                QS_BASE_AUTO, 8, 10 or 16
 *              int width                               largest field length in characters
 *              unsigned long *out                      value (two's complement if negative)
 * Return:      int                                     1 if at least one digit was read, else 0
 *-------------------------------------------------------------------------------------------------*/
static int qs_int(int base, int width, unsigned long *out)
{
	unsigned long value = 0;
	int negative = 0;
	int digits = 0;
	int used = 0;
	int c;
	int d;

	c = qs_get();
	if ((c == '-' || c == '+') && used < width) {
		negative = c == '-';
		used = used + 1;
		c = qs_get();
	}
	if (c == '0' && used < width && (base == QS_BASE_AUTO || base == QS_BASE_HEX)) {
		used = used + 1;
		digits = 1;
		c = qs_get();
		if ((c == 'x' || c == 'X') && used < width) {
			base = QS_BASE_HEX;
			used = used + 1;
			c = qs_get();
		} else if (base == QS_BASE_AUTO) {
			base = QS_BASE_OCT;
		}
	}
	if (base == QS_BASE_AUTO) base = QS_BASE_DEC;
	d = qs_digit(c, base);
	while (used < width && d >= 0) {
		value = value * (unsigned long)base + (unsigned long)d;
		digits = digits + 1;
		used = used + 1;
		c = qs_get();
		d = qs_digit(c, base);
	}
	qs_unget(c);
	if (digits == 0) return 0;
	if (negative != 0) value = (unsigned long)0 - value;
	*out = value;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_inset
 * Description: Tell whether a character belongs to a %[...] set. A range a-z inside the set
 *              stands for all characters from a to z.
 * Parameter:   int c                                   character
 *              const char *set                         first character of the set
 *              const char *end                         the closing ']'
 *              int negate                              1 for a set written as [^...]
 * Return:      int                                     1 if the character matches, else 0
 *-------------------------------------------------------------------------------------------------*/
static int qs_inset(int c, const char *set, const char *end, int negate)
{
	int found = 0;
	int low;
	int high;
	while (set < end && found == 0) {
		low = *set & 0xff;
		if (set + 2 < end && set[1] == '-') {
			high = set[2] & 0xff;
			if (c >= low && c <= high) found = 1;
			set = set + 3;
		} else {
			if (c == low) found = 1;
			set = set + 1;
		}
	}
	return negate != 0 ? found == 0 : found != 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_run
 * Description: Scan the input against a format and store the converted values.
 * Parameter:   const char *fmt                         format
 *              va_list ap                              pointers to the targets
 * Return:      int                                     number of assigned conversions, or EOF if
 *                                                      the input ended before the first one
 *-------------------------------------------------------------------------------------------------*/
static int qs_run(const char *fmt, va_list ap)
{
	int assigned = 0;
	int converted = 0;
	int suppress;
	int width;
	int size;
	int conv;
	int base;
	int c;
	int n;
	int negate;
	const char *set;
	const char *setEnd;
	char *text;
	unsigned long value;
	short *shortTarget;
	long *longTarget;
	int *intTarget;
	void **pointerTarget;

	qs_count = 0;
	while (*fmt != 0) {
		if (qs_space(*fmt & 0xff) != 0) {
			qs_skipws();
			fmt = fmt + 1;
			continue;
		}
		if (*fmt != '%') {
			c = qs_get();
			if (c == EOF) return converted != 0 ? assigned : EOF;
			if (c != (*fmt & 0xff)) {
				qs_unget(c);
				return assigned;
			}
			fmt = fmt + 1;
			continue;
		}
		fmt = fmt + 1;
		suppress = 0;
		if (*fmt == '*') {
			suppress = 1;
			fmt = fmt + 1;
		}
		width = 0;
		while (*fmt >= '0' && *fmt <= '9') {
			width = width * QS_BASE_DEC + (*fmt - '0');
			fmt = fmt + 1;
		}
		if (width == 0) width = QS_NO_LIMIT;
		size = 0;
		if (*fmt == 'h' || *fmt == 'l' || *fmt == 'L') {
			size = *fmt;
			fmt = fmt + 1;
		}
		conv = *fmt & 0xff;
		if (conv == 0) return assigned;
		fmt = fmt + 1;

		if (conv == '%') {
			if (qs_skipws() == EOF) return converted != 0 ? assigned : EOF;
			c = qs_get();
			if (c != '%') {
				qs_unget(c);
				return assigned;
			}
			continue;
		}
		if (conv == 'n') {
			if (suppress == 0) {
				intTarget = va_arg(ap, int *);
				*intTarget = qs_count;
			}
			continue;
		}
		if (conv != 'c' && conv != '[') {
			if (qs_skipws() == EOF) return converted != 0 ? assigned : EOF;
		}

		if (conv == 'd' || conv == 'i' || conv == 'u' || conv == 'o' || conv == 'x' ||
		    conv == 'X' || conv == 'p') {
			base = QS_BASE_DEC;
			if (conv == 'i') base = QS_BASE_AUTO;
			else if (conv == 'o') base = QS_BASE_OCT;
			else if (conv == 'x' || conv == 'X' || conv == 'p') base = QS_BASE_HEX;
			if (qs_int(base, width, &value) == 0) return assigned;   /* input is not at its end here */
			converted = converted + 1;
			if (suppress == 0) {
				if (conv == 'p') {
					pointerTarget = va_arg(ap, void **);
					*pointerTarget = (void *)value;
				} else if (size == 'h') {
					shortTarget = va_arg(ap, short *);
					*shortTarget = (short)value;
				} else if (size == 'l') {
					longTarget = va_arg(ap, long *);
					*longTarget = (long)value;
				} else {
					intTarget = va_arg(ap, int *);
					*intTarget = (int)value;
				}
				assigned = assigned + 1;
			}
			continue;
		}
		if (conv == 'c') {
			if (width == QS_NO_LIMIT) width = 1;
			text = suppress != 0 ? NULL : va_arg(ap, char *);
			for (n = 0; n < width; n++) {
				c = qs_get();
				if (c == EOF) return converted != 0 ? assigned : EOF;
				if (text != NULL) text[n] = (char)c;
			}
			converted = converted + 1;
			if (suppress == 0) assigned = assigned + 1;
			continue;
		}
		if (conv == 's' || conv == '[') {
			negate = 0;
			set = NULL;
			setEnd = NULL;
			if (conv == '[') {
				if (*fmt == '^') {
					negate = 1;
					fmt = fmt + 1;
				}
				set = fmt;
				if (*fmt == ']') fmt = fmt + 1;      /* a leading ']' belongs to the set */
				while (*fmt != 0 && *fmt != ']') fmt = fmt + 1;
				if (*fmt == 0) return assigned;     /* unterminated set */
				setEnd = fmt;
				fmt = fmt + 1;
			}
			text = suppress != 0 ? NULL : va_arg(ap, char *);
			n = 0;
			c = qs_get();
			while (n < width && c != EOF) {
				if (conv == 's' && qs_space(c) != 0) break;
				if (conv == '[' && qs_inset(c, set, setEnd, negate) == 0) break;
				if (text != NULL) text[n] = (char)c;
				n = n + 1;
				c = qs_get();
			}
			qs_unget(c);
			if (n == 0) return c == EOF && converted == 0 ? EOF : assigned;
			if (text != NULL) text[n] = 0;
			converted = converted + 1;
			if (suppress == 0) assigned = assigned + 1;
			continue;
		}
		/* e f g E G and unknown conversions: not supported, matching failure */
		return assigned;
	}
	return assigned;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sscanf
 * Description: Formatted input from a string.
 * Parameter:   const char *s                           input string
 *              const char *fmt                         format, followed by the target pointers
 * Return:      int                                     assigned conversions, or EOF
 *-------------------------------------------------------------------------------------------------*/
int sscanf(const char *s, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	qs_str = s;
	qs_fp = NULL;
	return qs_run(fmt, ap);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fscanf
 * Description: Formatted input from a stream.
 * Parameter:   FILE *fp                                input stream
 *              const char *fmt                         format, followed by the target pointers
 * Return:      int                                     assigned conversions, or EOF
 *-------------------------------------------------------------------------------------------------*/
int fscanf(FILE *fp, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	qs_str = NULL;
	qs_fp = fp;
	return qs_run(fmt, ap);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    scanf
 * Description: Formatted input from standard input.
 * Parameter:   const char *fmt                         format, followed by the target pointers
 * Return:      int                                     assigned conversions, or EOF
 *-------------------------------------------------------------------------------------------------*/
int scanf(const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	qs_str = NULL;
	qs_fp = stdin;
	return qs_run(fmt, ap);
}
