/* UTF-8 text in string literals and local arrays without a size. Umlauts in a comment: äöü ß.
 * Expected: the lines below, "sizes 13 6 3 2" and "sum 6 last 4". */
#include <stdio.h>
#include <string.h>
#define GREETING "Grüße"
const char global_text[] = "ÄÖÜ äöü ß €";
int main(void)
{
    const char text[] = "Tür\tÖl €";
    char word[] = "k" "ö" "nn";
    int number[] = {1, 2, 3};
    int sparse[] = {[1] = 4};
    static const char fixed[] = "statisch: ä";
    printf("%s\n%s\n%s\n%s\n", global_text, text, GREETING, fixed);
    word[0] = 'g';
    printf("%s %d\n", word, (int)strlen(word));
    printf("sizes %d %d %d %d\n", (int)sizeof text, (int)sizeof word,
           (int)(sizeof number / sizeof number[0]), (int)(sizeof sparse / sizeof sparse[0]));
    printf("sum %d last %d\n", number[0] + number[1] + number[2], sparse[1]);
    return 0;
}
