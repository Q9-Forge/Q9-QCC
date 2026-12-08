/*-------------------------------------------------------------------------------------------------
 * File:        kbsilent.c
 * Description: Compare QCC with the host compiler for language forms that used to fail without
 *              a useful message (KNOWN_BUGS 1, 2, 3, 10, 18, 21): the comma operator as a
 *              statement, function pointers as global variables and structure fields, member
 *              access on a parenthesized expression (also as an assignment target), offsetof,
 *              and sizeof with const or volatile.
 *              Usage: bash tests/libc68k.sh tests/kbsilent.c (68k)
 *                     python3 ../arm64/tests/run_qemu.py tests/kbsilent.c (ARM64)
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
#include <stddef.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    twice
 * Description: Target of the function pointers.
 * Parameter:   int a                                 value
 * Return:      int                                   2 * a
 *-------------------------------------------------------------------------------------------------*/
int twice(int a)
{
	return a * 2;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    thrice
 * Description: Second target of the function pointers.
 * Parameter:   int a                                 value
 * Return:      int                                   3 * a
 *-------------------------------------------------------------------------------------------------*/
int thrice(int a)
{
	return a * 3;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    label
 * Description: Target of a function pointer without parameters.
 * Parameter:   void
 * Return:      const char *                          a fixed text
 *-------------------------------------------------------------------------------------------------*/
const char *label(void)
{
	return "lbl";
}

int (*gfp)(int);
static int (*sfp)(int) = thrice;

struct Ops {
	int tag;
	int (*apply)(int);
	const char *(*name)(void);
};

struct Ops gops;

struct Pair {
	int a;
	int b;
};

struct Inner {
	int p;
	int q;
};

struct Outer {
	int x;
	int y;
	struct Inner in;
	int z;
};

struct Bits {
	unsigned int lo : 3;
	unsigned int hi : 4;
};

struct PtrFirst {
	int *ptr;
	int after;
};

typedef int Count;

int main(void)
{
	int i;
	int j;
	int k;
	struct Ops ops;
	struct Pair pair;
	struct Pair *pp;
	struct Bits bits;
	struct Bits *bp;
	char *raw;

	/* KNOWN_BUGS 1: the comma operator as a statement */
	i = 1, j = 2;
	k = 0;
	i++, j++, k += 5;
	printf("CASE comma %d %d %d\n", i, j, k);

	/* KNOWN_BUGS 2: function pointers as global variables */
	gfp = twice;
	printf("CASE gfp %d %d\n", gfp(5), sfp(5));
	gfp = sfp;
	printf("CASE gfp2 %d\n", gfp(4));

	/* KNOWN_BUGS 3: function pointers as structure fields */
	ops.tag = 1;
	ops.apply = thrice;
	ops.name = label;
	gops.apply = twice;
	printf("CASE field %d %d %s %d\n", ops.tag, ops.apply(7), ops.name(), gops.apply(8));

	/* KNOWN_BUGS 10: member access on a parenthesized expression */
	pair.a = 3;
	pair.b = 7;
	raw = (char *)&pair;
	pp = &pair;
	printf("CASE paren %d %d %d\n", ((struct Pair *)raw)->b, (pp)->a, (*pp).b);
	((struct Pair *)raw)->b = 9;
	(*pp).a = 4;
	((struct Pair *)raw)->b += 1;
	printf("CASE parenset %d %d\n", pair.a, pair.b);
	bits.lo = 0;
	bits.hi = 0;
	bp = &bits;
	(bp)->hi = 9;
	(*bp).lo = 5;
	printf("CASE parenbits %d %d\n", (bp)->hi, (bp)->lo);

	/* KNOWN_BUGS 18: offsetof */
	printf("CASE offsetof %d %d %d %d\n", (int)offsetof(struct Pair, b), (int)offsetof(struct Outer, in),
	       (int)offsetof(struct Outer, in.q), (int)offsetof(struct Outer, z));
	printf("CASE offsetptr %d\n", offsetof(struct PtrFirst, after) == sizeof(int *));

	/* KNOWN_BUGS 21: sizeof with const and volatile */
	printf("CASE sizeofq %d %d %d %d\n", (int)sizeof(const char), (int)sizeof(volatile int),
	       (int)sizeof(const Count), sizeof(const char *) == sizeof(char *));
	printf("CASE done\n");
	return 0;
}
