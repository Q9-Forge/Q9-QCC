/*-------------------------------------------------------------------------------------------------
 * File:        c99init.c
 *
 * Description: Compare the C99 initializer and enum work of QCC (package 3) with the host
 *              compiler: enumerations with a trailing comma, without a tag and with constant
 *              expressions, constant expressions as initializers, address constants (pointer,
 *              pointer array, element address, function pointer), arrays of structures with
 *              nested lists, designators and a flat list, string and address fields in
 *              structure initializers, and the implicit "return 0" at the end of a function.
 *              Usage: bash tests/libc68k.sh tests/c99init.c (68k)
 *                     python3 ../arm64/tests/run_qemu.py tests/c99init.c (ARM64)
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-08| 0.10| Initial version                                                          | ada
 * 26-12-08| 0.11| Address constants in local and compound literal initializers, the last   | ada
 *         |     | designator of a struct array element wins, double/float/long long from   |
 *         |     | integer expressions, &a[i] of a struct with pointers                     |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>

enum Color { RED = 1 << 3, GREEN, BLUE = RED + 0x10, LETTER = 'x', };
enum { ALPHA, BETA, GAMMA, };

int shifted = 1 << 4;
int product = -3 * 2;
unsigned int masked = 0xFFu & 0x0F;
char letter = 'A' + 1;
int sized = sizeof(int) * 2;
int table[5] = { 0, 1 | 2, 3 * 4, BLUE, GAMMA };
char text[4] = { 'a', '\n', 0x41, 0 };

int v1;
int v2;
int arr[4];
int *ptab[3] = { &v1, &v2, arr };
int *pelem = &arr[2];

/*-------------------------------------------------------------------------------------------------
 * Function:    twice
 * Description: Target of the function pointer initializers.
 * Parameter:   int a                                 value
 * Return:      int                                   2 * a
 *-------------------------------------------------------------------------------------------------*/
int twice(int a)
{
	return a * 2;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    thrice
 * Description: Second target of the function pointer table.
 * Parameter:   int a                                 value
 * Return:      int                                   3 * a
 *-------------------------------------------------------------------------------------------------*/
int thrice(int a)
{
	return a * 3;
}

typedef int (*Fn)(int);
Fn fsingle = twice;
Fn ftab[2] = { twice, thrice };

typedef struct {
	const char *name;
	int value;
} Pair;

static const Pair pairs[] = { { "one", 1 }, { "two", 2 }, };
Pair sparse[3] = { [1] = { .value = 7, .name = "mid" }, { "end", 9 } };

struct Mixed {
	int a;
	short b;
	char c;
	int d;
};

struct Mixed flat[2] = { 1, 2, 3, 4, 5, 6, 7, 8 };

struct Ref {
	int *target;
	int tag;
};

struct Ref refs[2] = { { &v1, 10 }, { &arr[3], 20 } };
struct Ref single = { &v2, 30 };

struct Pt {
	int x;
	int y;
};

struct Pt redo[2] = { [0] = { 1, 5 }, { 7, 8 }, [0] = { 9 } };
double dsum = 1 + 2;
float fprod = 2 * 3;
double dneg = -4 * 5;
long long lsmall = -1 + 3;
unsigned long long usmall = 5 * 7;
struct Ref *pref = &refs[1];
struct Ref *ptab2[2] = { &refs[1], &refs[0] };

/*-------------------------------------------------------------------------------------------------
 * Function:    falls_off
 * Description: A plain helper; main below ends without a return statement, which returns 0
 *              (C99 5.1.2.2.3).
 * Parameter:   void
 * Return:      int                                   0
 *-------------------------------------------------------------------------------------------------*/
int falls_off(void)
{
	v2 = v2 + 0;
	return 0;
}

int main(void)
{
	v1 = 100;
	v2 = 200;
	arr[0] = 50;
	arr[2] = 52;
	arr[3] = 53;
	printf("CASE enum %d %d %d %d %d %d\n", RED, GREEN, BLUE, LETTER, BETA, GAMMA);
	printf("CASE scalar %d %d %u %d %d\n", shifted, product, masked, letter, sized);
	printf("CASE table %d %d %d %d %d\n", table[0], table[1], table[2], table[3], table[4]);
	printf("CASE text %d %d %d\n", text[0], text[1], text[2]);
	printf("CASE ptab %d %d %d\n", *ptab[0], *ptab[1], *ptab[2]);
	printf("CASE pelem %d\n", *pelem);
	printf("CASE fn %d %d %d\n", fsingle(5), ftab[0](6), ftab[1](7));
	printf("CASE pairs %d %s %d %s %d\n", (int)(sizeof(pairs) / sizeof(pairs[0])),
	       pairs[0].name, pairs[0].value, pairs[1].name, pairs[1].value);
	printf("CASE sparse %d %d %s %d %s %d\n", sparse[0].name == 0, sparse[0].value,
	       sparse[1].name, sparse[1].value, sparse[2].name, sparse[2].value);
	printf("CASE flat %d %d %d %d %d %d %d %d\n", flat[0].a, flat[0].b, flat[0].c, flat[0].d,
	       flat[1].a, flat[1].b, flat[1].c, flat[1].d);
	printf("CASE refs %d %d %d %d %d %d\n", *refs[0].target, refs[0].tag, *refs[1].target,
	       refs[1].tag, *single.target, single.tag);
	printf("CASE falls %d\n", falls_off());
	printf("CASE redo %d %d %d %d\n", redo[0].x, redo[0].y, redo[1].x, redo[1].y);
	printf("CASE fexpr %d %d %d\n", (int)(dsum * 10.0), (int)(fprod * 10.0), (int)dneg);
	printf("CASE qexpr %d %d %d\n", (int)lsmall, (int)(lsmall >> 32), (int)usmall);
	printf("CASE prefs %d %d %d\n", pref == &refs[1], pref->tag, ptab2[0] == &refs[1] && ptab2[1] == &refs[0]);
	{
		struct Ref lr = { &v1, 40 };
		int *la[3] = { &arr[2], &v2, arr };
		Fn lf[2] = { thrice, twice };
		struct Ref *cr = &(struct Ref){ &arr[3], 50 };
		int **cp = (int *[]){ &v1, &arr[2] };

		printf("CASE localaddr %d %d %d %d %d\n", *lr.target, lr.tag, *la[0], *la[1], *la[2]);
		printf("CASE localfn %d %d\n", lf[0](4), lf[1](4));
		printf("CASE clitaddr %d %d %d %d\n", *cr->target, cr->tag, *cp[0], *cp[1]);
	}
	printf("CASE done\n");
}
