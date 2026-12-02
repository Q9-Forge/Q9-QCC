/*-------------------------------------------------------------------------------------------------
 * File:        printf_float_68k.c
 *
 * Description: printf("%f") on a real 68030 (tests/printf_float_68k.sh) -- hardware test of the
 *              IEEE-754-to-decimal conversion (qp_double) AND of the argument assignment in the
 *              CALLEXT byte offset model (first variadic argument as double vs. as non-double;
 *              placement measured against the reference compiler). Prints the lines "A ..." to
 *              "K ..."; the expected values were cross-checked with Python's %.6f.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-17| 0.10| Initial version                                                          | afoe
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int printf(char *, ...);

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Print double values with %f in the argument positions that matter.
 * Parameter:   none
 * Return:      0
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
	double x, y, z;

	x = 3.5;
	y = -3.5;
	z = 0.0;

	printf("A %f\n", x);            /* double FIRST -- the critical case */
	printf("B %f\n", y);            /* negative */
	printf("C %f\n", z);            /* zero */
	printf("D %d %f\n", 7, x);      /* int first, double second */
	printf("E %f %d\n", x, 7);      /* double first, then int -- sticky spill */
	printf("F %f %f\n", x, y);      /* two doubles */
	z = 1.0 / 3.0;
	printf("G %f\n", z);            /* needs real rounding */
	z = 100.0;
	printf("H %f\n", z);
	z = 0.001;
	printf("I %f\n", z);
	z = 123456.789;
	printf("J %f\n", z);
	printf("K %f %f %f\n", 2.0, 7.0, x); /* three doubles in a row */
	return 0;
}
