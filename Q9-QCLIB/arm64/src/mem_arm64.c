/*-------------------------------------------------------------------------------------------------
 * File:        mem_arm64.c
 *
 * Description: Q9-OS ARM64 memory allocation, process exit and errno support for Q9-QCLIB/arm64.
 *              Uses Q9A_SRQMEM (55), Q9A_SRTMEM (56) and Q9A_EXIT (17) via q9a_svc*.
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial ARM64 memory/exit/errno runtime                                  | agy
 * 26-12-30| 0.11| malloc: allocations share system blocks, a process gets only 64 of them  | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stddef.h>
#include <string.h>

extern int q9a_svc1(int code, int a);
extern void *q9a_svc2_retp(int code, int a, int b);
extern int q9a_svc2_pi(int code, const void *a, int b);

#define Q9A_EXIT   17
#define Q9A_SRQMEM 55
#define Q9A_SRTMEM 56

int errno = 0;

void exit(int status) {
	q9a_svc1(Q9A_EXIT, status);
	for (;;) {}
}

void abort(void) {
	exit(134);
}

/* ================================================================ Heap
 * The kernel grants a process 64 memory blocks, so allocations share them. The blocks grow while
 * a program keeps allocating. A system block goes back as soon as nothing in it is in use.
 * A system block starts with its size in one unit. This also keeps the blocks of two neighbouring
 * system blocks apart, so they never merge. */
#define HEAP_UNIT     16                  /* alignment and header size */
#define HEAP_GROW_MIN 1024
#define HEAP_GROW_MAX 0x100000
#define HEAP_MAX      0x7fff0000          /* the system call takes the size as an int */
#define HEAP_ROUND(n) (((n) + HEAP_UNIT - 1) & ~(size_t)(HEAP_UNIT - 1))

struct heap_block {
	size_t size;                      /* with header, a multiple of HEAP_UNIT */
	size_t first;                     /* 1: first block of a system block */
	struct heap_block *next;          /* only in a free block, part of the user's bytes */
};

static struct heap_block *heap_free = NULL;   /* free blocks, sorted by address */
static size_t heap_grow = HEAP_GROW_MIN;      /* size of the next system block */

/*-------------------------------------------------------------------------------------------------
 * Function:    heap_release
 * Description: Put a block into the free list and merge it with its free neighbours.
 * Parameter:   struct heap_block *b                  block
 * Return:      struct heap_block *                   free block that now holds b
 *-------------------------------------------------------------------------------------------------*/
static struct heap_block *heap_release(struct heap_block *b) {
	struct heap_block *before = NULL;
	struct heap_block *after = heap_free;
	while (after != NULL && (char *)after < (char *)b) {
		before = after;
		after = after->next;
	}
	if (after != NULL && (char *)b + b->size == (char *)after) {
		b->size = b->size + after->size;
		after = after->next;
	}
	b->next = after;
	if (before == NULL) {
		heap_free = b;
		return b;
	}
	if ((char *)before + before->size == (char *)b) {
		before->size = before->size + b->size;
		before->next = after;
		return before;
	}
	before->next = b;
	return b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    heap_extend
 * Description: Get a system block and put it into the free list.
 * Parameter:   size_t size                           bytes needed, a multiple of HEAP_UNIT
 * Return:      int                                   1 on success, 0 without memory
 *-------------------------------------------------------------------------------------------------*/
static int heap_extend(size_t size) {
	size_t need = size + HEAP_UNIT;
	size_t ask = need > heap_grow ? need : heap_grow;
	size_t *start = (size_t *)q9a_svc2_retp(Q9A_SRQMEM, (int)ask, 0);
	struct heap_block *b;
	if (start == NULL && ask > need) {
		ask = need;
		start = (size_t *)q9a_svc2_retp(Q9A_SRQMEM, (int)ask, 0);
	}
	if (start == NULL) return 0;
	if (heap_grow < HEAP_GROW_MAX) heap_grow = heap_grow * 2;
	start[0] = ask;
	b = (struct heap_block *)((char *)start + HEAP_UNIT);
	b->size = ask - HEAP_UNIT;
	b->first = 1;
	heap_release(b);
	return 1;
}

void *malloc(size_t size) {
	size_t need;
	struct heap_block *b;
	struct heap_block *before;
	struct heap_block *rest;
	int fresh = 0;
	if (size > HEAP_MAX) return NULL;
	need = HEAP_ROUND(size == 0 ? 1 : size) + HEAP_UNIT;
	for (;;) {
		before = NULL;
		b = heap_free;
		while (b != NULL && b->size < need) {
			before = b;
			b = b->next;
		}
		if (b != NULL) break;
		if (fresh || !heap_extend(need)) return NULL;
		fresh = 1;
	}
	rest = b->next;
	if (b->size - need >= 2 * HEAP_UNIT) {
		rest = (struct heap_block *)((char *)b + need);
		rest->size = b->size - need;
		rest->first = 0;
		rest->next = b->next;
		b->size = need;
	}
	if (before == NULL) heap_free = rest;
	else before->next = rest;
	b->next = NULL;
	/* Reused memory is cleared like memory from the system. */
	if (!fresh) memset((char *)b + HEAP_UNIT, 0, b->size - HEAP_UNIT);
	return (void *)((char *)b + HEAP_UNIT);
}

void free(void *ptr) {
	struct heap_block *b;
	struct heap_block *before;
	size_t *start;
	if (ptr == NULL) return;
	b = heap_release((struct heap_block *)((char *)ptr - HEAP_UNIT));
	start = (size_t *)((char *)b - HEAP_UNIT);
	if (!b->first || b->size != start[0] - HEAP_UNIT) return;
	/* The whole system block is free. */
	if (heap_free == b) {
		heap_free = b->next;
	} else {
		before = heap_free;
		while (before->next != b) before = before->next;
		before->next = b->next;
	}
	if (heap_grow > HEAP_GROW_MIN) heap_grow = heap_grow / 2;
	q9a_svc2_pi(Q9A_SRTMEM, start, (int)start[0]);
}

void *calloc(size_t count, size_t size) {
	if (size != 0 && count > HEAP_MAX / size) return NULL;
	return malloc(count * size);       /* malloc clears */
}

void *realloc(void *ptr, size_t size) {
	size_t old_size;
	void *np;
	if (ptr == NULL) return malloc(size);
	if (size == 0) { free(ptr); return NULL; }
	old_size = ((struct heap_block *)((char *)ptr - HEAP_UNIT))->size - HEAP_UNIT;
	if (old_size >= size) return ptr;
	np = malloc(size);
	if (np == NULL) return NULL;
	memcpy(np, ptr, old_size);
	free(ptr);
	return np;
}
