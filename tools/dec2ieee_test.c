/*-------------------------------------------------------------------------------------------------
 * File:        dec2ieee_test.c
 *
 * Description: Test driver for dec2ieee.c: checks the bit patterns of 25 literals against
 *              independently computed IEEE-754 values; compiles with clang/gcc and with QCC.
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
 * 26-11-29| 0.20| File and function headers, comments in English                           | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
/* ---------------------------------------------------------------------
 * Test driver. Compiles with clang/gcc just as with QCC itself and
 * therefore runs in the VM oracle as well as on real 68030 hardware. The
 * expected values are the bit patterns IEEE-754 prescribes -- recomputed,
 * not produced by the converter itself.
 * ------------------------------------------------------------------ */

/* The VM oracle has no printf -- there only the number of failures is
 * reported via putint (qcpp -DD2I_QUIET). On the target machine and on the
 * host, on the other hand, it should be visible WHICH case fails. */
#ifdef D2I_QUIET
extern void putint(int);
#define D2I_SAY1(f,a)           /* nothing */

#else
extern int printf(char*, ...);
#define D2I_SAY1(f,a)           printf(f,a)

#endif

char* d2iCase[] = { "0.0", "1.0", "0.5", "1.5", "3.14", "0.1", "2.5", "100.0", "7.0", "1e10", "1e-10", "1e20", "1e-20", "1e100", "1e-100", "1e308", "1e309", "5e-324", "1e-320", "9007199254740993", "0.49999999999999994", "1.0000000000000002", "3.141592653589793", "123456789012345678901234567890", "2.2250738585072014e-308" };
unsigned long d2iWantHi[] = { 0x00000000UL, 0x3FF00000UL, 0x3FE00000UL, 0x3FF80000UL, 0x40091EB8UL, 0x3FB99999UL, 0x40040000UL, 0x40590000UL, 0x401C0000UL, 0x4202A05FUL, 0x3DDB7CDFUL, 0x4415AF1DUL, 0x3BC79CA1UL, 0x54B249ADUL, 0x2B2BFF2EUL, 0x7FE1CCF3UL, 0x7FF00000UL, 0x00000000UL, 0x00000000UL, 0x43400000UL, 0x3FDFFFFFUL, 0x3FF00000UL, 0x400921FBUL, 0x45F8EE90UL, 0x00100000UL };
unsigned long d2iWantLo[] = { 0x00000000UL, 0x00000000UL, 0x00000000UL, 0x00000000UL, 0x51EB851FUL, 0x9999999AUL, 0x00000000UL, 0x00000000UL, 0x00000000UL, 0x20000000UL, 0xD9D7BDBBUL, 0x78B58C40UL, 0x0C924223UL, 0x2594C37DUL, 0xE48E0530UL, 0x85EBC8A0UL, 0x00000000UL, 0x00000001UL, 0x000007E8UL, 0x00000000UL, 0xFFFFFFFFUL, 0x00000001UL, 0x54442D18UL, 0xFF6C373EUL, 0x00000000UL };

/*-------------------------------------------------------------------------------------------------
 * Function:    d2iLen
 * Description: Return the length of a string.
 * Parameter:   char* s                               string
 * Return:      long                                  length
 *-------------------------------------------------------------------------------------------------*/
static long d2iLen(char* s) {
    long n = 0L;
    while (s[n] != 0) n++;
    return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run all conversion cases and report the failures.
 * Parameter:   none
 * Return:      int                                   0 (the failures are printed)
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    int i, bad;
    unsigned long hi, lo;
    bad = 0;
    i = 0;
    while (i < 25) {
        hi = 0UL; lo = 0UL;
        if (!qccDecToDouble(d2iCase[i], d2iCase[i] + d2iLen(d2iCase[i]), 0, &hi, &lo)) {
            D2I_SAY1("FEHLER unlesbar: %s\n", d2iCase[i]);
            bad = bad + 1;
        } else if (hi != d2iWantHi[i] || lo != d2iWantLo[i]) {
            D2I_SAY1("FALSCH %s\n", d2iCase[i]);
            bad = bad + 1;
        } else {
            D2I_SAY1("ok %s\n", d2iCase[i]);
        }
        i = i + 1;
    }
#ifdef D2I_QUIET
    putint(bad);
#else
    printf("dec2ieee done: %d of %d wrong\n", bad, 25);
#endif
    return 0;
}
