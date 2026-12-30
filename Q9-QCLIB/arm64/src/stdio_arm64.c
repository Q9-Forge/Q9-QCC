/*-------------------------------------------------------------------------------------------------
 * File:        stdio_arm64.c
 *
 * Description: Q9-OS ARM64 stdio implementation for Q9-QCLIB/arm64. Implements
 *              q9_standard_stream(0/1/2) per Q9-DEFS/include/stdio.h and maps FILE* streams onto
 *              Q9-OS ARM64 I/O system calls (Q9A_I_OPEN, Q9A_I_CREATE, Q9A_I_READ, Q9A_I_WRITE,
 *              Q9A_I_SEEK, Q9A_I_CLOSE).
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial ARM64 stdio runtime                                              | agy
 * 26-12-03| 0.11| fread/fwrite split blocks into calls of at most Q9A_IO_MAX bytes        | ada
 * 26-12-04| 0.12| printf: flags, * width/precision, hh h ll, e f g, 64-bit and %p digits   | ada
 * 26-12-04| 0.13| tmpfile: placeholder returning NULL, as in the 68k library              | ada
 * 26-12-05| 0.14| LP64: %l, %z, %t, %j read 64-bit values; long long and double read with  | cla
 *         |     | va_arg (AAPCS64 va_list), no raw-slot workaround (KNOWN_BUGS 33)         |
 * 26-12-05| 0.15| vfprintf, vprintf, vsprintf                                              | cla
 * 26-12-07| 0.16| Add bounded snprintf and vsnprintf output                         | lucy
 * 26-12-07| 0.17| q9_va_copy for the C99 va_copy of stdarg.h                               | ada
 * 26-12-08| 0.18| va_copy blocks are taken from a free list and released by q9_va_end      | ada
 * 26-12-30| 0.19| fwrite: \n returns to the left margin on a terminal (CR before LF)        | cla
 * 26-12-30| 0.20| fwrite: \t fills up to the next tab stop on a terminal                    | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int q9a_svc2(int code, int a, int b);
extern int q9a_svc2_pi(int code, const void *a, int b);
extern int q9a_svc3_pii(int code, const void *a, int b, int c);
extern int q9a_svc3_ipi(int code, int a, const void *b, int c);
extern int q9a_svc4_iipi(int code, int a, int b, void *c, int d);

#define Q9A_I_CREATE     0x83
#define Q9A_I_OPEN       0x84
#define Q9A_I_DELETE     0x87
#define Q9A_I_SEEK       0x88
#define Q9A_I_READ       0x89
#define Q9A_I_WRITE      0x8A
#define Q9A_I_GETSTT     0x8D
#define Q9A_I_CLOSE      0x8F
#define Q9A_SS_SIZE      2
#define Q9A_SS_PATHOPT   0     /* path options of a terminal; fails for files and pipes */
#define Q9A_POPT_SIZE    560
#define Q9A_POPT_ALF     529   /* offset of pd_alf: the terminal adds a line feed to a CR */
#define Q9A_POPT_TABCH   522   /* offset of pd_tabch: the tab character, 0 = shown by the device */
#define Q9A_POPT_TABSIZ  534   /* offset of pd_tabsiz: distance of the tab stops */
#define Q9A_PERM_DEFAULT 0x113

#define Q9A_MAX_FILES    16
#define Q9A_IO_MAX       4096  /* the kernel rejects a larger read or write (E$Param) */

struct q9a_file {
	int used;
	int path;
	int eof;
	int err;
	int ungot;
	int has_ungot;
	int after_cr;          /* the last byte written was a CR */
	int column;            /* column after the last byte written, for tab stops */
	long pos;
};

static struct q9a_file q9a_files[Q9A_MAX_FILES];
static int q9a_stdio_inited = 0;

static void q9a_stdio_init(void) {
	int i;
	if (q9a_stdio_inited) return;
	for (i = 0; i < Q9A_MAX_FILES; i++) {
		q9a_files[i].used = 0;
		q9a_files[i].path = -1;
		q9a_files[i].eof = 0;
		q9a_files[i].err = 0;
		q9a_files[i].ungot = 0;
		q9a_files[i].has_ungot = 0;
		q9a_files[i].after_cr = 0;
		q9a_files[i].column = 0;
		q9a_files[i].pos = 0;
	}
	/* Standard paths 0 (stdin), 1 (stdout), 2 (stderr) */
	q9a_files[0].used = 1; q9a_files[0].path = 0;
	q9a_files[1].used = 1; q9a_files[1].path = 1;
	q9a_files[2].used = 1; q9a_files[2].path = 2;
	q9a_stdio_inited = 1;
}

FILE *q9_standard_stream(int which) {
	q9a_stdio_init();
	if (which < 0 || which > 2) return NULL;
	return (FILE *)&q9a_files[which];
}

