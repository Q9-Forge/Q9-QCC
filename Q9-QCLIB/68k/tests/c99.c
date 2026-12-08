/*-------------------------------------------------------------------------------------------------
 * File:        c99.c
 *
 * Description: Compare the C99 additions of the library on the host and the Q9 68k runtime:
 *              strtoll (bases, signs, end pointer, overflow clamp and ERANGE), llabs, the
 *              printf length modifiers hh, h, z, t, ll and j, va_copy, strtoull and unsigned long
 *              long arithmetic. The source also runs on ARM64.
 *              Usage: bash tests/libc68k.sh tests/c99.c (68k)
 *                     python3 ../arm64/tests/run_qemu.py tests/c99.c (ARM64)
 * Owner:       afoe / cla
 * Version:     0.13
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-07| 0.10| Initial version                                                          | ada
 * 26-12-08| 0.11| "0x" without a hex digit, %ju/%jx/%jo, a va_copy that stays live while   | ada
 *         |     | 20 more copies are made and ended                                        |
 * 26-12-08| 0.12| strtoull, ULLONG_MAX, unsigned long long operations, %lld/%llu passed    | ada
 *         |     | straight to printf (package 2)                                           |
 * 26-12-08| 0.13| Conditional expression with long long and unsigned long long branches   | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdarg.h>
#include <limits.h>
#include <stdint.h>

/* A long long argument in the "..." part of an extern call is not passed correctly by QCC on
   68k yet (its width is given as 4 bytes), so there the 64-bit conversions are checked through
   vsnprintf with an argument array (a long long takes two cells, the high long first). The host
   and ARM64 pass the long long to snprintf directly. */
