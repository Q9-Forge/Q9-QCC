/*-------------------------------------------------------------------------------------------------
 * File:        search.c
 *
 * Description: qsort and bsearch, shared by all CPUs. qsort is a stable insertion sort that swaps
 *              bytewise; bsearch is a binary search in a sorted array.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version, from the x86 search.c and the 68k extra_qsort.c and     | cla
 *         |     | extra_bsearch.c (same algorithms; the swap byte is kept in an int)       |
 *---------+-----+--------------------------------------------------------------------------+------
 */
typedef int (*q9_compare_fn)(char *, char *);

/*-------------------------------------------------------------------------------------------------
 * Function:    qsort
 * Description: Sort an array in place (stable insertion sort, swaps bytewise). The swap byte is
 *              kept in an int: a char local was swapped wrongly by QCC on 68k.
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
	int t;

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
				t = x[k] & 255;
				x[k] = y[k];
				y[k] = (char) t;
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
