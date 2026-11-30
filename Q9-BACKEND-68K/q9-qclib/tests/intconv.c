/*-------------------------------------------------------------------------------------------------
 * File:        intconv.c
 *
 * Description: Exercise integer conversions and string comparisons.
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
#include <string.h>
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the test cases and print their results.
 * Parameter:   unspecified                            no parameters declared
 * Return:      int                                    process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    printf("CASE conv %ld %ld %ld %d %d %d\n", atol(" -2147483647x"), labs(-2147483647), labs(2147483647), strcoll("a","b"), strcoll("b","a"), strcoll("a","a"));
    printf("CASE done\n");
    return 0;
}
