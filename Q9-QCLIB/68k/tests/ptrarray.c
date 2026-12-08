/*-------------------------------------------------------------------------------------------------
 * File:        ptrarray.c
 * Description: Compare QCC with the host compiler for pointers to arrays ("T (*p)[N]"), local and
 *              global: a growing table of rows (realloc), partial indexing ("p[i]" is the address
 *              of row i), all indexes, row arithmetic ("p[i] + 1"), parameters, and rows of
 *              structures with a member access ("p[i][j].a").
 *              Usage: bash tests/libc68k.sh tests/ptrarray.c (68k)
 *                     python3 ../arm64/tests/run_qemu.py tests/ptrarray.c (ARM64)
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-08| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	int a;
	char b;
} Pair;

static char (*gnames)[8];
static int (*gcube)[3][4];
static Pair (*gpairs)[5];
static int (*gdims)[5];
static int gcap;

/*-------------------------------------------------------------------------------------------------
 * Function:    fill
 * Description: Write a string into row k of a table passed as a parameter.
 * Parameter:   char (*n)[8]                          table of rows
 *              int k                                 row
 * Return:      int                                   length of the string in row k
 *-------------------------------------------------------------------------------------------------*/
static int fill(char (*n)[8], int k)
{
	strcpy(n[k], "abc");
	return (int)strlen(n[k]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sum
 * Description: Sum of a row of ints.
 * Parameter:   const int* row                        first element
 *              int n                                 number of elements
 * Return:      int                                   sum
 *-------------------------------------------------------------------------------------------------*/
static int sum(const int *row, int n)
{
	int i;
	int s;

	s = 0;
	for (i = 0; i < n; i++)
		s += row[i];
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    addName
 * Description: Append a name to the global table, which grows by doubling (the pattern of the
 *              QCC tables).
 * Parameter:   int n                                 number of names so far
 *              const char* s                         name
 * Return:      int                                   new number of names
 *-------------------------------------------------------------------------------------------------*/
static int addName(int n, const char *s)
{
	void *p;

	if (n >= gcap) {
		gcap = gcap ? gcap * 2 : 2;
		p = realloc(gnames, gcap * (int)sizeof(gnames[0]));
		gnames = p;
	}
	strcpy(gnames[n], s);
	return n + 1;
}

int main(void)
{
	char (*names)[8];
	int (*cube)[3][4];
	int (*row)[4];
	void *vp;
	char *s;
	int i;
	int n;

	vp = malloc(10 * 8);
	names = vp;
	names = realloc(names, 20 * 8);
	strcpy(names[15], "hello");
	names[3][0] = 'Z';
	names[3][1] = 0;
	printf("CASE local %s %s %d %d\n", names[15], names[3], (int)sizeof(names[0]), fill(names, 7));
	vp = malloc(2 * 3 * 4 * 4);
	cube = vp;
	for (i = 0; i < 24; i++)
		cube[i / 12][(i / 4) % 3][i % 4] = i;
	printf("CASE cube %d %d %d\n", cube[1][2][3], cube[0][1][2], sum(cube[1][1], 4));
	row = cube[1];
	row = row + 1;
	printf("CASE rowstep %d %d\n", row[0][3], row[1][0]);
	n = 0;
	for (i = 0; i < 9; i++) {
		char t[8];
		sprintf(t, "n%d", i * 7);
		n = addName(n, t);
	}
	s = gnames[8];
	printf("CASE grow %d %s %s %s %c\n", gcap, gnames[0], gnames[5], gnames[8], s[1]);
	gnames[1][0] = 'Q';
	printf("CASE global %s %d\n", gnames[1], fill(gnames, 2));
	vp = calloc(2, 3 * 4 * 4);
	gcube = vp;
	for (i = 0; i < 24; i++)
		gcube[i / 12][(i / 4) % 3][i % 4] = i * 2;
	printf("CASE gcube %d %d %d\n", gcube[1][2][3], gcube[0][1][2], sum(gcube[1][2], 4));
	vp = calloc(7, 5 * 4);
	gdims = vp;
	gdims[6][4] = 99;
	gdims[0][0] = 1;
	gdims[6][0] = 5;
	printf("CASE gdims %d %d %d\n", gdims[6][4], sum(gdims[6], 5), sum(gdims[0], 5));
	vp = calloc(3, sizeof(Pair) * 5);
	gpairs = vp;
	gpairs[2][4].a = 42;
	gpairs[2][4].b = 'q';
	gpairs[1][0].a = 7;
	printf("CASE pairs %d %c %d %d\n", gpairs[2][4].a, gpairs[2][4].b, gpairs[1][0].a, gpairs[0][3].a);
	printf("CASE done\n");
	return 0;
}
