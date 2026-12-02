/*-------------------------------------------------------------------------------------------------
 * File:        locale.c
 *
 * Description: Exercise locale selection.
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
#include <locale.h>
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the test cases and print their results.
 * Parameter:   unspecified                            no parameters declared
 * Return:      int                                    process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    char *a; char *b; char *c;
    a=setlocale(0,0); b=setlocale(0,"C"); c=setlocale(0,"de_DE");
    printf("CASE locale %d %d %d %d\n",a!=0,a[0],b!=0,c==0);
    printf("CASE done\n");
    return 0;
}