#if defined(_Q9) && !defined(__Q9_ARM64__)
static int fmt_ll(char *dst, size_t size, const char *fmt, long long v, int after)
{
	int args[3];

	args[0] = (int)(v >> 32);
	args[1] = (int)(v & 4294967295LL);
	args[2] = after;
	return vsnprintf(dst, size, fmt, args);
}
#else
static int fmt_ll(char *dst, size_t size, const char *fmt, long long v, int after)
{
	return snprintf(dst, size, fmt, v, after);
}
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:    show_ll
 * Description: Print a long long as two hexadecimal halves (needs no 64-bit printf).
 * Parameter:   const char *tag                       case name
 *              long long v                           value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void show_ll(const char *tag, long long v)
{
	unsigned int hi;
	unsigned int lo;

	hi = (unsigned int)(v >> 32);
	lo = (unsigned int)(v & 4294967295LL);
	printf("CASE %s %08x%08x\n", tag, hi, lo);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    check_strtoll
 * Description: Convert one string and print value, end offset and whether errno is ERANGE.
 * Parameter:   const char *tag                       case name
 *              const char *s                         input
 *              int base                              base
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void check_strtoll(const char *tag, const char *s, int base)
{
	char *end;
	long long v;
	unsigned int hi;
	unsigned int lo;
	int range;

	errno = 0;
	end = (char *)0;
	v = strtoll(s, &end, base);
	range = errno == ERANGE;
	hi = (unsigned int)(v >> 32);
	lo = (unsigned int)(v & 4294967295LL);
	printf("CASE %s %08x%08x end %d range %d\n", tag, hi, lo, (int)(end - (char *)s), range);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    check_strtoull
 * Description: Convert one string with strtoull and print value, end offset and ERANGE.
 * Parameter:   const char *tag                       case name
 *              const char *s                         input
 *              int base                              base
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void check_strtoull(const char *tag, const char *s, int base)
{
	char *end;
	unsigned long long v;
	int range;

	errno = 0;
	end = (char *)0;
	v = strtoull(s, &end, base);
	range = errno == ERANGE;
	printf("CASE %s %llu end %d range %d\n", tag, v, (int)(end - (char *)s), range);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sum_twice
 * Description: Sum the int arguments twice, once through a va_copy of the list.
 * Parameter:   int n                                 number of int arguments
 *              ...                                   the arguments
 * Return:      int                                   1000 * first sum + second sum
 *-------------------------------------------------------------------------------------------------*/
static int sum_twice(int n, ...)
{
	va_list ap;
	va_list cp;
	int a;
	int b;
	int i;

	va_start(ap, n);
	va_copy(cp, ap);
	a = 0;
	for (i = 0; i < n; i++)
		a = a + va_arg(ap, int);
	b = 0;
	for (i = 0; i < n; i++)
		b = b + va_arg(cp, int);
	va_end(cp);
	va_end(ap);
	return a * 1000 + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    copy_keep
 * Description: Keep one va_copy live while 21 more copies are made and ended (the first 20 read
 *              nothing): the kept copy must go on from its own position.
 * Parameter:   int n                                 number of int arguments (at least 2)
 *              ...                                   the arguments
 * Return:      int                                   100 * first + 10 * second argument through
 *                                                    the kept copy + first one through the last
 *                                                    copy
 *-------------------------------------------------------------------------------------------------*/
static int copy_keep(int n, ...)
{
	va_list ap;
	va_list keep;
	va_list tmp;
	int first;
	int second;
	int last;
	int i;

	va_start(ap, n);
	va_copy(keep, ap);
	first = va_arg(keep, int);
	for (i = 0; i < 20; i++) {
		va_copy(tmp, ap);
		va_end(tmp);
	}
	va_copy(tmp, ap);
	last = va_arg(tmp, int);
	va_end(tmp);
	second = va_arg(keep, int);
	va_end(keep);
	va_end(ap);
	return first * 100 + second * 10 + last;
}

int main(void)
{
	char buf[64];
	int n;
	size_t z;
	ptrdiff_t t;

	check_strtoll("ll_dec", "123", 10);
	check_strtoll("ll_neg", "-456", 10);
	check_strtoll("ll_space", "  +789xyz", 10);
	check_strtoll("ll_big", "1234567890123", 10);
	check_strtoll("ll_max", "9223372036854775807", 10);
	check_strtoll("ll_over", "9223372036854775808", 10);
	check_strtoll("ll_min", "-9223372036854775808", 10);
	check_strtoll("ll_under", "-9223372036854775809", 10);
	check_strtoll("ll_hugeover", "123456789012345678901234567890", 10);
	check_strtoll("ll_hex", "0x7fffffffffffffff", 0);
	check_strtoll("ll_hex16", "0XFFfF", 16);
	check_strtoll("ll_hexover", "0x8000000000000000", 16);
	check_strtoll("ll_oct", "0777777777777", 0);
	check_strtoll("ll_bin", "-101101", 2);
	check_strtoll("ll_b36", "zz9", 36);
	check_strtoll("ll_none", "abc", 10);
	check_strtoll("ll_empty", "", 10);
	check_strtoll("ll_sign", "-", 10);
	check_strtoll("ll_0xg", "0xg", 0);
	check_strtoll("ll_0x16", "0x", 16);
	check_strtoll("ll_neg0xz", "-0xz", 16);
	check_strtoll("ll_0x1", "0x1g", 0);

	show_ll("llabs_neg", llabs(-5000000000LL));
	show_ll("llabs_pos", llabs(42LL));
	show_ll("llabs_max", llabs(-9223372036854775807LL));
	show_ll("llabs_zero", llabs(0LL));

	printf("CASE hh %hhd %hhi %hhu %hhx %hhX %hho\n", 255, 128, 257, 511, 0x1AB, 520);
	printf("CASE h %hd %hi %hu %hx %hX %ho\n", 65535, 32768, 65537, 0x1ffff, 0x2ABCD, 65544);
	/* Computed in size_t: on ARM64 QCC widens an unsigned int constant with sign extension
	   (KNOWN_BUGS 20), which would test the compiler instead of printf. */
	z = 40000;
	z = z * 100000;
	printf("CASE z %zu %zx %zX %zo\n", z, z, z, (size_t)8);
	printf("CASE zd %zd %zi\n", (size_t)42, (size_t)7);
	t = -5;
	printf("CASE t %td %ti\n", t, (ptrdiff_t)123456);
	printf("CASE wide [%5hhd] [%-6hu] [%08zx] [%+td]\n", 300, 70000, (size_t)48879, (ptrdiff_t)9);

	n = snprintf(buf, sizeof(buf), "%hhd|%hu|%zu", -129, 65536 + 9, (size_t)77);
	printf("CASE snp %d [%s]\n", n, buf);
	n = snprintf(buf, 6, "%zu", (size_t)1234567890);
	printf("CASE snpcut %d [%s]\n", n, buf);

	n = fmt_ll(buf, sizeof(buf), "%lld|%d", -1234567890123LL, 7);
	printf("CASE lld %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "%lli|%d", 9223372036854775807LL, 8);
	printf("CASE lli %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "%lld|%d", -9223372036854775807LL - 1LL, 9);
	printf("CASE llmin %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "%llx|%d", 81985529216486895LL, 1);
	printf("CASE llx %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "%#llX|%d", 1311768467463790320LL, 2);
	printf("CASE llX %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "%llu|%d", 5000000000LL, 3);
	printf("CASE llu %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "%llo|%d", 68719476736LL, 4);
	printf("CASE llo %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "[%20lld]|%d", -42LL, 5);
	printf("CASE llw %d [%s]\n", n, buf);
	n = fmt_ll(buf, sizeof(buf), "%jd|%d", -7000000000LL, 6);
	printf("CASE jd %d [%s]\n", n, buf);
	n = fmt_ll(buf, 8, "%lld|%d", 123456789012LL, 0);
	printf("CASE llcut %d [%s]\n", n, buf);

	n = snprintf(buf, sizeof(buf), "%ju|%jx|%jo|%u", (uintmax_t)42, (uintmax_t)255, (uintmax_t)8, 7);
	printf("CASE ju %d [%s]\n", n, buf);
	printf("CASE va_copy %d\n", sum_twice(4, 1, 2, 3, 4));

	/* unsigned long long and long long passed straight to printf */
	check_strtoull("ull_max", "18446744073709551615", 10);
	check_strtoull("ull_over", "18446744073709551616", 10);
	check_strtoull("ull_hex", "0xFFFFFFFFFFFFFFFE", 16);
	check_strtoull("ull_neg", "-1", 10);
	check_strtoull("ull_none", "x", 10);
	printf("CASE ullmax %llu %llx %d\n", ULLONG_MAX, (unsigned long long)UINT64_MAX, ULLONG_MAX > 5);
	printf("CASE lldirect %lld|%llu|%d|%lli\n", -1234567890123LL, 5000000000ULL, 42, LLONG_MIN);
	{
		unsigned long long a;
		unsigned int u;

		a = 18446744073709551615ULL;
		u = 4000000000U;
		printf("CASE ullops %llu %llu %llu %d %llu\n", a / 3, a % 10, a >> 60, a > 5ULL, (unsigned long long)u);
		{
			long long sb;

			sb = -2;
			printf("CASE ullcond %llu %llu\n", 1 ? a : sb, 0 ? a : sb);
		}
	}
	printf("CASE va_keep %d\n", copy_keep(3, 1, 2, 3));
	printf("CASE done\n");
	return 0;
}