FILE *fopen(const char *name, const char *mode) {
	int i;
	int slot;
	int is_write;
	int is_append;
	int is_plus;
	int qmode;
	int fd;

	q9a_stdio_init();
	if (name == NULL || mode == NULL) return NULL;
	slot = -1;
	for (i = 3; i < Q9A_MAX_FILES; i++) {
		if (!q9a_files[i].used) { slot = i; break; }
	}
	if (slot < 0) return NULL;

	is_write = (mode[0] == 'w');
	is_append = (mode[0] == 'a');
	is_plus = (strchr(mode, '+') != NULL);
	qmode = 1; /* read */
	if (is_write || is_append) qmode = is_plus ? 3 : 2;
	else if (is_plus) qmode = 3;

	if (is_write) {
		fd = q9a_svc3_pii(Q9A_I_CREATE, name, qmode, Q9A_PERM_DEFAULT);
	} else if (is_append) {
		fd = q9a_svc2_pi(Q9A_I_OPEN, name, qmode);
		if (fd < 0) {
			fd = q9a_svc3_pii(Q9A_I_CREATE, name, qmode, Q9A_PERM_DEFAULT);
		} else {
			int sz = q9a_svc2(Q9A_I_GETSTT, fd, Q9A_SS_SIZE);
			if (sz > 0) q9a_svc2(Q9A_I_SEEK, fd, sz);
		}
	} else {
		fd = q9a_svc2_pi(Q9A_I_OPEN, name, qmode);
	}
	if (fd < 0) return NULL;

	q9a_files[slot].used = 1;
	q9a_files[slot].path = fd;
	q9a_files[slot].eof = 0;
	q9a_files[slot].err = 0;
	q9a_files[slot].ungot = 0;
	q9a_files[slot].has_ungot = 0;
	q9a_files[slot].after_cr = 0;
	q9a_files[slot].column = 0;
	q9a_files[slot].pos = 0;
	return (FILE *)&q9a_files[slot];
}

int fclose(FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	int r;
	if (f == NULL || !f->used) return EOF;
	r = q9a_svc2(Q9A_I_CLOSE, f->path, 0);
	f->used = 0;
	f->path = -1;
	return r < 0 ? EOF : 0;
}

