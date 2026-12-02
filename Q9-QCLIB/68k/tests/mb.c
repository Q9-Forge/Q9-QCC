/*-------------------------------------------------------------------------------------------------
 * File:        mb.c
 *
 * Description: Exercise single-character multibyte conversion.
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
    char s[4]; int w; char out[4]; int a; int b; int c;
    s[0]='A'; s[1]=0; w=0; out[0]=0;
    a=mblen(s,1); b=mbtowc(&w,s,1); c=wctomb(out,'Z');
    printf("CASE mb %d %d %d %d %d %d\n",a,b,c,w,out[0]&255,mblen(s,0));
    printf("CASE done\n");
    return 0;
}
