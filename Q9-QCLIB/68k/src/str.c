/*-------------------------------------------------------------------------------------------------
 * File:        str.c
 *
 * Description: String and memory functions of the Q9 68k runtime.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-07| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.11| English source header                                                    | cla
 * 26-11-26| 0.12| Preserve the first unconverted character in strtol                       | cla
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/* The assembly adapters in str.a pack the arguments into one contiguous frame, which the C bodies
 * read as a[0], a[1], and so on.
 *
 * Comparisons use the unsigned-byte semantics required by C89. Since char is signed on the 68k,
 * byte values are masked with 255 before comparison. Null-pointer checks are intentionally omitted
 * because the corresponding C89 operations are undefined for null pointers.
 */

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_len
 * Description: Compute the length of a NUL-terminated string.
 * Parameter:   int *a                                argument frame: a[0] = string
 * Return:      int                                   string length
 *-------------------------------------------------------------------------------------------------*/
int qs_len(int *a)
{
	char *s;
	int n;

	s = (char *) a[0];
	n = 0;
	while (s[n] != 0)
		n++;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_chr
 * Description: Find the first occurrence of a byte (strchr). The terminating NUL also matches, so
 *              the byte is compared before the end is checked.
 * Parameter:   int *a                                argument frame: a[0] = string, a[1] = byte
 * Return:      char *                                address of the match, or NULL
 *-------------------------------------------------------------------------------------------------*/
char *qs_chr(int *a)
{
	char *s;
	int c;

	s = (char *) a[0];
	c = a[1] & 255;
	while (1) {
		if ((*s & 255) == c)
			return s;
		if (*s == 0)
			return 0;
		s++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_ncmp
 * Description: Compare at most n bytes of two strings (strncmp).
 * Parameter:   int *a                                argument frame: a[0], a[1] = strings, a[2] =
 *                                                    n
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int qs_ncmp(int *a)
{
	char *x;
	char *y;
	int n;
	int i;
	int cx;
	int cy;

	x = (char *) a[0];
	y = (char *) a[1];
	n = a[2];
	i = 0;
	while (i < n) {
		cx = x[i] & 255;
		cy = y[i] & 255;
		if (cx != cy) {
			if (cx < cy)
				return -1;
			return 1;
		}
		if (cx == 0)
			return 0;
		i++;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_cmp
 * Description: Compare two strings as unsigned char (strcmp).
 * Parameter:   int *a                                argument frame: a[0], a[1] = strings
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int qs_cmp(int *a)
{
	char *x;
	char *y;
	int i;
	int cx;
	int cy;

	x = (char *) a[0];
	y = (char *) a[1];
	i = 0;
	while (1) {
		cx = x[i] & 255;
		cy = y[i] & 255;
		if (cx != cy) {
			if (cx < cy)
				return -1;
			return 1;
		}
		if (cx == 0)
			return 0;
		i++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_cat
 * Description: Append a string to the destination (strcat). The caller provides sufficient space,
 *              as required by C89; no bound can be checked here.
 * Parameter:   int *a                                argument frame: a[0] = destination, a[1] =
 *                                                    source
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *qs_cat(int *a)
{
	char *dst;
	char *src;
	int n;
	int i;

	dst = (char *) a[0];
	src = (char *) a[1];
	n = 0;
	while (dst[n] != 0)
		n++;
	i = 0;
	while (src[i] != 0) {
		dst[n + i] = src[i];
		i++;
	}
	dst[n + i] = 0;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_ncpy
 * Description: Copy at most n bytes and pad with NULs when the source is shorter (strncpy, exact
 *              C89 behaviour). If the source is at least n bytes long, no terminating NUL is
 *              written.
 * Parameter:   int *a                                argument frame: a[0] = destination, a[1] =
 *                                                    source, a[2] = n
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *qs_ncpy(int *a)
{
	char *dst;
	char *src;
	int n;
	int i;

	dst = (char *) a[0];
	src = (char *) a[1];
	n = a[2];
	i = 0;
	while (i < n && src[i] != 0) {
		dst[i] = src[i];
		i++;
	}
	while (i < n) {
		dst[i] = 0;
		i++;
	}
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_rchr
 * Description: Find the last occurrence of a byte (strrchr). The terminating NUL is included, as
 *              in C89.
 * Parameter:   int *a                                argument frame: a[0] = string, a[1] = byte
 * Return:      char *                                address of the match, or NULL
 *-------------------------------------------------------------------------------------------------*/
char *qs_rchr(int *a)
{
	char *s;
	int c;
	char *fund;
	int i;

	s = (char *) a[0];
	c = a[1] & 255;
	fund = 0;
	i = 0;
	while (1) {
		if ((s[i] & 255) == c)
			fund = s + i;
		if (s[i] == 0)
			return fund;
		i++;
	}
}

/* ---------------------------------------------------------------- strtok */
/* State shared between calls: the position AFTER the last match. strtok is
   therefore not reentrant, as specified by C89; this is intentional here. */
char *qs_tokp;

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_istrenner
 * Description: Test whether a byte is in the delimiter list.
 * Parameter:   char *delim                           delimiter list
 *              int c                                 byte (0..255)
 * Return:      int                                   1 if c is a delimiter, else 0
 *-------------------------------------------------------------------------------------------------*/
int qs_istrenner(char *delim, int c)
{
	int i;

	i = 0;
	while (delim[i] != 0) {
		if ((delim[i] & 255) == c)
			return 1;
		i++;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_tok
 * Description: Return the next delimiter-separated token (strtok). The string is modified: each
 *              token is terminated with NUL.
 * Parameter:   int *a                                argument frame: a[0] = string or NULL to
 *                                                    continue, a[1] = delimiters
 * Return:      char *                                token, or NULL when no token is left
 *-------------------------------------------------------------------------------------------------*/
char *qs_tok(int *a)
{
	char *s;
	char *delim;
	char *anfang;

	s = (char *) a[0];
	delim = (char *) a[1];
	if (s != 0)
		qs_tokp = s;            /* new scan */
	if (qs_tokp == 0)
		return 0;               /* continued after the end */

	while (*qs_tokp != 0 && qs_istrenner(delim, *qs_tokp & 255))
		qs_tokp++;              /* skip leading delimiters */
	if (*qs_tokp == 0) {
		qs_tokp = 0;
		return 0;
	}
	anfang = qs_tokp;
	while (*qs_tokp != 0 && !qs_istrenner(delim, *qs_tokp & 255))
		qs_tokp++;
	if (*qs_tokp != 0) {
		*qs_tokp = 0;           /* Terminate the field; strtok modifies it. */
		qs_tokp++;
	} else {
		qs_tokp = 0;            /* end reached */
	}
	return anfang;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_tol
 * Description: Convert a string to a long value (strtol). Bases 2..36 and 0 (the prefix selects
 *              hexadecimal for 0x, octal for 0, decimal otherwise). Leading white space and an
 *              optional sign are skipped. The end pointer is set to the first unused character, or
 *              to the start of the input when no digit was consumed, as required by C89. Overflow
 *              is clamped to 2147483647 or -2147483648 while all valid digits are still consumed;
 *              C89 also requires errno = ERANGE, which qclib does not provide.
 * Parameter:   int *a                                argument frame: a[0] = string, a[1] = end
 *                                                    pointer address or NULL, a[2] = base
 * Return:      int                                   converted value
 *-------------------------------------------------------------------------------------------------*/
int qs_tol(int *a)
{
	char *s;
	char **endp;
	int base;
	char *p;
	int neg;
	int wert;
	int ziffern;
	int ueber;
	int c;
	int d;

	s = (char *) a[0];
	endp = (char **) a[1];
	base = a[2];
	if (s == 0) {
		if (endp != 0)
			*endp = 0;
		return 0;
	}
	p = s;
	while (*p == 32 || (*p >= 9 && *p <= 13))
		p++;
	neg = 0;
	if (*p == '+') {
		p++;
	} else if (*p == '-') {
		neg = 1;
		p++;
	}
	if (base == 0) {
		if (*p == '0' && (p[1] == 'x' || p[1] == 'X')) {
			base = 16;
			p = p + 2;
		} else if (*p == '0') {
			base = 8;
		} else {
			base = 10;
		}
	} else if (base == 16) {
		if (*p == '0' && (p[1] == 'x' || p[1] == 'X'))
			p = p + 2;
	}
	wert = 0;
	ziffern = 0;
	ueber = 0;
	while (*p != 0) {
		c = *p & 255;
		if (c >= '0' && c <= '9')
			d = c - '0';
		else if (c >= 'a' && c <= 'z')
			d = c - 'a' + 10;
		else if (c >= 'A' && c <= 'Z')
			d = c - 'A' + 10;
		else
			break;
		if (d >= base)
			break;
		if (wert > (2147483647 - d) / base)
			ueber = 1;
		else
			wert = wert * base + d;
		ziffern++;
		p++;
	}
	if (ziffern == 0) {
		if (endp != 0)
			*endp = s;
		return 0;
	}
	/* The first unconverted character begins at p. */
	if (endp != 0)
		*endp = p;

	if (ueber != 0) {
		if (neg != 0)
			return -2147483647 - 1;
		return 2147483647;
	}
	if (neg != 0)
		return -wert;
	return wert;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_set
 * Description: Fill a byte range with one value (memset).
 * Parameter:   int *a                                argument frame: a[0] = destination, a[1] =
 *                                                    value, a[2] = count
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *qs_set(int *a)
{
	char *d;
	int c;
	int n;
	int i;

	d = (char *) a[0];
	c = a[1] & 255;
	n = a[2];
	i = 0;
	while (i < n) {
		d[i] = c;
		i++;
	}
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_cpy
 * Description: Copy a byte range forward (memcpy), using longword copies when both addresses are
 *              aligned. Overlapping ranges are undefined, as in C89; the tools copy only disjoint
 *              ranges.
 * Parameter:   int *a                                argument frame: a[0] = destination, a[1] =
 *                                                    source, a[2] = count
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *qs_cpy(int *a)
{
	char *d;
	char *q;
	int n;
	int i;
	int *ld;
	int *lq;

	d = (char *) a[0];
	q = (char *) a[1];
	n = a[2];
	if ((((int) d) & 3) == 0 && (((int) q) & 3) == 0) {
		ld = (int *) d;
		lq = (int *) q;
		i = 0;
		while (i < n / 4) {
			ld[i] = lq[i];
			i++;
		}
		i = (n / 4) * 4;
	} else {
		i = 0;
	}
	while (i < n) {
		d[i] = q[i];
		i++;
	}
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_lower
 * Description: Convert an ASCII uppercase letter to lowercase (tolower); other values are returned
 *              unchanged.
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   converted character
 *-------------------------------------------------------------------------------------------------*/
int qs_lower(int *a)
{
	int c;

	c = a[0];
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_scpy
 * Description: Copy a string including the terminating NUL (strcpy). Overlapping strings are
 *              undefined, as in C89.
 * Parameter:   int *a                                argument frame: a[0] = destination, a[1] =
 *                                                    source
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *qs_scpy(int *a)
{
	char *dst;
	char *src;
	int i;

	dst = (char *) a[0];
	src = (char *) a[1];
	i = 0;
	while (src[i] != 0) {
		dst[i] = src[i];
		i++;
	}
	dst[i] = 0;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qs_upper
 * Description: Convert an ASCII lowercase letter to uppercase (toupper); other values are returned
 *              unchanged.
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   converted character
 *-------------------------------------------------------------------------------------------------*/
int qs_upper(int *a)
{
	int c;

	c = a[0];
	if (c >= 'a' && c <= 'z')
		return c - 32;
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strstr
 * Description: Find the first occurrence of needle in haystack.
 * Parameter:   int *a                                argument frame: a[0] = haystack, a[1] =
 *                                                    needle
 * Return:      char *                                address of the match, or NULL
 *-------------------------------------------------------------------------------------------------*/
char *strstr(int *a)
{
	char *hay;
	char *needle;
	char *p;
	char *q;
	char *n;

	hay = (char *) a[0];
	needle = (char *) a[1];
	if (hay == 0 || needle == 0)
		return 0;
	if (*needle == 0)
		return hay;
	p = hay;
	while (*p != 0) {
		q = p;
		n = needle;
		while (*q == *n && *n != 0) {
			q = q + 1;
			n = n + 1;
		}
		if (*n == 0)
			return p;
		p = p + 1;
	}
	return 0;
}
