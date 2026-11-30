/*-------------------------------------------------------------------------------------------------
 * File:        abs.c
 *
 * Description: Exercise integer absolute value.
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
#include <stdlib.h>
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the test cases and print their results.
 * Parameter:   unspecified                            no parameters declared
 * Return:      int                                    process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    int n;
    n=-1000;
    while(n<=1000) { printf("CASE abs %d %d\n",n,abs(n)); n=n+17; }
    printf("CASE zero %d\n",abs(0));
    printf("CASE limits %d %d\n",abs(-2147483647),abs(2147483647));
    printf("CASE done\n");
    return 0;
}
