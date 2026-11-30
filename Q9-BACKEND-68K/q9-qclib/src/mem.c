/*-------------------------------------------------------------------------------------------------
 * File:        mem.c
 *
 * Description: Arena-based memory allocator (realloc, malloc, calloc, free).
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-07| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.11| English source header                                                    | cla
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/* The allocator uses one arena and grows the most recent allocation in place. This avoids the
 * temporary old-plus-new peak of a conventional copying realloc, which matters on the
 * memory-constrained target. Memory is never reused: free only releases logically, and the system
 * returns the arena when the process exits. The implementation stays within the QCC bootstrap
 * subset.
 */

extern int _os_srqmem(int want, int *granted, char **addr);
extern int _os_srtmem(int size, char *addr);

/* Memory left available to the system after acquiring the arena. The system still
   needs memory when a program opens a file or starts a process. Two MiB is
   deliberately generous for this toolchain. */
#define QM_RESERVE 2097152

char *qm_base;                  /* Arena base; zero means not acquired. */
int qm_size;                    /* Granted arena size. */
int qm_top;                     /* Used bytes from arena start. */

/*-------------------------------------------------------------------------------------------------
 * Function:    qm_arena
 * Description: Acquire the arena on first demand. First query the largest free block with
 *              _os_srqmem(-1), return it, then request that size minus the reserve; this keeps the
 *              arena size machine-dependent instead of hard-coded.
 * Parameter:   none
 * Return:      int                                   1 if the arena is available, 0 if no memory
 *                                                    can be provided
 *-------------------------------------------------------------------------------------------------*/
int qm_arena(void)
{
	char *p;
	int gr;
	int rc;
	int want;

	if (qm_base != 0)
		return 1;
	gr = 0;
	p = 0;
	rc = _os_srqmem(-1, &gr, &p);
	if (rc != 0 || p == 0)
		return 0;
	_os_srtmem(gr, p);
	want = gr - QM_RESERVE;
	if (want < 65536)
		want = gr;              /* Small machine: use the entire block. */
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
 * Function:    qm_realloc
 * Description: Allocate a block or grow an existing one. Each block has an 8-byte header with its
 *              capacity; the most recent block grows in place.
 * Parameter:   int *a                                argument frame: a[0] = block or NULL, a[1] =
 *                                                    new size
 * Return:      char *                                block address, or NULL on failure
 *-------------------------------------------------------------------------------------------------*/
char *qm_realloc(int *a)
{
	char *alt;
	char *neu;
	int *hdr;
	int *nh;
	int *lq;
	int *lz;
	int want;
	int n4;
	int cap;
	int off;
	int lang;
	int i;

	alt = (char *) a[0];
	want = a[1];
	if (want <= 0)
		return 0;
	if (qm_arena() == 0)
		return 0;
	/* Round every block size up to four bytes so the next header is aligned. */
	n4 = ((want + 3) / 4) * 4;

	cap = 0;
	if (alt != 0) {
		hdr = (int *) (alt - 8);
		cap = hdr[0];
		if (n4 <= cap)
			return alt;             /* Existing capacity is sufficient. */
		/* The most recent block grows in place, leaving the unused arena
		   directly behind it. This is the normal toolchain path and avoids
		   both copying and a temporary peak allocation. */
		off = (alt - 8) - qm_base;
		if (off + 8 + cap == qm_top) {
			if (off + 8 + n4 > qm_size)
				return 0;
			hdr[0] = n4;
			qm_top = off + 8 + n4;
			return alt;
		}
	}

	if (qm_top + 8 + n4 > qm_size)
		return 0;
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
	}
	return neu;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qm_free
 * Description: Release a block logically; the arena is reclaimed at process exit.
 * Parameter:   int *a                                argument frame: a[0] = block
 * Return:      void                                  no return value
 *-------------------------------------------------------------------------------------------------*/
void qm_free(int *a)
{
	(void) a;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qm_malloc
 * Description: Allocate one block from the arena.
 * Parameter:   int *a                                argument frame: a[0] = size
 * Return:      char *                                block address, or NULL on failure
 *-------------------------------------------------------------------------------------------------*/
char *qm_malloc(int *a)
{
	int args[2];
	args[0] = 0;
	args[1] = a[0];
	return qm_realloc(args);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qm_calloc
 * Description: Allocate and clear an array from the arena.
 * Parameter:   int *a                                argument frame: a[0] = element count, a[1] =
 *                                                    element size
 * Return:      char *                                cleared block address, or NULL on failure
 *-------------------------------------------------------------------------------------------------*/
char *qm_calloc(int *a)
{
	int args[2];
	char *p;
	int n;
	int i;

	n = a[0] * a[1];
	args[0] = 0;
	args[1] = n;
	p = qm_realloc(args);
	if (p == 0)
		return 0;
	i = 0;
	while (i < n) {
		p[i] = 0;
		i++;
	}
	return p;
}
