/*-------------------------------------------------------------------------------------------------
 * File:        fprun.c
 *
 * Description: Cross-check of the FPU instruction test: does the FPU really compute on the
 *              target? The calculations are in tests/target/fprun.a; this file only checks the
 *              results (run by tests/fprun68k.sh). Every expected value is chosen so that a
 *              wrong calculation does NOT produce it -- 3 instead of 4 for 7.0/2.0, for
 *              example, shows that fintrz truncates and does not round.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-16| 0.10| Initial version                                                          | afoe
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int printf(char*, ...);
extern int fpcalc();
extern int fpdiv();
extern int fpconv();
extern int fpless();
extern int fpfrac();
extern int fpsave();

/*-------------------------------------------------------------------------------------------------
 * Function:    check
 * Description: Compare one result with its expected value and print "ok" or "WRONG".
 * Parameter:   name                                  name of the case
 *              actual                                computed value
 *              expected                              expected value
 * Return:      0 if equal, 1 otherwise
 *-------------------------------------------------------------------------------------------------
 */
int check(char* name, int actual, int expected)
{
	if (actual == expected) {
		printf("ok %s\n", name);
		return 0;
	}
	printf("WRONG %s\n", name);
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the six floating point cases and print the number of wrong results.
 * Parameter:   none
 * Return:      0
 *-------------------------------------------------------------------------------------------------
 */
int main()
{
	int bad;

	bad = 0;
	bad = bad + check("fpcalc 1.5*2.0+1.0=4", fpcalc(), 4);
	bad = bad + check("fpdiv 7.0/2.0=3.5 -> 3", fpdiv(), 3);
	bad = bad + check("fpconv 123*2.0=246", fpconv(), 246);
	bad = bad + check("fpless 1.5<2.0", fpless(), 1);
	bad = bad + check("fpfrac (0.1+0.2)*10 -> 3", fpfrac(), 3);
	bad = bad + check("fpsave registers preserved", fpsave(), 4);
	printf("fprun done: %d of 6 wrong\n", bad);
	return 0;
}
