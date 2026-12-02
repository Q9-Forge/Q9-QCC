/* qsort (insertion sort, stable). 2026-11-18 cla: the adapter in
 * extra_qsort.a passes a pointer to the argument frame (base, count, size,
 * cmp), as for all qclib functions; this function took four separate
 * parameters and so got the frame pointer as cmp -- qsort never worked
 * (found when Q9-Tools qsort hung). */
typedef int (*QSortCmp)(char*, char*);

void qf_qsort(int *a)
{
    char *base;
    int count;
    int size;
    QSortCmp cmp;
    int i;
    int j;
    int k;
    char *x;
    char *y;
    int t;                 /* int: a char local swapped wrongly (QCC) */
    base = (char *) a[0];
    count = a[1];
    size = a[2];
    cmp = (QSortCmp) a[3];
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
