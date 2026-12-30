/* More allocations than the kernel grants memory blocks (64), checked with patterns.
 * The output is the same with every correct C library. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SLOTS  2000
#define ROUNDS 40000

static unsigned char *held[SLOTS];
static int sizes[SLOTS];
static unsigned int seed = 1;

static int pick(int n) {
	seed = seed * 1664525u + 1013904223u;
	return (int)((seed >> 8) % (unsigned int)n);
}

static int damaged(int i, int n) {
	int k;
	for (k = 0; k < n; k++) if (held[i][k] != (i & 255)) return 1;
	return 0;
}

int main(void) {
	int i;
	int k;
	int round;
	int n;
	int bad = 0;
	int failed = 0;
	unsigned char *p;
	for (round = 0; round < ROUNDS; round++) {
		i = pick(SLOTS);
		n = pick(100) == 0 ? pick(20000) : pick(120);
		if (held[i] == NULL) {
			held[i] = (unsigned char *)malloc((size_t)n);
			if (held[i] == NULL) { failed++; continue; }
			if (((unsigned long)held[i] & 15) != 0) bad++;
		} else {
			bad += damaged(i, sizes[i]);
			if (pick(3) != 0) {
				free(held[i]);
				held[i] = NULL;
				continue;
			}
			if (n == 0) n = 1;
			p = (unsigned char *)realloc(held[i], (size_t)n);
			if (p == NULL) { failed++; continue; }
			held[i] = p;
			bad += damaged(i, n < sizes[i] ? n : sizes[i]);
		}
		sizes[i] = n;
		memset(held[i], i & 255, (size_t)n);
	}
	for (i = 0; i < SLOTS; i++) {
		if (held[i] != NULL) bad += damaged(i, sizes[i]);
		free(held[i]);
	}
	p = (unsigned char *)calloc(300, 7);
	for (k = 0; k < 2100; k++) if (p[k] != 0) bad++;
	free(p);
	printf("CASE heap damaged=%d failed=%d\n", bad, failed);
	return bad != 0 || failed != 0;
}
