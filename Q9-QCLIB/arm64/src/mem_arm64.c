/*-------------------------------------------------------------------------------------------------
 * File:        mem_arm64.c
 *
 * Description: Q9-OS ARM64 memory allocation, process exit and errno support for Q9-QCLIB/arm64.
 *              Uses Q9A_SRQMEM (55), Q9A_SRTMEM (56) and Q9A_EXIT (17) via q9a_svc*.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial ARM64 memory/exit/errno runtime                                  | agy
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

/* Simple header-tagged allocator backed by Q9A_SRQMEM(size, color=0) / Q9A_SRTMEM. */
void *malloc(size_t size) {
	size_t total;
	void *res;
	size_t *hdr;
	if (size == 0) size = 1;
	total = (size + 16 + 15) & ~(size_t)15;
	res = q9a_svc2_retp(Q9A_SRQMEM, (int)total, 0);
	if (res == NULL) return NULL;
	hdr = (size_t *)res;
	hdr[0] = total;
	hdr[1] = size;
	return (void *)(hdr + 2);
}

void free(void *ptr) {
	size_t *hdr;
	if (ptr == NULL) return;
	hdr = ((size_t *)ptr) - 2;
	q9a_svc2_pi(Q9A_SRTMEM, hdr, (int)hdr[0]);
}

void *calloc(size_t count, size_t size) {
	size_t total = count * size;
	void *p = malloc(total);
	if (p != NULL) memset(p, 0, total);
	return p;
}

void *realloc(void *ptr, size_t size) {
	size_t *hdr;
	size_t old_size;
	void *np;
	if (ptr == NULL) return malloc(size);
	if (size == 0) { free(ptr); return NULL; }
	hdr = ((size_t *)ptr) - 2;
	old_size = hdr[1];
	np = malloc(size);
	if (np == NULL) return NULL;
	memcpy(np, ptr, old_size < size ? old_size : size);
	free(ptr);
	return np;
}
