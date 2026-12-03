/*-------------------------------------------------------------------------------------------------
 * File:        stdstream.c
 *
 * Description: Exercise the standard streams of stdio.h: stdin, stdout and stderr are distinct,
 *              non-null handles, and fwrite, fputs, fputc and fprintf on stdout reach standard
 *              output. tests/libc68k.sh compares the "CASE" lines with the host.
 * Owner:       afoe / ada
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>

#define T_FWRITE_LEN 19             /* length of "CASE fwrite stdout\n" */

int main(void)
{
	FILE *in;
	FILE *out;
	FILE *err;

	in = stdin;
	out = stdout;
	err = stderr;
	if (in != 0 && out != 0 && err != 0)
		printf("CASE handles: set\n");
	else
		printf("CASE handles: null\n");
	if (in != out && out != err && in != err)
		printf("CASE handles: distinct\n");
	else
		printf("CASE handles: shared\n");
	fwrite("CASE fwrite stdout\n", 1, T_FWRITE_LEN, stdout);
	fputs("CASE fputs stdout\n", stdout);
	fputc('C', stdout);
	fputc('A', stdout);
	fputc('S', stdout);
	fputc('E', stdout);
	fputs(" fputc stdout\n", stdout);
	fprintf(stdout, "CASE fprintf stdout %d\n", 42);
	if (ferror(stdout) == 0)
		printf("CASE ferror stdout: 0\n");
	else
		printf("CASE ferror stdout: set\n");
	printf("CASE done\n");
	return 0;
}
