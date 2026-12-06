/*-------------------------------------------------------------------------------------------------
 * File:        file.c
 *
 * Description: The Q9 FILE abstraction and the unbuffered stdio file functions of qclib. A FILE
 *              handle is the address of an entry in the path table of this file, not a native
 *              FILE layout.
 * Owner:       afoe / cla
 * Version:     0.51
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.10| English source header                                                    | afoe
 * 26-11-15| 0.20| Real stdin/stdout/stderr streams (table entries for paths 0-2), qf_init, | cla
 *         |     | freopen, getc/ungetc, line input via I$ReadLn, LF -> CR LF on terminals  |
 * 26-11-15| 0.21| qf_std instead of stdin/stdout/stderr globals (-largedata -remotedata)   | cla
 * 26-11-16| 0.22| _os_delete with access mode (write = data directory)                     | cla
 * 26-11-18| 0.30| fopen modes "a", "r+", "w+", "a+"; fseek, ftell, rewind, fgetpos,        | cla
 *         |     | fsetpos; tmpnam, tmpfile; built with -remotedata (tables per process)    |
 * 26-12-02| 0.40| qf_open receives the path number as a 16-bit value (path_id)             | cla
 * 26-12-06| 0.50| Built with -regabi: the frame functions (int *a) became the public stdio | ada
 *         |     | functions with ordinary prototypes; the adapters of file.a,              |
 *         |     | extra_file.a, extra_getc.a and extra_stdio.a are gone                    |
 * 26-12-06| 0.51| Comment: -regabi is gone, the register convention is the only mode       | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
/*
 * The public FILE handle is the address of a Q9 path-table entry. The entry
 * stores the Q9 path number; the private layout of the native FILE is not copied.
 * The implementation is intentionally unbuffered because the toolchain reads
 * and writes large blocks, making an additional buffer unnecessary.
 *
 * The source stays within the QCC subset: no string concatenation, no indexed
 * access through pointer fields and no static local variables.
 */

extern int _os_open(char *name, int mode, unsigned short *path);
extern int _os_create(char *name, int mode, unsigned short *path, int perms);
extern int _os_delete(char *name, int mode);
extern int _os_close(int path);
extern int _os_read(int path, char *buf, int *count);
extern int _os_write(int path, char *buf, int *count);
extern int _os_readln(int path, char *buf, int *count);
extern int _os_gs_popt(int path, char *buf);
extern int _os_seek(int path, long pos);
extern int _os_gs_pos(int path, long *pos);
extern int _os_gs_size(int path, long *size);
extern int _q9_pid(void);
extern void _q9_seterrno(int e);

#define QF_MAX   16     /* Maximum number of simultaneously open files. */
#define QF_STD   QF_MAX /* Index of stdin; stdout and stderr follow. */
#define QF_TAB   19     /* QF_MAX plus the three standard streams. */
#define QF_TTYS  32     /* Paths whose terminal state is cached. */

/* Access modes: FAM_READ 0x01 and FAM_WRITE 0x02. */
#define QF_READ  1
#define QF_WRITE 2
#define QF_UPDATE 3
#define QF_TNAME 40     /* room for a tmpnam name */

/* One path-table entry per stream. Entries 0..QF_MAX-1 are fopen slots,
 * QF_STD..QF_STD+2 are stdin, stdout and stderr. qf_live marks an open
 * entry (path 0 is a valid path number, so the number itself cannot). */
int qf_path[QF_TAB];
int qf_live[QF_TAB];

/* The standard streams are the fixed entries QF_STD..QF_STD+2; programs
 * reach them through q9_standard_stream (stdio.h macros), never through a shared global:
 * -remotedata forbids cross-file globals. */

/* Terminal cache per path: 0 unknown, 1 SCF device, 2 anything else. */
int qf_tty[QF_TTYS];
/* Per terminal path: the last byte written was CR (a following LF is part
 * of the same line end, also when it comes in a separate write). */
int qf_lcr[QF_TTYS];

