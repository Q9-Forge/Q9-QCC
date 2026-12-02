/*-------------------------------------------------------------------------------------------------
 * File:        string.c
 *
 * Description: Exercise strlen, strchr, strrchr, strcmp, strncmp, strcpy, strncpy, strcat,
 *              strstr, strtok, memset, memcpy and strcoll, including bytes above 127 and the
 *              terminating NUL. The output lines start with "CASE" so that tests/libc68k.sh can
 *              compare them with the host libc.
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
#include <string.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    sign
 * Description: Sign of a comparison result.
 * Parameter:   int n                                 result
 * Return:      int                                   -1, 0 or 1
 *-------------------------------------------------------------------------------------------------*/
int sign(int n)
{
    if (n < 0)
        return -1;
    if (n > 0)
        return 1;
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    pos
 * Description: Offset of a found position, -1 for none.
 * Parameter:   char *base                            string
 *              char *p                               position or 0
 * Return:      int                                   offset or -1
 *-------------------------------------------------------------------------------------------------*/
int pos(char *base, char *p)
{
    if (p == 0)
        return -1;
    return (int) (p - base);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the string cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    char buf[40];
    char hi[4];
    char *t;
    char *b;
    char *h;
    char *a;
    int i;
    int sum;
    long words[4];
    long copy[4];

    printf("CASE strlen %d %d\n", (int) strlen(""), (int) strlen("hello world"));
    b = "banana";               /* one literal: QCC does not merge equal literals */
    h = "hello world";
    a = "aab";
    printf("CASE strchr %d %d %d\n", pos(b, strchr(b, 'n')), pos(b, strchr(b, 'x')),
           pos(b, strchr(b, 0)));
    printf("CASE strrchr %d %d\n", pos(b, strrchr(b, 'a')), pos(b, strrchr(b, 'q')));
    hi[0] = 'a'; hi[1] = (char) 200; hi[2] = 0;
    printf("CASE strcmp %d %d %d %d %d\n", sign(strcmp("abc", "abc")), sign(strcmp("abc", "abd")),
           sign(strcmp("abd", "abc")), sign(strcmp("ab", "abc")), sign(strcmp(hi, "ab")));
    printf("CASE strncmp %d %d %d\n", sign(strncmp("abcX", "abcY", 3)),
           sign(strncmp("abcX", "abcY", 4)), sign(strncmp("a", "b", 0)));
    printf("CASE strcoll %d %d\n", sign(strcoll("pear", "apple")), sign(strcoll("x", "x")));
    strcpy(buf, "start");
    strcat(buf, "+more");
    printf("CASE strcpy/strcat [%s] %d\n", buf, (int) strlen(buf));
    memset(buf, 'z', 10);
    strncpy(buf, "ab", 6);
    sum = 0;
    for (i = 0; i < 10; i++)
        sum = sum * 3 + (buf[i] & 255);
    printf("CASE strncpy %d\n", sum);
    strncpy(buf, "abcdefgh", 4);
    buf[4] = 0;
    printf("CASE strncpy-cut [%s]\n", buf);
    printf("CASE strstr %d %d %d %d\n", pos(h, strstr(h, "o w")), pos(h, strstr(h, "")),
           pos(h, strstr(h, "xyz")), pos(a, strstr(a, "ab")));
    strcpy(buf, ",,alpha,,beta;gamma,");
    printf("CASE strtok");
    t = strtok(buf, ",;");
    while (t != 0) {
        printf(" [%s]", t);
        t = strtok(0, ",;");
    }
    printf("\n");
    memset(buf, 0, sizeof(buf));
    memset(buf + 3, 65, 4);
    printf("CASE memset %d %d %d %d\n", buf[2], buf[3], buf[6], buf[7]);
    words[0] = 11; words[1] = 22; words[2] = 33; words[3] = 44;
    memcpy(copy, words, sizeof(words));
    printf("CASE memcpy-aligned %ld %ld %ld %ld\n", copy[0], copy[1], copy[2], copy[3]);
    strcpy(buf, "0123456789");
    memcpy(buf + 1, "ABCDE", 5);
    printf("CASE memcpy-bytes [%s]\n", buf);
    printf("CASE done\n");
    return 0;
}
