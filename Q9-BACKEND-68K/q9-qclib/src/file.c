/*-------------------------------------------------------------------------------------------------
 * File:        file.c
 *
 * Description: FILE abstraction and unbuffered file operations of qclib.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-05| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.11| English source header                                                    | cla
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/* The public FILE handle is the address of an entry in the qclib path table; the entry stores the
 * path number. The implementation is intentionally unbuffered (except for fgets) because the tools
 * read and write large blocks.
 *
 * The source stays within the QCC subset: no string concatenation, no indexed access through
 * pointer fields and no static local variables.
 */

extern int _os_open(char *name, int mode, int *path);
extern int _os_create(char *name, int mode, int *path, int perms);
extern int _os_delete(char *name);
extern int _os_close(int path);
extern int _os_read(int path, char *buf, int *count);
extern int _os_write(int path, char *buf, int *count);

#define QF_MAX   16     /* Maximum number of simultaneously open files. */

/* Access modes: FAM_READ 0x01 and FAM_WRITE 0x02. */
#define QF_READ  1
#define QF_WRITE 2

/* One path-table entry per open file; zero means unused. */
int qf_path[QF_MAX];

/* Per-file state fields, indexed like qf_path.
 *
 * fgets reads line by line. Without a buffer this would require one system
 * call per byte, so fgets reads a block and serves lines from it.
 *
 * The buffer is allocated lazily on the first fgets call and only for files
 * read line by line. fread remains unbuffered for large toolchain inputs.
 *
 * Do not mix fgets and fread on the same stream: fread would skip bytes that
 * are already buffered. The toolchain does not do this. */
char *qf_rbuf[QF_MAX];          /* Read buffer, zero before allocation. */
int qf_rlen[QF_MAX];            /* Number of valid bytes. */
int qf_rpos[QF_MAX];            /* Current read position. */
int qf_err[QF_MAX];             /* Error flag for ferror. */
int qf_eof[QF_MAX];             /* End-of-file flag for feof. */

#define QF_RBUF 1024

extern char *realloc(char *p, int n);

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_index
 * Description: Find the table index of a FILE handle by comparing addresses directly, without
 *              assuming an element size.
 * Parameter:   char *fp                              FILE handle
 * Return:      int                                   table index, or -1 when invalid
 *-------------------------------------------------------------------------------------------------*/
