/*****************************************************************************
 * File:        extra_env.c
 * Description: Process environment for qclib: environ from the argv block
 *              of the parent, getenv, and system() through the q9sh shell.
 * Owner:       afoe, cla
 * Version:     1.2
 * Date:        2026-12-06
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-18  cla   Created (plan K, environment group); before,
 *                         getenv always reported "unset" and system()
 *                         failed.
 *   2   2026-12-06  ada   Built with -regabi: getenv and system with
 *                         ordinary prototypes; their adapters in
 *                         extra_env.a and extra_system.a removed.
 *   3   2026-12-06  cla   Note on the convention updated: -regabi is gone,
 *                         the register convention is the only mode.
 *
 * Notes:
 *   - The argv block is the F$Fork parameter form used by the bash 1.12
 *     port, login/su/sysgo/q9sh (userland lib/q9param.c):
 *       args\0\r  env1 env2 ...\0  [pad] $FC $00 L name\0 [pad] \r
 *       tables: 0, [0], arg offsets 2..n, 0, env offsets, 0
 *     It is recognised by an even size, a zero last long and the $FC $00
 *     marker whose offset L points just behind itself.
 *   - The environment strings are made NUL-terminated in place (the blank
 *     in front of each string becomes a NUL, as the bash reader does).
 *   - system() forks q9sh with the command as its parameter, passes the
 *     environment on and returns the exit status (system error code). The
 *     shell must be in memory or in the execution directory.
 *   - Register convention: getenv and system are called directly; _initarg
 *     in extra_env.a calls qe_init.
 *   - No C globals here: qclib C globals live in the module and are shared
 *     by all processes of a program. The environment vector and the
 *     parameter buffer are per-process vsect storage of the adapters
 *     (_q9_envvec, _q9_parbuf).
 *****************************************************************************/

/* extra_env.a */
extern char *_q9_parblk(long *size);
extern void _q9_setenvp(char **vec);
extern char **_q9_envvec(void);
/* extra_system.a */
extern char *_q9_parbuf(void);
/* q9call.a */
extern int _os_fork(int typelang, long addmem, long paramsize, int numpaths,
                    int priority, char *name, char *params);
extern int _os_wait(int *status);

#define QE_MAX      64          /* environment strings (vsect: 65 slots) */
#define QE_PAR      2048        /* parameter block of system() (vsect) */
#define QE_WORDS    32          /* argument words of system() */

/* Function: qe_long
 * Reads a big-endian long from any address.
 * Parameters: p address.
 * Returns: The value. */
long qe_long(unsigned char *p)
{
	return ((long)p[0] << 24) | ((long)p[1] << 16) | ((long)p[2] << 8) |
	       (long)p[3];
}

/* Function: qe_marker
 * Looks for the $FC $00 L marker of the argv block in front of a position.
 * Parameters: p block; end search limit (first table byte).
 * Returns: 1 if found, 0 if not. */
int qe_marker(unsigned char *p, long end)
{
	long x;

	for (x = 0; x + 6 <= end; x = x + 2) {
		if (p[x] == 0xFC && p[x + 1] == 0 && qe_long(p + x + 2) == x + 6)
			return 1;
	}
	return 0;
}

/* Function: qe_init
 * Builds environ from the own parameter area (called by _initarg before
 * main). Without an argv block environ stays empty.
 * Returns: Nothing. */