size_t fread(void *buf, size_t size, size_t count, FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	size_t total = size * count;
	char *dst = (char *)buf;
	size_t done = 0;
	int n;

	if (f == NULL || !f->used || total == 0) return 0;
	if (f == &q9a_files[0]) {              /* Enter was typed: output starts at the left margin */
		q9a_files[1].column = 0;
		q9a_files[2].column = 0;
	}
	if (f->has_ungot) {
		dst[0] = (char)f->ungot;
		f->has_ungot = 0;
		done = 1;
		f->pos++;
	}
	while (done < total) {
		size_t part = total - done > Q9A_IO_MAX ? Q9A_IO_MAX : total - done;
		n = q9a_svc3_ipi(Q9A_I_READ, f->path, dst + done, (int)part);
		if (n <= 0) {
			f->eof = 1;
			break;
		}
		done += (size_t)n;
		f->pos += (long)n;
		if ((size_t)n < part) break;   /* short read: no more data available now */
	}
	return size > 0 ? (done / size) : 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_terminal
 * Description: Check if the library prepares text for a terminal: a line feed needs a carriage
 *              return in front, a tab becomes spaces. Only a terminal that also adds line feeds
 *              itself (pd_alf) wants that. A program that controls the screen turns pd_alf off
 *              and gets its bytes unchanged. Files and pipes always do.
 * Parameter:   int path                              open path
 *              int *tab_size                         distance of the tab stops, 0 = keep tabs
 * Return:      int                                   1 for such a terminal
 *-------------------------------------------------------------------------------------------------*/
static int q9a_terminal(int path, int *tab_size) {
	static unsigned char options[Q9A_POPT_SIZE];
	*tab_size = 0;
	if (q9a_svc4_iipi(Q9A_I_GETSTT, path, Q9A_SS_PATHOPT, options, Q9A_POPT_SIZE) < 0) return 0;
	if (options[Q9A_POPT_ALF] == 0) return 0;
	if (options[Q9A_POPT_TABCH] == '\t') *tab_size = options[Q9A_POPT_TABSIZ];
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_advance
 * Description: Column after some text. A UTF-8 character takes one column.
 * Parameter:   int column                            column before the text
 *              const char *src                       text
 *              size_t total                          number of bytes
 * Return:      int                                   column after the text
 *-------------------------------------------------------------------------------------------------*/
static int q9a_advance(int column, const char *src, size_t total) {
	size_t i;
	for (i = 0; i < total; i++) {
		if (src[i] == '\r' || src[i] == '\n') column = 0;
		else if (src[i] == '\b') {
			if (column > 0) column--;
		}
		else if ((src[i] & 0xC0) != 0x80) column++;
	}
	return column;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_put
 * Description: Write bytes unchanged, in calls the kernel accepts. Sets the error flag.
 * Parameter:   struct q9a_file *f                    open file
 *              const char *src                       bytes
 *              size_t total                          number of bytes
 * Return:      size_t                                bytes written
 *-------------------------------------------------------------------------------------------------*/
static size_t q9a_put(struct q9a_file *f, const char *src, size_t total) {
	size_t done = 0;
	int n;
	while (done < total) {
		size_t part = total - done > Q9A_IO_MAX ? Q9A_IO_MAX : total - done;
		n = q9a_svc3_ipi(Q9A_I_WRITE, f->path, src + done, (int)part);
		if (n < 0) {
			f->err = 1;
			break;
		}
		done += (size_t)n;
		f->pos += (long)n;
		if ((size_t)n < part) break;
	}
	return done;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_put_tab
 * Description: Write spaces up to the next tab stop.
 * Parameter:   struct q9a_file *f                    open file
 *              int tab_size                          distance of the tab stops, 1 to 255
 * Return:      int                                   1 if all spaces were written
 *-------------------------------------------------------------------------------------------------*/
static int q9a_put_tab(struct q9a_file *f, int tab_size) {
	char spaces[256];
	int width = tab_size - f->column % tab_size;
	memset(spaces, ' ', (size_t)width);
	f->column += width;
	return q9a_put(f, spaces, (size_t)width) == (size_t)width;
}

size_t fwrite(const void *buf, size_t size, size_t count, FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	size_t total = size * count;
	const char *src = (const char *)buf;
	size_t done = 0;
	size_t end;
	size_t n;
	int after_cr;
	int tab_size;
	if (f == NULL || !f->used || total == 0) return 0;
	after_cr = f->after_cr;
	f->after_cr = src[total - 1] == '\r';
	if ((memchr(src, '\n', total) == NULL && memchr(src, '\t', total) == NULL) ||
	    !q9a_terminal(f->path, &tab_size)) {
		f->column = q9a_advance(f->column, src, total);
		return q9a_put(f, src, total) / size;
	}
	while (done < total) {
		end = done;
		while (end < total && src[end] != '\n' && (src[end] != '\t' || tab_size == 0)) end++;
		if (end > done) {
			after_cr = src[end - 1] == '\r';
			f->column = q9a_advance(f->column, src + done, end - done);
			n = q9a_put(f, src + done, end - done);
			done += n;
			if (done < end) break;
		}
		if (end < total) {
			if (src[end] == '\t') n = (size_t)q9a_put_tab(f, tab_size);
			else {
				if (after_cr) n = q9a_put(f, "\n", 1);
				else n = q9a_put(f, "\r\n", 2) / 2;
				f->column = 0;
			}
			if (n == 0) break;
			done++;
			after_cr = 0;
		}
	}
	return done / size;
}

int fgetc(FILE *fp) {
	unsigned char ch;
	if (fread(&ch, 1, 1, fp) != 1) return EOF;
	return (int)ch;
}

int getc(FILE *fp) { return fgetc(fp); }
int getchar(void) { return fgetc(stdin); }

int ungetc(int c, FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	if (f == NULL || c == EOF) return EOF;
	f->ungot = c & 0xFF;
	f->has_ungot = 1;
	f->eof = 0;
	return c & 0xFF;
}

int fputc(int c, FILE *fp) {
	unsigned char ch = (unsigned char)c;
	if (fwrite(&ch, 1, 1, fp) != 1) return EOF;
	return (int)ch;
}

int putc(int c, FILE *fp) { return fputc(c, fp); }
int putchar(int c) { return fputc(c, stdout); }
void tc_putchar(int c) { fputc(c, stdout); }

int fputs(const char *s, FILE *fp) {
	size_t n;
	if (s == NULL) return EOF;
	n = strlen(s);
	if (n == 0) return 0;
	return fwrite(s, 1, n, fp) == n ? 0 : EOF;
}

int puts(const char *s) {
	if (fputs(s, stdout) == EOF) return EOF;
	return fputc('\n', stdout) == EOF ? EOF : 0;
}

char *fgets(char *s, int n, FILE *fp) {
	int i = 0;
	int c;
	if (s == NULL || n <= 0) return NULL;
	while (i < n - 1) {
		c = fgetc(fp);
		if (c == EOF) {
			if (i == 0) return NULL;
			break;
		}
		s[i++] = (char)c;
		if (c == '\n' || c == '\r') break;
	}
	s[i] = '\0';
	return s;
}

int feof(FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	return f != NULL ? f->eof : 1;
}

int ferror(FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	return f != NULL ? f->err : 1;
}

void clearerr(FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	if (f != NULL) { f->eof = 0; f->err = 0; }
}

int fflush(FILE *fp) {
	(void)fp;
	return 0;
}

int fseek(FILE *fp, long offset, int whence) {
	struct q9a_file *f = (struct q9a_file *)fp;
	long target = offset;
	if (f == NULL || !f->used) return -1;
	if (whence == SEEK_CUR) {
		target = f->pos + offset;
	} else if (whence == SEEK_END) {
		int sz = q9a_svc2(Q9A_I_GETSTT, f->path, Q9A_SS_SIZE);
		if (sz < 0) return -1;
		target = (long)sz + offset;
	}
	if (target < 0) return -1;
	if (q9a_svc2(Q9A_I_SEEK, f->path, (int)target) < 0) return -1;
	f->pos = target;
	f->eof = 0;
	f->has_ungot = 0;
	return 0;
}

long ftell(FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	return (f != NULL && f->used) ? f->pos : -1L;
}

void rewind(FILE *fp) {
	fseek(fp, 0L, SEEK_SET);
	clearerr(fp);
}

int remove(const char *name) {
	return q9a_svc2_pi(Q9A_I_DELETE, name, 0) < 0 ? -1 : 0;
}

void perror(const char *s) {
	if (s != NULL && s[0] != '\0') {
		fputs(s, stderr);
		fputs(": ", stderr);
	}
	fputs("I/O error\n", stderr);
}

/* Minimal printf/fprintf/sprintf core supporting %d, %i, %u, %x, %X, %o, %c, %s, %p, %%. */
/* ================================================================ Formatted output (printf) */
#define FMT_LEFT        1                 /* '-': pad on the right */
#define FMT_PLUS        2                 /* '+': sign for positive numbers */
#define FMT_SPACE       4                 /* ' ': blank for positive numbers */
#define FMT_ZERO        8                 /* '0': pad with zeros after sign and prefix */
#define FMT_ALT         16                /* '#': 0 / 0x prefix, keep point and zeros of %g */
#define FMT_LEN_NONE    0                 /* no length letter: int */
#define FMT_LEN_CHAR    1                 /* hh */
#define FMT_LEN_SHORT   2                 /* h */
#define FMT_LEN_LLONG   3                 /* l, ll, z, t, j: 64 bits (LP64) */
#define FMT_NUM_LEN     96                /* longest number text */
#define FMT_PREC_NONE   (-1)
#define FMT_PREC_DOUBLE 6                 /* default precision of %e %f %g */
#define FMT_PREC_MAX    40                /* more decimals than a double holds */
#define FMT_FIXED_MAX   1e40              /* %f above: written in %e style (FMT_NUM_LEN) */
#define FMT_G_EXP_MIN   (-4)              /* %g switches to %e below 10^-4 */
#define FMT_EXP_DIGITS  2                 /* at least two exponent digits */
#define FMT_OCT         8
#define FMT_DEC         10
#define FMT_HEX         16
#define FMT_TEN         10.0
#define FMT_HALF        0.5
#define FMT_EXACT_MAX   1e15              /* below, a scaled double holds its digits exactly */
#define FMT_BYTE_MASK   0xff
#define FMT_SHORT_MASK  0xffff
#define FMT_SHORT_SIGN  0x8000
#define FMT_SHORT_RANGE 0x10000
#define FMT_CHAR_SIGN   0x80
#define FMT_CHAR_RANGE  0x100
/* Bit that a signed shift right copies; clearing it makes the shift logical. QCC has no
   unsigned long long (KNOWN_BUGS 20), so 64-bit magnitudes are long long read as unsigned. */
#define FMT_NO_SIGN     (~(((long long)1) << 63))

static int q9a_fmt_emit(FILE *fp, char **bufp, char *base, size_t size,
			size_t *stored, int c) {
	if (fp != NULL) {
		fputc(c, fp);
	} else if (bufp != NULL && base != NULL && size != 0 && *stored < size - 1) {
		base[*stored] = (char)c;
		*stored = *stored + 1;
		*bufp = base + *stored;
	}
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_pad
 * Description: Emit a character n times.
 * Parameter:   FILE *fp / char **bufp                 destination (stream or string)
 *              int c                                 character
 *              int n                                 count (none if <= 0)
 * Return:      int                                   characters emitted
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_pad(FILE *fp, char **bufp, char *base, size_t size,
		       size_t *stored, int c, int n) {
	int out = 0;
	while (n > 0) {
		out = out + q9a_fmt_emit(fp, bufp, base, size, stored, c);
		n = n - 1;
	}
	return out;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_field
 * Description: Emit one converted field: blanks (right-aligned), prefix (sign, 0x), zero fill
 *              (flag 0), extra zeros (integer precision), body, blanks (flag -).
 * Parameter:   FILE *fp / char **bufp                 destination
 *              const char *prefix                    sign and base prefix, may be ""
 *              const char *body                      digits or text
 *              int len                               length of body
 *              int width                             minimum field width
 *              int flags                             FMT_* flags
 *              int zeros                             zeros before the body
 * Return:      int                                   characters emitted
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_field(FILE *fp, char **bufp, char *base, size_t size,
			  size_t *stored, const char *prefix, const char *body,
			  int len, int width, int flags, int zeros) {
	int plen = (int)strlen(prefix);
	int fill = width - plen - len - zeros;
	int out = 0;
	int i;
	if (fill < 0) fill = 0;
	if ((flags & FMT_LEFT) == 0 && (flags & FMT_ZERO) == 0) out = out + q9a_fmt_pad(fp, bufp, base, size, stored, ' ', fill);
	for (i = 0; i < plen; i++) out = out + q9a_fmt_emit(fp, bufp, base, size, stored, prefix[i] & FMT_BYTE_MASK);
	if ((flags & FMT_LEFT) == 0 && (flags & FMT_ZERO) != 0) out = out + q9a_fmt_pad(fp, bufp, base, size, stored, '0', fill);
	out = out + q9a_fmt_pad(fp, bufp, base, size, stored, '0', zeros);
	for (i = 0; i < len; i++) out = out + q9a_fmt_emit(fp, bufp, base, size, stored, body[i] & FMT_BYTE_MASK);
	if ((flags & FMT_LEFT) != 0) out = out + q9a_fmt_pad(fp, bufp, base, size, stored, ' ', fill);
	return out;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_u64
 * Description: Digits of v read as an unsigned 64-bit number, most significant first. A
 *              division by 10 starts with a logical shift right by one ((v / 2) / 5 = v / 10).
 * Parameter:   char *out                             receives the digits (no terminator)
 *              const long long *pv                   value, read as unsigned (by pointer: a
 *                                                    long long parameter would make QCC define
 *                                                    __llArg_* here, KNOWN_BUGS 32)
 *              int base                              8, 10 or 16
 *              int upper                             1: A-F instead of a-f
 * Return:      int                                   number of digits (0 for v == 0)
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_u64(char *out, const long long *pv, int base, int upper) {
	char tmp[FMT_NUM_LEN];
	const char *digits = "0123456789abcdef";
	int len = 0;
	int n = 0;
	long long v = *pv;
	long long q;
	if (upper != 0) digits = "0123456789ABCDEF";
	while (v != 0) {
		if (base == FMT_DEC) {
			q = ((v >> 1) & FMT_NO_SIGN) / (FMT_DEC / 2);
			tmp[len] = digits[(int)(v - q * FMT_DEC)];
		} else if (base == FMT_HEX) {
			q = ((v >> 1) & FMT_NO_SIGN) >> 3;
			tmp[len] = digits[(int)(v & (FMT_HEX - 1))];
		} else {
			q = ((v >> 1) & FMT_NO_SIGN) >> 2;
			tmp[len] = digits[(int)(v & (FMT_OCT - 1))];
		}
		len = len + 1;
		v = q;
	}
	while (len > 0) {
		len = len - 1;
		out[n] = tmp[len];
		n = n + 1;
	}
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_digit
 * Description: Next decimal digit of a double in 0 <= v < 10, clamped against rounding errors.
 * Parameter:   const double *pv                      value (by pointer: a double parameter would
 *                                                    make QCC define __dblArg_* here, KNOWN_BUGS 32)
 * Return:      int                                   digit 0..9
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_digit(const double *pv) {
	int d = (int)*pv;
	if (d < 0) d = 0;
	if (d > FMT_DEC - 1) d = FMT_DEC - 1;
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_round
 * Description: Round v >= 0 for prec decimals before the digits are cut: add half a unit of the
 *              last place, except on an exact tie with an even last digit (round half to even,
 *              as the host C library does for 1.25 -> "1.2").
 * Parameter:   double *v                             value, rounded in place
 *              int prec                              decimals
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9a_fmt_round(double *v, int prec) {
	double r = FMT_HALF;
	double scaled = *v;
	long long k;
	int i;
	for (i = 0; i < prec; i++) {
		r = r / FMT_TEN;
		scaled = scaled * FMT_TEN;
	}
	if (scaled < FMT_EXACT_MAX) {
		k = (long long)scaled;
		if (scaled - (double)k == FMT_HALF && (k & 1) == 0) return;
	}
	*v = *v + r;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_fixed
 * Description: %f text of a finite v >= 0 with prec decimals, rounded half up.
 * Parameter:   char *out                             receives the text
 *              const double *pv                      value (by pointer, KNOWN_BUGS 32)
 *              int prec                              decimals
 *              int alt                               1: keep the point when prec is 0
 * Return:      int                                   length of the text
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_fixed(char *out, const double *pv, int prec, int alt) {
	double v = *pv;
	double t;
	double scale = 1.0;
	int digits = 1;
	int n = 0;
	int i;
	int d;
	q9a_fmt_round(&v, prec);
	while (v / scale >= FMT_TEN) {
		scale = scale * FMT_TEN;
		digits = digits + 1;
	}
	for (i = 0; i < digits; i++) {
		t = v / scale;
		d = q9a_fmt_digit(&t);
		out[n] = (char)('0' + d);
		n = n + 1;
		v = v - d * scale;
		if (v < 0.0) v = 0.0;
		scale = scale / FMT_TEN;
	}
	if (prec > 0 || alt != 0) {
		out[n] = '.';
		n = n + 1;
	}
	for (i = 0; i < prec; i++) {
		v = v * FMT_TEN;
		d = q9a_fmt_digit(&v);
		out[n] = (char)('0' + d);
		n = n + 1;
		v = v - d;
	}
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_norm
 * Description: Scale a finite v >= 0 to 1 <= v < 10 and round it to prec decimals.
 * Parameter:   double *v                             value in, mantissa out
 *              int prec                              decimals after the point
 * Return:      int                                   decimal exponent
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_norm(double *v, int prec) {
	double x = *v;
	int e = 0;
	if (x != 0.0) {
		while (x >= FMT_TEN) { x = x / FMT_TEN; e = e + 1; }
		while (x < 1.0) { x = x * FMT_TEN; e = e - 1; }
	}
	q9a_fmt_round(&x, prec);
	if (x >= FMT_TEN) { x = x / FMT_TEN; e = e + 1; }
	*v = x;
	return e;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_exp
 * Description: %e text of a finite v >= 0: one digit, point, prec decimals, e, sign, exponent.
 * Parameter:   char *out                             receives the text
 *              const double *pv                      value (by pointer, KNOWN_BUGS 32)
 *              int prec                              decimals
 *              int upper                             1: E instead of e
 *              int alt                               1: keep the point when prec is 0
 * Return:      int                                   length of the text
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_exp(char *out, const double *pv, int prec, int upper, int alt) {
	char expText[FMT_NUM_LEN];
	long long ev;
	double v = *pv;
	int e = q9a_fmt_norm(&v, prec);
	int n = 0;
	int en;
	int i;
	int d = q9a_fmt_digit(&v);
	out[n] = (char)('0' + d);
	n = n + 1;
	v = v - d;
	if (prec > 0 || alt != 0) {
		out[n] = '.';
		n = n + 1;
	}
	for (i = 0; i < prec; i++) {
		v = v * FMT_TEN;
		d = q9a_fmt_digit(&v);
		out[n] = (char)('0' + d);
		n = n + 1;
		v = v - d;
	}
	if (upper != 0) out[n] = 'E'; else out[n] = 'e';
	n = n + 1;
	if (e < 0) { out[n] = '-'; e = -e; } else out[n] = '+';
	n = n + 1;
	ev = e;
	en = q9a_fmt_u64(expText, &ev, FMT_DEC, 0);
	for (i = en; i < FMT_EXP_DIGITS; i++) {
		out[n] = '0';
		n = n + 1;
	}
	for (i = 0; i < en; i++) {
		out[n] = expText[i];
		n = n + 1;
	}
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_strip
 * Description: %g without '#': drop trailing zeros of the fraction and a point left alone,
 *              in front of an exponent part if there is one.
 * Parameter:   char *text                            text, changed in place
 *              int n                                 length
 * Return:      int                                   new length
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_strip(char *text, int n) {
	int point = -1;
	int expAt = n;
	int end;
	int i;
	for (i = 0; i < n; i++) {
		if (text[i] == '.') point = i;
		if (text[i] == 'e' || text[i] == 'E') expAt = i;
	}
	if (point < 0) return n;
	end = expAt;
	while (end > point + 1 && text[end - 1] == '0') end = end - 1;
	if (end == point + 1) end = point;
	for (i = expAt; i < n; i++) {
		text[end] = text[i];
		end = end + 1;
	}
	return end;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_fmt_double
 * Description: Text of a double for e E f F g G (without sign); "inf"/"nan" when not finite.
 * Parameter:   char *out                             receives the text
 *              const double *pv                      value >= 0 or not finite (by pointer,
 *                                                    KNOWN_BUGS 32)
 *              int conv                              conversion letter
 *              int prec                              precision or FMT_PREC_NONE
 *              int alt                               '#' flag
 * Return:      int                                   length of the text
 *-------------------------------------------------------------------------------------------------*/
static int q9a_fmt_double(char *out, const double *pv, int conv, int prec, int alt) {
	int upper = conv == 'E' || conv == 'F' || conv == 'G';
	double v = *pv;
	double m;
	int x;
	int n;
	if (v != v || v - v != 0.0) {
		const char *t = "nan";
		if (v == v) t = "inf";
		if (upper != 0 && v == v) t = "INF";
		if (upper != 0 && v != v) t = "NAN";
		strcpy(out, t);
		return (int)strlen(t);
	}
	if (prec == FMT_PREC_NONE) prec = FMT_PREC_DOUBLE;
	if (prec > FMT_PREC_MAX) prec = FMT_PREC_MAX;
	if (conv == 'f' || conv == 'F') {
		if (v >= FMT_FIXED_MAX) return q9a_fmt_exp(out, &v, prec, upper, alt);
		return q9a_fmt_fixed(out, &v, prec, alt);
	}
	if (conv == 'e' || conv == 'E') return q9a_fmt_exp(out, &v, prec, upper, alt);
	if (prec == 0) prec = 1;
	m = v;
	x = q9a_fmt_norm(&m, prec - 1);
	if (x < prec && x >= FMT_G_EXP_MIN && v < FMT_FIXED_MAX) n = q9a_fmt_fixed(out, &v, prec - 1 - x, alt);
	else n = q9a_fmt_exp(out, &v, prec - 1, upper, alt);
	if (alt == 0) n = q9a_fmt_strip(out, n);
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9a_vformat
 * Description: C89 printf engine: flags - + space 0 #, width and precision (also *), length
 *              hh h l ll L, conversions d i u o x X p c s n % e E f F g G. Writes to a stream or
 *              into a string.
 * Parameter:   FILE *fp                              stream, or NULL for a string
 *              char *buf                             string (NUL-terminated at the end), or NULL
 *              const char *fmt                       format
 *              va_list ap                            arguments
 * Return:      int                                   characters written
 *-------------------------------------------------------------------------------------------------*/
static int q9a_vformat(FILE *fp, char *buf, size_t size, const char *fmt, va_list ap) {
	char *bp = buf;
	size_t stored = 0;
	int count = 0;
	char num[FMT_NUM_LEN];
	char sign[2];
	const char *prefix;
	int flags;
	int width;
	int prec;
	int lenmod;
	int conv;
	int n;
	int zeros;
	int iv;
	long long v;
	double d;
	void *ptr;
	const char *s;
	int *countOut;

	while (*fmt != '\0') {
		if (*fmt != '%') {
			count = count + q9a_fmt_emit(fp, &bp, buf, size, &stored, *fmt & FMT_BYTE_MASK);
			fmt++;
			continue;
		}
		fmt++;
		flags = 0;
		width = 0;
		prec = FMT_PREC_NONE;
		lenmod = FMT_LEN_NONE;
		for (;;) {
			if (*fmt == '-') flags = flags | FMT_LEFT;
			else if (*fmt == '+') flags = flags | FMT_PLUS;
			else if (*fmt == ' ') flags = flags | FMT_SPACE;
			else if (*fmt == '0') flags = flags | FMT_ZERO;
			else if (*fmt == '#') flags = flags | FMT_ALT;
			else break;
			fmt++;
		}
		if (*fmt == '*') {
			width = va_arg(ap, int);
			if (width < 0) {
				flags = flags | FMT_LEFT;
				width = -width;
			}
			fmt++;
		} else {
			while (*fmt >= '0' && *fmt <= '9') {
				width = width * FMT_DEC + (*fmt - '0');
				fmt++;
			}
		}
		if (*fmt == '.') {
			fmt++;
			prec = 0;
			if (*fmt == '*') {
				prec = va_arg(ap, int);
				if (prec < 0) prec = FMT_PREC_NONE;
				fmt++;
			} else {
				while (*fmt >= '0' && *fmt <= '9') {
					prec = prec * FMT_DEC + (*fmt - '0');
					fmt++;
				}
			}
		}
		if (*fmt == 'h') {
			lenmod = FMT_LEN_SHORT;
			fmt++;
			if (*fmt == 'h') {
				lenmod = FMT_LEN_CHAR;
				fmt++;
			}
		} else if (*fmt == 'l') {
			/* LP64: long has 64 bits like long long. */
			lenmod = FMT_LEN_LLONG;
			fmt++;
			if (*fmt == 'l') fmt++;
		} else if (*fmt == 'z' || *fmt == 't' || *fmt == 'j') {
			lenmod = FMT_LEN_LLONG;
			fmt++;
		} else if (*fmt == 'L') {
			fmt++;
		}
		conv = *fmt & FMT_BYTE_MASK;
		if (conv == 0) break;
		fmt++;
		if ((flags & FMT_LEFT) != 0) flags = flags & ~FMT_ZERO;
		sign[0] = 0;
		sign[1] = 0;

		if (conv == 'd' || conv == 'i') {
			if (lenmod == FMT_LEN_LLONG) {
				v = va_arg(ap, long long);
			} else {
				iv = va_arg(ap, int);
				if (lenmod == FMT_LEN_SHORT) {
					iv = iv & FMT_SHORT_MASK;
					if ((iv & FMT_SHORT_SIGN) != 0) iv = iv - FMT_SHORT_RANGE;
				} else if (lenmod == FMT_LEN_CHAR) {
					iv = iv & FMT_BYTE_MASK;
					if ((iv & FMT_CHAR_SIGN) != 0) iv = iv - FMT_CHAR_RANGE;
				}
				v = iv;
			}
			if (v < 0) {
				sign[0] = '-';
				v = -v;
			} else if ((flags & FMT_PLUS) != 0) {
				sign[0] = '+';
			} else if ((flags & FMT_SPACE) != 0) {
				sign[0] = ' ';
			}
			n = q9a_fmt_u64(num, &v, FMT_DEC, 0);
			zeros = 0;
			if (prec != FMT_PREC_NONE) {
				flags = flags & ~FMT_ZERO;
				if (prec > n) zeros = prec - n;
			} else if (n == 0) {
				num[0] = '0';
				n = 1;
			}
			count = count + q9a_fmt_field(fp, &bp, buf, size, &stored, sign, num, n, width, flags, zeros);
		} else if (conv == 'u' || conv == 'o' || conv == 'x' || conv == 'X') {
			int base = FMT_DEC;
			if (conv == 'o') base = FMT_OCT;
			if (conv == 'x' || conv == 'X') base = FMT_HEX;
			if (lenmod == FMT_LEN_LLONG) {
				v = va_arg(ap, long long);
			} else {
				iv = va_arg(ap, int);
				if (lenmod == FMT_LEN_SHORT) iv = iv & FMT_SHORT_MASK;
				else if (lenmod == FMT_LEN_CHAR) iv = iv & FMT_BYTE_MASK;
				/* zero-extend the 32 bits: (v >> 1) is non-negative, then double it */
				v = ((long long)((unsigned int)iv >> 1) << 1) | (long long)(iv & 1);
			}
			n = q9a_fmt_u64(num, &v, base, conv == 'X');
			zeros = 0;
			prefix = "";
			if ((flags & FMT_ALT) != 0 && base == FMT_HEX && v != 0) {
				if (conv == 'X') prefix = "0X"; else prefix = "0x";
			}
			if (prec != FMT_PREC_NONE) {
				flags = flags & ~FMT_ZERO;
				if (prec > n) zeros = prec - n;
			} else if (n == 0) {
				num[0] = '0';
				n = 1;
			}
			if ((flags & FMT_ALT) != 0 && base == FMT_OCT && zeros == 0 && (n == 0 || num[0] != '0')) zeros = 1;
			count = count + q9a_fmt_field(fp, &bp, buf, size, &stored, prefix, num, n, width, flags, zeros);
		} else if (conv == 'p') {
			ptr = va_arg(ap, void *);
			v = 0;
			memcpy(&v, &ptr, sizeof(ptr));   /* QCC cannot cast a pointer to long long (KNOWN_BUGS 31) */
			n = q9a_fmt_u64(num, &v, FMT_HEX, 0);
			if (n == 0) {
				num[0] = '0';
				n = 1;
			}
			count = count + q9a_fmt_field(fp, &bp, buf, size, &stored, "0x", num, n, width, flags & ~FMT_ZERO, 0);
		} else if (conv == 'c') {
			num[0] = (char)va_arg(ap, int);
			count = count + q9a_fmt_field(fp, &bp, buf, size, &stored, "", num, 1, width, flags & ~FMT_ZERO, 0);
		} else if (conv == 's') {
			s = va_arg(ap, char *);
			if (s == NULL) s = "(null)";
			n = 0;
			while (s[n] != '\0' && (prec == FMT_PREC_NONE || n < prec)) n = n + 1;
			count = count + q9a_fmt_field(fp, &bp, buf, size, &stored, "", s, n, width, flags & ~FMT_ZERO, 0);
		} else if (conv == 'e' || conv == 'E' || conv == 'f' || conv == 'F' || conv == 'g' || conv == 'G') {
			d = va_arg(ap, double);
			if (d < 0.0) {
				sign[0] = '-';
				d = -d;
			} else if ((flags & FMT_PLUS) != 0) {
				sign[0] = '+';
			} else if ((flags & FMT_SPACE) != 0) {
				sign[0] = ' ';
			}
			n = q9a_fmt_double(num, &d, conv, prec, (flags & FMT_ALT) != 0);
			if (num[0] < '0' || num[0] > '9') flags = flags & ~FMT_ZERO;   /* inf, nan */
			count = count + q9a_fmt_field(fp, &bp, buf, size, &stored, sign, num, n, width, flags, 0);
		} else if (conv == 'n') {
			countOut = va_arg(ap, int *);
			*countOut = count;
		} else {
			count = count + q9a_fmt_emit(fp, &bp, buf, size, &stored, conv);   /* %% and unknown letters */
		}
	}
	if (buf != NULL && size > 0) buf[stored] = '\0';
	return count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    tmpfile
 * Description: Temporary files are not provided yet (no deletion on close in the file
 *              managers); callers must handle NULL, as with the 68k library.
 * Parameter:   void
 * Return:      FILE *                                always NULL
 *-------------------------------------------------------------------------------------------------*/
FILE *tmpfile(void) {
	return NULL;
}

int fprintf(FILE *fp, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	return q9a_vformat(fp, NULL, 0, fmt, ap);
}

int printf(const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	return q9a_vformat(stdout, NULL, 0, fmt, ap);
}

int sprintf(char *buf, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	return q9a_vformat(NULL, buf, (size_t)-1, fmt, ap);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    snprintf
 * Description: Formatted output into a size-limited buffer.
 * Parameter:   char *buf                             destination buffer
 *              size_t size                           destination size
 *              const char *fmt                       format
 *              ...                                   conversion arguments
 * Return:      int                                   total formatted length
 *-------------------------------------------------------------------------------------------------*/
int snprintf(char *buf, size_t size, const char *fmt, ...) {
	va_list ap;
	int n;
	va_start(ap, fmt);
	n = q9a_vformat(NULL, buf, size, fmt, ap);
	va_end(ap);
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vfprintf
 * Description: Formatted output to a stream with an argument list from va_start (AAPCS64 va_list,
 *              so clang code may pass its own va_list).
 * Parameter:   FILE *fp                              stream
 *              const char *fmt                       format
 *              va_list ap                            arguments
 * Return:      int                                   number of characters written
 *-------------------------------------------------------------------------------------------------*/
int vfprintf(FILE *fp, const char *fmt, va_list ap) {
	return q9a_vformat(fp, NULL, 0, fmt, ap);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vprintf
 * Description: Formatted output to stdout with an argument list from va_start.
 * Parameter:   const char *fmt                       format
 *              va_list ap                            arguments
 * Return:      int                                   number of characters written
 *-------------------------------------------------------------------------------------------------*/
int vprintf(const char *fmt, va_list ap) {
	return q9a_vformat(stdout, NULL, 0, fmt, ap);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vsprintf
 * Description: Formatted output into a buffer with an argument list from va_start.
 * Parameter:   char *buf                             buffer, NUL-terminated afterwards
 *              const char *fmt                       format
 *              va_list ap                            arguments
 * Return:      int                                   number of characters written
 *-------------------------------------------------------------------------------------------------*/
int vsprintf(char *buf, const char *fmt, va_list ap) {
	return q9a_vformat(NULL, buf, (size_t)-1, fmt, ap);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vsnprintf
 * Description: Formatted output into a size-limited buffer from a va_list.
 * Parameter:   char *buf                             destination buffer
 *              size_t size                           destination size
 *              const char *fmt                       format
 *              va_list ap                            arguments
 * Return:      int                                   total formatted length
 *-------------------------------------------------------------------------------------------------*/
int vsnprintf(char *buf, size_t size, const char *fmt, va_list ap) {
	return q9a_vformat(NULL, buf, size, fmt, ap);
}

/* Copy blocks of va_copy (stdarg.h). A va_list is the address of an AAPCS64 va_list block
   (__stack, __gr_top, __vr_top: 8 bytes each; __gr_offs, __vr_offs: 4 bytes each), which
   va_arg advances in place, so a copy needs a block of its own. A block stays taken until
   va_end (q9_va_end) releases it, so a live copy is never reused; Q9_VA_COPIES in stdarg.h
   names how many copies can be live at the same time. */
#define Q9A_VA_BLOCK_BYTES 32
#define Q9A_VA_COPIES      16
static char q9a_va_blocks[512];   /* Q9A_VA_COPIES * Q9A_VA_BLOCK_BYTES */
static char q9a_va_taken[16];     /* Q9A_VA_COPIES: 1 while the block holds a live copy */

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_va_copy
 * Description: Copy a va_list for the C99 va_copy: the AAPCS64 block is copied into the next copy
 *              block; both lists then advance independently.
 * Parameter:   va_list src                           list to copy (address of its block)
 * Return:      va_list                               address of the copy
 *-------------------------------------------------------------------------------------------------*/
va_list q9_va_copy(va_list src) {
	char *from;
	char *to;
	va_list dst;
	int i;

	i = 0;
	while (i < Q9A_VA_COPIES && q9a_va_taken[i]) i++;
	if (i >= Q9A_VA_COPIES) {
		/* More live copies than blocks: reusing one would corrupt a list in use. */
		fputs("va_copy: more than Q9_VA_COPIES copies without va_end\n", stderr);
		abort();
	}
	q9a_va_taken[i] = 1;
	memcpy(&from, &src, sizeof(from));
	to = &q9a_va_blocks[i * Q9A_VA_BLOCK_BYTES];
	memcpy(to, from, Q9A_VA_BLOCK_BYTES);
	memcpy(&dst, &to, sizeof(dst));
	return dst;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_va_end
 * Description: The C99 va_end on ARM64 (stdarg.h): release the copy block of a list made by
 *              va_copy. A list from va_start needs nothing, its block lies in the frame of the
 *              variadic function.
 * Parameter:   va_list ap                            list to end
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void q9_va_end(va_list ap) {
	char *at;
	char *first;
	int i;

	memcpy(&at, &ap, sizeof(at));
	first = &q9a_va_blocks[0];
	for (i = 0; i < Q9A_VA_COPIES; i++) {
		if (at == first + i * Q9A_VA_BLOCK_BYTES) {
			q9a_va_taken[i] = 0;
			return;
		}
	}
}
