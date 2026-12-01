/*-------------------------------------------------------------------------------------------------
 * File:        fgtest.c
 *
 * Description: Test program for fgets and ferror, run by tests/fgets68k.sh once natively on the
 *              host (clang, host libc) and once against qclib on the 68030 of the emulator; both
 *              outputs must be identical character by character.
 *              Why not hello.c with the reference C library as oracle: the reference library is
 *              no valid fgets oracle. Measured with tests/lineend68k.sh, its fgets splits lines
 *              at $0d because its C maps '\n' to CR; QCC maps it to $0a, and all files of this
 *              chain use that convention. The host libc reads '\n' as $0a as well, so the host
 *              is the oracle. For the same reason the file name is relative: both sides must be
 *              able to use it.
 *              The cases where fgets implementations differ are covered:
 *                - an ordinary line
 *                - an EMPTY line (only the line ending)
 *                - a line LONGER than the buffer (cut at n-1, continued by the next call)
 *                - the last line WITHOUT a line ending
 *                - a call after end of file (must return 0)
 *                - ferror must stay clear afterwards.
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
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Write the sample file, read it back with fgets and print every line as bytes.
 * Parameter:   none
 * Return:      0 on success, 1 if the file cannot be opened
 *-------------------------------------------------------------------------------------------------
 */
int main()
{
	FILE *fp;
	char sample[24];
	char buf[8];
	char *r;
	int i;
	int n;
	int k;

	/* "a" LF LF "bbbbbbbbbb" LF "cc"  -- no line ending at the end */
	sample[0] = 97;
	sample[1] = 10;
	sample[2] = 10;
	i = 3;
	while (i < 13) {
		sample[i] = 98;
		i++;
	}
	sample[13] = 10;
	sample[14] = 99;
	sample[15] = 99;

	fp = fopen("fgtest.bin", "w");
	if (fp == 0) {
		printf("fopen w failed\n");
		return 1;
	}
	n = fwrite(sample, 1, 16, fp);
	printf("written %d ferror %d\n", n, ferror(fp));
	fclose(fp);

	fp = fopen("fgtest.bin", "r");
	if (fp == 0) {
		printf("fopen r failed\n");
		return 1;
	}
	i = 1;
	r = fgets(buf, 6, fp);
	while (r != 0) {
		n = 0;
		while (buf[n] != 0)
			n++;
		printf("line %d length %d:", i, n);
		k = 0;
		while (k < n) {
			printf(" %d", buf[k] & 255);
			k++;
		}
		printf("\n");
		i++;
		r = fgets(buf, 6, fp);
	}
	printf("lines %d ferror %d\n", i - 1, ferror(fp));
	fclose(fp);
	return 0;
}
