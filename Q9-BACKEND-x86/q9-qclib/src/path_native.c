/*-------------------------------------------------------------------------------------------------
 * File:        path_native.c
 *
 * Description: x86 path adapter for the stream layer in file.c: open with C mode strings, close,
 *              read, write and seek with origin. Experimental: not yet validated on the target
 *              system; append mode is not supported.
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
 * 26-11-30| 0.20| Migration: English, neutral wording, headers, named constants            | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include "q9_x86_svc.h"

extern int q9_trap_block(int *);
extern int _os_open(const char *, unsigned int, unsigned int *);
extern int _os_create(const char *, unsigned int, unsigned int *, unsigned int);
extern int _os_close(unsigned int);
extern int q9_x86_setstat(unsigned int, unsigned int, void *);
extern int errno;

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_path_open
 * Description: Open a path with a C mode string ("r", "w", "r+", "w+", optional "b"). "w"
 *              truncates an
 *              existing file and keeps its directory entry and permissions; only "path not found"
 *              leads to
 *              a create, which is done with the no-create-race bit set.
 * Parameter:   const char *name                      path name
 *              const char *mode                      C mode string
 * Return:      int                                   path number, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_path_open(const char *name, const char *mode)
{
	unsigned int path, size = 0;
	int access, error, plus = 0, binary = 0;
	const char *p;

	if (!name || !mode || (mode[0] != 'r' && mode[0] != 'w'))
		return -1;
	p = mode + 1;
	while (*p) {
		if (*p == '+' && !plus)
			plus = 1;
		else if (*p == 'b' && !binary)
			binary = 1;
		else
			return -1;
		++p;
	}
	access = plus ? Q9_MODE_UPDATE : (mode[0] == 'r' ? Q9_MODE_READ : Q9_MODE_WRITE);
	error = _os_open(name, access, &path);
	if (mode[0] == 'w') {
		if (!error) {
			/* Truncate: SS_SIZE takes a pointer to the new 32-bit size. */
			error = q9_x86_setstat(path, Q9_SS_SIZE, &size);
			if (error)
				_os_close(path);
		} else if (error == Q9_ERR_NOTFOUND) {
			error = _os_create(name, access | Q9_MODE_NOCREATE, &path, Q9_PERM_OWNER_RW);
		}
	}
	if (error) {
		errno = error;
		return -1;
	}
	return path;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_path_close
 * Description: Close a path.
 * Parameter:   int path                              path number
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_path_close(int path)
{
	unsigned int block[4];

	if (path < 0)
		return -1;
	block[0] = Q9_HDR_CLOSE;
	block[1] = 0;
	block[2] = Q9_BLK_PATH;
	block[3] = path;
	return q9_trap_block((int *)block) == 0 ? 0 : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_path_transfer
 * Description: Common part of read and write. End of file on read counts as 0 bytes.
 * Parameter:   int code                              Q9_SVC_READ or Q9_SVC_WRITE
 *              int path                              path number
 *              char *buffer                          data buffer
 *              int count                             number of bytes
 * Return:      int                                   bytes transferred, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_path_transfer(int code, int path, char *buffer, int count)
{
	unsigned int block[6];
	int error;

	if (path < 0 || count < 0 || (!buffer && count))
		return -1;
	block[0] = Q9_HDR_FORMAT1 | code;
	block[1] = 0;
	block[2] = Q9_BLK_TRANSFER;
	block[3] = path;
	block[4] = (unsigned int)buffer;
	block[5] = count;
	error = q9_trap_block((int *)block);
	if (error == Q9_ERR_EOF && code == Q9_SVC_READ)
		return 0;
	if (error || block[5] > (unsigned int)count)
		return -1;
	return block[5];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_path_read
 * Description: Read bytes from a path.
 * Parameter:   int path                              path number
 *              char *buffer                          destination
 *              int count                             bytes requested
 * Return:      int                                   bytes read (0 at end of file), or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_path_read(int path, char *buffer, int count)
{
	return q9_path_transfer(Q9_SVC_READ, path, buffer, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_path_write
 * Description: Write bytes to a path.
 * Parameter:   int path                              path number
 *              const char *buffer                    source
 *              int count                             bytes to write
 * Return:      int                                   bytes written, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_path_write(int path, const char *buffer, int count)
{
	return q9_path_transfer(Q9_SVC_WRITE, path, (char *)buffer, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_path_seek
 * Description: Set the file position relative to start (0), current position (1) or end (2). The
 *              base
 *              position is read with GetStat SS_POS or SS_SIZE; overflow and negative results are
 *              refused.
 * Parameter:   int path                              path number
 *              int offset                            signed offset
 *              int origin                            0, 1 or 2
 * Return:      int                                   new position, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_path_seek(int path, int offset, int origin)
{
	unsigned int block[6], position = 0;
	int i;

	if (path < 0 || origin < 0 || origin > 2)
		return -1;
	for (i = 0; i < 6; ++i)
		block[i] = 0;
	if (origin) {
		block[0] = Q9_HDR_GETSTAT;
		block[2] = Q9_BLK_STATUS;
		block[3] = path;
		block[4] = origin == 1 ? Q9_SS_POS : Q9_SS_SIZE;
		*(unsigned int *)((char *)block + Q9_OFS_RESULT) = (unsigned int)&position;
		if (q9_trap_block((int *)block))
			return -1;
	}
	if (position > 2147483647U)
		return -1;
	if (offset < 0) {
		if ((unsigned int)(0U - (unsigned int)offset) > position)
			return -1;
	} else if ((unsigned int)offset > 2147483647U - position)
		return -1;
	position += offset;
	block[0] = Q9_HDR_SEEK;
	block[1] = 0;
	block[2] = Q9_BLK_SEEK;
	block[3] = path;
	block[4] = position;
	if (q9_trap_block((int *)block))
		return -1;
	return position;
}
