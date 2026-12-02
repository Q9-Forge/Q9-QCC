/*-------------------------------------------------------------------------------------------------
 * File:        callext_double_68k.c
 *
 * Description: Targeted regression test (tests/callext_double_68k.sh): CALLEXT/CALLEXTP with
 *              double arguments against the calling convention measured against the reference
 *              compiler (six probes, "byte offset model" with sticky spill). Each mock
 *              in tests/target/callext_double_mocks.a reads d0/d1/stack as raw 32-bit values
 *              and builds a bit mask -- not a single field may fail, otherwise the result is
 *              smaller than the expected full value.
 *                x = 3.5  -> IEEE-754 hi=0x400C0000 lo=0x00000000
 *                y = 1.25 -> IEEE-754 hi=0x3FF40000 lo=0x00000000
 *              Prints "ok <case>" or "WRONG <case> ..." and finally
 *              "callext_dbl_abi done: <n> of 5 wrong".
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
extern int printf(char*, ...);

extern int mock1(double d, int i);        /* double first: all in registers, i all on the stack */
extern int mock2(int i, double d);        /* int first: d0, double all on the stack */
extern int mock3(double d);               /* double alone: d0:d1 */
extern int mock4(double a, double b);     /* two doubles: a in registers, b on the stack */
extern int mock5(int i, double d, int j); /* sticky spill: d spills, j MUST spill too (not d1!) */

/*-------------------------------------------------------------------------------------------------
 * Function:    check
 * Description: Compare a mock result with the full bit mask and print the verdict.
 * Parameter:   name                                  description of the case
 *              actual                                bit mask returned by the mock
 *              expected                              full bit mask
 * Return:      0 if equal, 1 otherwise
 *-------------------------------------------------------------------------------------------------
 */
int check(char* name, int actual, int expected)
{
	if (actual == expected) {
		printf("ok %s\n", name);
		return 0;
	}
	printf("WRONG %s actual=%d expected=%d\n", name, actual, expected);
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Call the five mocks and print the summary line.
 * Parameter:   none
 * Return:      number of failed cases
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
	double x, y;
	int fails;

	x = 3.5;
	y = 1.25;
	fails = 0;

	fails = fails + check("mock1 (double,int)", mock1(x, 7), 7);
	fails = fails + check("mock2 (int,double)", mock2(7, x), 7);
	fails = fails + check("mock3 (double)", mock3(x), 3);
	fails = fails + check("mock4 (double,double)", mock4(x, y), 15);
	fails = fails + check("mock5 (int,double,int) sticky spill", mock5(7, x, 9), 15);

	printf("callext_dbl_abi done: %d of 5 wrong\n", fails);
	return fails;
}
