/*-------------------------------------------------------------------------------------------------
 * File:        stdio_arm64.c
 *
 * Description: Q9-OS ARM64 stdio implementation for Q9-QCLIB/arm64. Implements
 *              q9_standard_stream(0/1/2) per Q9-DEFS/include/stdio.h and maps FILE* streams onto
 *              Q9-OS ARM64 I/O system calls (Q9A_I_OPEN, Q9A_I_CREATE, Q9A_I_READ, Q9A_I_WRITE,
 *              Q9A_I_SEEK, Q9A_I_CLOSE).
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial ARM64 stdio runtime                                              | agy
 * 26-12-03| 0.11| fread/fwrite split blocks into calls of at most Q9A_IO_MAX bytes        | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>

extern int q9a_svc2(int code, int a, int b);
extern int q9a_svc2_pi(int code, const void *a, int b);
extern int q9a_svc3_pii(int code, const void *a, int b, int c);
extern int q9a_svc3_ipi(int code, int a, const void *b, int c);

#define Q9A_I_CREATE     0x83
#define Q9A_I_OPEN       0x84
#define Q9A_I_DELETE     0x87
#define Q9A_I_SEEK       0x88
#define Q9A_I_READ       0x89
#define Q9A_I_WRITE      0x8A
#define Q9A_I_GETSTT     0x8D
#define Q9A_I_CLOSE      0x8F
#define Q9A_SS_SIZE      2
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

size_t fwrite(const void *buf, size_t size, size_t count, FILE *fp) {
	struct q9a_file *f = (struct q9a_file *)fp;
	size_t total = size * count;
	const char *src = (const char *)buf;
	size_t done = 0;
	int n;
	if (f == NULL || !f->used || total == 0) return 0;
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
	return size > 0 ? (done / size) : 0;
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
static int q9a_fmt_emit(FILE *fp, char **bufp, int c) {
	if (fp != NULL) {
		fputc(c, fp);
	} else if (bufp != NULL && *bufp != NULL) {
		char *p = *bufp;
		*p = (char)c;
		*bufp = p + 1;
	}
	return 1;
}

static int q9a_fmt_uint(FILE *fp, char **bufp, unsigned long v, int base, int upper, int width, int zero_pad) {
	char tmp[32];
	const char *digits = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	int len = 0;
	int out = 0;
	if (v == 0) {
		tmp[len++] = '0';
	} else {
		while (v != 0 && len < 31) {
			tmp[len++] = digits[v % (unsigned long)base];
			v /= (unsigned long)base;
		}
	}
	while (len < width) {
		out += q9a_fmt_emit(fp, bufp, zero_pad ? '0' : ' ');
		width--;
	}
	while (len > 0) {
		out += q9a_fmt_emit(fp, bufp, tmp[--len]);
	}
	return out;
}

static int q9a_vformat(FILE *fp, char *buf, const char *fmt, va_list ap) {
	char *bp = buf;
	int count = 0;
	while (*fmt != '\0') {
		if (*fmt != '%') {
			count += q9a_fmt_emit(fp, &bp, (unsigned char)*fmt++);
			continue;
		}
		fmt++;
		if (*fmt == '%') {
			count += q9a_fmt_emit(fp, &bp, '%');
			fmt++;
			continue;
		}
		{
			int zero_pad = 0;
			int width = 0;
			if (*fmt == '0') { zero_pad = 1; fmt++; }
			while (*fmt >= '0' && *fmt <= '9') {
				width = width * 10 + (*fmt - '0');
				fmt++;
			}
			if (*fmt == 'l') fmt++;
			if (*fmt == 'd' || *fmt == 'i') {
				int val = va_arg(ap, int);
				unsigned long uv;
				if (val < 0) {
					count += q9a_fmt_emit(fp, &bp, '-');
					if (width > 0) width--;
					uv = (unsigned long)(-(long)val);
				} else {
					uv = (unsigned long)val;
				}
				count += q9a_fmt_uint(fp, &bp, uv, 10, 0, width, zero_pad);
			} else if (*fmt == 'u') {
				unsigned int val = (unsigned int)va_arg(ap, int);
				count += q9a_fmt_uint(fp, &bp, (unsigned long)val, 10, 0, width, zero_pad);
			} else if (*fmt == 'x' || *fmt == 'X') {
				unsigned int val = (unsigned int)va_arg(ap, int);
				count += q9a_fmt_uint(fp, &bp, (unsigned long)val, 16, *fmt == 'X', width, zero_pad);
			} else if (*fmt == 'o') {
				unsigned int val = (unsigned int)va_arg(ap, int);
				count += q9a_fmt_uint(fp, &bp, (unsigned long)val, 8, 0, width, zero_pad);
			} else if (*fmt == 'p') {
				void *p = va_arg(ap, void *);
				count += q9a_fmt_emit(fp, &bp, '0');
				count += q9a_fmt_emit(fp, &bp, 'x');
				count += q9a_fmt_uint(fp, &bp, (unsigned long)p, 16, 0, 0, 0);
			} else if (*fmt == 'c') {
				int ch = va_arg(ap, int);
				count += q9a_fmt_emit(fp, &bp, ch);
			} else if (*fmt == 's') {
				const char *s = va_arg(ap, char *);
				int slen;
				if (s == NULL) s = "(null)";
				slen = (int)strlen(s);
				while (slen < width) { count += q9a_fmt_emit(fp, &bp, ' '); width--; }
				while (*s != '\0') count += q9a_fmt_emit(fp, &bp, (unsigned char)*s++);
			}
			if (*fmt != '\0') fmt++;
		}
	}
	if (buf != NULL) *bp = '\0';
	return count;
}

int fprintf(FILE *fp, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	return q9a_vformat(fp, NULL, fmt, ap);
}

int printf(const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	return q9a_vformat(stdout, NULL, fmt, ap);
}

int sprintf(char *buf, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	return q9a_vformat(NULL, buf, fmt, ap);
}
