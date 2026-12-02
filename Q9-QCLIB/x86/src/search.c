/*-------------------------------------------------------------------------------------------------
 * File:        search.c
 *
 * Description: Sorting and binary search for the x86 C library (qsort, bsearch), same logic as
 *              the 68k qclib, callbacks with the normal C calling convention.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
typedef int (*q9_compare_fn)(char *, char *);

/*-------------------------------------------------------------------------------------------------
 * Function:    qsort
 * Description: Sort an array in place (stable insertion sort, swaps bytewise).
 * Parameter:   char *base                            first element
 *              int count                             number of elements
 *              int size                              size of one element
 *              q9_compare_fn cmp                     comparison, result < 0, 0 or > 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void qsort(char *base, int count, int size, q9_compare_fn cmp)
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

/*-------------------------------------------------------------------------------------------------
 * Function:    bsearch
 * Description: Binary search in a sorted array.
 * Parameter:   char *key                             element to find
 *              char *base                            first element
 *              int count                             number of elements
 *              int size                              size of one element
 *              q9_compare_fn cmp                     comparison of key and element
 * Return:      char *                                matching element, or 0
 *-------------------------------------------------------------------------------------------------*/
char *bsearch(char *key, char *base, int count, int size, q9_compare_fn cmp)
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
