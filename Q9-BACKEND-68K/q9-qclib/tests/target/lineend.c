/*-------------------------------------------------------------------------------------------------
 * File:        lineend.c
 *
 * Description: Measurement, no pass/fail comparison: how does the reference C library split
 *              lines? Run by tests/lineend68k.sh, linked against the reference C library.
 *              The target system traditionally ends lines with CR ($0d), while C writes LF
 *              ($0a), and the IR files of this chain are written with $0a (measured with the
 *              printf of qclib and of the reference library). Which byte the reference fgets
 *              takes as the end of a line cannot be inferred, so it is measured here: a file
 *              with ALL THREE cases in a row is written,
 *                A $0d B $0a C $0d $0a D
 *              read back with fgets, and every line is printed as a byte sequence. The split
 *              gives the answer (it became the specification for the fgets of qclib).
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
	char sample[9];
	char buf[64];
	int i;
	int n;
	int k;
	char *r;

	sample[0] = 65;         /* A  */
	sample[1] = 13;         /* CR */
	sample[2] = 66;         /* B  */
	sample[3] = 10;         /* LF */
	sample[4] = 67;         /* C  */
	sample[5] = 13;         /* CR */
	sample[6] = 10;         /* LF */
	sample[7] = 68;         /* D  */
	sample[8] = 0;

	fp = fopen("/dd/lineend.bin", "w");
	if (fp == 0) {
		printf("fopen w failed\n");
		return 1;
	}
	n = fwrite(sample, 1, 8, fp);
	printf("written %d\n", n);
	fclose(fp);

	fp = fopen("/dd/lineend.bin", "r");
	if (fp == 0) {
		printf("fopen r failed\n");
		return 1;
	}
	i = 1;
	r = fgets(buf, 60, fp);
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
		r = fgets(buf, 60, fp);
	}
	printf("lines total %d\n", i - 1);
	fclose(fp);
	return 0;
}
