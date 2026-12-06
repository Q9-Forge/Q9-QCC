/*-------------------------------------------------------------------------------------------------
 * File:        mem.c
 *
 * Description: The arena allocator of qclib (malloc, calloc, realloc, free) used by the Q9 tools.
 *              The newest allocation grows in place when possible.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.10| English source header                                                    | afoe
 * 26-11-16| 0.20| Chunks of 64 KiB (or the request) instead of one arena of all free       | cla
 *         |     | memory minus 2 MiB, which starved child processes                        |
 * 26-12-06| 0.30| Built with -regabi: malloc, calloc, realloc and free with ordinary       | ada
 *         |     | prototypes, mem.a removed                                                |
 *---------+-----+--------------------------------------------------------------------------+------
 */
/* realloc implementation for qclib.
 *
 * The allocator takes memory in chunks and grows the most recent allocation
 * in place while its chunk allows. A block that outgrows its chunk moves to
 * a chunk twice its size; if it was alone in the old chunk, that chunk is
 * returned, so the old-plus-new peak lasts only for the copy.
 * qclib intentionally has no free operation: the toolchain does not need it
 * and the system releases the arena when the process exits. The implementation also
 * stays within the QCC bootstrap subset. */

extern int _os_srqmem(int want, int *granted, char **addr);
extern int _os_srtmem(int size, char *addr);

/* 2026-11-16 cla: the arena comes in CHUNKS instead of one block of "all
   free memory minus 2 MiB". That single block left a program's children
   (the qcc driver's stages, a shell's commands) about 2 MiB -- qcc failed
   with E$MemFul forking qcpp on a 64 MiB machine. A chunk is QM_CHUNK bytes
   or, for a larger request, the request itself (growth: twice the size). */
#define QM_CHUNK 65536

char *qm_base;                  /* Current chunk; zero means none yet. */
int qm_size;                    /* Granted size of the current chunk. */
int qm_top;                     /* Used bytes from the chunk start. */

/* Function: qm_chunk
 * Acquires a new chunk and makes it the current one.
 * Parameters: need bytes that must fit (header and alignment included).
 * Returns: Non-zero on success, zero when the system cannot provide the memory. */
int qm_chunk(int need)
{
	char *p;
	int gr;
	int rc;
	int want;

	want = need;
	if (want < QM_CHUNK)
		want = QM_CHUNK;
	gr = 0;
	p = 0;
	rc = _os_srqmem(want, &gr, &p);
	if (rc != 0 || p == 0)
		return 0;
	qm_base = p;
	qm_size = gr;
	qm_top = 0;
	/* Align to four bytes: the system guarantees only an even address, while
	   the copy loop below operates on longwords. */
	while ((((int) qm_base) + qm_top) & 3)
		qm_top = qm_top + 1;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    realloc
 * Description: Allocate or grow a block. The newest block of the current chunk grows in place
 *              while it fits; otherwise the data moves to a new block, and a chunk that held only
 *              the moved block goes back to the system.
 * Parameter:   char *alt                             block to grow, or 0 for a new block
 *              int want                              new size in bytes
 * Return:      char *                                new block address, or 0 on failure (also for want <= 0)
 *-------------------------------------------------------------------------------------------------*/
char *realloc(char *alt, int want)
{
	char *neu;
	char *oldbase;
	int *hdr;
	int *nh;
	int *lq;
	int *lz;
	int n4;
	int cap;
	int off;
	int lang;
	int i;
	int newest;
	int alone;
	int oldsize;

	if (want <= 0)
		return 0;
	/* Round every block size up to four bytes so the next header is aligned. */
	n4 = ((want + 3) / 4) * 4;

	cap = 0;
	newest = 0;
	alone = 0;
	if (alt != 0) {
		hdr = (int *) (alt - 8);
		cap = hdr[0];
		if (n4 <= cap)
			return alt;             /* Existing capacity is sufficient. */
		if (qm_base != 0) {
			off = ((int) (alt - 8)) - ((int) qm_base);
			if (off >= 0 && off < qm_size && off + 8 + cap == qm_top) {
				newest = 1;
				/* The newest block grows in place, leaving the unused
				   chunk directly behind it -- the normal toolchain path,
				   no copy and no temporary peak. */
				if (off + 8 + n4 <= qm_size) {
					hdr[0] = n4;
					qm_top = off + 8 + n4;
					return alt;
				}
				if (off < 4)
					alone = 1;      /* only block of its chunk */
			}
		}
	}

	oldbase = qm_base;
	oldsize = qm_size;
	if (qm_base == 0 || qm_top + 8 + n4 > qm_size) {
		i = 8 + n4 + 4;
		if (cap > 0)
			i = 8 + 2 * n4 + 4;     /* growing: leave room to grow again */
		if (qm_chunk(i) == 0) {
			if (cap > 0 && qm_chunk(8 + n4 + 4) != 0)
				i = 0;
			else
				return 0;
		}
	}
	nh = (int *) (qm_base + qm_top);
	nh[0] = n4;
	nh[1] = 0;
	neu = qm_base + qm_top + 8;
	qm_top = qm_top + 8 + n4;

	/* Copy longword-wise: both blocks begin eight bytes after a four-byte
	   aligned address. This matters for multi-megabyte allocations. */
	if (cap > 0) {
		lang = cap;
		if (lang > n4)
			lang = n4;
		lq = (int *) alt;
		lz = (int *) neu;
		i = 0;
		while (i < lang / 4) {
			lz[i] = lq[i];
			i++;
		}
		i = (lang / 4) * 4;
		while (i < lang) {
			neu[i] = alt[i];
			i++;
		}
		/* the old chunk held nothing else: return it at once */
		if (newest && alone && oldbase != 0 && oldbase != qm_base)
			_os_srtmem(oldsize, oldbase);
	}
	return neu;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    free
 * Description: Release a block logically; the arena goes back to the system when the process
 *              ends.
 * Parameter:   char *p                               block, or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void free(char *p)
{
	(void) p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    malloc
 * Description: Allocate one block from the qclib arena.
 * Parameter:   int n                                 size in bytes
 * Return:      char *                                block address, or 0 on failure
 *-------------------------------------------------------------------------------------------------*/
char *malloc(int n)
{
	return realloc(0, n);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    calloc
 * Description: Allocate and clear an array from the qclib arena.
 * Parameter:   int count                             number of elements
 *              int size                              element size in bytes
 * Return:      char *                                cleared block address, or 0 on failure
 *-------------------------------------------------------------------------------------------------*/
char *calloc(int count, int size)
{
	char *p;
	int n;
	int i;

	n = count * size;
	p = realloc(0, n);
	if (p == 0)
		return 0;
	i = 0;
	while (i < n) {
		p[i] = 0;
		i++;
	}
	return p;
}
