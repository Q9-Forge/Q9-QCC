/*-------------------------------------------------------------------------------------------------
 * File:        modes.h
 *
 * Description: File access mode bits, permission bits and the basic path I/O calls of the target
 *              runtime. Values are derived from the published system documentation; names follow
 *              the documented interface so that existing target programs compile unchanged.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-30| 0.10| Initial version                                                          | afoe
 * 26-11-26| 0.11| x86 runtime variants of the mode and permission bits                     | afoe
 * 26-11-30| 0.20| Migration: file and block headers, neutral wording                       | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_MODES_H
#define Q9_MODES_H

#include <types.h>

/*-------------------------------------------------------------------------------------------------
 * Block:       access mode bits
 * Description: Mode bits passed to _os_open/_os_create. Read, write and execute are bits 0..2.
 *              The x86 runtime uses a 16-bit mode word with additional directory, share and
 *              creation bits; the 68k runtime uses a single mode byte.
 *-------------------------------------------------------------------------------------------------*/
#define FAP_READ   0x01
#define FAP_WRITE  0x02

#define FAM_READ   0x01   /* mode bit 0 */
#define FAM_WRITE  0x02   /* mode bit 1 */
#define FAM_EXEC   0x04   /* mode bit 2 */
#ifdef __Q9_X86__
#define FAM_DIR       0x8000
#define FAM_NOCREATE  0x0400
#define FAM_APPEND    0x1000
#define FAM_SIZE      0x2000
#define FAM_NONSHARE  0x4000
#define FAM_BLKMODE   0x0080
#else
#define FAM_DIR    0x80
#endif

/*-------------------------------------------------------------------------------------------------
 * Block:       permission bits
 * Description: Owner, group and public permission bits of a file. The layout is selected per
 *              runtime ABI, not inferred from the CPU byte order.
 *-------------------------------------------------------------------------------------------------*/
#define S_IREAD    FAM_READ    /* synonym of FAM_READ */
#define S_IWRITE   FAM_WRITE   /* synonym of FAM_WRITE */
#ifdef __Q9_X86__
#define S_IGREAD   0x0010
#define S_IGWRITE  0x0020
#define S_IGEXEC   0x0040
#define S_IOREAD   0x0100
#define S_IOWRITE  0x0200
#define S_IOEXEC   0x0400
#define S_ISHARE   0x4000
#define S_IFDIR    0x8000
#else
#define S_IOREAD   0x08
#define S_IOWRITE  0x10
#define S_IOEXEC   0x20
#define S_ISHARE   0x40
#define S_IFDIR    0x80
#endif

#define S_IEXEC    FAM_EXEC    /* synonym of FAM_EXEC */

/*-------------------------------------------------------------------------------------------------
 * Block:       path I/O calls
 * Description: Basic path calls of the system library. Each returns 0 on success or an error code.
 *-------------------------------------------------------------------------------------------------*/
extern error_code _os_close(path_id path);
extern error_code _os_open(const char *name, u_int32 mode, path_id *path);
extern error_code _os_read(path_id path, void *buffer, u_int32 *count);
extern error_code _os_write(path_id path, void *buffer, u_int32 *count);
extern error_code _os_create(const char *name, u_int32 mode, path_id *path, u_int32 perm, ...);
extern error_code _os_seek(path_id path, u_int32 position);
extern error_code _os_delete(const char *name, u_int32 mode);

#endif /* Q9_MODES_H */
