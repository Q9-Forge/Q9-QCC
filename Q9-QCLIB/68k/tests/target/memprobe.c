/*-------------------------------------------------------------------------------------------------
 * File:        memprobe.c
 *
 * Description: Memory probe for the target system, run by tests/mem68k.sh (a measurement, no
 *              pass/fail comparison).
 *              WRITTEN AFTER A FAILURE: running QCC against qclib on the target failed with
 *              "no memory for the action log" because realloc returned 0.
 *              One emulator run makes four measurements:
 *                1. The largest free block. The memory request call with -1 as size returns
 *                   exactly that ("the largest block of free memory of the specified type is
 *                   allocated").
 *                2. The parser's REAL ladder: first the 524288-byte input buffer, then the action
 *                   log from 1024 entries up to 262144 (the final size measured on the host;
 *                   one entry takes 12 bytes on the 68k). The whole sequence must fit.
 *                3. The largest free block AFTERWARDS. It shrinks by the arena qclib takes on
 *                   the first realloc (largest block minus reserve), not by the sum of the
 *                   ladder steps. This measurement ruled out a leak in the first failure and
 *                   showed the peak requirement.
 *                4. How far the ladder goes beyond the required size.
 *              The error code is printed as well: _os_srqmem returns it, and without it the
 *              output would only say "failed".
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
#include <stdlib.h>
extern int _os_srqmem(int want, int *granted, char **addr);
extern int _os_srtmem(int size, char *addr);

/*-------------------------------------------------------------------------------------------------
 * Function:    largest
 * Description: Determine the largest free memory block without keeping it.
 * Parameter:   none
 * Return:      size of the block, or the negated error code
 *-------------------------------------------------------------------------------------------------
 */
int largest(void)
{
	char *p;
	int gr;
	int rc;

	gr = 0;
	p = 0;
	rc = _os_srqmem(-1, &gr, &p);
	if (rc != 0)
		return -rc;
	_os_srtmem(gr, p);
	return gr;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the four memory measurements and print their results.
 * Parameter:   none
 * Return:      0 when the ladder fits, 1 otherwise
 *-------------------------------------------------------------------------------------------------
 */
int main()
{
	char *input;
	char *log;
	char *q;
	int before;
	int after;
	int n;
	int sum;

	before = largest();
	printf("largest block before: %d\n", before);

	input = realloc(0, 524288);
	if (input == 0) {
		printf("input buffer: FAIL\n");
		return 1;
	}
	printf("input buffer 524288: ok\n");

	/* The ladder of the action log, 12 bytes per entry. */
	sum = 0;
	log = 0;
	n = 12288;
	while (n <= 3145728) {
		q = realloc(log, n);
		if (q == 0) {
			printf("log %d: FAIL\n", n);
			printf("largest block at that point: %d\n", largest());
			return 1;
		}
		q[0] = 1;
		q[n - 1] = 2;
		log = q;
		sum = sum + n;
		n = n * 2;
	}
	printf("log up to 3145728: ok, sum of all steps %d\n", sum);

	after = largest();
	printf("largest block after: %d\n", after);
	printf("used: %d\n", before - after);

	/* How far does it go beyond the required size? */
	while (n <= 50331648) {
		q = realloc(log, n);
		if (q == 0) {
			printf("beyond %d: FAIL (this is fine)\n", n);
			break;
		}
		log = q;
		printf("beyond %d: ok\n", n);
		n = n * 2;
	}

	/* Nothing is released here: qclib keeps one arena and has no free (see src/mem.c); the
	   target system takes it back when the process exits. The largest free block is therefore
	   smaller by the arena size after the first realloc; that is the expected measurement, not
	   a leak. */
	printf("probe finished\n");
	return 0;
}
