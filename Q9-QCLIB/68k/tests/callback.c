/*-------------------------------------------------------------------------------------------------
 * File:        callback.c
 *
 * Description: Library functions that call back into the program (qsort, bsearch) with callbacks
 *              that call the library themselves, also nested three levels deep: main -> qsort ->
 *              by_sorted -> qsort -> by_char -> strncmp. Built with -largedata (tests/libc68k.sh),
 *              every library call goes through the extern wrapper, whose return address must
 *              survive the nested calls (docs/KNOWN_BUGS.md, entry 14). All orders are total, so
 *              the result does not depend on the order in which qsort compares. The output lines
 *              start with "CASE" so that tests/libc68k.sh can compare them with the host libc.
 * Owner:       afoe / ada
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WORDS 5         /* number of test words */
#define WORD_MAX 16     /* buffer for one word and its end */

/*-------------------------------------------------------------------------------------------------
 * Function:    by_text
 * Description: Compare two words alphabetically with strcmp (library call in the callback).
 * Parameter:   const void *a                          pointer to the first word pointer
 *              const void *b                          pointer to the second word pointer
 * Return:      int                                    <0, 0 or >0
 *-------------------------------------------------------------------------------------------------*/
int by_text(const void *a, const void *b)
{
    return strcmp(*(char * const *) a, *(char * const *) b);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    by_len
 * Description: Compare two words by length with strlen, called twice in a row in the callback.
 * Parameter:   const void *a                          pointer to the first word pointer
 *              const void *b                          pointer to the second word pointer
 * Return:      int                                    <0, 0 or >0
 *-------------------------------------------------------------------------------------------------*/
int by_len(const void *a, const void *b)
{
    return (int) strlen(*(char * const *) a) - (int) strlen(*(char * const *) b);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    by_char
 * Description: Compare two characters with strncmp: the third nesting level.
 * Parameter:   const void *a                          first character
 *              const void *b                          second character
 * Return:      int                                    <0, 0 or >0
 *-------------------------------------------------------------------------------------------------*/
int by_char(const void *a, const void *b)
{
    return strncmp((const char *) a, (const char *) b, 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    by_sorted
 * Description: Compare two words by their letters in sorted order. Sorts copies of both words with
 *              qsort inside the callback, so the library is entered again while qsort runs.
 * Parameter:   const void *a                          pointer to the first word pointer
 *              const void *b                          pointer to the second word pointer
 * Return:      int                                    <0, 0 or >0
 *-------------------------------------------------------------------------------------------------*/
int by_sorted(const void *a, const void *b)
{
    char x[WORD_MAX];
    char y[WORD_MAX];

    strcpy(x, *(char * const *) a);
    strcpy(y, *(char * const *) b);
    qsort(x, strlen(x), 1, by_char);
    qsort(y, strlen(y), 1, by_char);
    return strcmp(x, y);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fill
 * Description: Put the test words into the array in a fixed, unsorted order.
 * Parameter:   char **t                               array of WORDS word pointers
 * Return:      void                                   no return
 *-------------------------------------------------------------------------------------------------*/
void fill(char **t)
{
    t[0] = "pear";
    t[1] = "cherries";
    t[2] = "fig";
    t[3] = "banana";
    t[4] = "apple";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    show
 * Description: Print one result line: "CASE <name>" and the words in their current order.
 * Parameter:   char *name                             name of the case
 *              char **t                               array of WORDS word pointers
 * Return:      void                                   no return
 *-------------------------------------------------------------------------------------------------*/
void show(char *name, char **t)
{
    int i;

    printf("CASE %s", name);
    for (i = 0; i < WORDS; i++) {
        printf(" %s", t[i]);
    }
    printf("\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Sort and search with callbacks that call the library, then call the library again
 *              from main to see that every return address came back.
 * Parameter:   void                                   no parameter
 * Return:      int                                    0
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    char *t[WORDS];
    char *key;
    char **hit;

    fill(t);
    qsort(t, WORDS, sizeof(char *), by_text);
    show("text", t);

    key = "fig";
    hit = (char **) bsearch(&key, t, WORDS, sizeof(char *), by_text);
    if (hit != 0) {
        printf("CASE bsearch %s\n", *hit);
    } else {
        printf("CASE bsearch not found\n");
    }

    fill(t);
    qsort(t, WORDS, sizeof(char *), by_len);
    show("len", t);

    fill(t);
    qsort(t, WORDS, sizeof(char *), by_sorted);
    show("sorted", t);

    printf("CASE after %d\n", (int) strlen("callbacks"));
    printf("CASE done\n");
    return 0;
}
