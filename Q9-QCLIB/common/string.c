/*-------------------------------------------------------------------------------------------------
 * File:        string.c
 *
 * Description: String and memory functions of string.h, shared by all CPUs: strlen, strchr,
 *              strrchr, strcmp, strncmp, strcpy, strncpy, strcat, strstr, strtok, memset, memcpy.
 *              The functions that the 68k library keeps in assembler are in string_more.c.
 *              Bytes are compared as unsigned char (C89); char is signed on the 68k, so bytes are
 *              masked with 255. Null pointers are not checked, except in strstr.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version, from the bodies of the 68k str.c with ordinary          | cla
 *         |     | prototypes                                                               |
 *---------+-----+--------------------------------------------------------------------------+------
 */

/* Position after the last token of strtok. strtok is not reentrant (C89). The variable is per
   process: the library is built with -remotedata on 68k. */
char *q9_strtok_next;

/*-------------------------------------------------------------------------------------------------
 * Function:    strlen
 * Description: Length of a string without the terminating NUL.
 * Parameter:   char *s                               string
 * Return:      int                                   number of characters
 *-------------------------------------------------------------------------------------------------*/
int strlen(char *s)
{
	int n;

	n = 0;
	while (s[n] != 0)
		n++;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strchr
 * Description: First occurrence of a byte in a string; the terminating NUL can be searched.
 * Parameter:   char *s                               string
 *              int c                                 byte (converted to unsigned char)
 * Return:      char *                                position, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strchr(char *s, int c)
{
	c = c & 255;
	while (1) {
		if ((*s & 255) == c)
			return s;
		if (*s == 0)
			return 0;
		s++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strrchr
 * Description: Last occurrence of a byte in a string; the terminating NUL can be searched.
 * Parameter:   char *s                               string
 *              int c                                 byte (converted to unsigned char)
 * Return:      char *                                position, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strrchr(char *s, int c)
{
	char *found;
	int i;

	c = c & 255;
	found = 0;
	i = 0;
	while (1) {
		if ((s[i] & 255) == c)
			found = s + i;
		if (s[i] == 0)
			return found;
		i++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcmp
 * Description: Compare two strings as unsigned bytes.
 * Parameter:   char *x                               first string
 *              char *y                               second string
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int strcmp(char *x, char *y)
{
	int i;
	int cx;
	int cy;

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
 * Function:    strncmp
 * Description: Compare at most n bytes of two strings as unsigned bytes.
 * Parameter:   char *x                               first string
 *              char *y                               second string
 *              int n                                 maximum number of bytes
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int strncmp(char *x, char *y, int n)
{
	int i;
	int cx;
	int cy;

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
 * Function:    strcpy
 * Description: Copy a string including the terminating NUL (overlapping strings are undefined).
 * Parameter:   char *dst                             destination
 *              char *src                             source
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *strcpy(char *dst, char *src)
{
	int i;

	i = 0;
	while (src[i] != 0) {
		dst[i] = src[i];
		i++;
	}
	dst[i] = 0;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strncpy
 * Description: Copy at most n bytes of a string and fill the rest of the n bytes with NUL.
 * Parameter:   char *dst                             destination
 *              char *src                             source
 *              int n                                 number of bytes written
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *strncpy(char *dst, char *src, int n)
{
	int i;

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
 * Function:    strcat
 * Description: Append a string to another.
 * Parameter:   char *dst                             destination string
 *              char *src                             string to append
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *strcat(char *dst, char *src)
{
	int n;
	int i;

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
 * Function:    strstr
 * Description: First occurrence of a string in another; an empty needle matches at the start.
 * Parameter:   char *hay                             string to search
 *              char *needle                          string to find
 * Return:      char *                                position, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strstr(char *hay, char *needle)
{
	char *p;
	char *q;
	char *n;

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

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_in_set
 * Description: Test whether a byte is in a delimiter list.
 * Parameter:   char *set                             delimiter list
 *              int c                                 byte (0..255)
 * Return:      int                                   1 if c is in the list, else 0
 *-------------------------------------------------------------------------------------------------*/
static int q9_in_set(char *set, int c)
{
	int i;

	i = 0;
	while (set[i] != 0) {
		if ((set[i] & 255) == c)
			return 1;
		i++;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strtok
 * Description: Next token of a string separated by delimiters; each token is terminated with NUL
 *              in place.
 * Parameter:   char *s                               string, or 0 to continue the last one
 *              char *delim                           delimiters
 * Return:      char *                                token, or 0 when no token is left
 *-------------------------------------------------------------------------------------------------*/
char *strtok(char *s, char *delim)
{
	char *start;

	if (s != 0)
		q9_strtok_next = s;
	if (q9_strtok_next == 0)
		return 0;
	while (*q9_strtok_next != 0 && q9_in_set(delim, *q9_strtok_next & 255))
		q9_strtok_next++;
	if (*q9_strtok_next == 0) {
		q9_strtok_next = 0;
		return 0;
	}
	start = q9_strtok_next;
	while (*q9_strtok_next != 0 && !q9_in_set(delim, *q9_strtok_next & 255))
		q9_strtok_next++;
	if (*q9_strtok_next != 0) {
		*q9_strtok_next = 0;
		q9_strtok_next++;
	} else {
		q9_strtok_next = 0;
	}
	return start;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memset
 * Description: Fill a byte range with one value.
 * Parameter:   char *d                               destination
 *              int c                                 value (converted to unsigned char)
 *              int n                                 number of bytes
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *memset(char *d, int c, int n)
{
	int i;

	c = c & 255;
	i = 0;
	while (i < n) {
		d[i] = c;
		i++;
	}
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memcpy
 * Description: Copy a byte range (overlapping ranges are undefined, see memmove). When both
 *              addresses are multiples of 4, whole longs are copied first.
 * Parameter:   char *d                               destination
 *              char *q                               source
 *              int n                                 number of bytes
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *memcpy(char *d, char *q, int n)
{
	int i;
	int *ld;
	int *lq;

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
