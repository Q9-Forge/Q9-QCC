/*-------------------------------------------------------------------------------------------------
 * File:        strxfrm.c
 *
 * Description: Exercise string transformation.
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
    char d[16];
    int n; int i; int r;
    n=0;
    while(n<=12) {
        i=0; while(i<16) { d[i]=42; i++; }
        r=strxfrm(d,"alpha",n);
        printf("CASE xfrm %d %d:",n,r);
        i=0; while(i<8) { printf(" %d",d[i]&255); i++; }
        printf("\n");
        n++;
    }
    printf("CASE done\n");
    return 0;
}