int qf_index(char *fp)
{
	int i;

	if (fp == 0)
		return -1;
	i = 0;
	while (i < QF_MAX) {
		if ((char *) &qf_path[i] == fp)
			return i;
		i++;
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_clearerr
 * Description: Clear the error and end-of-file indicators of a stream.
 * Parameter:   int *a                                argument frame: a[0] = stream
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
int qf_clearerr(int *a)
{
	int i;

	i = qf_index((char *) a[0]);
	if (i >= 0) {
		qf_err[i] = 0;
		qf_eof[i] = 0;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_fill
 * Description: Refill the read buffer of an open file; the buffer is allocated on first use.
 * Parameter:   int i                                 table index
 * Return:      int                                   1 if bytes are available, 0 at end of file or
 *                                                    on error
 *-------------------------------------------------------------------------------------------------*/
int qf_fill(int i)
{
	char *buf;
	int n;
	int rc;

	buf = qf_rbuf[i];
	if (buf == 0) {
		buf = realloc(0, QF_RBUF);
		if (buf == 0) {
			qf_err[i] = 1;
			return 0;
		}
		qf_rbuf[i] = buf;
	}
	n = QF_RBUF;
	rc = _os_read(qf_path[i], buf, &n);
	if (rc != 0) {
		/* End of file is not an error; the system reports EQ$EOF (211). */
		if (rc != 211)
			qf_err[i] = 1;
		qf_rlen[i] = 0;
		qf_rpos[i] = 0;
		qf_eof[i] = (rc == 211);
		return 0;
	}
	if (n <= 0) {
		qf_rlen[i] = 0;
		qf_rpos[i] = 0;
		qf_eof[i] = 1;
		return 0;
	}
	qf_rlen[i] = n;
	qf_rpos[i] = 0;
	qf_eof[i] = 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_open
 * Description: Open ("r") or create ("w") a file. Other modes fail.
 * Parameter:   int *a                                argument frame: a[0] = path name, a[1] = mode
 *                                                    string
 * Return:      char *                                FILE handle, or NULL on failure
 *-------------------------------------------------------------------------------------------------*/
char *qf_open(int *a)
{
	char *name;
	char *mode;
	int i;
	int frei;
	int p;
	int rc;
	int m;
	char fullName[256];
	int j;

	name = (char *) a[0];
	mode = (char *) a[1];
	frei = -1;
	for (i = 0; i < QF_MAX; i++) {
		if (qf_path[i] == 0)
			frei = i;
	}
	if (frei < 0 || name == 0 || mode == 0)
		return 0;

	m = mode[0];
	p = 0;
	if (m == 'r') {
		rc = _os_open(name, QF_READ, &p);
	} else if (m == 'w') {
		/* IQ$Create rejects an existing file. C fopen("w") must truncate,
		 * so remove the old directory entry before creating the new file. */
		_os_delete(name);
		rc = _os_create(name, QF_WRITE, &p, 0x03);
		/* Some file managers do not resolve relative IQ$Create paths even
		 * when the process has a current data directory. Retry in /dd, the
		 * Q9 system data device, while preserving the caller's relative name. */
		if (rc != 0 && name[0] != '/') {
			fullName[0] = '/';
			fullName[1] = 'd';
			fullName[2] = 'd';
			fullName[3] = '/';
			j = 0;
			while (name[j] != 0 && j < 251) {
				fullName[j + 4] = name[j];
				j++;
			}
			fullName[j + 4] = 0;
			_os_delete(fullName);
			rc = _os_create(fullName, QF_WRITE, &p, 0x03);
		}
	} else {
		/* Unsupported modes fail explicitly instead of opening incorrectly. */
		return 0;
	}
	if (rc != 0 || p == 0)
		return 0;
	qf_path[frei] = p;
	qf_rlen[frei] = 0;
	qf_rpos[frei] = 0;
	qf_err[frei] = 0;
	qf_eof[frei] = 0;
	/* Keep the buffer for reuse. qclib currently has no free-list allocator. */
	return (char *) &qf_path[frei];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_close
 * Description: Close a FILE handle and release its table entry.
 * Parameter:   int *a                                argument frame: a[0] = stream
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
int qf_close(int *a)
{
	char *fp;
	int *slot;
	int rc;

	fp = (char *) a[0];
	if (fp == 0)
		return -1;
	slot = (int *) fp;
	if (*slot == 0)
		return -1;
	rc = _os_close(*slot);
	*slot = 0;
	if (rc != 0)
		return -1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_read
 * Description: Read complete items, as required by C89.
 * Parameter:   int *a                                argument frame: a[0] = buffer, a[1] = item
 *                                                    size, a[2] = count, a[3] = stream
 * Return:      int                                   number of complete items read
 *-------------------------------------------------------------------------------------------------*/
int qf_read(int *a)
{
	char *buf;
	int size;
	int n;
	char *fp;
	int *slot;
	int want;
	int got;
	int rc;
	int i;

	buf = (char *) a[0];
	size = a[1];
	n = a[2];
	fp = (char *) a[3];
	if (fp == 0 || buf == 0 || size <= 0 || n <= 0)
		return 0;
	slot = (int *) fp;
	if (*slot == 0)
		return 0;
	want = size * n;
	got = want;
	rc = _os_read(*slot, buf, &got);
	if (rc != 0) {
		/* 211 is EQ$EOF and is not an I/O error. */
		if (rc != 211) {
			i = qf_index(fp);
			if (i >= 0)
				qf_err[i] = 1;
		}
		return 0;
	}
	if (got <= 0)
		return 0;
	return got / size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_write
 * Description: Write complete items; a failed write sets the error indicator so that ferror can
 *              report it.
 * Parameter:   int *a                                argument frame: a[0] = buffer, a[1] = item
 *                                                    size, a[2] = count, a[3] = stream
 * Return:      int                                   number of complete items written
 *-------------------------------------------------------------------------------------------------*/
int qf_write(int *a)
{
	char *buf;
	int size;
	int n;
	char *fp;
	int *slot;
	int want;
	int done;
	int rc;
	int i;

	buf = (char *) a[0];
	size = a[1];
	n = a[2];
	fp = (char *) a[3];
	if (fp == 0 || buf == 0 || size <= 0 || n <= 0)
		return 0;
	slot = (int *) fp;
	if (*slot == 0)
		return 0;
	want = size * n;
	done = want;
	rc = _os_write(*slot, buf, &done);
	if (rc != 0) {
		/* Remember the error so ferror can report it; callers may only inspect
		   the number of successfully written items. */
		i = qf_index(fp);
		if (i >= 0)
			qf_err[i] = 1;
		return 0;
	}
	if (done <= 0)
		return 0;
	return done / size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_gets
 * Description: Read one line. fgets keeps the line end, reads at most n-1 bytes and always
 *              terminates the result with NUL. Q9 uses LF ($0a) as line end; a CR ($0d), the
 *              traditional line end of native text files, is converted to LF and ends the line.
 * Parameter:   int *a                                argument frame: a[0] = buffer, a[1] = buffer
 *                                                    size n, a[2] = stream
 * Return:      char *                                the buffer, or NULL at end of file or on
 *                                                    error
 *-------------------------------------------------------------------------------------------------*/
char *qf_gets(int *a)
{
	char *dst;
	int n;
	char *fp;
	int i;
	int k;
	char *buf;
	int c;

	dst = (char *) a[0];
	n = a[1];
	fp = (char *) a[2];
	i = qf_index(fp);
	if (dst == 0 || n <= 1 || i < 0 || qf_path[i] == 0)
		return 0;
	k = 0;
	while (k < n - 1) {
		if (qf_rpos[i] >= qf_rlen[i]) {
			if (qf_fill(i) == 0)
				break;
		}
		buf = qf_rbuf[i];
		c = buf[qf_rpos[i]] & 255;
		qf_rpos[i] = qf_rpos[i] + 1;
		/* Text files with native CR line endings are normalized to the
		   Q9 LF convention exposed by fgets(). */
		if (c == 13) {
			dst[k] = 10;
			k++;
			break;
		}
		dst[k] = c;
		k++;
		if (c == 10)
			break;
	}
	if (k == 0)
		return 0;               /* No bytes read: end of file. */
	dst[k] = 0;
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_error
 * Description: Return the error indicator of a stream.
 * Parameter:   int *a                                argument frame: a[0] = stream
 * Return:      int                                   nonzero after an I/O error or for an invalid
 *                                                    stream
 *-------------------------------------------------------------------------------------------------*/
int qf_error(int *a)
{
	int i;

	i = qf_index((char *) a[0]);
	if (i < 0)
		return 1;               /* An invalid stream is itself an error. */
	return qf_err[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_eof_state
 * Description: Return the end-of-file indicator of a stream.
 * Parameter:   int *a                                argument frame: a[0] = stream
 * Return:      int                                   nonzero after a read reached end of file
 *-------------------------------------------------------------------------------------------------*/
int qf_eof_state(int *a)
{
	int i;

	i = qf_index((char *) a[0]);
	if (i < 0)
		return 1;
	return qf_eof[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_pathof
 * Description: Derive the path number from a FILE handle. A NULL handle maps to path 2 (diagnostic
 *              output), a closed handle to -1. The same logic is duplicated in printf.c because
 *              QCC exports tc_* symbols while callers use the plain names.
 * Parameter:   int fp                                FILE handle
 * Return:      int                                   path number, or -1 for a closed file
 *-------------------------------------------------------------------------------------------------*/
int qf_pathof(int fp)
{
	int *slot;

	if (fp == 0)
		return 2;
	slot = (int *) fp;
	if (*slot == 0)
		return -1;
	return *slot;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_putc
 * Description: Write one character to a stream; C89 requires the written character as result, not
 *              zero.
 * Parameter:   int *a                                argument frame: a[0] = character, a[1] =
 *                                                    stream
 * Return:      int                                   the character (0..255), or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int qf_putc(int *a)
{
	char eins[4];
	int p;
	int n;
	int rc;

	p = qf_pathof(a[1]);
	if (p < 0)
		return -1;
	eins[0] = a[0];
	n = 1;
	rc = _os_write(p, eins, &n);
	if (rc != 0)
		return -1;
	return a[0] & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    putchar
 * Description: Write one character to path 1 (standard output). Unlike putc/fputc there is no
 *              handle: qf_pathof(0) would resolve to path 2.
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   the character (0..255), or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int putchar(int *a)
{
	char eins[4];
	int n;
	int rc;

	eins[0] = a[0];
	/* Characters are written immediately, one system call each. */
	n = 1;
	rc = _os_write(1, eins, &n);
	if (rc != 0)
		return -1;
	/* If caller wrote a newline just write it; we don't add a second one. */
	return a[0] & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_puts_f
 * Description: Write a string without a newline, directly from the caller's string.
 * Parameter:   int *a                                argument frame: a[0] = string, a[1] = stream
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
int qf_puts_f(int *a)
{
	char *s;
	int p;
	int n;
	int rc;

	s = (char *) a[0];
	if (s == 0)
		return -1;
	p = qf_pathof(a[1]);
	if (p < 0)
		return -1;
	n = 0;
	while (s[n] != 0)
		n++;
	if (n == 0)
		return 0;
	rc = _os_write(p, s, &n);
	if (rc != 0)
		return -1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_puts
 * Description: Write a string and LF ($0a) to standard output, matching the printf output and Q9
 *              text files. At most 254 characters are written.
 * Parameter:   int *a                                argument frame: a[0] = string
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
int qf_puts(int *a)
{
	char *s;
	char zeile[256];
	int n;
	int rc;

	s = (char *) a[0];
	if (s == 0)
		return -1;
	n = 0;
	while (s[n] != 0 && n < 254) {
		zeile[n] = s[n];
		n++;
	}
	zeile[n] = 0x0a;
	n++;
	rc = _os_write(1, zeile, &n);
	if (rc != 0)
		return -1;
	return 0;
}
