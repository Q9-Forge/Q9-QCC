/*-------------------------------------------------------------------------------------------------
 * File:        string_more.c
 *
 * Description: The remaining functions of string.h and the BSD byte functions in C: strncat,
 *              strspn, strcspn, strpbrk, strcoll, strxfrm, memchr, memcmp, memmove, bzero, bcopy,
 *              bcmp. The 68k library has them as fast assembler routines and does not use this
 *              file; x86 takes them from here.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version, from the x86 string.c in the style of common/string.c   | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int strlen(char *s);
extern int strcmp(char *x, char *y);

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_in_list
 * Description: Test whether a byte is in a character list.
 * Parameter:   char *set                             character list
 *              int c                                 byte (0..255)
 * Return:      int                                   1 if c is in the list, else 0
 *-------------------------------------------------------------------------------------------------*/
static int q9_in_list(char *set, int c)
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
 * Function:    strncat
 * Description: Append at most n bytes of a string, then a NUL.
 * Parameter:   char *dst                             destination string
 *              char *src                             string to append
 *              int n                                 maximum number of bytes taken from src
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *strncat(char *dst, char *src, int n)
{
	char *d;

	d = dst + strlen(dst);
	while (n != 0 && *src != 0) {
		*d = *src;
		d++;
		src++;
		n--;
	}
	*d = 0;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strspn
 * Description: Length of the initial part of s that consists of characters of accept.
 * Parameter:   char *s                               string
 *              char *accept                          accepted characters
 * Return:      int                                   length
 *-------------------------------------------------------------------------------------------------*/
int strspn(char *s, char *accept)
{
	int n;

	n = 0;
	while (s[n] != 0 && q9_in_list(accept, s[n] & 255))
		n++;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcspn
 * Description: Length of the initial part of s that has no character of reject.
 * Parameter:   char *s                               string
 *              char *reject                          rejected characters
 * Return:      int                                   length
 *-------------------------------------------------------------------------------------------------*/
int strcspn(char *s, char *reject)
{
	int n;

	n = 0;
	while (s[n] != 0 && !q9_in_list(reject, s[n] & 255))
		n++;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strpbrk
 * Description: First character of s that is in accept.
 * Parameter:   char *s                               string
 *              char *accept                          characters to find
 * Return:      char *                                position, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strpbrk(char *s, char *accept)
{
	while (*s != 0) {
		if (q9_in_list(accept, *s & 255))
			return s;
		s++;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcoll
 * Description: Compare two strings in the current locale; only the C locale exists, so this is
 *              strcmp.
 * Parameter:   char *x                               first string
 *              char *y                               second string
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int strcoll(char *x, char *y)
{
	return strcmp(x, y);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strxfrm
 * Description: Transform a string for strcmp (in the C locale a copy of at most n-1 characters
 *              and a NUL).
 * Parameter:   char *dst                             destination
 *              char *src                             source
 *              int n                                 size of the destination
 * Return:      int                                   length of the source
 *-------------------------------------------------------------------------------------------------*/
int strxfrm(char *dst, char *src, int n)
{
	int len;
	int copy;
	int i;

	len = strlen(src);
	if (n != 0) {
		copy = len;
		if (copy > n - 1)
			copy = n - 1;
		i = 0;
		while (i < copy) {
			dst[i] = src[i];
			i++;
		}
		dst[copy] = 0;
	}
	return len;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memchr
 * Description: First occurrence of a byte in a byte range.
 * Parameter:   char *s                               range
 *              int c                                 byte (converted to unsigned char)
 *              int n                                 length
 * Return:      char *                                position, or 0
 *-------------------------------------------------------------------------------------------------*/
char *memchr(char *s, int c, int n)
{
	int i;

	c = c & 255;
	i = 0;
	while (i < n) {
		if ((s[i] & 255) == c)
			return s + i;
		i++;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memcmp
 * Description: Compare two byte ranges as unsigned bytes.
 * Parameter:   char *x                               first range
 *              char *y                               second range
 *              int n                                 length
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int memcmp(char *x, char *y, int n)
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
		i++;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memmove
 * Description: Copy a byte range; overlapping ranges are allowed.
 * Parameter:   char *d                               destination
 *              char *s                               source
 *              int n                                 length
 * Return:      char *                                the destination
 *-------------------------------------------------------------------------------------------------*/
char *memmove(char *d, char *s, int n)
{
	int i;

	if (d < s) {
		i = 0;
		while (i < n) {
			d[i] = s[i];
			i++;
		}
	} else {
		while (n != 0) {
			n--;
			d[n] = s[n];
		}
	}
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bzero
 * Description: Set a byte range to zero.
 * Parameter:   char *buffer                          range
 *              int count                             length
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void bzero(char *buffer, int count)
{
	int i;

	i = 0;
	while (i < count) {
		buffer[i] = 0;
		i++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bcopy
 * Description: Copy a byte range, source first; overlapping ranges are allowed.
 * Parameter:   char *source                          source
 *              char *destination                     destination
 *              int count                             length
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void bcopy(char *source, char *destination, int count)
{
	memmove(destination, source, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bcmp
 * Description: Compare two byte ranges.
 * Parameter:   char *left                            first range
 *              char *right                           second range
 *              int count                             length
 * Return:      int                                   0 if equal, otherwise not 0
 *-------------------------------------------------------------------------------------------------*/
int bcmp(char *left, char *right, int count)
{
	return memcmp(left, right, count);
}
