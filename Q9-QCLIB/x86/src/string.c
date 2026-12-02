/*-------------------------------------------------------------------------------------------------
 * File:        string.c
 *
 * Description: Byte and string functions (mem*, str*, b*) for the x86 C library, same behaviour
 *              as the 68k qclib, normal i386 C calling convention.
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
typedef unsigned int size_t;

/*-------------------------------------------------------------------------------------------------
 * Function:    memcpy
 * Description: Copy n bytes; the areas must not overlap.
 * Parameter:   void *dst                             destination
 *              const void *src                       source
 *              size_t n                              number of bytes
 * Return:      void *                                dst
 *-------------------------------------------------------------------------------------------------*/
void *memcpy(void *dst, const void *src, size_t n)
{
	size_t i;
	unsigned char *d = (unsigned char *)dst;
	const unsigned char *s = (const unsigned char *)src;

	for (i = 0; i < n; ++i)
		d[i] = s[i];
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memmove
 * Description: Copy n bytes; the areas may overlap.
 * Parameter:   void *dst                             destination
 *              const void *src                       source
 *              size_t n                              number of bytes
 * Return:      void *                                dst
 *-------------------------------------------------------------------------------------------------*/
void *memmove(void *dst, const void *src, size_t n)
{
	size_t i;
	unsigned char *d = (unsigned char *)dst;
	const unsigned char *s = (const unsigned char *)src;

	if (d < s)
		for (i = 0; i < n; ++i)
			d[i] = s[i];
	else
		while (n != 0) {
			--n;
			d[n] = s[n];
		}
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memset
 * Description: Fill n bytes with a value.
 * Parameter:   void *dst                             destination
 *              int c                                 fill byte
 *              size_t n                              number of bytes
 * Return:      void *                                dst
 *-------------------------------------------------------------------------------------------------*/
void *memset(void *dst, int c, size_t n)
{
	size_t i;
	unsigned char *d = (unsigned char *)dst;

	for (i = 0; i < n; ++i)
		d[i] = (unsigned char)c;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memcmp
 * Description: Compare n bytes as unsigned characters.
 * Parameter:   const void *a                         first area
 *              const void *b                         second area
 *              size_t n                              number of bytes
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int memcmp(const void *a, const void *b, size_t n)
{
	size_t i;
	const unsigned char *x = (const unsigned char *)a;
	const unsigned char *y = (const unsigned char *)b;

	for (i = 0; i < n; ++i) {
		if (x[i] != y[i])
			return x[i] < y[i] ? -1 : 1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    memchr
 * Description: Find the first occurrence of a byte.
 * Parameter:   const void *s                         area
 *              int c                                 byte to find
 *              size_t n                              number of bytes
 * Return:      void *                                pointer to the byte, or 0
 *-------------------------------------------------------------------------------------------------*/
void *memchr(const void *s, int c, size_t n)
{
	size_t i;
	const unsigned char *p = (const unsigned char *)s;

	for (i = 0; i < n; ++i)
		if (p[i] == (unsigned char)c)
			return (void *)(p + i);
	return (void *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strlen
 * Description: Length of a string.
 * Parameter:   const char *s                         string
 * Return:      size_t                                number of characters before the terminating 0
 *-------------------------------------------------------------------------------------------------*/
size_t strlen(const char *s)
{
	size_t n = 0;

	while (s[n] != 0)
		++n;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcpy
 * Description: Copy a string including the terminating 0.
 * Parameter:   char *dst                             destination
 *              const char *src                       source
 * Return:      char *                                dst
 *-------------------------------------------------------------------------------------------------*/
char *strcpy(char *dst, const char *src)
{
	char *result = dst;

	while ((*dst++ = *src++) != 0) {
	}
	return result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strchr
 * Description: Find the first occurrence of a character (the terminating 0 can be found).
 * Parameter:   const char *s                         string
 *              int c                                 character
 * Return:      char *                                pointer to the character, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strchr(const char *s, int c)
{
	for (;;) {
		if (*s == (char)c)
			return (char *)s;
		if (*s++ == 0)
			return (char *)0;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strrchr
 * Description: Find the last occurrence of a character.
 * Parameter:   const char *s                         string
 *              int c                                 character
 * Return:      char *                                pointer to the character, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strrchr(const char *s, int c)
{
	const char *result = (const char *)0;

	do {
		if (*s == (char)c)
			result = s;
	} while (*s++ != 0);
	return (char *)result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcmp
 * Description: Compare two strings as unsigned characters.
 * Parameter:   const char *a                         first string
 *              const char *b                         second string
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int strcmp(const char *a, const char *b)
{
	while (*a != 0 && *a == *b) {
		++a;
		++b;
	}
	return (unsigned char)*a == (unsigned char)*b ? 0 :
	       ((unsigned char)*a < (unsigned char)*b ? -1 : 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strncmp
 * Description: Compare at most n characters of two strings.
 * Parameter:   const char *a                         first string
 *              const char *b                         second string
 *              size_t n                              maximum number of characters
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int strncmp(const char *a, const char *b, size_t n)
{
	size_t i;

	for (i = 0; i < n; ++i) {
		if ((unsigned char)a[i] != (unsigned char)b[i])
			return (unsigned char)a[i] < (unsigned char)b[i] ? -1 : 1;
		if (a[i] == 0)
			return 0;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcat
 * Description: Append a string.
 * Parameter:   char *dst                             string to extend
 *              const char *src                       string to append
 * Return:      char *                                dst
 *-------------------------------------------------------------------------------------------------*/
char *strcat(char *dst, const char *src)
{
	char *result = dst;

	while (*dst != 0)
		++dst;
	while ((*dst++ = *src++) != 0) {
	}
	return result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strncpy
 * Description: Copy at most n characters and pad the rest of dst with 0.
 * Parameter:   char *dst                             destination
 *              const char *src                       source
 *              size_t n                              size of dst
 * Return:      char *                                dst
 *-------------------------------------------------------------------------------------------------*/
char *strncpy(char *dst, const char *src, size_t n)
{
	size_t i = 0;

	while (i < n && src[i] != 0) {
		dst[i] = src[i];
		++i;
	}
	while (i < n)
		dst[i++] = 0;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strncat
 * Description: Append at most n characters and a terminating 0.
 * Parameter:   char *dst                             string to extend
 *              const char *src                       string to append
 *              size_t n                              maximum number of characters
 * Return:      char *                                dst
 *-------------------------------------------------------------------------------------------------*/
char *strncat(char *dst, const char *src, size_t n)
{
	char *d = dst + strlen(dst);

	while (n != 0 && *src != 0) {
		*d++ = *src++;
		--n;
	}
	*d = 0;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_in_set
 * Description: Test whether a character is contained in a set string.
 * Parameter:   const char *set                       set of characters
 *              int c                                 character
 * Return:      int                                   nonzero if contained
 *-------------------------------------------------------------------------------------------------*/
static int q9_in_set(const char *set, int c)
{
	return strchr(set, c) != (char *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strtok
 * Description: Split a string into tokens; the position is kept between calls.
 * Parameter:   char *s                               string for the first call, 0 to continue
 *              const char *delim                     delimiter characters
 * Return:      char *                                next token, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strtok(char *s, const char *delim)
{
	static char *next;
	char *start;

	if (s != (char *)0)
		next = s;
	if (next == (char *)0)
		return (char *)0;
	while (*next != 0 && q9_in_set(delim, (unsigned char)*next))
		++next;
	if (*next == 0) {
		next = (char *)0;
		return (char *)0;
	}
	start = next;
	while (*next != 0 && !q9_in_set(delim, (unsigned char)*next))
		++next;
	if (*next != 0)
		*next++ = 0;
	else
		next = (char *)0;
	return start;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strstr
 * Description: Find the first occurrence of a substring.
 * Parameter:   const char *haystack                  string to search
 *              const char *needle                    substring
 * Return:      char *                                pointer to the match, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strstr(const char *haystack, const char *needle)
{
	const char *p;

	if (*needle == 0)
		return (char *)haystack;
	for (p = haystack; *p != 0; ++p)
		if (*p == *needle && strncmp(p, needle, strlen(needle)) == 0)
			return (char *)p;
	return (char *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strspn
 * Description: Length of the leading part that consists only of characters from accept.
 * Parameter:   const char *s                         string
 *              const char *accept                    allowed characters
 * Return:      size_t                                length
 *-------------------------------------------------------------------------------------------------*/
size_t strspn(const char *s, const char *accept)
{
	size_t n = 0;

	while (s[n] && q9_in_set(accept, (unsigned char)s[n]))
		++n;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcspn
 * Description: Length of the leading part that contains no character from reject.
 * Parameter:   const char *s                         string
 *              const char *reject                    stop characters
 * Return:      size_t                                length
 *-------------------------------------------------------------------------------------------------*/
size_t strcspn(const char *s, const char *reject)
{
	size_t n = 0;

	while (s[n] && !q9_in_set(reject, (unsigned char)s[n]))
		++n;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strpbrk
 * Description: Find the first character that is contained in accept.
 * Parameter:   const char *s                         string
 *              const char *accept                    characters to find
 * Return:      char *                                pointer to the character, or 0
 *-------------------------------------------------------------------------------------------------*/
char *strpbrk(const char *s, const char *accept)
{
	while (*s) {
		if (q9_in_set(accept, (unsigned char)*s))
			return (char *)s;
		++s;
	}
	return (char *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcoll
 * Description: Compare two strings (only the C locale exists).
 * Parameter:   const char *a                         first string
 *              const char *b                         second string
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int strcoll(const char *a, const char *b)
{
	return strcmp(a, b);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strxfrm
 * Description: Transform a string for strcmp (C locale: plain copy, truncated to n - 1
 *              characters).
 * Parameter:   char *dst                             destination
 *              const char *src                       source
 *              size_t n                              size of dst
 * Return:      size_t                                length of src
 *-------------------------------------------------------------------------------------------------*/
size_t strxfrm(char *dst, const char *src, size_t n)
{
	size_t len = strlen(src);

	if (n) {
		size_t copy = len < n - 1 ? len : n - 1;
		memcpy(dst, src, copy);
		dst[copy] = 0;
	}
	return len;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strerror
 * Description: Text for an error number (one common text for now).
 * Parameter:   int err                               error number
 * Return:      char *                                error text
 *-------------------------------------------------------------------------------------------------*/
char *strerror(int err)
{
	(void)err;
	return "Q9 error";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bzero
 * Description: Clear a memory area.
 * Parameter:   void *buffer                          area
 *              unsigned int count                    number of bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void bzero(void *buffer, unsigned int count)
{
	memset(buffer, 0, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bcopy
 * Description: Copy a memory area (overlap allowed); note the order source, destination.
 * Parameter:   const void *source                    source
 *              void *destination                     destination
 *              unsigned int count                    number of bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void bcopy(const void *source, void *destination, unsigned int count)
{
	memmove(destination, source, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bcmp
 * Description: Compare two memory areas.
 * Parameter:   const void *left                      first area
 *              const void *right                     second area
 *              unsigned int count                    number of bytes
 * Return:      int                                   0 if equal
 *-------------------------------------------------------------------------------------------------*/
int bcmp(const void *left, const void *right, unsigned int count)
{
	return memcmp(left, right, count);
}
