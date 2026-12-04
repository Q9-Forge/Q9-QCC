/*-------------------------------------------------------------------------------------------------
 * File:        os9_arm64.c
 *
 * Description: Q9-OS ARM64 filesystem and OS-9 service wrappers for Q9-QCLIB/arm64:
 *              unlinkx, unlink, stat, q9_stat_mode, chmod, rename, and core _os_* I/O calls.
 *              Matches the Q9-OS/kernel/kernel_arm64 ABI 0xa647 (svc #0, x8 service number).
 * Owner:       afoe / cla
 * Version:     0.14
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial OS-9/POSIX filesystem wrappers for Q9-QCLIB/arm64                | agy
 * 26-12-04| 0.11| chmod passes the attributes (POSIX mode mapped to the attribute byte)    | ada
 * 26-12-04| 0.12| getenv: no environment reaches ARM64 processes yet; always NULL         | ada
 * 26-12-04| 0.13| time (Q$Time), _os_sleep/_os9_sleep (Q$Sleep), _os_create (I$Create)    | ada
 * 26-12-04| 0.14| stat from the file descriptor (I$GetStt SS_FD): attributes, owner, size, | ada
 *         |     | dates. rename follows the 68k rules (new name in the old directory) and  |
 *         |     | keeps the attributes. chmod takes the attribute byte as on 68k (0.11     |
 *         |     | took POSIX bits); chmod and _os_create convert it to the permission word |
 *         |     | of the kernel                                                            |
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
extern int q9a_svc4(int code, const void *a, int b, int c, int d);
extern int q9a_svc4_iipi(int code, int a, int b, void *c, int d);
long q9_time_days(long y, long m, long d);      /* ../../common/time.c */

#define Q9A_TIME_SVC     28      /* x0 struct q9a_time (seconds, ticks, usecs) */
#define Q9A_SLEEP_SVC    54      /* x0 ticks; x1 interrupting signal, 0 if it completed */
#define Q9A_CREATE_SVC   0x83    /* x0 name, x1 mode, x2 permissions, x3 size */
#define Q9_ERR_PARAM     225     /* E$Param */

/* Permissions. Programs and stat use the attribute byte of modes.h (owner read/write/execute in
   bits 0-2, public in bits 3-5, directory bit 7). The kernel takes a permission word for
   I$Create and I$SetStt SS_ATTR: owner in bits 0-2, group in bits 4-6, public in bits 8-10. */
#define ATTR_RIGHTS_MASK   0x07     /* read, write, execute of one class */
#define ATTR_PUBLIC_SHIFT  3
#define PERM_GROUP_SHIFT   4
#define PERM_PUBLIC_SHIFT  8
#define ATTR_BYTE_MASK     0xFF

#define Q9A_I_OPEN    0x84
#define Q9A_I_CHDIR   0x86
#define Q9A_I_DELETE  0x87
#define Q9A_I_SEEK    0x88
#define Q9A_I_READ    0x89
#define Q9A_I_WRITE   0x8A
#define Q9A_I_GETSTT  0x8D
#define Q9A_I_SETSTT  0x8E
#define Q9A_I_CLOSE   0x8F
#define Q9A_MODE_READ  0x01
#define Q9A_MODE_WRITE 0x02
#define Q9A_MODE_DIR  0x80
#define Q9A_SS_SIZE   2
#define Q9A_SS_FD     0x0F       /* x2 buffer, x3 byte count */
#define Q9A_SS_ATTR   0x1C

/* File descriptor bytes read by stat: attributes up to the creation date. */
#define FD_BYTES        16
#define FD_ATT          0        /* attribute byte (directory bit and permissions) */
#define FD_GROUP        1
#define FD_USER         2
#define FD_DATE         3        /* last change: year since 1900, month, day, hour, minute */
#define FD_LINK         8
#define FD_SIZE         9        /* four bytes, most significant first */
#define FD_CREAT        13       /* creation: year since 1900, month, day */
#define FD_YEAR_BASE    1900
#define FD_MONTHS       12
#define FD_ATTR_PERMS   0x7F     /* attribute bits without the directory bit */
#define SECONDS_PER_DAY    86400L
#define SECONDS_PER_HOUR   3600L
#define SECONDS_PER_MINUTE 60L

