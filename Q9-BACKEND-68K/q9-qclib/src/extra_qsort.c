/*-------------------------------------------------------------------------------------------------
 * File:        extra_qsort.c
 *
 * Description: Sort an array using a comparison callback.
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
typedef int (*QSortCmp)(char*, char*);

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_qsort
 * Description: Sort an array using a comparison callback.
 * Parameter:   char *base                            first array element
 *              int count                             number of elements
 *              int size                              bytes per element
 *              QSortCmp cmp                          comparison callback
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
void qf_qsort(char *base, int count, int size, QSortCmp cmp)
{
    int i;
    int j;
    int k;
    char *x;
    char *y;
    char t;
    i = 1;
    while (i < count) {
        j = i;
        while (j > 0) {
            x = base + (j - 1) * size;
            y = base + j * size;
            if (cmp(x, y) <= 0)
                break;
            k = 0;
            while (k < size) {
                t = x[k];
                x[k] = y[k];
                y[k] = t;
                k++;
            }
            j--;
        }
        i++;
    }
}
