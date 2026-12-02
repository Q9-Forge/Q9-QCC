/*-------------------------------------------------------------------------------------------------
 * File:        hello.c
 *
 * Description: Behavior probe of the C library for target runs: formatted output, files, string
 *              functions, realloc, strtok/strtol, ctype and putchar/putc. Every line it prints is
 *              checked by tests/hello68k.sh (own library on the target) and compared line by line
 *              between the own and the reference C library by tests/vsclib.sh. The last line
 *              "hello done" tells the emulator scripts that the program has finished.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-05| 0.10| Initial version                                                          | afoe
 * 26-09-18| 0.20| Added the shared library behavior checks                                 | cla
 * 26-11-26| 0.21| Flush formatted output before the putchar comparison                     | cla
 * 26-12-01| 0.30| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    sign
 * Description: Normalize a comparison result to its sign.
 * Parameter:   v                                     comparison result
 * Return:      -1, 0 or 1
 *-------------------------------------------------------------------------------------------------
 */
int sign(int v)
{
	if (v < 0)
		return -1;
	if (v > 0)
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the library behavior checks and print one line per check.
 * Parameter:   none
 * Return:      0 on success, 1 if a file or memory request fails
 *-------------------------------------------------------------------------------------------------
 */
int main()
{
	FILE *fp;
	char *p;
	char *q;
	char buf[64];
	char sbuf[64];
	char tbuf[20];
	char *end;
	int n;
	int i;
	int good;

	printf("Hello %s\n", "world");
	printf("%d %d %d\n", 42, -7, 0);
	printf("hex %x, char %c, percent %%\n", 255, 65);
	puts("puts works");

	fp = fopen("/dd/qftest.txt", "w");
	if (fp == 0) {
		printf("fopen w failed\n");
		return 1;
	}
	n = fwrite("Hello File!", 1, 11, fp);
	printf("written %d\n", n);
	fclose(fp);

	fp = fopen("/dd/qftest.txt", "r");
	if (fp == 0) {
		printf("fopen r failed\n");
		return 1;
	}
	n = fread(buf, 1, 63, fp);
	i = n;
	if (i < 0)
		i = 0;
	buf[i] = 0;
	printf("read %d: %s\n", n, buf);
	fclose(fp);

	/* The three string functions. strchr returns a pointer INTO the string, so the rest of the
	   string is the evidence; the failing search is checked as 0/1, not printed. */
	printf("str %d %s %d %d %d\n", strlen("Hello File!"),
	       strchr("Hello File!", 70), sign(strncmp("ab", "ab", 2)),
	       sign(strncmp("ab", "ac", 2)), sign(strncmp("ac", "ab", 2)));
	printf("strchr0 %d\n", strchr("abc", 122) == 0);

	/* sprintf, including .* precision and the l length modifier. */
	sprintf(sbuf, "%d|%s|%c|%.*s", 42, "xy", 65, 3, "abcdef");
	printf("sprintf %s\n", sbuf);
	sprintf(sbuf, "%ld", -123456);
	printf("long %s\n", sbuf);

	/* realloc must preserve the content -- the generated parser doubles its action log this
	   way. Fill 100 bytes first, then grow to 4000 and check everything. */
	p = realloc(0, 100);
	if (p == 0) {
		printf("realloc 1 failed\n");
		return 1;
	}
	i = 0;
	while (i < 100) {
		p[i] = 33 + (i % 60);
		i++;
	}
	q = realloc(p, 4000);
	if (q == 0) {
		printf("realloc 2 failed\n");
		return 1;
	}
	good = 1;
	i = 0;
	while (i < 100) {
		if ((q[i] & 255) != 33 + (i % 60))
			good = 0;
		i++;
	}
	/* The new part must be writable as well, otherwise the granted size is a lie. */
	i = 100;
	while (i < 4000) {
		q[i] = 7;
		i++;
	}
	printf("realloc %d %d\n", good, q[3999] & 255);

	/* fprintf, fputs and fputc to a file and back. */
	fp = fopen("/dd/qftest2.txt", "w");
	if (fp == 0) {
		printf("fopen w2 failed\n");
		return 1;
	}
	fprintf(fp, "fp %d %s %c\n", 7, "seven", 55);
	n = fputs("fputs no newline", fp);
	i = fputc(33, fp);
	fclose(fp);
	printf("returns %d %d\n", n >= 0, i);

	/* The eight functions the compiler back end needs. fgets and ferror are NOT here: the
	   reference library is no valid oracle for fgets (it splits lines at $0d, see
	   tests/lineend68k.sh), and ferror cannot be compared without a real write error. */
	printf("strcmp %d %d %d\n", sign(strcmp("ab", "ab")),
	       sign(strcmp("ab", "ac")), sign(strcmp("b", "a")));

	sbuf[0] = 0;
	strcat(sbuf, "abc");
	strcat(sbuf, "de");
	printf("strcat %s\n", sbuf);

	/* strncpy pads a shorter source with zeros up to n, not further: the '#' at index 5 must
	   stay. */
	memset(sbuf, 35, 8);
	strncpy(sbuf, "xy", 5);
	printf("strncpy %d %d %d %d %d %d\n", sbuf[0] & 255, sbuf[1] & 255,
	       sbuf[2] & 255, sbuf[3] & 255, sbuf[4] & 255, sbuf[5] & 255);

	printf("strrchr %s\n", strrchr("a/b/c", 47));

	/* strtok WRITES into its buffer, so it gets an own array and no string literal. Two
	   separators in a row must not yield an empty field. */
	strncpy(tbuf, "one two  three", 19);
	tbuf[19] = 0;
	p = strtok(tbuf, " ");
	n = 0;
	while (p != 0) {
		printf("tok %d %s\n", n, p);
		n++;
		p = strtok(0, " ");
	}

	printf("strtol %d %d %d\n", strtol("42", &end, 10),
	       strtol("-7", &end, 10), strtol("ff", &end, 16));
	i = strtol("123abc", &end, 10);
	printf("strtol-end %d %s\n", i, end);

	memset(sbuf, 46, 6);
	memcpy(sbuf, "AB", 2);
	printf("memcpy %d %d %d\n", sbuf[0] & 255, sbuf[1] & 255, sbuf[2] & 255);

	fp = fopen("/dd/qftest2.txt", "r");
	if (fp == 0) {
		printf("fopen r2 failed\n");
		return 1;
	}
	n = fread(buf, 1, 63, fp);
	i = n;
	if (i < 0)
		i = 0;
	buf[i] = 0;
	printf("back %d: %s\n", n, buf);
	fclose(fp);

	/* ctype completion, strcpy, putchar/putc. abort() is NOT here: it does not return, so it
	   needs a test of its own. */
	printf("ctype %d %d %d %d %d %d %d %d\n",
	       isdigit('5'), isdigit('a'), isupper('A'), isupper('a'),
	       islower('a'), islower('A'), isxdigit('f'), isxdigit('g'));
	printf("ctype2 %d %d %d %d %d\n",
	       iscntrl(9), iscntrl('a'), isgraph(' '), isgraph('a'),
	       ispunct('.'));
	printf("toupper %c %c %c\n", toupper('a'), toupper('A'), toupper('9'));

	strcpy(sbuf, "copied");
	printf("strcpy %s\n", sbuf);

	/* Flush formatted output before writing directly with putchar. */
	fflush(stdout);
	putchar('X');
	putchar('\n');

	fp = fopen("/dd/qftest3.txt", "w");
	if (fp == 0) {
		printf("fopen w3 failed\n");
		return 1;
	}
	n = putc('Y', fp);
	fclose(fp);
	printf("putc %d\n", n);

	/* ONE end marker, so the emulator scripts know the program has finished. Waiting for the
	   prompt instead does not work: after the login it is still in the buffer, matches at
	   once, and Ctrl-] kills the module before it prints anything (seen once as 0 of 14 lines,
	   green again on the next run -- a flaky test, worse than a failing one). */
	printf("hello done\n");
	return 0;
}
