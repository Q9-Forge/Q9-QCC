/*-------------------------------------------------------------------------------------------------
 * File:        stdlib.c
 *
 * Description: Number conversion and absolute values of stdlib.h, shared by all CPUs: strtol,
 *              strtoul, atoi, atol, abs, labs. The 68k library keeps its own assembler versions
 *              of atoi, atol, abs and labs and takes only strtol and strtoul from here: its
 *              build defines QCLIB_ASM_ATOI_ABS, which leaves those four out, so their names
 *              are defined only once in the library.
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version: strtol from the 68k qs_tol (C89 end pointer, overflow   | cla
 *         |     | clamp), strtoul now unsigned, atoi/atol/abs/labs from the x86 stdlib.c   |
 * 26-12-06| 0.11| QCLIB_ASM_ATOI_ABS leaves out atoi/atol/abs/labs (68k, real names)      | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#define Q9_LONG_MAX  2147483647
#define Q9_ULONG_MAX 4294967295U

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_digit
 * Description: Value of a digit character in bases up to 36.
 * Parameter:   int c                                 character
 * Return:      int                                   0..35, or 99 if c is no digit
 *-------------------------------------------------------------------------------------------------*/
static int q9_digit(int c)
{
	c = c & 255;
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'Z')
		return c - 'A' + 10;
	return 99;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_number_start
 * Description: Skip white space and the sign, and settle the base (0 selects it from the prefix:
 *              0x hexadecimal, 0 octal, otherwise decimal; base 16 also accepts 0x).
 * Parameter:   char *s                               string
 *              int *base                             in: base 0 or 2..36; out: the base used
 *              int *neg                              receives 1 for a minus sign, else 0
 * Return:      char *                                first digit position
 *-------------------------------------------------------------------------------------------------*/
static char *q9_number_start(char *s, int *base, int *neg)
{
	char *p;
	int b;

	p = s;
	while (*p == 32 || (*p >= 9 && *p <= 13))
		p++;
	*neg = 0;
	if (*p == '+') {
		p++;
	} else if (*p == '-') {
		*neg = 1;
		p++;
	}
	b = *base;
	if (b == 0) {
		if (*p == '0' && (p[1] == 'x' || p[1] == 'X')) {
			b = 16;
			p = p + 2;
		} else if (*p == '0') {
			b = 8;
		} else {
			b = 10;
		}
	} else if (b == 16) {
		if (*p == '0' && (p[1] == 'x' || p[1] == 'X'))
			p = p + 2;
	}
	*base = b;
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strtol
 * Description: Convert a string to long. The end pointer receives the first unused character, or
 *              the start of the input when no digit was read (C89). Overflow is clamped to the
 *              largest or smallest long while all digits are still read; errno is not set.
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      long                                  converted value
 *-------------------------------------------------------------------------------------------------*/
long strtol(char *s, char **end, int base)
{
	char *p;
	int neg;
	long value;
	int digits;
	int over;
	int d;

	if (s == 0) {
		if (end != 0)
			*end = 0;
		return 0;
	}
	p = q9_number_start(s, &base, &neg);
	value = 0;
	digits = 0;
	over = 0;
	while (*p != 0) {
		d = q9_digit(*p);
		if (d >= base)
			break;
		if (value > (Q9_LONG_MAX - d) / base)
			over = 1;
		else
			value = value * base + d;
		digits++;
		p++;
	}
	if (digits == 0) {
		if (end != 0)
			*end = s;
		return 0;
	}
	if (end != 0)
		*end = p;
	if (over != 0) {
		if (neg != 0)
			return -Q9_LONG_MAX - 1;
		return Q9_LONG_MAX;
	}
	if (neg != 0)
		return -value;
	return value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strtoul
 * Description: Convert a string to unsigned long. As strtol, but overflow is clamped to the
 *              largest unsigned long, and a minus sign negates the result in unsigned arithmetic
 *              (C89).
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      unsigned long                         converted value
 *-------------------------------------------------------------------------------------------------*/
unsigned long strtoul(char *s, char **end, int base)
{
	char *p;
	int neg;
	unsigned long value;
	unsigned long limit;
	int digits;
	int over;
	int d;

	if (s == 0) {
		if (end != 0)
			*end = 0;
		return 0;
	}
	p = q9_number_start(s, &base, &neg);
	value = 0;
	digits = 0;
	over = 0;
	while (*p != 0) {
		d = q9_digit(*p);
		if (d >= base)
			break;
		limit = (Q9_ULONG_MAX - (unsigned long) d) / (unsigned long) base;
		if (value > limit)
			over = 1;
		else
			value = value * (unsigned long) base + (unsigned long) d;
		digits++;
		p++;
	}
	if (digits == 0) {
		if (end != 0)
			*end = s;
		return 0;
	}
	if (end != 0)
		*end = p;
	if (over != 0)
		return Q9_ULONG_MAX;
	if (neg != 0)
		return 0 - value;
	return value;
}

#ifndef QCLIB_ASM_ATOI_ABS
/*-------------------------------------------------------------------------------------------------
 * Function:    atoi
 * Description: Convert a decimal string to int.
 * Parameter:   char *s                               string
 * Return:      int                                   converted value
 *-------------------------------------------------------------------------------------------------*/
int atoi(char *s)
{
	return (int) strtol(s, (char **) 0, 10);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    atol
 * Description: Convert a decimal string to long.
 * Parameter:   char *s                               string
 * Return:      long                                  converted value
 *-------------------------------------------------------------------------------------------------*/
long atol(char *s)
{
	return strtol(s, (char **) 0, 10);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    abs
 * Description: Absolute value of an int.
 * Parameter:   int value                             value
 * Return:      int                                   absolute value
 *-------------------------------------------------------------------------------------------------*/
int abs(int value)
{
	if (value < 0)
		return -value;
	return value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    labs
 * Description: Absolute value of a long.
 * Parameter:   long value                            value
 * Return:      long                                  absolute value
 *-------------------------------------------------------------------------------------------------*/
long labs(long value)
{
	if (value < 0)
		return -value;
	return value;
}
#endif /* QCLIB_ASM_ATOI_ABS */
