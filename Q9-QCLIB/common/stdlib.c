/*-------------------------------------------------------------------------------------------------
 * File:        stdlib.c
 *
 * Description: Number conversion and absolute values of stdlib.h, shared by all CPUs: strtol,
 *              strtoul, atoi, atol, abs, labs, and the C99 strtoll, strtoull and llabs (68k and ARM64;
 *              the x86 back end has no 64-bit arithmetic yet). The 68k library keeps its own assembler versions
 *              of atoi, atol, abs and labs and takes only strtol and strtoul from here: its
 *              build defines QCLIB_ASM_ATOI_ABS, which leaves those four out, so their names
 *              are defined only once in the library.
 * Owner:       afoe / cla
 * Version:     0.14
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
 * 26-12-07| 0.12| C99 strtoll (errno ERANGE on overflow) and llabs                         | ada
 * 26-12-08| 0.13| 0x prefix only before a hexadecimal digit ("0xg" reads the 0)            | ada
 * 26-12-08| 0.14| C99 strtoull (unsigned long long)                                        | ada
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
 *              0x hexadecimal, 0 octal, otherwise decimal; base 16 also accepts 0x). The prefix
 *              counts only when a hexadecimal digit follows it: in "0xg" the number is the 0 and
 *              the end pointer stops at the x.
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
		if (*p == '0' && (p[1] == 'x' || p[1] == 'X') && q9_digit(p[2]) < 16) {
			b = 16;
			p = p + 2;
		} else if (*p == '0') {
			b = 8;
		} else {
			b = 10;
		}
	} else if (b == 16) {
		if (*p == '0' && (p[1] == 'x' || p[1] == 'X') && q9_digit(p[2]) < 16)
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

#ifndef __Q9_X86__
#define Q9_LLONG_MAX 9223372036854775807LL
#define Q9_ULLONG_MAX 18446744073709551615ULL
#define Q9_ERANGE    34          /* ERANGE of errno.h */

