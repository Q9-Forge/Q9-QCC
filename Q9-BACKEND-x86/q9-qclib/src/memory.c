/*-------------------------------------------------------------------------------------------------
 * File:        memory.c
 *
 * Description: Process-local heap for the x86 C library: a 64 KiB arena with 4-byte alignment,
 *              block split and merge of adjacent free blocks; malloc, free, calloc, realloc.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
typedef unsigned int size_t;

#define Q9_HEAP_BYTES 65536U
#define Q9_HEAP_HDR   8U

/* Each block starts with two words: capacity in bytes and in-use flag. */
unsigned int q9_heap_words[16384];
unsigned int q9_heap_used;

/*-------------------------------------------------------------------------------------------------
 * Function:    malloc
 * Description: Allocate memory: first fit in the used part of the arena, else append at its end.
 * Parameter:   size_t bytes                          requested size
 * Return:      void *                                memory, or 0
 *-------------------------------------------------------------------------------------------------*/
void *malloc(size_t bytes)
{
	unsigned int capacity, offset = 0, old;
	unsigned char *heap = (unsigned char *)q9_heap_words;
	unsigned int *header;

	if (!bytes || bytes > Q9_HEAP_BYTES - Q9_HEAP_HDR)
		return (void *)0;
	capacity = (bytes + 3U) & ~3U;
	while (offset < q9_heap_used) {
		header = (unsigned int *)(heap + offset);
		old = header[0];
		if (!header[1] && old >= capacity) {
			if (old >= capacity + 12U) {
				header[0] = capacity;
				header = (unsigned int *)(heap + offset + Q9_HEAP_HDR + capacity);
				header[0] = old - capacity - Q9_HEAP_HDR;
				header[1] = 0;
				header = (unsigned int *)(heap + offset);
			}
			header[1] = 1;
			return (void *)(heap + offset + Q9_HEAP_HDR);
		}
		offset += old + Q9_HEAP_HDR;
	}
	if (capacity + Q9_HEAP_HDR > Q9_HEAP_BYTES - q9_heap_used)
		return (void *)0;
	header = (unsigned int *)(heap + q9_heap_used);
	header[0] = capacity;
	header[1] = 1;
	q9_heap_used += capacity + Q9_HEAP_HDR;
	return (void *)((unsigned char *)header + 8);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    free
 * Description: Release memory, merge adjacent free blocks and shrink the used part at its end.
 * Parameter:   void *pointer                         memory from malloc, or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void free(void *pointer)
{
	unsigned int offset = 0, next;
	unsigned char *heap = (unsigned char *)q9_heap_words;
	unsigned int *header, *following;

	if (!pointer)
		return;
	while (offset < q9_heap_used) {
		header = (unsigned int *)(heap + offset);
		if ((void *)(heap + offset + Q9_HEAP_HDR) == pointer) {
			header[1] = 0;
			break;
		}
		offset += header[0] + Q9_HEAP_HDR;
	}
	offset = 0;
	while (offset < q9_heap_used) {
		header = (unsigned int *)(heap + offset);
		next = offset + header[0] + Q9_HEAP_HDR;
		if (!header[1]) {
			if (next == q9_heap_used) {
				q9_heap_used = offset;
				break;
			}
			following = (unsigned int *)(heap + next);
			if (!following[1]) {
				header[0] += following[0] + Q9_HEAP_HDR;
				continue;
			}
		}
		offset = next;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    calloc
 * Description: Allocate cleared memory for an array.
 * Parameter:   size_t count                          number of elements
 *              size_t bytes                          size of one element
 * Return:      void *                                memory, or 0 (also on overflow)
 *-------------------------------------------------------------------------------------------------*/
void *calloc(size_t count, size_t bytes)
{
	unsigned int total, i;
	unsigned char *p;

	if (bytes && count > (Q9_HEAP_BYTES - Q9_HEAP_HDR) / bytes)
		return (void *)0;
	total = count * bytes;
	p = (unsigned char *)malloc(total);
	if (!p)
		return (void *)0;
	for (i = 0; i < total; ++i)
		p[i] = 0;
	return (void *)p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    realloc
 * Description: Change the size of a block; keeps the block if it is large enough.
 * Parameter:   void *pointer                         memory from malloc, or 0
 *              size_t bytes                          new size (0 releases the block)
 * Return:      void *                                memory, or 0
 *-------------------------------------------------------------------------------------------------*/
void *realloc(void *pointer, size_t bytes)
{
	unsigned char *old = (unsigned char *)pointer, *fresh;
	unsigned int capacity, i;

	if (!old)
		return malloc(bytes);
	if (!bytes) {
		free(pointer);
		return (void *)0;
	}
	capacity = *(unsigned int *)(old - 8);
	if (bytes <= capacity)
		return pointer;
	fresh = (unsigned char *)malloc(bytes);
	if (!fresh)
		return (void *)0;
	for (i = 0; i < capacity; ++i)
		fresh[i] = old[i];
	free(pointer);
	return (void *)fresh;
}
