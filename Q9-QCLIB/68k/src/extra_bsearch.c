/* bsearch. 2026-11-18 cla: takes the argument frame of extra_bsearch.a
 * (key, base, count, size, cmp) like all qclib functions; the former
 * separate parameters did not match the adapter (as in qsort). */
typedef int (*QSearchCmp)(char*, char*);

char *qf_bsearch(int *a)
{
    char *key;
    char *base;
    int count;
    int size;
    QSearchCmp cmp;
    int lo;
    int hi;
    int mid;
    int c;
    char *p;

    key = (char *) a[0];
    base = (char *) a[1];
    count = a[2];
    size = a[3];
    cmp = (QSearchCmp) a[4];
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
