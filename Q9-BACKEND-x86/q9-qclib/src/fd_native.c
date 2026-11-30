/*-------------------------------------------------------------------------------------------------
 * File:        fd_native.c
 *
 * Description: x86 file descriptor services: read and write the 48-byte file descriptor
 *              (fd_stats), stat/fstat, chmod, makdir and chown. Experimental: not yet validated
 *              on the target system.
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
#include <rbf.h>
#include "q9_x86_svc.h"

extern int q9_x86_getstat(unsigned int, unsigned int, void *);
extern int q9_x86_setstat(unsigned int, unsigned int, void *);

/* GetStat SS_FD takes {size, buffer}, SetStat SS_FD takes {buffer}. */

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_gs_fd
 * Description: Read the file descriptor of a path.
 * Parameter:   unsigned int path                     path number
 *              unsigned int size                     size of the buffer
 *              fd_stats *buffer                      receives the descriptor
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_gs_fd(unsigned int path, unsigned int size, fd_stats *buffer)
{
	unsigned int parameters[2];

	if (!buffer || size < sizeof(fd_stats))
		return -1;
	parameters[0] = size;
	parameters[1] = (unsigned int)buffer;
	return q9_x86_getstat(path, Q9_SS_FD, parameters);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_ss_fd
 * Description: Write the file descriptor of a path.
 * Parameter:   unsigned int path                     path number
 *              fd_stats *buffer                      new descriptor
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_ss_fd(unsigned int path, fd_stats *buffer)
{
	unsigned int pointer;

	if (!buffer)
		return -1;
	pointer = (unsigned int)buffer;
	return q9_x86_setstat(path, Q9_SS_FD, &pointer);
}

#include <UNIX/stat.h>
extern int errno;

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_gs_fdaddr
 * Description: Read the address of the file descriptor (used as inode number).
 * Parameter:   unsigned int path                     path number
 *              unsigned int *address                 receives the address
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_gs_fdaddr(unsigned int path, unsigned int *address)
{
	return q9_x86_getstat(path, Q9_SS_FDADDR, address);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fstat
 * Description: Fill a stat structure for an open path. st_dev and st_rdev are always 0.
 * Parameter:   int path                              path number
 *              struct stat *info                     receives the status
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int fstat(int path, struct stat *info)
{
	fd_stats descriptor;
	unsigned int address;
	int error;

	if (!info)
		return -1;
	error = _os_gs_fd(path, sizeof descriptor, &descriptor);
	if (!error)
		error = _os_gs_fdaddr(path, &address);
	if (error) {
		errno = error;
		return -1;
	}
	info->st_mode  = descriptor.fd_flag;
	info->st_nlink = descriptor.fd_links;
	info->st_uid   = descriptor.fd_owner;
	info->st_gid   = descriptor.fd_group;
	info->st_size  = descriptor.fd_size;
	info->st_atime = descriptor.fd_atime;
	info->st_mtime = descriptor.fd_mtime;
	info->st_ctime = descriptor.fd_utime;
	info->st_ino   = address;
	info->st_dev   = 0;
	info->st_rdev  = 0;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_open_meta
 * Description: Open a file or, if that is refused, a directory for reading its metadata.
 * Parameter:   const char *name                      path name
 *              unsigned int *path                    receives the path number
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
static int q9_open_meta(const char *name, unsigned int *path)
{
	int error;

	if (!name || !path)
		return -1;
	error = _os_open(name, 0, path);
	if (error == Q9_ERR_NOACCESS)
		error = _os_open(name, FAM_DIR, path);
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    stat
 * Description: Fill a stat structure for a path name.
 * Parameter:   const char *name                      path name
 *              struct stat *info                     receives the status
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int stat(const char *name, struct stat *info)
{
	unsigned int path;
	int error, result;

	if (!info)
		return -1;
	error = q9_open_meta(name, &path);
	if (error) {
		errno = error;
		return -1;
	}
	result = fstat(path, info);
	error = _os_close(path);
	if (!result && error) {
		errno = error;
		return -1;
	}
	return result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    chmod
 * Description: Set the permission attributes of a file or directory.
 * Parameter:   const char *name                      path name
 *              int permissions                       new attributes (16 bit)
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int chmod(const char *name, int permissions)
{
	unsigned int path, attributes;
	int error, close_error;

	error = q9_open_meta(name, &path);
	if (error) {
		errno = error;
		return -1;
	}
	attributes = (unsigned short)permissions;
	error = q9_x86_setstat(path, Q9_SS_ATTR, &attributes);
	close_error = _os_close(path);
	if (!error)
		error = close_error;
	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}

extern int q9_trap_block(int *);

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_makdir
 * Description: Create a directory.
 * Parameter:   const char *name                      path name
 *              unsigned int mode                     access mode (16 bit, without initial size)
 *              unsigned int permissions              permissions
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_makdir(const char *name, unsigned int mode, unsigned int permissions)
{
	unsigned int block[6];
	int i;

	if (!name || mode > 65535U || (mode & FAM_SIZE))
		return -1;
	for (i = 0; i < 6; ++i)
		block[i] = 0;
	block[0] = Q9_HDR_MAKDIR;
	block[2] = Q9_BLK_MAKDIR;
	block[3] = (unsigned int)name;
	*(unsigned short *)((char *)block + Q9_OFS_MODE) = mode;
	*(unsigned int *)((char *)block + Q9_OFS_RESULT) = permissions;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    makdir
 * Description: Create a directory, error number in errno. An initial size is not supported.
 * Parameter:   const char *name                      path name
 *              int mode                              access mode
 *              int permissions                       permissions
 *              int initial_size                      must be 0
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int makdir(const char *name, int mode, int permissions, int initial_size)
{
	int error;

	if (initial_size || (mode & FAM_SIZE))
		return -1;
	error = q9_x86_makdir(name, (unsigned short)mode, (unsigned short)permissions);
	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    chown
 * Description: Set the owner of a file: read the descriptor, change group and owner (16 bit each)
 *              and
 *              write it back; all other fields are kept.
 * Parameter:   const char *name                      path name
 *              int owner                             group in the high, user in the low 16 bits
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int chown(const char *name, int owner)
{
	unsigned int path;
	fd_stats descriptor;
	int error, close_error;

	if (!name)
		return -1;
	error = _os_open(name, FAM_READ | FAM_WRITE, &path);
	if (error == Q9_ERR_NOACCESS)
		error = _os_open(name, FAM_READ | FAM_WRITE | FAM_DIR, &path);
	if (error) {
		errno = error;
		return -1;
	}
	error = _os_gs_fd(path, sizeof descriptor, &descriptor);
	if (!error) {
		descriptor.fd_group = (unsigned int)owner >> 16;
		descriptor.fd_owner = (unsigned int)owner & 65535U;
		error = _os_ss_fd(path, &descriptor);
	}
	close_error = _os_close(path);
	if (!error)
		error = close_error;
	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}
