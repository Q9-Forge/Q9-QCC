/*-------------------------------------------------------------------------------------------------
 * File:        search.c
 *
 * Description: Exercise qsort (numbers, stability, strings, empty and single arrays) and bsearch
 *              (found and not found). The output lines start with "CASE" so that
 *              tests/libc68k.sh can compare them with the host libc.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct pair {
    int key;
    int order;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    by_int
 * Description: Compare two ints.
 * Parameter:   const void *a, const void *b          elements
 * Return:      int                                   < 0, 0 or > 0
 *-------------------------------------------------------------------------------------------------*/
int by_int(const void *a, const void *b)
{
    int x;
    int y;

    x = *(const int *) a;
    y = *(const int *) b;
    if (x < y)
        return -1;
    if (x > y)
        return 1;
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    by_key
 * Description: Compare two pairs by key only (for the stability case).
 * Parameter:   const void *a, const void *b          elements
 * Return:      int                                   < 0, 0 or > 0
 *-------------------------------------------------------------------------------------------------*/
int by_key(const void *a, const void *b)
{
    const struct pair *x;
    const struct pair *y;

    x = (const struct pair *) a;
    y = (const struct pair *) b;
    return x->key - y->key;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    by_text
 * Description: Compare two string pointers (without strcmp, see below).
 * Parameter:   const void *a, const void *b          elements (char *)
 * Return:      int                                   < 0, 0 or > 0
 *-------------------------------------------------------------------------------------------------*/
int by_text(const void *a, const void *b)
{
    const char *x;
    const char *y;

    /* compared by hand: tests/libc68k.sh builds with -largedata, and there a library call
       inside the callback ends the program (docs/KNOWN_BUGS.md, entry 14) */
    x = *(char * const *) a;
    y = *(char * const *) b;
    while (*x != 0 && *x == *y) {
        x++;
        y++;
    }
    return (*x & 255) - (*y & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the qsort and bsearch cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    int v[9];
    struct pair p[6];
    char *t[5];
    int key;
    int *hit;
    int i;

    v[0] = 42; v[1] = -7; v[2] = 0; v[3] = 1000; v[4] = 3;
    v[5] = 3; v[6] = -100; v[7] = 99; v[8] = 1;
    qsort(v, 9, sizeof(int), by_int);
    printf("CASE ints");
    for (i = 0; i < 9; i++)
        printf(" %d", v[i]);
    printf("\n");

    p[0].key = 2; p[0].order = 0;
    p[1].key = 1; p[1].order = 1;
    p[2].key = 2; p[2].order = 2;
    p[3].key = 1; p[3].order = 3;
    p[4].key = 0; p[4].order = 4;
    p[5].key = 2; p[5].order = 5;
    qsort(p, 6, sizeof(struct pair), by_key);
    printf("CASE stable");
    for (i = 0; i < 6; i++)
        printf(" %d/%d", p[i].key, p[i].order);
    printf("\n");

    t[0] = "pear"; t[1] = "apple"; t[2] = "fig"; t[3] = "banana"; t[4] = "cherry";
    qsort(t, 5, sizeof(char *), by_text);
    printf("CASE texts %s %s %s %s %s\n", t[0], t[1], t[2], t[3], t[4]);

    qsort(v, 0, sizeof(int), by_int);
    qsort(v, 1, sizeof(int), by_int);
    printf("CASE small %d\n", v[0]);

    key = 99;
    hit = (int *) bsearch(&key, v, 9, sizeof(int), by_int);
    printf("CASE found %d\n", hit == NULL ? -1 : (int) (hit - v));
    key = 5;
    hit = (int *) bsearch(&key, v, 9, sizeof(int), by_int);
    printf("CASE missing %d\n", hit == NULL ? 1 : 0);
    key = -100;
    hit = (int *) bsearch(&key, v, 9, sizeof(int), by_int);
    printf("CASE first %d\n", hit == NULL ? -1 : (int) (hit - v));
    printf("CASE done\n");
    return 0;
}
