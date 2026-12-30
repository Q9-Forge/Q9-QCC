/* Line ends on a terminal and in a file. On the terminal every line starts at the left margin.
 * "/dd/lf.txt" and redirected output keep the bytes of the program: 78 0a 79 0d 0a 7a 0d. */
#include <stdio.h>
#include <string.h>
int main(void)
{
    FILE *f;
    int c;
    const char *block = "block one\nblock two\r\nblock three\n\nafter empty line\n";
    printf("line one\nline two %d\n", 2);
    puts("puts line");
    fputs("cr", stdout); fputs("\r", stdout); fputs("\nsplit pair\n", stdout);
    if (fwrite(block, 1, strlen(block), stdout) != strlen(block)) printf("BAD COUNT\n");
    printf("50%%\r100%%\n");
    f = fopen("/dd/lf.txt", "w");
    if (f == NULL) return 1;
    fprintf(f, "x\ny\r\nz\r");
    fclose(f);
    f = fopen("/dd/lf.txt", "r");
    while ((c = fgetc(f)) != EOF) printf("%02x ", c);
    printf("\nfile done\n");
    fclose(f);
    return 0;
}
