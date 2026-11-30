/*-------------------------------------------------------------------------------------------------
 * File:        memcmp.c
 *
 * Description: Exercise memory comparisons over several lengths and byte values.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-28| 0.10| Document test purpose and functions                                      | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    sign
 * Description: Normalize an integer to its sign.
 * Parameter:   int n: comparison result
 * Return:      int: -1, 0, or 1
 *-------------------------------------------------------------------------------------------------*/
int sign(int n) { if (n < 0) return -1; if (n > 0) return 1; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the memory-comparison cases.
 * Parameter:   unspecified: no parameters declared
 * Return:      int: process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    char a[5];
    char b[5];
    int i;
    int j;
    i = 0;
    while (i < 5) { a[i] = i * 63; b[i] = a[i]; i++; }
    printf("CASE empty %d equal %d\n", memcmp(a,b,0), memcmp(a,b,5));
    i = 0;
    while (i < 5) {
        b[i] = (a[i] + 128) & 255;
        j = 0;
        while (j <= 5) {
            printf("CASE cmp %d %d %d %d\n", i, j, sign(memcmp(a,b,j)), sign(memcmp(b,a,j)));
            j++;
        }
        b[i] = a[i];
        i++;
    }
    printf("CASE done\n");
    return 0;
}
