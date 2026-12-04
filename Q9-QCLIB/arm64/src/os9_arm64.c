/*-------------------------------------------------------------------------------------------------
 * File:        os9_arm64.c
 *
 * Description: Q9-OS ARM64 filesystem and OS-9 service wrappers for Q9-QCLIB/arm64:
 *              unlinkx, unlink, stat, q9_stat_mode, chmod, rename, and core _os_* I/O calls.
 *              Matches the Q9-OS/kernel/kernel_arm64 ABI 0xa647 (svc #0, x8 service number).
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial OS-9/POSIX filesystem wrappers for Q9-QCLIB/arm64                | agy
 * 26-12-04| 0.11| chmod passes the attributes (POSIX mode mapped to the attribute byte)    | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <UNIX/stat.h>

extern int q9a_svc2(int code, int a, int b);
extern int q9a_svc2_pi(int code, const void *a, int b);
extern int q9a_svc3_ipi(int code, int a, const void *b, int c);
extern int q9a_svc3(int code, int a, int b, int c);

/* POSIX permission bits and the attribute bits of the file system (I$SetStt SS_ATTR). */
#define POSIX_OWNER_READ   0400
#define POSIX_OWNER_WRITE  0200
#define POSIX_OWNER_EXEC   0100
#define POSIX_OTHER_READ   0004
#define POSIX_OTHER_WRITE  0002
#define POSIX_OTHER_EXEC   0001
#define Q9_ATTR_READ       0x01
#define Q9_ATTR_WRITE      0x02
#define Q9_ATTR_EXEC       0x04
#define Q9_ATTR_PUB_READ   0x08
#define Q9_ATTR_PUB_WRITE  0x10
#define Q9_ATTR_PUB_EXEC   0x20

#define Q9A_I_OPEN    0x84
#define Q9A_I_CHDIR   0x86
#define Q9A_I_DELETE  0x87
#define Q9A_I_SEEK    0x88
#define Q9A_I_READ    0x89
#define Q9A_I_WRITE   0x8A
#define Q9A_I_GETSTT  0x8D
#define Q9A_I_SETSTT  0x8E
#define Q9A_I_CLOSE   0x8F
#define Q9A_MODE_DIR  0x80
#define Q9A_SS_SIZE   2
#define Q9A_SS_ATTR   0x1C

int unlinkx(const char *name, int mode) {
	if (name == NULL) return -1;
	return q9a_svc2_pi(Q9A_I_DELETE, name, mode) < 0 ? -1 : 0;
}

int unlink(const char *name) {
	return unlinkx(name, 0);
}

int q9_stat_mode(const char *name, unsigned int mode, struct stat *out) {
	int fd;
	int sz;
	if (name == NULL || out == NULL) return -1;
	memset(out, 0, sizeof(*out));
	fd = q9a_svc2_pi(Q9A_I_OPEN, name, (int)(mode | Q9A_MODE_DIR));
	if (fd >= 0) {
		out->st_mode = S_IFDIR;
	} else {
		fd = q9a_svc2_pi(Q9A_I_OPEN, name, (int)mode);
	}
	if (fd < 0) return -1;
	sz = q9a_svc2(Q9A_I_GETSTT, fd, Q9A_SS_SIZE);
	if (sz >= 0) out->st_size = (unsigned int)sz;
	return q9a_svc2(Q9A_I_CLOSE, fd, 0) < 0 ? -1 : 0;
}

int stat(const char *name, struct stat *out) {
	return q9_stat_mode(name, 0, out);
}

int chmod(const char *name, int mode) {
	int fd;
	int rc;
	int attr = 0;
	if (name == NULL) return -1;
	if ((mode & POSIX_OWNER_READ) != 0) attr = attr | Q9_ATTR_READ;
	if ((mode & POSIX_OWNER_WRITE) != 0) attr = attr | Q9_ATTR_WRITE;
	if ((mode & POSIX_OWNER_EXEC) != 0) attr = attr | Q9_ATTR_EXEC;
	if ((mode & POSIX_OTHER_READ) != 0) attr = attr | Q9_ATTR_PUB_READ;
	if ((mode & POSIX_OTHER_WRITE) != 0) attr = attr | Q9_ATTR_PUB_WRITE;
	if ((mode & POSIX_OTHER_EXEC) != 0) attr = attr | Q9_ATTR_PUB_EXEC;
	fd = q9a_svc2_pi(Q9A_I_OPEN, name, 2);
	if (fd < 0) fd = q9a_svc2_pi(Q9A_I_OPEN, name, 1);
	if (fd < 0) return -1;
	rc = q9a_svc3(Q9A_I_SETSTT, fd, Q9A_SS_ATTR, attr);   /* attributes in x2 */
	q9a_svc2(Q9A_I_CLOSE, fd, 0);
	return rc < 0 ? -1 : 0;
}

int rename(const char *oldpath, const char *newpath) {
	FILE *in;
	FILE *out;
	char buf[512];
	size_t n;
	if (oldpath == NULL || newpath == NULL) return -1;
	in = fopen(oldpath, "rb");
	if (in == NULL) return -1;
	out = fopen(newpath, "wb");
	if (out == NULL) {
		fclose(in);
		return -1;
	}
	while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
		if (fwrite(buf, 1, n, out) != n) {
			fclose(in);
			fclose(out);
			return -1;
		}
	}
	fclose(in);
	if (fclose(out) != 0) return -1;
	return remove(oldpath);
}

error_code _os_open(const char *name, u_int32 mode, path_id *path) {
	int fd;
	if (name == NULL || path == NULL) return 225;
	fd = q9a_svc2_pi(Q9A_I_OPEN, name, (int)mode);
	if (fd < 0) return (error_code)(-fd);
	*path = (path_id)fd;
	return 0;
}

error_code _os_close(path_id path) {
	int r = q9a_svc2(Q9A_I_CLOSE, (int)path, 0);
	return r < 0 ? (error_code)(-r) : 0;
}

error_code _os_read(path_id path, void *buf, u_int32 *count) {
	int n;
	if (count == NULL) return 225;
	n = q9a_svc3_ipi(Q9A_I_READ, (int)path, buf, (int)(*count));
	if (n < 0) { *count = 0; return (error_code)(-n); }
	*count = (u_int32)n;
	return 0;
}

error_code _os_write(path_id path, void *buf, u_int32 *count) {
	int n;
	if (count == NULL) return 225;
	n = q9a_svc3_ipi(Q9A_I_WRITE, (int)path, buf, (int)(*count));
	if (n < 0) { *count = 0; return (error_code)(-n); }
	*count = (u_int32)n;
	return 0;
}

error_code _os_delete(const char *name, u_int32 mode) {
	int r = q9a_svc2_pi(Q9A_I_DELETE, name, (int)mode);
	return r < 0 ? (error_code)(-r) : 0;
}

error_code _os_seek(path_id path, u_int32 offset) {
	int r = q9a_svc2(Q9A_I_SEEK, (int)path, (int)offset);
	return r < 0 ? (error_code)(-r) : 0;
}

error_code _os_chgdir(const char *name, u_int32 mode) {
	int r = q9a_svc2_pi(Q9A_I_CHDIR, name, (int)mode);
	return r < 0 ? (error_code)(-r) : 0;
}
