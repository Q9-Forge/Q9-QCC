/*-------------------------------------------------------------------------------------------------
 * File:        rbf.h
 *
 * Description: Disk (random block file) structures and the file descriptor calls of the target
 *              runtime. Layouts are derived from the documented on-disk format; names follow the
 *              documented interface so that existing target programs compile unchanged. Only
 *              members with a documented C name are named; gaps are unnamed filler so that the
 *              documented offsets hold.
 * Owner:       afoe / cla
 * Version:     0.31
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-30| 0.10| Initial version                                                          | afoe
 * 26-10-02| 0.20| fd_att/fd_own_group/fd_own_user named for chown(3)                       | afoe
 * 26-11-26| 0.21| x86 runtime variant of fd_stats, _os_gs_fdaddr                          | afoe
 * 26-11-30| 0.30| Migration: file and block headers, neutral wording                       | cla
 * 26-12-06| 0.31| _os_gs_fdaddr also on 68k (there it returns QErr$UnkSvc, see below)      | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_RBF_H
#define Q9_RBF_H

#include <types.h>

/*-------------------------------------------------------------------------------------------------
 * Block:       Sector0
 * Description: Identification sector (LSN 0) of a disk; layout from the disk format. The type
 *              name denotes a pointer to the sector layout: callers cast a sector buffer to it
 *              and access the members with ->.
 *-------------------------------------------------------------------------------------------------*/
typedef struct {
	unsigned char dd_tot[3];       /* @0  total sectors, big-endian, 3 bytes */
	unsigned char dd_tks;          /* @3  track size */
	u_int16       dd_map;          /* @4  bytes in the allocation map */
	u_int16       dd_bit;          /* @6  sectors per map bit */
	unsigned char dd_dir[3];       /* @8  sector of the root directory */
	unsigned char _filler_11[20];  /* @11 .. @30, members without a documented C name */
	char          dd_name[32];     /* @31 volume name, bit 7 set on last character */
} *Sector0;

/*-------------------------------------------------------------------------------------------------
 * Block:       fd_stats
 * Description: File descriptor as returned by _os_gs_fd and written by _os_ss_fd.
 *              x86 runtime: native GetStat result (48 bytes), distinct from the on-disk sector.
 *              68k runtime: the file descriptor sector itself; the owner bytes are named flat
 *              (same offsets, same total size).
 *-------------------------------------------------------------------------------------------------*/
#ifdef __Q9_X86__
typedef struct {
    u_int32 fd_sync;
    u_int32 fd_parity;
    u_int32 fd_flag;
    u_int16 fd_host;
    u_int16 fd_group;
    u_int16 fd_owner;
    u_int16 fd_links;
    u_int32 fd_size;
    u_int32 fd_ctime;
    u_int32 fd_atime;
    u_int32 fd_mtime;
    u_int32 fd_utime;
    u_int32 fd_btime;
    u_int16 fd_rev;
    u_int16 fd_unused;
} fd_stats;
#else
typedef struct {
	unsigned char fd_att;          /* @0  file attributes */
	unsigned char fd_own_group;    /* @1  owner group id */
	unsigned char fd_own_user;     /* @2  owner user id */
	unsigned char fd_date[5];      /* @3  year, month, day, hour, minute */
	unsigned char _filler_8[248];  /* @8  .. @255, remaining descriptor members */
} fd_stats;
#endif

/*-------------------------------------------------------------------------------------------------
 * Block:       file descriptor calls
 * Description: Read and write the file descriptor of an open path. Each returns 0 on success or
 *              an error code.
 *-------------------------------------------------------------------------------------------------*/
extern error_code _os_gs_fd(path_id path, u_int32 size, fd_stats *fdbuf);
#ifndef __Q9_ARM64__
/* Byte address of the file descriptor (used as inode number). The 68k file managers have no
   status code for it; there the call returns QErr$UnkSvc and leaves *address unchanged. */
extern error_code _os_gs_fdaddr(path_id path, u_int32 *address);
#endif
extern error_code _os_ss_fd(path_id path, fd_stats *fdinfo);

#endif /* Q9_RBF_H */
