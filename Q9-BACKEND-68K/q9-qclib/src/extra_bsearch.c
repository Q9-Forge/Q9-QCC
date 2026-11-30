/*-------------------------------------------------------------------------------------------------
 * File:        extra_bsearch.c
 *
 * Description: Search a sorted array using a comparison callback.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-28| 0.10| Document file and function                                               | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
typedef int (*QSearchCmp)(char*, char*);

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_bsearch
 * Description: Search a sorted array using a comparison callback.
 * Parameter:   char *key                             search key
 *              char *base                            first array element
 *              int count                             number of elements
 *              int size                              bytes per element
 *              QSearchCmp cmp                        comparison callback
 * Return:      char *                                matching element, or zero
 *-------------------------------------------------------------------------------------------------*/
char *qf_bsearch(char *key, char *base, int count, int size, QSearchCmp cmp)
{
    int lo;
    int hi;
    int mid;
    int c;
    char *p;

    lo = 0;
    hi = count;
    while (lo < hi) {
        mid = lo + (hi - lo) / 2;
        p = base + mid * size;
        c = cmp(key, p);
        if (c == 0)
            return p;
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return 0;
}