/* One pushed-back character per entry for ungetc, -1 when empty. */
int qf_back[QF_TAB];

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
char *qf_rbuf[QF_TAB];          /* Read buffer, zero before allocation. */
int qf_rlen[QF_TAB];            /* Number of valid bytes. */
int qf_rpos[QF_TAB];            /* Current read position. */
int qf_err[QF_TAB];             /* Error flag for ferror. */
int qf_eof[QF_TAB];             /* End-of-file flag for feof. */

#define QF_RBUF 1024

int qf_tmp[QF_TAB];             /* 1: remove the file on fclose (tmpfile) */
char qf_tname[QF_TAB][QF_TNAME]; /* its name */
char qf_tnbuf[QF_TNAME];        /* tmpnam(0) result */
int qf_tcount;                  /* tmpnam serial number */

extern char *realloc(char *p, int n);

/* The functions below are entered with the register convention of the library (the only mode
 * of qir68k, docs/ABI_68K.md): arguments 1 and 2 in d0/d1, the rest on the stack. Programs call them under
 * their stdio.h names directly, there are no adapters. A FILE * is written as char * here because
 * the source does not include stdio.h. */

/* A FILE handle is the address of qf_path[i]. Compare addresses directly
 * instead of assuming a particular array element size. */
/* Function: qf_index
 * Finds the table entry represented by a FILE handle.
 * Parameters: fp FILE handle.
 * Returns: Table index, or -1 when invalid. */
int qf_index(char *fp)
{
	int i;

	if (fp == 0)
		return -1;
	i = 0;
	while (i < QF_TAB) {
		if ((char *) &qf_path[i] == fp)
			return i;
		i++;
	}
	return -1;
}

/* Function: qf_init
 * Resets all stream state and opens the standard streams on paths 0-2.
 * Called once per process from _iobinit (iob.a): QCC keeps globals in the
 * module, so a module that stays in memory would see the last run's state.
 * Returns: 0. */
