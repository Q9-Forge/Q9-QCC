/*-------------------------------------------------------------------------------------------------
 * File:        syscalls_native.c
 *
 * Description: x86 system service wrappers: path services (open, create, close, read, write,
 *              seek, delete, status), module, process and memory services. Each wrapper fills a
 *              parameter block and passes it to q9_trap_block. Experimental: not yet validated on
 *              the target system.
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
#include <module.h>
#include "q9_x86_svc.h"

extern int q9_trap_block(int *);
int errno;

/*-------------------------------------------------------------------------------------------------
 * Parameter blocks are arrays of 32-bit words. Word 0 = format | service code, word 1 = 0,
 * word 2 = block size in bytes, followed by the service arguments. 16-bit fields are packed
 * and may sit at unaligned offsets.
 *-------------------------------------------------------------------------------------------------*/

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_blk_init
 * Description: Clear a parameter block and write its header words.
 * Parameter:   unsigned int *block                   parameter block
 *              int words                             number of 32-bit words to clear
 *              int code                              service code
 *              int size                              block size in bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9_blk_init(unsigned int *block, int words, int code, int size)
{
	int i;

	for (i = 0; i < words; ++i)
		block[i] = 0;
	block[0] = Q9_BLK_FORMAT1 | code;
	block[2] = size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_open
 * Description: Open a path.
 * Parameter:   const char *name                      path name
 *              unsigned int mode                     access mode (16 bit)
 *              unsigned int *path                    receives the path number
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_open(const char *name, unsigned int mode, unsigned int *path)
{
	unsigned int block[6];
	int error;

	if (!name || !path || mode > 65535U)
		return -1;
	q9_blk_init(block, 6, Q9_SVC_OPEN, Q9_BLK_OPEN);
	block[3] = (unsigned int)name;
	*(unsigned short *)((char *)block + Q9_OFS_MODE) = mode;
	error = q9_trap_block((int *)block);
	if (!error)
		*path = *(unsigned int *)((char *)block + Q9_OFS_RESULT);
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_close
 * Description: Close a path.
 * Parameter:   unsigned int path                     path number
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_close(unsigned int path)
{
	unsigned int block[4];

	q9_blk_init(block, 4, Q9_SVC_CLOSE, Q9_BLK_PATH);
	block[3] = path;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_svc_transfer
 * Description: Common part of read and write: transfer bytes over a path.
 * Parameter:   int code                              Q9_SVC_READ or Q9_SVC_WRITE
 *              unsigned int path                     path number
 *              void *buffer                          data buffer
 *              unsigned int *count                   in: bytes requested, out: bytes transferred
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
static int q9_svc_transfer(int code, unsigned int path, void *buffer, unsigned int *count)
{
	unsigned int block[6];
	int error;

	if (!count || (!buffer && *count))
		return -1;
	q9_blk_init(block, 6, code, Q9_BLK_TRANSFER);
	block[3] = path;
	block[4] = (unsigned int)buffer;
	block[5] = *count;
	error = q9_trap_block((int *)block);
	*count = block[5];
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_read
 * Description: Read bytes from a path.
 * Parameter:   unsigned int path                     path number
 *              void *buffer                          destination
 *              unsigned int *count                   in: bytes requested, out: bytes read
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_read(unsigned int path, void *buffer, unsigned int *count)
{
	return q9_svc_transfer(Q9_SVC_READ, path, buffer, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_write
 * Description: Write bytes to a path.
 * Parameter:   unsigned int path                     path number
 *              void *buffer                          source
 *              unsigned int *count                   in: bytes to write, out: bytes written
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_write(unsigned int path, void *buffer, unsigned int *count)
{
	return q9_svc_transfer(Q9_SVC_WRITE, path, buffer, count);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_seek
 * Description: Set the file position of a path.
 * Parameter:   unsigned int path                     path number
 *              unsigned int position                 new absolute position
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_seek(unsigned int path, unsigned int position)
{
	unsigned int block[5];

	q9_blk_init(block, 5, Q9_SVC_SEEK, Q9_BLK_SEEK);
	block[3] = path;
	block[4] = position;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_delete
 * Description: Delete a file.
 * Parameter:   const char *name                      path name
 *              unsigned int mode                     access mode (16 bit)
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_delete(const char *name, unsigned int mode)
{
	unsigned int block[5];

	if (!name || mode > 65535U)
		return -1;
	q9_blk_init(block, 5, Q9_SVC_DELETE, Q9_BLK_DELETE);
	block[3] = (unsigned int)name;
	*(unsigned short *)((char *)block + Q9_OFS_MODE) = mode;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_create
 * Description: Create a file and open it. The form with an initial size is not supported.
 * Parameter:   const char *name                      path name
 *              unsigned int mode                     access mode (16 bit)
 *              unsigned int *path                    receives the path number
 *              unsigned int permissions              file permissions
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_create(const char *name, unsigned int mode, unsigned int *path, unsigned int permissions)
{
	unsigned int block[8];
	int error;

	if (!name || !path || mode > 65535U || (mode & Q9_MODE_INITSIZE))
		return -1;
	q9_blk_init(block, 8, Q9_SVC_CREATE, Q9_BLK_CREATE);
	block[3] = (unsigned int)name;
	*(unsigned short *)((char *)block + Q9_OFS_MODE) = mode;
	*(unsigned int *)((char *)block + Q9_OFS_PERM) = permissions;
	error = q9_trap_block((int *)block);
	if (!error)
		*path = *(unsigned int *)((char *)block + Q9_OFS_RESULT);
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_svc_status
 * Description: Common part of GetStat and SetStat.
 * Parameter:   int code                              Q9_SVC_GETSTAT or Q9_SVC_SETSTAT
 *              unsigned int path                     path number
 *              unsigned int status                   status code (16 bit)
 *              void *buffer                          status argument
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
static int q9_svc_status(int code, unsigned int path, unsigned int status, void *buffer)
{
	unsigned int block[6];

	if (status > 65535U || !buffer)
		return -1;
	q9_blk_init(block, 6, code, Q9_BLK_STATUS);
	block[3] = path;
	*(unsigned short *)((char *)block + Q9_OFS_MODE) = status;
	*(unsigned int *)((char *)block + Q9_OFS_RESULT) = (unsigned int)buffer;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_getstat
 * Description: Read path status.
 * Parameter:   unsigned int path                     path number
 *              unsigned int status                   status code
 *              void *buffer                          status argument
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_getstat(unsigned int path, unsigned int status, void *buffer)
{
	return q9_svc_status(Q9_SVC_GETSTAT, path, status, buffer);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_setstat
 * Description: Set path status.
 * Parameter:   unsigned int path                     path number
 *              unsigned int status                   status code
 *              void *buffer                          status argument
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_setstat(unsigned int path, unsigned int status, void *buffer)
{
	return q9_svc_status(Q9_SVC_SETSTAT, path, status, buffer);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getstat
 * Description: Read path status, error number in errno.
 * Parameter:   int path                              path number
 *              int status                            status code
 *              void *buffer                          status argument
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int getstat(int path, int status, void *buffer)
{
	int error = q9_x86_getstat(path, status, buffer);

	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    setstat
 * Description: Set path status, error number in errno.
 * Parameter:   int path                              path number
 *              int status                            status code
 *              void *buffer                          status argument
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int setstat(int path, int status, void *buffer)
{
	int error = q9_x86_setstat(path, status, buffer);

	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_gs_pos
 * Description: Read the current file position.
 * Parameter:   unsigned int path                     path number
 *              unsigned int *position                receives the position
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_gs_pos(unsigned int path, unsigned int *position)
{
	return q9_x86_getstat(path, Q9_SS_POS, position);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_gs_size
 * Description: Read the file size.
 * Parameter:   unsigned int path                     path number
 *              unsigned int *size                    receives the size
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_gs_size(unsigned int path, unsigned int *size)
{
	return q9_x86_getstat(path, Q9_SS_SIZE, size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_gs_devnm
 * Description: Read the device name of a path.
 * Parameter:   unsigned int path                     path number
 *              char *name                            receives the device name
 * Return:      int                                   0 or error number
 *-------------------------------------------------------------------------------------------------*/
int _os_gs_devnm(unsigned int path, char *name)
{
	return q9_x86_getstat(path, Q9_SS_DEVNM, name);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _gs_devn
 * Description: Read the device name of a path, error number in errno.
 * Parameter:   int path                              path number
 *              char *name                            receives the device name
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int _gs_devn(int path, char *name)
{
	return getstat(path, Q9_SS_DEVNM, name);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    unlinkx
 * Description: Delete a file with an explicit access mode, error number in errno.
 * Parameter:   const char *name                      path name
 *              int mode                              access mode
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int unlinkx(const char *name, int mode)
{
	int error = _os_delete(name, mode);

	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    remove
 * Description: Delete a file.
 * Parameter:   const char *name                      path name
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int remove(const char *name)
{
	return unlinkx(name, 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    unlink
 * Description: Delete a file.
 * Parameter:   const char *name                      path name
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int unlink(const char *name)
{
	return unlinkx(name, 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_get_moddir
 * Description: Copy the module directory.
 * Parameter:   void *buffer                          destination
 *              unsigned int *count                   in: buffer size, out: bytes copied
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_get_moddir(void *buffer, unsigned int *count)
{
	unsigned int block[5];
	int error;

	if (!buffer || !count)
		return -1;
	q9_blk_init(block, 5, Q9_SVC_MODDIR, Q9_BLK_TABLE);
	block[3] = (unsigned int)buffer;
	block[4] = *count;
	error = q9_trap_block((int *)block);
	*count = block[4];
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_get_prtbl
 * Description: Copy the process table.
 * Parameter:   void *buffer                          destination
 *              unsigned int *count                   in: buffer size, out: bytes copied
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_get_prtbl(void *buffer, unsigned int *count)
{
	unsigned int block[5];
	int error;

	if (!buffer || !count)
		return -1;
	q9_blk_init(block, 5, Q9_SVC_PRTBL, Q9_BLK_TABLE);
	block[3] = (unsigned int)buffer;
	block[4] = *count;
	error = q9_trap_block((int *)block);
	*count = block[4];
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_gprdsc
 * Description: Copy the descriptor of a process.
 * Parameter:   unsigned int pid                      process ID
 *              void *buffer                          destination
 *              unsigned int *count                   in: buffer size, out: bytes copied
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_gprdsc(unsigned int pid, void *buffer, unsigned int *count)
{
	unsigned int block[6];
	int error;

	if (!buffer || !count)
		return -1;
	q9_blk_init(block, 6, Q9_SVC_GPRDSC, Q9_BLK_GPRDSC);
	block[3] = pid;
	block[4] = (unsigned int)buffer;
	block[5] = *count;
	error = q9_trap_block((int *)block);
	*count = block[5];
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_device_list
 * Description: Read the address of the device table.
 * Parameter:   unsigned int *address                 receives the address
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_device_list(unsigned int *address)
{
	unsigned int block[4];
	int error;

	if (!address)
		return -1;
	q9_blk_init(block, 4, Q9_SVC_DEVLIST, Q9_BLK_PATH);
	error = q9_trap_block((int *)block);
	if (!error)
		*address = block[3];
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_link
 * Description: Link to a module in memory. Name, type and attributes are passed in the block and
 *              updated
 *              from it; the block fields are values, not pointers to the caller's variables.
 * Parameter:   char **name                           in: module name, out: name pointer after the module name
 *              mh_com **head                         receives the module header
 *              void **entry                          receives the entry point
 *              unsigned short *type                  in/out: type/language
 *              unsigned short *attr                  in/out: attributes/revision
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_link(char **name, mh_com **head, void **entry, unsigned short *type, unsigned short *attr)
{
	unsigned int block[7];
	int error;

	if (!name || !*name || !head || !entry || !type || !attr)
		return -1;
	q9_blk_init(block, 7, Q9_SVC_LINK, Q9_BLK_LINK);
	block[3] = (unsigned int)*name;
	*(unsigned short *)((char *)block + Q9_OFS_TYPE) = *type;
	*(unsigned short *)((char *)block + Q9_OFS_ATTR) = *attr;
	error = q9_trap_block((int *)block);
	if (!error) {
		*name = (char *)block[3];
		*head = (mh_com *)block[4];
		*entry = (void *)block[5];
		*type = *(unsigned short *)((char *)block + Q9_OFS_TYPE);
		*attr = *(unsigned short *)((char *)block + Q9_OFS_ATTR);
	}
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_unlink
 * Description: Release a linked module.
 * Parameter:   mh_com *head                          module header
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_unlink(mh_com *head)
{
	unsigned int block[4];

	if (!head)
		return -1;
	q9_blk_init(block, 4, Q9_SVC_UNLINK, Q9_BLK_WORD);
	block[3] = (unsigned int)head;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_copy_memory
 * Description: Copy memory from another process.
 * Parameter:   unsigned int pid                      source process ID
 *              unsigned int count                    number of bytes
 *              void *from                            source address in the other process
 *              void *to                              destination
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_copy_memory(unsigned int pid, unsigned int count, void *from, void *to)
{
	unsigned int block[7];

	if (count && (!from || !to))
		return -1;
	q9_blk_init(block, 7, Q9_SVC_CPYMEM, Q9_BLK_CPYMEM);
	block[3] = pid;
	block[4] = (unsigned int)from;
	block[5] = (unsigned int)to;
	block[6] = count;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    attach
 * Description: Attach a device.
 * Parameter:   const char *name                      device name
 *              int mode                              access mode (16 bit)
 * Return:      void *                                device table entry, or 0 with errno set
 *-------------------------------------------------------------------------------------------------*/
void *attach(const char *name, int mode)
{
	unsigned int block[6];
	int error;

	if (!name || mode < 0 || mode > 65535)
		return (void *)0;
	q9_blk_init(block, 6, Q9_SVC_ATTACH, Q9_BLK_ATTACH);
	block[3] = (unsigned int)name;
	*(unsigned short *)((char *)block + Q9_OFS_MODE) = mode;
	error = q9_trap_block((int *)block);
	if (error) {
		errno = error;
		return (void *)0;
	}
	return (void *)*(unsigned int *)((char *)block + Q9_OFS_RESULT);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    detach
 * Description: Detach a device.
 * Parameter:   void *device                          device table entry from attach
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int detach(void *device)
{
	unsigned int block[4];
	int error;

	if (!device)
		return -1;
	q9_blk_init(block, 4, Q9_SVC_DETACH, Q9_BLK_WORD);
	block[3] = (unsigned int)device;
	error = q9_trap_block((int *)block);
	if (error) {
		errno = error;
		return -1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os9_sleep
 * Description: Sleep for a number of ticks. With the high bit set the value counts 1/256 seconds;
 *              the
 *              conversion is done by the system, so no tick rate is assumed here.
 * Parameter:   unsigned int *ticks                   in: ticks to sleep, out: ticks remaining
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os9_sleep(unsigned int *ticks)
{
	unsigned int block[5];
	int error;

	if (!ticks)
		return -1;
	q9_blk_init(block, 5, Q9_SVC_SLEEP, Q9_BLK_SLEEP);
	block[3] = *ticks;
	error = q9_trap_block((int *)block);
	*ticks = block[3];
	return error;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _os_load
 * Description: Load a module file and link to the first module in it.
 * Parameter:   const char *name                      file name
 *              mh_com **head                         receives the module header
 *              void **entry                          receives the entry point
 *              unsigned int mode                     access mode (16 bit)
 *              unsigned short *type                  in/out: type/language
 *              unsigned short *attr                  in/out: attributes/revision
 *              unsigned int color                    memory color (16 bit)
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int _os_load(const char *name, mh_com **head, void **entry, unsigned int mode,
             unsigned short *type, unsigned short *attr, unsigned int color)
{
	unsigned int block[9];
	int error;

	if (!name || !head || !entry || !type || !attr || mode > 65535U || color > 65535U)
		return -1;
	q9_blk_init(block, 9, Q9_SVC_LOAD, Q9_BLK_LOAD);
	block[3] = (unsigned int)name;
	block[6] = mode;
	*(unsigned short *)((char *)block + Q9_OFS_LOAD_TYPE) = *type;
	*(unsigned short *)((char *)block + Q9_OFS_LOAD_ATTR) = *attr;
	*(unsigned short *)((char *)block + Q9_OFS_LOAD_COLOR) = color;
	error = q9_trap_block((int *)block);
	if (!error) {
		*head = (mh_com *)block[4];
		*entry = (void *)block[5];
		*type = *(unsigned short *)((char *)block + Q9_OFS_LOAD_TYPE);
		*attr = *(unsigned short *)((char *)block + Q9_OFS_LOAD_ATTR);
	}
	return error;
}

struct q9_gblkmp_info {
	unsigned int minimum_block;
	unsigned int fragments;
	unsigned int total_ram;
	unsigned int total_free;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_gblkmp
 * Description: Read the free memory map and the memory totals (used by mfree).
 * Parameter:   void *map                             receives 128 address/size pairs (1024 bytes)
 *              struct q9_gblkmp_info *info           receives block size, fragments and totals
 * Return:      int                                   0 or error number, -1 on invalid arguments
 *-------------------------------------------------------------------------------------------------*/
int q9_gblkmp(void *map, struct q9_gblkmp_info *info)
{
	unsigned int block[10];
	int error;

	if (!map || !info)
		return -1;
	q9_blk_init(block, 10, Q9_SVC_GBLKMP, Q9_BLK_GBLKMP);
	block[4] = (unsigned int)map;
	block[5] = Q9_GBLKMP_BYTES;
	error = q9_trap_block((int *)block);
	if (!error) {
		info->minimum_block = block[6];
		info->fragments = block[7];
		info->total_ram = block[8];
		info->total_free = block[9];
	}
	return error;
}
