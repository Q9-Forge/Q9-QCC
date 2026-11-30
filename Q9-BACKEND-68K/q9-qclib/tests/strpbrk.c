/*-------------------------------------------------------------------------------------------------
 * File:        strpbrk.c
 *
 * Description: Exercise character-set search in strings.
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
    char s[9]; char set[6]; char values[5];
    char *p;
    int mask; int len; int i; int k; int bit; int r;
    values[0]=1; values[1]=65; values[2]=128; values[3]=255; values[4]=42;
    mask=0;
    while(mask<32) {
        i=0; k=0; bit=1;
        while(i<5) {
            if((mask & bit)!=0) { set[k]=values[i]; k++; }
            bit=bit*2; i++;
        }
        set[k]=0;
        len=0;
        while(len<=8) {
            i=0;
            while(i<len) { s[i]=values[i%4]; i++; }
            s[len]=0;
            p=strpbrk(s,set);
            r=-1;
            if(p!=0) r=p-s;
            printf("CASE span %d %d %d\n",mask,len,r);
            len++;
        }
        mask++;
    }
    printf("CASE done\n");
    return 0;
}
