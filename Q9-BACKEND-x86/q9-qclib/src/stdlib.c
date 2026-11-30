/*-------------------------------------------------------------------------------------------------
 * File:        stdlib.c
 *
 * Description: Integer conversion and absolute values for the x86 C library (strtol, strtoul,
 *              atoi, atol, abs, labs), same behaviour as the 68k qclib.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/*-------------------------------------------------------------------------------------------------
 * Function:    strtol
 * Description: Convert a string to long. Base 0 detects octal (0) and hexadecimal (0x) prefixes.
 * Parameter:   const char *s                         string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      long                                  converted value
 *-------------------------------------------------------------------------------------------------*/
long strtol(const char *s, char **end, int base)
{
	unsigned long value = 0;
	int sign = 1;
	int digit;

	while (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r')
		++s;
	if (*s == '-') {
		sign = -1;
		++s;
	} else if (*s == '+')
		++s;
	if (base == 0) {
		base = 10;
		if (s[0] == '0') {
			base = 8;
			if (s[1] == 'x' || s[1] == 'X') {
				base = 16;
				s += 2;
			}
		}
	}
	while (*s != 0) {
		if (*s >= '0' && *s <= '9')
			digit = *s - '0';
		else if (*s >= 'a' && *s <= 'z')
			digit = *s - 'a' + 10;
		else if (*s >= 'A' && *s <= 'Z')
			digit = *s - 'A' + 10;
		else
			break;
		if (digit >= base)
			break;
		value = value * (unsigned long)base + (unsigned long)digit;
		++s;
	}
	if (end != (char **)0)
		*end = (char *)s;
	return sign < 0 ? -(long)value : (long)value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strtoul
 * Description: Convert a string to unsigned long.
 * Parameter:   const char *s                         string
 *              char **end                            receives the end of the number, may be 0
 *              int base                              0 or 2..36
 * Return:      unsigned long                         converted value
 *-------------------------------------------------------------------------------------------------*/
unsigned long strtoul(const char *s, char **end, int base)
{
	return (unsigned long)strtol(s, end, base);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    atoi
 * Description: Convert a decimal string to int.
 * Parameter:   const char *s                         string
 * Return:      int                                   converted value
 *-------------------------------------------------------------------------------------------------*/
int atoi(const char *s)
{
	return (int)strtol(s, (char **)0, 10);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    atol
 * Description: Convert a decimal string to long.
 * Parameter:   const char *s                         string
 * Return:      long                                  converted value
 *-------------------------------------------------------------------------------------------------*/
long atol(const char *s)
{
	return strtol(s, (char **)0, 10);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    abs
 * Description: Absolute value of an int.
 * Parameter:   int value                             value
 * Return:      int                                   absolute value
 *-------------------------------------------------------------------------------------------------*/
int abs(int value)
{
	return value < 0 ? -value : value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    labs
 * Description: Absolute value of a long.
 * Parameter:   long value                            value
 * Return:      long                                  absolute value
 *-------------------------------------------------------------------------------------------------*/
long labs(long value)
{
	return value < 0 ? -value : value;
}
