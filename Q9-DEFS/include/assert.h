/*-------------------------------------------------------------------------------------------------
 * File:        assert.h
 *
 * Description: The assert macro of C89/C99. Without NDEBUG a false condition prints the
 *              condition, the source file and the line on stderr and ends the program with
 *              abort(); with NDEBUG defined when this header is included, assert does nothing.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
/* No include guard: as the C standard requires, every inclusion defines assert anew from the
   current state of NDEBUG. The condition is not evaluated with NDEBUG.
   Both forms start with the cast (void) and have no outer parentheses: QCC does not accept an
   expression statement that starts with an opening parenthesis other than a cast. The cast
   binds tighter than every binary operator, so the macro still behaves as one expression. */
#undef assert

#ifdef NDEBUG
#define assert(expression) (void)0
#else
/* Library function (Q9-QCLIB/common/assert.c): message on stderr, then abort(). It returns int
   only so that the macro stays a plain conditional expression. */
extern int _q9_assert_fail(const char *expression, const char *file, int line);
#define assert(expression) \
	(void)((expression) ? 0 : _q9_assert_fail(#expression, __FILE__, __LINE__))
#endif