int qf_init(void)
{
	int i;

	for (i = 0; i < QF_TAB; i++) {
		qf_path[i] = 0;
		qf_live[i] = 0;
		qf_rbuf[i] = 0;
		qf_rlen[i] = 0;
		qf_rpos[i] = 0;
		qf_err[i] = 0;
		qf_eof[i] = 0;
		qf_back[i] = -1;
	}
	for (i = 0; i < QF_TTYS; i++) {
		qf_tty[i] = 0;
		qf_lcr[i] = 0;
	}
	for (i = 0; i < 3; i++) {
		qf_path[QF_STD + i] = i;
		qf_live[QF_STD + i] = 1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_standard_stream
 * Description: Handle of a standard stream; stdio.h defines stdin, stdout and stderr with it.
 * Parameter:   int n                                 0 stdin, 1 stdout, 2 stderr
 * Return:      int *                                 FILE handle, or 0 for any other n
 *-------------------------------------------------------------------------------------------------*/
int *q9_standard_stream(int n)
{
	if (n < 0 || n > 2)
		return 0;
	return &qf_path[QF_STD + n];
}

/* Function: qf_isterm
 * Tells whether a path is an SCF device (terminal); the answer is cached.
 * Parameters: p Q9 path number.
 * Returns: 1 for a terminal, 0 otherwise. */
int qf_isterm(int p)
{
	char opt[128];
	int t;

	if (p < 0)
		return 0;
	if (p >= QF_TTYS)
		return (_os_gs_popt(p, opt) == 0 && opt[0] == 0);
	t = qf_tty[p];
	if (t == 0) {
		t = 2;
		if (_os_gs_popt(p, opt) == 0 && opt[0] == 0)
			t = 1;
		qf_tty[p] = t;
	}
	return t == 1;
}

/* Function: qf_out
 * Writes bytes to a path. On a terminal every line end -- LF (Q9 text),
 * CR (CR text) or CR LF -- becomes CR LF; other paths get the bytes
 * unchanged.
 * Parameters: p path, buf data, n byte count.
 * Returns: Bytes of buf written (n on success), or -1 on error. */
int qf_out(int p, char *buf, int n)
{
	char tmp[160];
	int i;
	int k;
	int c;
	int cnt;
	int lcr;

	if (p < 0)
		return -1;
	if (n <= 0)
		return 0;
	if (qf_isterm(p) == 0) {
		cnt = n;
		if (_os_write(p, buf, &cnt) != 0)
			return -1;
		return cnt;
	}
	lcr = 0;
	if (p < QF_TTYS)
		lcr = qf_lcr[p];
	i = 0;
	while (i < n) {
		k = 0;
		while (i < n && k < 158) {
			c = buf[i] & 255;
			i++;
			if (c == 13 || c == 10) {
				if (c == 13 || lcr == 0) {
					tmp[k] = 13;
					tmp[k + 1] = 10;
					k = k + 2;
				}
				lcr = (c == 13);
			} else {
				tmp[k] = c;
				k++;
				lcr = 0;
			}
		}
		cnt = k;
		if (k > 0 && _os_write(p, tmp, &cnt) != 0)
			return -1;
	}
	if (p < QF_TTYS)
		qf_lcr[p] = lcr;
	return n;
}

/* Function: qf_forget
 * Drops the cached terminal state of a path (after close or reopen).
 * Parameters: p Q9 path number. */
void qf_forget(int p)
{
	if (p >= 0 && p < QF_TTYS)
		qf_tty[p] = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    clearerr
 * Description: Clear the error and end-of-file indicators of a stream.
 * Parameter:   char *fp                              stream
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void clearerr(char *fp)
{
	int i;

	i = qf_index(fp);
	if (i >= 0) {
		qf_err[i] = 0;
		qf_eof[i] = 0;
	}
}

/* Refills one per-file read buffer. */
/* Function: qf_fill
 * Fills the read buffer for an open file.
 * Parameters: i File table index.
 * Returns: Number of bytes read, or a negative error status. */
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
	/* A terminal delivers one edited, echoed line; a raw read would wait
	 * for QF_RBUF bytes without echo. */
	if (qf_isterm(qf_path[i]))
		rc = _os_readln(qf_path[i], buf, &n);
	else
		rc = _os_read(qf_path[i], buf, &n);
	if (rc != 0) {
		/* End of file is not an error; the system reports E$EOF (211). */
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
 * Function:    fopen
 * Description: Open or create a file. Modes "r", "w", "a", each optionally with "+" ("b" is
 *              ignored).
 * Parameter:   char *name                            path name
 *              char *mode                            mode string
 * Return:      char *                                FILE handle, or 0 on failure
 *-------------------------------------------------------------------------------------------------*/
char *fopen(char *name, char *mode)
{
	int i;
	int frei;
	int p;
	unsigned short pn;              /* path number as the open calls store it (16 bits) */
	int rc;
	int m;
	char fullName[256];
	int j;
	int plus;
	int am;
	long size;

	frei = -1;
	for (i = 0; i < QF_MAX; i++) {
		if (qf_live[i] == 0)
			frei = i;
	}
	if (frei < 0 || name == 0 || mode == 0)
		return 0;

	m = mode[0];
	plus = 0;
	for (j = 1; mode[j] != 0; j++) {
		if (mode[j] == '+')
			plus = 1;
	}
	am = (plus != 0) ? QF_UPDATE : ((m == 'r') ? QF_READ : QF_WRITE);
	pn = 0;
	if (m == 'r') {
		rc = _os_open(name, am, &pn);
	} else if (m == 'w' || m == 'a') {
		rc = 216;
		if (m == 'a')
			rc = _os_open(name, am, &pn);
		if (rc != 0) {
			/* I$Create rejects an existing file. C fopen("w") must
			 * truncate, so remove the old directory entry first. */
			if (m == 'w')
				_os_delete(name, QF_WRITE);
			rc = _os_create(name, am, &pn, 0x03);
		}
		/* Some some file managers do not resolve relative I$Create paths
		 * even when the process has a current data directory. Retry in
		 * /dd, the Q9 system data device, keeping the relative name. */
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
			if (m == 'w')
				_os_delete(fullName, QF_WRITE);
			rc = _os_create(fullName, am, &pn, 0x03);
		}
		p = pn;
		/* "a": start at the end (every write then extends the file as
		 * long as the program does not seek) */
		if (rc == 0 && m == 'a') {
			size = 0;
			if (_os_gs_size(p, &size) == 0)
				_os_seek(p, size);
		}
	} else {
		/* Unsupported modes fail explicitly instead of opening incorrectly. */
		return 0;
	}
	p = pn;
	if (rc != 0) {
		_q9_seterrno(rc);
		return 0;
	}
	qf_forget(p);
	qf_path[frei] = p;
	qf_live[frei] = 1;
	qf_back[frei] = -1;
	qf_rlen[frei] = 0;
	qf_rpos[frei] = 0;
	qf_err[frei] = 0;
	qf_eof[frei] = 0;
	qf_tmp[frei] = 0;
	/* Keep the buffer for reuse. qclib currently has no free-list allocator. */
	return (char *) &qf_path[frei];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fclose
 * Description: Close a stream and release its table entry; a tmpfile is removed.
 * Parameter:   char *fp                              stream
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fclose(char *fp)
{
	int i;
	int rc;

	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0)
		return -1;
	rc = _os_close(qf_path[i]);
	qf_forget(qf_path[i]);
	qf_live[i] = 0;
	qf_rlen[i] = 0;
	qf_rpos[i] = 0;
	if (qf_tmp[i] != 0) {
		_os_delete(qf_tname[i], QF_WRITE);
		qf_tmp[i] = 0;
	}
	if (rc != 0) {
		_q9_seterrno(rc);
		return -1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    freopen
 * Description: Close the stream and open a new file in the same table entry. For a standard
 *              stream the new file gets the same path number, because Q9 hands out the lowest
 *              free number and the old one was just closed.
 * Parameter:   char *name                            path name
 *              char *mode                            mode string as for fopen
 *              char *stream                          stream to reuse
 * Return:      char *                                the stream, or 0 on failure
 *-------------------------------------------------------------------------------------------------*/
char *freopen(char *name, char *mode, char *stream)
{
	char *fp;
	int i;
	int j;

	i = qf_index(stream);
	if (i < 0)
		return 0;
	if (qf_live[i] != 0) {
		_os_close(qf_path[i]);
		qf_forget(qf_path[i]);
		qf_live[i] = 0;
	}
	fp = fopen(name, mode);
	if (fp == 0)
		return 0;
	j = qf_index(fp);
	qf_path[i] = qf_path[j];
	qf_live[i] = 1;
	qf_back[i] = -1;
	qf_rlen[i] = 0;
	qf_rpos[i] = 0;
	qf_err[i] = 0;
	qf_eof[i] = 0;
	qf_live[j] = 0;
	return (char *) &qf_path[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fgetc
 * Description: Read one character from a stream (buffered like fgets); CR is returned as LF.
 * Parameter:   char *fp                              stream
 * Return:      int                                   character 0..255, or -1 at end of file or on error
 *-------------------------------------------------------------------------------------------------*/
int fgetc(char *fp)
{
	int i;
	int c;
	char *buf;

	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0)
		return -1;
	if (qf_back[i] >= 0) {
		c = qf_back[i];
		qf_back[i] = -1;
		return c;
	}
	if (qf_rpos[i] >= qf_rlen[i]) {
		if (qf_fill(i) == 0)
			return -1;
	}
	buf = qf_rbuf[i];
	c = buf[qf_rpos[i]] & 255;
	qf_rpos[i] = qf_rpos[i] + 1;
	if (c == 13)
		c = 10;
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getc
 * Description: Read one character from a stream; the same as fgetc.
 * Parameter:   char *fp                              stream
 * Return:      int                                   character 0..255, or -1
 *-------------------------------------------------------------------------------------------------*/
int getc(char *fp)
{
	return fgetc(fp);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getchar
 * Description: Read one character from stdin (which may have been reopened).
 * Parameter:   void
 * Return:      int                                   character 0..255, or -1
 *-------------------------------------------------------------------------------------------------*/
int getchar(void)
{
	return fgetc((char *) &qf_path[QF_STD]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ungetc
 * Description: Push one character back onto a stream (one character per stream).
 * Parameter:   int c                                 character; -1 (EOF) is rejected
 *              char *fp                              stream
 * Return:      int                                   the character as unsigned char, or -1
 *-------------------------------------------------------------------------------------------------*/
int ungetc(int c, char *fp)
{
	int i;

	i = qf_index(fp);
	if (i < 0 || c < 0)
		return -1;
	qf_back[i] = c & 255;
	qf_eof[i] = 0;
	return c & 255;
}

/* Return the number of complete items read, as required by C89. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fread
 * Description: Read complete items from a stream, unbuffered.
 * Parameter:   char *buf                             destination
 *              int size                              item size in bytes
 *              int n                                 item count
 *              char *fp                              stream
 * Return:      int                                   number of complete items read
 *-------------------------------------------------------------------------------------------------*/
int fread(char *buf, int size, int n, char *fp)
{
	int want;
	int got;
	int rc;
	int i;

	if (fp == 0 || buf == 0 || size <= 0 || n <= 0)
		return 0;
	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0)
		return 0;
	want = size * n;
	got = want;
	rc = _os_read(qf_path[i], buf, &got);
	if (rc != 0) {
		/* 211 is E$EOF and is not an I/O error. */
		if (rc != 211) {
			qf_err[i] = 1;
			_q9_seterrno(rc);
		}
		else
			qf_eof[i] = 1;
		return 0;
	}
	if (got <= 0)
		return 0;
	return got / size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fwrite
 * Description: Write complete items to a stream; on a terminal line ends become CR LF.
 * Parameter:   char *buf                             source
 *              int size                              item size in bytes
 *              int n                                 item count
 *              char *fp                              stream
 * Return:      int                                   number of complete items written
 *-------------------------------------------------------------------------------------------------*/
int fwrite(char *buf, int size, int n, char *fp)
{
	int want;
	int done;
	int i;

	if (fp == 0 || buf == 0 || size <= 0 || n <= 0)
		return 0;
	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0)
		return 0;
	want = size * n;
	done = qf_out(qf_path[i], buf, want);
	if (done < 0) {
		/* Remember the error so ferror can report it; callers may only inspect
		   the number of successfully written items. */
		qf_err[i] = 1;
		return 0;
	}
	if (done <= 0)
		return 0;
	return done / size;
}

/* fgets includes the line ending, reads at most n-1 bytes and always
   terminates the result with NUL. Q9 uses LF ($0a), while the reference clib
   uses CR ($0d); the difference follows from the compiler's newline
   representation. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fgets
 * Description: Read one line, including its line end, into the caller's buffer.
 * Parameter:   char *dst                             buffer
 *              int n                                 buffer size; at most n-1 bytes are read
 *              char *fp                              stream
 * Return:      char *                                dst, or 0 at end of file or on error
 *-------------------------------------------------------------------------------------------------*/
char *fgets(char *dst, int n, char *fp)
{
	int i;
	int k;
	char *buf;
	int c;

	i = qf_index(fp);
	if (dst == 0 || n <= 1 || i < 0 || qf_live[i] == 0)
		return 0;
	k = 0;
	if (qf_back[i] >= 0) {
		dst[0] = qf_back[i];
		qf_back[i] = -1;
		k = 1;
		if (dst[0] == 10) {
			dst[1] = 0;
			return dst;
		}
	}
	while (k < n - 1) {
		if (qf_rpos[i] >= qf_rlen[i]) {
			if (qf_fill(i) == 0)
				break;
		}
		buf = qf_rbuf[i];
		c = buf[qf_rpos[i]] & 255;
		qf_rpos[i] = qf_rpos[i] + 1;
		/* Text copies made with the image tools use CR line endings. Normalize them to
		   the Q9 LF convention exposed by fgets(). */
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

/* Return the stored stream error state. */
/*-------------------------------------------------------------------------------------------------
 * Function:    ferror
 * Description: Return the error indicator of a stream.
 * Parameter:   char *fp                              stream
 * Return:      int                                   non-zero after an I/O error or for an invalid stream
 *-------------------------------------------------------------------------------------------------*/
int ferror(char *fp)
{
	int i;

	i = qf_index(fp);
	if (i < 0)
		return 1;               /* An invalid stream is itself an error. */
	return qf_err[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    feof
 * Description: Return the end-of-file indicator of a stream.
 * Parameter:   char *fp                              stream
 * Return:      int                                   non-zero after a read reached the end of the file
 *-------------------------------------------------------------------------------------------------*/
int feof(char *fp)
{
	int i;

	i = qf_index(fp);
	if (i < 0)
		return 1;
	return qf_eof[i];
}

/* Derive the Q9 path number from a FILE handle. A null handle maps to
   path 2 (diagnostic output), while a closed handle maps to -1. This logic
   is duplicated in printf.c because the QCC ABI exports tc_* symbols while
   callers use the plain names. */
/* Function: qf_pathof
 * Resolves a Q9 FILE handle to its Q9 path number.
 * Parameters: fp Handle value.
 * Returns: Q9 path number, or the diagnostic path for null. */
int qf_pathof(int fp)
{
	int i;

	if (fp == 0)
		return 2;
	i = qf_index((char *) fp);
	if (i < 0 || qf_live[i] == 0)
		return -1;
	return qf_path[i];
}

/* C89 requires fputc to return the written character, not zero. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fputc
 * Description: Write one character to a stream.
 * Parameter:   int c                                 character
 *              char *fp                              stream
 * Return:      int                                   the character as unsigned char, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fputc(int c, char *fp)
{
	char eins[4];

	eins[0] = c;
	if (qf_out(qf_pathof((int) fp), eins, 1) < 0)
		return -1;
	return c & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    putc
 * Description: Write one character to a stream; the same as fputc.
 * Parameter:   int c                                 character
 *              char *fp                              stream
 * Return:      int                                   the character as unsigned char, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int putc(int c, char *fp)
{
	return fputc(c, fp);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    putchar
 * Description: Write one character to stdout (which may have been reopened).
 * Parameter:   int c                                 character
 * Return:      int                                   the character as unsigned char, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int putchar(int c)
{
	return fputc(c, (char *) &qf_path[QF_STD + 1]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fputs
 * Description: Write a string to a stream without a line end.
 * Parameter:   char *s                               string
 *              char *fp                              stream
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fputs(char *s, char *fp)
{
	int n;

	if (s == 0)
		return -1;
	n = 0;
	while (s[n] != 0)
		n++;
	if (n == 0)
		return 0;
	if (qf_out(qf_pathof((int) fp), s, n) < 0)
		return -1;
	return 0;
}

/* puts appends LF ($0a), matching qclib printf output and Q9 text files. */
/*-------------------------------------------------------------------------------------------------
 * Function:    puts
 * Description: Write a string and a line end (LF) to stdout.
 * Parameter:   char *s                               string
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
int puts(char *s)
{
	char nl[2];
	int n;
	int p;

	if (s == 0)
		return -1;
	p = qf_pathof((int) &qf_path[QF_STD + 1]);
	n = 0;
	while (s[n] != 0)
		n++;
	if (n > 0 && qf_out(p, s, n) < 0)
		return -1;
	nl[0] = 10;
	if (qf_out(p, nl, 1) < 0)
		return -1;
	return 0;
}

/*===========================================================================
 * File position (2026-11-18, cla)
 *===========================================================================*/

/* Function: qf_drop
 * Forgets buffered input and pushback of a stream (before a seek).
 * Parameters: i table index. */
void qf_drop(int i)
{
	qf_rlen[i] = 0;
	qf_rpos[i] = 0;
	qf_back[i] = -1;
	qf_eof[i] = 0;
}

/* Function: qf_tellpos
 * Logical position of a stream: the path position minus the bytes still
 * in the read buffer and a pushed-back character.
 * Parameters: i table index.
 * Returns: Position, or -1 (e.g. a terminal or pipe). */
long qf_tellpos(int i)
{
	long pos;

	pos = 0;
	if (_os_gs_pos(qf_path[i], &pos) != 0)
		return -1;
	pos = pos - (long)(qf_rlen[i] - qf_rpos[i]);
	if (qf_back[i] >= 0)
		pos = pos - 1;
	if (pos < 0)
		pos = 0;
	return pos;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fseek
 * Description: Set the position of a stream; buffered input and a pushed-back character are
 *              dropped.
 * Parameter:   char *fp                              stream
 *              long offset                           offset from the origin
 *              int whence                            origin: SEEK_SET 0, SEEK_CUR 1, SEEK_END 2
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fseek(char *fp, long offset, int whence)
{
	int i;
	long base;
	long size;

	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0)
		return -1;
	base = 0;
	if (whence == 1) {
		base = qf_tellpos(i);
		if (base < 0)
			return -1;
	} else if (whence == 2) {
		size = 0;
		if (_os_gs_size(qf_path[i], &size) != 0)
			return -1;
		base = size;
	} else if (whence != 0) {
		return -1;
	}
	base = base + offset;
	if (base < 0)
		return -1;
	qf_drop(i);
	if (_os_seek(qf_path[i], base) != 0)
		return -1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ftell
 * Description: Return the logical position of a stream.
 * Parameter:   char *fp                              stream
 * Return:      long                                  position, or -1 (for example on a terminal)
 *-------------------------------------------------------------------------------------------------*/
long ftell(char *fp)
{
	int i;

	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0)
		return -1;
	return qf_tellpos(i);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rewind
 * Description: Set a stream to its start and clear its error indicator.
 * Parameter:   char *fp                              stream
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void rewind(char *fp)
{
	int i;

	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0)
		return;
	qf_drop(i);
	qf_err[i] = 0;
	_os_seek(qf_path[i], 0L);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fgetpos
 * Description: Store the position of a stream; fpos_t is a long.
 * Parameter:   char *fp                              stream
 *              long *pp                              receives the position
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fgetpos(char *fp, long *pp)
{
	int i;
	long pos;

	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0 || pp == 0)
		return -1;
	pos = qf_tellpos(i);
	if (pos < 0)
		return -1;
	*pp = pos;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fsetpos
 * Description: Set the position of a stream to a value stored by fgetpos.
 * Parameter:   char *fp                              stream
 *              long *pp                              position
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fsetpos(char *fp, long *pp)
{
	int i;

	i = qf_index(fp);
	if (i < 0 || qf_live[i] == 0 || pp == 0)
		return -1;
	qf_drop(i);
	if (_os_seek(qf_path[i], *pp) != 0)
		return -1;
	return 0;
}

/* Function: qf_putnum
 * Appends a decimal number to a name.
 * Parameters: d name; n position; v value (>= 0).
 * Returns: New position. */
int qf_putnum(char *d, int n, long v)
{
	char t[12];
	int k;

	k = 0;
	if (v == 0) {
		t[0] = '0';
		k = 1;
	}
	while (v > 0 && k < 11) {
		t[k] = (char)('0' + (int)(v % 10));
		v = v / 10;
		k++;
	}
	while (k > 0) {
		k--;
		d[n] = t[k];
		n++;
	}
	d[n] = 0;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    tmpnam
 * Description: Make a file name "/dd/TMP/t<pid>_<n>" that differs on every call.
 * Parameter:   char *d                               buffer of at least L_tmpnam bytes, or 0
 * Return:      char *                                the name (in an own buffer when d is 0)
 *-------------------------------------------------------------------------------------------------*/
char *tmpnam(char *d)
{
	int n;

	if (d == 0)
		d = qf_tnbuf;
	d[0] = '/';
	d[1] = 'd';
	d[2] = 'd';
	d[3] = '/';
	d[4] = 'T';
	d[5] = 'M';
	d[6] = 'P';
	d[7] = '/';
	d[8] = 't';
	n = qf_putnum(d, 9, (long)_q9_pid());
	d[n] = '_';
	qf_tcount = qf_tcount + 1;
	qf_putnum(d, n + 1, (long)qf_tcount);
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    tmpfile
 * Description: Open a new temporary file with mode "w+"; fclose removes it again.
 * Parameter:   void
 * Return:      char *                                FILE handle, or 0 on failure
 *-------------------------------------------------------------------------------------------------*/
char *tmpfile(void)
{
	char name[QF_TNAME];
	char *fp;
	int i;
	int k;

	tmpnam(name);
	fp = fopen(name, "w+");
	if (fp == 0)
		return 0;
	i = qf_index(fp);
	for (k = 0; k < QF_TNAME; k++)
		qf_tname[i][k] = name[k];
	qf_tmp[i] = 1;
	return fp;
}
