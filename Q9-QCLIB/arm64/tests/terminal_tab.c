/* Tabs on a terminal and in a file. On the terminal the columns line up at 8 and 16.
 * "/dd/tab.txt" and redirected output keep the bytes of the program: 61 09 62 0a. */
#include <stdio.h>
int main(void)
{
    FILE *f;
    int c;
    printf("a\tb\tc\n12345\t6\t7\n");
    printf("1234567\tb\tc\n12345678\tc\n");
    printf("\303\244\303\266\tb\tc\n");
    printf("ab"); printf("\tb"); putchar('\t'); puts("c");
    printf("lost\rx\tb\tc\n\t\tc\n");
    f = fopen("/dd/tab.txt", "w");
    if (f == NULL) return 1;
    fprintf(f, "a\tb\n");
    fclose(f);
    f = fopen("/dd/tab.txt", "r");
    while ((c = fgetc(f)) != EOF) printf("%02x ", c);
    printf("\n");
    fclose(f);
    return 0;
}
