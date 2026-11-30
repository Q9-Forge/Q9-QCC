/*-------------------------------------------------------------------------------------------------
 * File:        memchr.c
 *
 * Description: Exercise byte search in memory.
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
    char a[8]; char *p;
    int i; int c; int n;
    i=0;
    while(i<8) { a[i]=(i%4)*85; i++; }
    c=-256;
    while(c<=511) {
        n=0;
        while(n<=8) {
            p=memchr(a,c,n);
            i=-1;
            if(p!=0) i=p-a;
            printf("CASE chr %d %d %d\n",c,n,i);
            n++;
        }
        c=c+17;
    }
    printf("CASE done\n");
    return 0;
}