/* rename: longest resulting path, copy chunk, name rules and the temporary name suffix. */
#define RENAME_PATH_MAX    256
#define RENAME_CHUNK       512
#define NAME_HIGH_BIT      0x80
#define NAME_CHAR_MASK     0x7F
#define RENAME_TEMP_SUFFIX "_q9ren"
#define RENAME_TEMP_ROOM   8      /* suffix and terminating zero */

int unlinkx(const char *name, int mode) {
	if (name == NULL) return -1;
	return q9a_svc2_pi(Q9A_I_DELETE, name, mode) < 0 ? -1 : 0;
}

int unlink(const char *name) {
	return unlinkx(name, 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fd_time
 * Description: Seconds since 1970 of a file descriptor date.
 * Parameter:   const unsigned char *date        year since 1900, month, day[, hour, minute]
 *              int with_clock                   1 when hour and minute follow the day
 * Return:      long                             seconds, or 0 for an empty date
 *-------------------------------------------------------------------------------------------------*/
static long fd_time(const unsigned char *date, int with_clock) {
	long seconds;
	if (date[1] < 1 || date[1] > FD_MONTHS || date[2] < 1) return 0;
	seconds = q9_time_days((long)date[0] + FD_YEAR_BASE, (long)date[1], (long)date[2]) * SECONDS_PER_DAY;
	if (with_clock) seconds = seconds + date[3] * SECONDS_PER_HOUR + date[4] * SECONDS_PER_MINUTE;
	return seconds;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_stat_mode
 * Description: stat with an explicit open mode (FAM_EXEC selects the execution directory). The
 *              file descriptor (I$GetStt SS_FD) gives attributes, owner, size and dates; a file
 *              manager without SS_FD still reports the directory bit and the size.
 * Parameter:   const char *name                 path
 *              unsigned int mode                additional open mode bits
 *              struct stat *out                 result
 * Return:      int                              0, or -1 when the path cannot be opened
 *-------------------------------------------------------------------------------------------------*/
int q9_stat_mode(const char *name, unsigned int mode, struct stat *out) {
	int fd;
	int sz;
	unsigned char desc[FD_BYTES];
	if (name == NULL || out == NULL) return -1;
	memset(out, 0, sizeof(*out));
	fd = q9a_svc2_pi(Q9A_I_OPEN, name, (int)(mode | Q9A_MODE_DIR));
	if (fd >= 0) {
		out->st_mode = S_IFDIR;
	} else {
		fd = q9a_svc2_pi(Q9A_I_OPEN, name, (int)mode);
	}
	if (fd < 0) return -1;
	if (q9a_svc4_iipi(Q9A_I_GETSTT, fd, Q9A_SS_FD, desc, FD_BYTES) >= 0) {
		out->st_mode = (unsigned short)(out->st_mode | desc[FD_ATT]);
		out->st_gid = desc[FD_GROUP];
		out->st_uid = desc[FD_USER];
		out->st_nlink = desc[FD_LINK];
		out->st_size = ((unsigned long)desc[FD_SIZE] << 24) |
			((unsigned long)desc[FD_SIZE + 1] << 16) |
			((unsigned long)desc[FD_SIZE + 2] << 8) | (unsigned long)desc[FD_SIZE + 3];
		out->st_mtime = fd_time(desc + FD_DATE, 1);
		out->st_atime = out->st_mtime;
		out->st_ctime = fd_time(desc + FD_CREAT, 0);
	} else {
		sz = q9a_svc2(Q9A_I_GETSTT, fd, Q9A_SS_SIZE);
		if (sz >= 0) out->st_size = (unsigned int)sz;
	}
	return q9a_svc2(Q9A_I_CLOSE, fd, 0) < 0 ? -1 : 0;
}

int stat(const char *name, struct stat *out) {
	return q9_stat_mode(name, 0, out);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    attr_to_perm
 * Description: Permission word of the kernel for an attribute byte. The byte knows no group:
 *              everybody but the owner is public, so the public rights also become the group
 *              rights. The directory and share bits are not permissions and are dropped.
 * Parameter:   int attr                         attribute byte (modes.h)
 * Return:      int                              permission word
 *-------------------------------------------------------------------------------------------------*/
static int attr_to_perm(int attr) {
	int owner = attr & ATTR_RIGHTS_MASK;
	int others = (attr >> ATTR_PUBLIC_SHIFT) & ATTR_RIGHTS_MASK;
	return owner | (others << PERM_GROUP_SHIFT) | (others << PERM_PUBLIC_SHIFT);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    set_attributes
 * Description: Set the permissions of a file or directory (I$SetStt SS_ATTR, word in x2).
 * Parameter:   const char *name                 path
 *              int attr                         attribute byte (modes.h)
 * Return:      int                              0, or -1 on an error
 *-------------------------------------------------------------------------------------------------*/
static int set_attributes(const char *name, int attr) {
	int fd;
	int rc;
	fd = q9a_svc2_pi(Q9A_I_OPEN, name, Q9A_MODE_WRITE);
	if (fd < 0) fd = q9a_svc2_pi(Q9A_I_OPEN, name, Q9A_MODE_READ);
	if (fd < 0) fd = q9a_svc2_pi(Q9A_I_OPEN, name, Q9A_MODE_READ | Q9A_MODE_DIR);
	if (fd < 0) return -1;
	rc = q9a_svc3(Q9A_I_SETSTT, fd, Q9A_SS_ATTR, attr_to_perm(attr));
	q9a_svc2(Q9A_I_CLOSE, fd, 0);
	return rc < 0 ? -1 : 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    chmod
 * Description: Set the attributes of a file or directory, as on 68k (attribute byte of modes.h).
 * Parameter:   const char *name                 path
 *              int mode                         attribute byte
 * Return:      int                              0, or -1 on an error
 *-------------------------------------------------------------------------------------------------*/
int chmod(const char *name, int mode) {
	if (name == NULL) return -1;
	return set_attributes(name, mode & ATTR_BYTE_MASK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    copy_file
 * Description: Copy a file and give the copy the attribute byte attr. A failed copy is removed.
 * Parameter:   const char *from                 source path
 *              const char *to                   target path (an existing file is replaced)
 *              int attr                         attribute byte of the copy
 * Return:      int                              0, or -1 on an error
 *-------------------------------------------------------------------------------------------------*/
static int copy_file(const char *from, const char *to, int attr) {
	FILE *in;
	FILE *out;
	char buf[RENAME_CHUNK];
	size_t n;
	int failed = 0;
	in = fopen(from, "rb");
	if (in == NULL) return -1;
	out = fopen(to, "wb");
	if (out == NULL) {
		fclose(in);
		return -1;
	}
	while (failed == 0 && (n = fread(buf, 1, sizeof(buf), in)) > 0) {
		if (fwrite(buf, 1, n, out) != n) failed = 1;
	}
	if (ferror(in)) failed = 1;
	fclose(in);
	if (fclose(out) != 0) failed = 1;
	if (failed) {
		remove(to);
		return -1;
	}
	set_attributes(to, attr);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    name_lower
 * Description: Lower-case form of a name character without bit 7 (names compare without case).
 *-------------------------------------------------------------------------------------------------*/
static int name_lower(int c) {
	c = c & NAME_CHAR_MASK;
	if (c >= 'A' && c <= 'Z') c = c - 'A' + 'a';
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rename
 * Description: Rename a file within its directory, by the rules of the 68k library: newpath is a
 *              name, or a path that repeats the directory of oldpath (compared without case). An
 *              existing other file of that name is replaced. ARM64 has no rename service, so the
 *              file is copied (attributes kept, dates new) and the old one deleted; a change of
 *              case only goes through a temporary name, because the host file system may ignore
 *              case. Directories cannot be renamed.
 * Parameter:   const char *oldpath              file to rename
 *              const char *newpath              new name
 * Return:      int                              0, or -1 when nothing was renamed
 *-------------------------------------------------------------------------------------------------*/
int rename(const char *oldpath, const char *newpath) {
	char target[RENAME_PATH_MAX + 1];
	char temp[RENAME_PATH_MAX + RENAME_TEMP_ROOM];
	struct stat info;
	const char *base;
	int dir_len;
	int new_base;
	int old_len;
	int len;
	int same;
	int attr;
	int i;
	if (oldpath == NULL || newpath == NULL) return -1;
	dir_len = -1;
	for (i = 0; oldpath[i] != 0; i++)
		if (oldpath[i] == '/') dir_len = i;
	old_len = i;
	new_base = 0;
	for (i = 0; newpath[i] != 0; i++)
		if (newpath[i] == '/') new_base = i + 1;
	if (new_base != 0) {
		if (new_base - 1 != dir_len) return -1;
		for (i = 0; i < dir_len; i++)
			if (name_lower(newpath[i]) != name_lower(oldpath[i])) return -1;
	}
	base = newpath + new_base;
	len = (int)strlen(base);
	if (len == 0 || dir_len + 1 == old_len) return -1;
	if (strcmp(base, ".") == 0 || strcmp(base, "..") == 0) return -1;
	for (i = 0; i < len; i++)
		if ((base[i] & 0xFF) <= ' ' || (base[i] & NAME_HIGH_BIT) != 0) return -1;
	if (dir_len + 1 + len > RENAME_PATH_MAX) return -1;
	memcpy(target, oldpath, (size_t)(dir_len + 1));
	memcpy(target + dir_len + 1, base, (size_t)(len + 1));
	if (strcmp(target, oldpath) == 0) return 0;
	if (q9_stat_mode(oldpath, 0, &info) != 0) return -1;
	if ((info.st_mode & S_IFDIR) != 0) return -1;
	attr = info.st_mode & FD_ATTR_PERMS;
	same = (int)strlen(target) == old_len;
	for (i = 0; same && i < old_len; i++)
		if (name_lower(target[i]) != name_lower(oldpath[i])) same = 0;
	if (!same) {
		if (copy_file(oldpath, target, attr) != 0) return -1;
		return remove(oldpath);
	}
	strcpy(temp, target);
	strcat(temp, RENAME_TEMP_SUFFIX);
	if (copy_file(oldpath, temp, attr) != 0) return -1;
	if (remove(oldpath) != 0) {
		remove(temp);
		return -1;
	}
	if (copy_file(temp, target, attr) != 0) return -1;
	return remove(temp);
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

/*-------------------------------------------------------------------------------------------------
 * Function:    getenv
 * Description: Look up an environment variable. The ARM64 kernel does not pass an environment
 *              to a process yet (Q$Fork has only the parameter line), so no variable is set, as
 *              in the 68k library.
 * Parameter:   const char *name                      variable name
 * Return:      char *                                always NULL
 *-------------------------------------------------------------------------------------------------*/
char *getenv(const char *name)
{
	(void)name;
	return NULL;
}

/* struct q9a_time of the ARM64 kernel ABI (abi.h). */
struct q9a_clock {
	unsigned int seconds;
	unsigned int ticks;
	unsigned int usecs;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    time
 * Description: Seconds since 1970-01-01 from Q$Time (the calendar functions are in common/time.c).
 * Parameter:   time_t *out                           also receives the value, may be NULL
 * Return:      time_t                                seconds, -1 on error
 *-------------------------------------------------------------------------------------------------*/
time_t time(time_t *out)
{
	struct q9a_clock clock;
	time_t result = -1;
	if (q9a_svc2_pi(Q9A_TIME_SVC, &clock, 0) >= 0) result = (time_t)clock.seconds;
	if (out != NULL) *out = result;
	return result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_sleep
 * Description: Sleep for a number of ticks (0 = until a signal, 1 = give up the time slice).
 * Parameter:   u_int32 *ticks                        ticks; 0 afterwards when the sleep completed
 * Return:      error_code                            0, E$Param without ticks, 1 if interrupted
 *-------------------------------------------------------------------------------------------------*/
error_code _os_sleep(u_int32 *ticks)
{
	if (ticks == NULL) return Q9_ERR_PARAM;
	if (q9a_svc2(Q9A_SLEEP_SVC, (int)*ticks, 0) != 0) return 1;
	*ticks = 0;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os9_sleep
 * Description: Older name of _os_sleep, kept for existing sources.
 * Parameter:   u_int32 *ticks                        see _os_sleep
 * Return:      error_code                            see _os_sleep
 *-------------------------------------------------------------------------------------------------*/
error_code _os9_sleep(u_int32 *ticks)
{
	return _os_sleep(ticks);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_create
 * Description: Create a file and open it (I$Create); an existing file is truncated.
 * Parameter:   const char *name                      path name
 *              u_int32 mode                          access mode (FAM_*)
 *              path_id *path                         receives the path number
 *              u_int32 perm                          permissions (attribute byte of modes.h)
 * Return:      error_code                            0 or the error number
 *-------------------------------------------------------------------------------------------------*/
error_code _os_create(const char *name, u_int32 mode, path_id *path, u_int32 perm, ...)
{
	int rc;
	if (name == NULL || path == NULL) return Q9_ERR_PARAM;
	rc = q9a_svc4(Q9A_CREATE_SVC, name, (int)mode, attr_to_perm((int)perm), 0);
	if (rc < 0) return (error_code)(-rc);
	*path = (path_id)rc;
	return 0;
}
