/*-------------------------------------------------------------------------------------------------
 * File:        pathfile.c
 *
 * Description: Exercise the calls that open a path by name: fopen "w", "a" and "r", stat, chmod,
 *              rename and remove. The output lines start with "CASE" so that tests/libc68k.sh
 *              can compare them with the host libc.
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
#ifdef _Q9
#include <UNIX/stat.h>
extern int stat(const char *name, struct stat *buf);   /* not declared in UNIX/stat.h */
#else
#include <sys/stat.h>
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:    put
 * Description: Write a text to a new or existing file.
 * Parameter:   char *name                            file name
 *              char *mode                            fopen mode
 *              char *text                            text to write
 * Return:      int                                   1 on success, 0 on error
 *-------------------------------------------------------------------------------------------------*/
int put(char *name, char *mode, char *text)
{
    FILE *f;

    f = fopen(name, mode);
    if (f == NULL)
        return 0;
    fputs(text, f);
    fclose(f);
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    count
 * Description: Count the bytes of a file by reading it.
 * Parameter:   char *name                            file name
 * Return:      int                                   number of bytes, -1 if it cannot be opened
 *-------------------------------------------------------------------------------------------------*/
int count(char *name)
{
    FILE *f;
    int n;

    f = fopen(name, "r");
    if (f == NULL)
        return -1;
    n = 0;
    while (getc(f) != EOF)
        n++;
    fclose(f);
    return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    size
 * Description: File size according to stat.
 * Parameter:   char *name                            file name
 * Return:      long                                  size, -1 if stat fails
 *-------------------------------------------------------------------------------------------------*/
long size(char *name)
{
    struct stat st;

    if (stat(name, &st) != 0)
        return -1;
    return (long) st.st_size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the path cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    remove("q9pf_a");
    remove("q9pf_b");
    printf("CASE write %d\n", put("q9pf_a", "w", "hello"));
    printf("CASE append %d\n", put("q9pf_a", "a", " world"));
    printf("CASE read %d\n", count("q9pf_a"));
    printf("CASE stat %ld\n", size("q9pf_a"));
    printf("CASE stat-missing %ld\n", size("q9pf_none"));
    printf("CASE rename %d\n", rename("q9pf_a", "q9pf_b") == 0);
    printf("CASE old-gone %d\n", count("q9pf_a"));
    printf("CASE new-size %ld\n", size("q9pf_b"));
    printf("CASE remove %d\n", remove("q9pf_b") == 0);
    printf("CASE removed %d\n", count("q9pf_b"));
    printf("CASE done\n");
    return 0;
}
