/*-------------------------------------------------------------------------------------------------
 * File:        memmove.c
 *
 * Description: Exercise overlapping memory moves.
 * Owner:       Q9-Forge
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document test purpose and entry point                                     | codex
 * 26-11-27| 0.11| Clarify the entry-point parameter declaration                             | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the test cases and print their results.
 * Parameter:   unspecified                            no parameters declared
 * Return:      int                                    process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    char a[32];
    char *r;
    int d; int s; int n; int i;
    d = 0;
    while (d < 8) {
        s = 0;
        while (s < 8) {
            n = 0;
            while (n <= 16) {
                i = 0;
                while (i < 32) { a[i] = i * 17; i++; }
                r = memmove(a+d,a+s,n);
                printf("CASE move %d %d %d return %d:",d,s,n,r==a+d);
                i = 0;
                while (i < 32) { printf(" %d",a[i]&255); i++; }
                printf("\n");
                n++;
            }
            s++;
        }
        d++;
    }
    printf("CASE done\n");
    return 0;
}
