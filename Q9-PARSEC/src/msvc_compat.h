/*-------------------------------------------------------------------------------------------------
 * File:        msvc_compat.h
 *
 * Description: Provide the portability layer used by the parser tools.
 * Owner:       cla / afoe
 * Version:     0.3
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.1 | Introduce the English source header                                      | -
 * 26-11-25| 0.2 | Replace unbounded formatting calls                                       | -
 * 26-11-29| 0.3 | Document portability functions                                           | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
// This header maps the secure-CRT subset used by the Q9 parser tools.
// The implementation is available on non-Windows hosts; Windows uses its
// native runtime support.
//
// The interface stays explicit so the same source remains portable across
// supported build hosts.
//------------------------------------------------------------------------------------------------
#ifndef MSVC_COMPAT_H
#define MSVC_COMPAT_H

#ifndef _WIN32

#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <stddef.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    strnlen
 * Description: Count characters up to a maximum length.
 * Parameter:   const char *s                         input string
 *              size_t maxlen                         maximum length
 * Return:      size_t                                number of characters
 *-------------------------------------------------------------------------------------------------*/
inline size_t strnlen(const char* s, size_t maxlen) {
	size_t n = 0;
	while (n < maxlen && s[n] != '\0') n++;
	return n;
}

// Use memmove rather than memcpy/strcpy: some call sites copy within the same
// buffer (the comment filter), so overlap safety is required.
/*-------------------------------------------------------------------------------------------------
 * Function:    strcpy_s
 * Description: Copy a string into a bounded destination.
 * Parameter:   char *dst                             destination
 *              size_t dstSize                        destination capacity
 *              const char *src                       source
 * Return:      int                                   zero on success, 1 for zero capacity
 *-------------------------------------------------------------------------------------------------*/
inline int strcpy_s(char* dst, size_t dstSize, const char* src) {
	size_t len = strlen(src);
	if (dstSize == 0) return 1;
	if (len >= dstSize) len = dstSize - 1;
	memmove(dst, src, len);
	dst[len] = '\0';
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strncpy_s
 * Description: Copy at most count characters into a bounded destination.
 * Parameter:   char *dst                             destination
 *              size_t dstSize                        destination capacity
 *              const char *src                       source
 *              size_t count                          source limit
 * Return:      int                                   zero on success, 1 for zero capacity
 *-------------------------------------------------------------------------------------------------*/
inline int strncpy_s(char* dst, size_t dstSize, const char* src, size_t count) {
	size_t len = strnlen(src, count);
	if (dstSize == 0) return 1;
	if (len >= dstSize) len = dstSize - 1;
	memmove(dst, src, len);
	dst[len] = '\0';
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strcat_s
 * Description: Append a string within a bounded destination.
 * Parameter:   char *dst                             destination
 *              size_t dstSize                        destination capacity
 *              const char *src                       source
 * Return:      int                                   zero on success, otherwise failure
 *-------------------------------------------------------------------------------------------------*/
inline int strcat_s(char* dst, size_t dstSize, const char* src) {
	size_t used = strnlen(dst, dstSize);
	if (used >= dstSize) return 1;
	return strcpy_s(dst + used, dstSize - used, src);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strncat_s
 * Description: Append a bounded string within a bounded destination.
 * Parameter:   char *dst                             destination
 *              size_t dstSize                        destination capacity
 *              const char *src                       source
 *              size_t count                          source limit
 * Return:      int                                   zero on success, otherwise failure
 *-------------------------------------------------------------------------------------------------*/
inline int strncat_s(char* dst, size_t dstSize, const char* src, size_t count) {
	size_t used = strnlen(dst, dstSize);
	if (used >= dstSize) return 1;
	return strncpy_s(dst + used, dstSize - used, src, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sprintf_s
 * Description: Format text into a bounded destination.
 * Parameter:   char *dst                             destination
 *              size_t dstSize                        destination capacity
 *              const char *fmt                       format; ...: format arguments
 * Return:      int                                   formatting result
 *-------------------------------------------------------------------------------------------------*/
inline int sprintf_s(char* dst, size_t dstSize, const char* fmt, ...) {
	va_list args;
	int ret;
	va_start(args, fmt);
	ret = vsnprintf(dst, dstSize, fmt, args);
	va_end(args);
	return ret;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fopen_s
 * Description: Open a file and store the resulting stream.
 * Parameter:   FILE **fp                             output stream
 *              const char *name                      path
 *              const char *mode                      access mode
 * Return:      int                                   zero on success, 1 on failure
 *-------------------------------------------------------------------------------------------------*/
inline int fopen_s(FILE** fp, const char* name, const char* mode) {
	*fp = fopen(name, mode);
	return (*fp == NULL) ? 1 : 0;
}

// Only base 10 is used by the project; support other bases for completeness.
/*-------------------------------------------------------------------------------------------------
 * Function:    _itoa_s
 * Description: Format an integer in a supported radix.
 * Parameter:   int value                             input value
 *              char *dst                             destination
 *              size_t dstSize                        destination capacity
 *              int radix                             base 8, 10, or 16
 * Return:      int                                   zero for a supported radix, otherwise 1
 *-------------------------------------------------------------------------------------------------*/
inline int _itoa_s(int value, char* dst, size_t dstSize, int radix) {
	if (radix == 10) {
		snprintf(dst, dstSize, "%d", value);
	}
	else if (radix == 16) {
		snprintf(dst, dstSize, "%x", value);
	}
	else if (radix == 8) {
		snprintf(dst, dstSize, "%o", value);
	}
	else {
		return 1;
	}
	return 0;
}

#endif // !_WIN32

#endif // MSVC_COMPAT_H