void qe_init(void)
{
	unsigned char *p;
	char **v;
	long c;
	long n;
	long i;
	long j;
	long k;
	long off;

	v = _q9_envvec();
	c = 0;
	v[0] = 0;
	n = 0;
	p = (unsigned char *)_q9_parblk(&n);
	if (p != 0 && n >= 12 && (n & 1) == 0 && qe_long(p + n - 4) == 0) {
		i = n - 8;              /* last env offset, or end of the args */
		j = i;
		while (j >= 0 && qe_long(p + j) != 0)
			j = j - 4;
		if (j >= 0 && qe_marker(p, j) != 0) {
			for (k = j + 4; k <= i && c < QE_MAX; k = k + 4) {
				off = qe_long(p + k);
				if (off <= 0 || off >= j)
					break;
				if (p[off - 1] == ' ')
					p[off - 1] = 0;
				v[c] = (char *)(p + off);
				c = c + 1;
			}
			v[c] = 0;
		}
	}
	_q9_setenvp(v);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getenv
 * Description: Value of an environment variable.
 * Parameter:   char *name                            variable name
 * Return:      char *                                the value, or 0 if the variable is not set
 *-------------------------------------------------------------------------------------------------*/
char *getenv(char *name)
{
	char *e;
	char **v;
	long i;
	long k;

	if (name == 0)
		return 0;
	v = _q9_envvec();
	for (i = 0; v[i] != 0; i = i + 1) {
		e = v[i];
		k = 0;
		while (name[k] != 0 && e[k] == name[k])
			k = k + 1;
		if (name[k] == 0 && e[k] == '=')
			return e + k + 1;
	}
	return 0;
}

/* Function: qe_put
 * Appends a string (without NUL) to the parameter block.
 * Parameters: b block; n position; s string.
 * Returns: New position. */
long qe_put(char *b, long n, char *s)
{
	while (*s != 0) {
		b[n] = *s;
		n = n + 1;
		s = s + 1;
	}
	return n;
}

/* Function: qe_putl
 * Appends a big-endian long to the parameter block.
 * Parameters: b block; n position; v value.
 * Returns: New position. */
long qe_putl(char *b, long n, long v)
{
	b[n] = (char)(v >> 24);
	b[n + 1] = (char)(v >> 16);
	b[n + 2] = (char)(v >> 8);
	b[n + 3] = (char)v;
	return n + 4;
}

/* Function: qe_mkparam
 * Builds an argv block (same layout as userland lib/q9param.c) with the
 * current environment.
 * Parameters: prog program name; args command line (words split at
 *             blanks); qe_par output buffer (QE_PAR bytes).
 * Returns: Length in qe_par, or -1 if it does not fit. */
long qe_mkparam(char *prog, char *args, char *qe_par)
{
	long woff[QE_WORDS];
	long eoff[QE_MAX];
	char **v;
	long ne;
	long nw;
	long n;
	long i;
	long need;
	char *p;

	v = _q9_envvec();
	ne = 0;
	while (v[ne] != 0)
		ne = ne + 1;
	need = 64 + 4 * (QE_WORDS + QE_MAX);
	for (p = args; *p != 0; p = p + 1)
		need = need + 1;
	for (i = 0; i < ne; i = i + 1)
		for (p = v[i]; *p != 0; p = p + 1)
			need = need + 1;
	need = need + ne;
	if (need > QE_PAR)
		return -1;
	n = 0;
	nw = 0;
	p = args;
	for (;;) {
		while (*p == ' ')
			p = p + 1;
		if (*p == 0 || *p == 13)
			break;
		if (nw == QE_WORDS)
			return -1;
		if (nw > 0) {
			qe_par[n] = ' ';
			n = n + 1;
		}
		woff[nw] = n;
		nw = nw + 1;
		while (*p != 0 && *p != ' ' && *p != 13) {
			qe_par[n] = *p;
			n = n + 1;
			p = p + 1;
		}
	}
	if (nw > 0) {
		qe_par[n] = 0;
		n = n + 1;
	}
	qe_par[n] = 13;
	n = n + 1;
	for (i = 0; i < ne; i = i + 1) {
		if (i > 0) {
			qe_par[n] = ' ';
			n = n + 1;
		}
		eoff[i] = n;
		n = qe_put(qe_par, n, v[i]);
	}
	qe_par[n] = 0;
	n = n + 1;
	if ((n & 1) != 0) {
		qe_par[n] = 0;
		n = n + 1;
	}
	qe_par[n] = (char)0xFC;
	qe_par[n + 1] = 0;
	n = qe_putl(qe_par, n + 2, n + 6);
	n = qe_put(qe_par, n, prog);
	qe_par[n] = 0;
	n = n + 1;
	while ((n & 3) != 3) {
		qe_par[n] = 0;
		n = n + 1;
	}
	qe_par[n] = 13;
	n = n + 1;
	n = qe_putl(qe_par, n, 0);
	if (nw > 0)
		n = qe_putl(qe_par, n, 0);
	for (i = 1; i < nw; i = i + 1)
		n = qe_putl(qe_par, n, woff[i]);
	n = qe_putl(qe_par, n, 0);
	for (i = 0; i < ne; i = i + 1)
		n = qe_putl(qe_par, n, eoff[i]);
	n = qe_putl(qe_par, n, 0);
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    system
 * Description: Run a command line through q9sh and wait for it.
 * Parameter:   char *cmd                             command line, or 0 to ask whether a shell exists
 * Return:      int                                   exit status of the shell, 1 for a null command, -1 if the shell could not be started
 *-------------------------------------------------------------------------------------------------*/
int system(char *cmd)
{
	char *par;
	long n;
	int pid;
	int got;
	int st;

	if (cmd == 0)
		return 1;
	par = _q9_parbuf();
	n = qe_mkparam("q9sh", cmd, par);
	if (n < 0)
		return -1;
	pid = _os_fork(0, 0L, n, 3, 0, "q9sh", par);
	if (pid <= 0)
		return -1;
	for (;;) {
		st = 0;
		got = _os_wait(&st);
		if (got < 0)
			return -1;
		if (got == pid)
			return st;
	}
}