#ifdef __Q9_ARM64__
extern int errno;

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_range_error
 * Description: Set errno to ERANGE (ARM64: errno is a global of the library).
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9_range_error(void)
{
	errno = Q9_ERANGE;
}
#else
extern void _q9_seterrno(int e);

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_range_error
 * Description: Set errno to ERANGE (68k: errno is per process, set through the library).
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9_range_error(void)
{
	_q9_seterrno(Q9_ERANGE);
}
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_strtoll
 * Description: Core of strtoll. The digits are summed up as a negative number, which holds the
 *              magnitude of LLONG_MIN as well; the limits come from LLONG_MAX / base and
 *              LLONG_MAX % base with positive operands only. On overflow every digit is still
 *              read, the result is clamped and errno becomes ERANGE.
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 *              long long *result                     receives the converted value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9_strtoll(char *s, char **end, int base, long long *result)
{
	char *p;
	int neg;
	long long acc;
	long long cut;
	int last;
	int digits;
	int over;
	int d;

	*result = 0;
	if (s == 0) {
		if (end != 0)
			*end = 0;
		return;
	}
	p = q9_number_start(s, &base, &neg);
	if (base < 2 || base > 36) {
		if (end != 0)
			*end = s;
		return;
	}
	/* acc may not go below -cut * base - last: -LLONG_MAX for a positive number, LLONG_MIN
	   (one more) for a negative one. */
	cut = Q9_LLONG_MAX / base;
	last = (int) (Q9_LLONG_MAX % base);
	if (neg != 0) {
		last = last + 1;
		if (last == base) {
			cut = cut + 1;
			last = 0;
		}
	}
	acc = 0;
	digits = 0;
	over = 0;
	while (*p != 0) {
		d = q9_digit(*p);
		if (d >= base)
			break;
		if (over == 0) {
			if (acc < -cut || (acc == -cut && d > last))
				over = 1;
			else
				acc = acc * base - d;
		}
		digits++;
		p++;
	}
	if (digits == 0) {
		if (end != 0)
			*end = s;
		return;
	}
	if (end != 0)
		*end = p;
	if (over != 0) {
		q9_range_error();
		if (neg != 0)
			*result = -Q9_LLONG_MAX - 1;
		else
			*result = Q9_LLONG_MAX;
		return;
	}
	if (neg != 0)
		*result = acc;
	else
		*result = -acc;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_strtoull
 * Description: Core of strtoull: as q9_strtoll, but in unsigned long long; overflow is clamped
 *              to ULLONG_MAX with errno ERANGE, and a minus sign negates the result in unsigned
 *              arithmetic (C99 7.20.1.4).
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 *              unsigned long long *result            receives the converted value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9_strtoull(char *s, char **end, int base, unsigned long long *result)
{
	char *p;
	int neg;
	unsigned long long acc;
	unsigned long long cut;
	unsigned long long ubase;
	int last;
	int digits;
	int over;
	int d;

	*result = 0;
	if (s == 0) {
		if (end != 0)
			*end = 0;
		return;
	}
	p = q9_number_start(s, &base, &neg);
	if (base < 2 || base > 36) {
		if (end != 0)
			*end = s;
		return;
	}
	ubase = (unsigned long long) base;
	cut = Q9_ULLONG_MAX / ubase;
	last = (int) (Q9_ULLONG_MAX % ubase);
	acc = 0;
	digits = 0;
	over = 0;
	while (*p != 0) {
		d = q9_digit(*p);
		if (d >= base)
			break;
		if (over == 0) {
			if (acc > cut || (acc == cut && d > last))
				over = 1;
			else
				acc = acc * ubase + (unsigned long long) d;
		}
		digits++;
		p++;
	}
	if (digits == 0) {
		if (end != 0)
			*end = s;
		return;
	}
	if (end != 0)
		*end = p;
	if (over != 0) {
		q9_range_error();
		*result = Q9_ULLONG_MAX;
		return;
	}
	if (neg != 0)
		*result = 0 - acc;
	else
		*result = acc;
}

#ifdef __Q9_ARM64__
/*-------------------------------------------------------------------------------------------------
 * Function:    strtoull
 * Description: Convert a string to unsigned long long (C99 7.20.1.4), see q9_strtoull.
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      unsigned long long                    converted value
 *-------------------------------------------------------------------------------------------------*/
unsigned long long strtoull(char *s, char **end, int base)
{
	unsigned long long value;

	q9_strtoull(s, end, base, &value);
	return value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strtoll
 * Description: Convert a string to long long (C99 7.20.1.4). The end pointer receives the first
 *              unused character, or the start of the input when no digit was read. Overflow is
 *              clamped to LLONG_MAX or LLONG_MIN and sets errno to ERANGE.
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      long long                             converted value
 *-------------------------------------------------------------------------------------------------*/
long long strtoll(char *s, char **end, int base)
{
	long long value;

	q9_strtoll(s, end, base, &value);
	return value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    llabs
 * Description: Absolute value of a long long (C99 7.20.6.1).
 * Parameter:   long long value                       value
 * Return:      long long                             absolute value
 *-------------------------------------------------------------------------------------------------*/
long long llabs(long long value)
{
	if (value < 0)
		return -value;
	return value;
}
#else
/* 68k: QCC returns a long long as the address of an eight-byte buffer, and the caller reads the
   result through it (KNOWN_BUGS 32; stdlib.h declares both functions so that this convention is
   used). Both functions keep their result in a buffer of this file and return its address:
   a long long return statement would define the compiler's program-wide __llRet buffer here,
   and a program with long long functions of its own defines it as well. */
static long long q9_ll_result;
static unsigned long long q9_ull_result;

/*-------------------------------------------------------------------------------------------------
 * Function:    strtoull
 * Description: Convert a string to unsigned long long (C99 7.20.1.4), see q9_strtoull.
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      unsigned long long *                  address of the converted value (the
 *                                                    long long result of QCC on 68k)
 *-------------------------------------------------------------------------------------------------*/
unsigned long long *strtoull(char *s, char **end, int base)
{
	q9_strtoull(s, end, base, &q9_ull_result);
	return &q9_ull_result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strtoll
 * Description: Convert a string to long long (C99 7.20.1.4); see the ARM64 version above.
 * Parameter:   char *s                               string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      long long *                           address of the converted value (the
 *                                                    long long result of QCC on 68k)
 *-------------------------------------------------------------------------------------------------*/
long long *strtoll(char *s, char **end, int base)
{
	q9_strtoll(s, end, base, &q9_ll_result);
	return &q9_ll_result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    llabs
 * Description: Absolute value of a long long (C99 7.20.6.1).
 * Parameter:   long long value                       value
 * Return:      long long *                           address of the absolute value (the
 *                                                    long long result of QCC on 68k)
 *-------------------------------------------------------------------------------------------------*/
long long *llabs(long long value)
{
	q9_ll_result = value;
	if (value < 0)
		q9_ll_result = -value;
	return &q9_ll_result;
}
#endif
#endif /* __Q9_X86__ */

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
