/*-------------------------------------------------------------------------------------------------
 * File:        q9_x86_svc.h
 *
 * Description: Private constants of the x86 system service layer: service codes, parameter block
 *              sizes, status codes, error numbers and mode bits used by the *_native.c wrappers.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-30| 0.10| Initial version (named constants for the service wrappers)               | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_X86_SVC_H
#define Q9_X86_SVC_H

/* Parameter block header: the high half of word 0 holds the block format (1), the low half
 * the service code. Word 1 is reserved (0), word 2 holds the block size in bytes. */
#define Q9_BLK_FORMAT1       0x10000U

/* Service codes */
#define Q9_SVC_CPYMEM        9
#define Q9_SVC_EXIT          17
#define Q9_SVC_GBLKMP        20
#define Q9_SVC_MODDIR        0x15
#define Q9_SVC_GPRDSC        0x16
#define Q9_SVC_PRTBL         0x17
#define Q9_SVC_LINK          32
#define Q9_SVC_LOAD          33
#define Q9_SVC_TIME          35
#define Q9_SVC_UNLINK        36
#define Q9_SVC_STIME         50
#define Q9_SVC_SLEEP         54
#define Q9_SVC_DEVLIST       0x93
#define Q9_SVC_ATTACH        150
#define Q9_SVC_CLOSE         0x98
#define Q9_SVC_CREATE        0x99
#define Q9_SVC_DELETE        0x9a
#define Q9_SVC_DETACH        155
#define Q9_SVC_GETSTAT       0x9d
#define Q9_SVC_MAKDIR        0x9e
#define Q9_SVC_OPEN          0x9f
#define Q9_SVC_READ          0xa0
#define Q9_SVC_SEEK          0xa2
#define Q9_SVC_SETSTAT       0xa3
#define Q9_SVC_WRITE         0xa4

/* Full header words (format 1 | code) for the wrappers that write word 0 directly */
#define Q9_HDR_CLOSE         0x00010098
#define Q9_HDR_GETSTAT       0x0001009d
#define Q9_HDR_SEEK          0x000100a2
#define Q9_HDR_FORMAT1       0x00010000
#define Q9_HDR_EXIT          0x10011
#define Q9_HDR_TIME          0x10023
#define Q9_HDR_STIME         0x10032
#define Q9_HDR_MAKDIR        0x1009e

/* Parameter block sizes in bytes */
#define Q9_BLK_PATH          0x10
#define Q9_BLK_DELETE        0x12
#define Q9_BLK_SEEK          0x14
#define Q9_BLK_OPEN          0x16
#define Q9_BLK_STATUS        0x16
#define Q9_BLK_TRANSFER      0x18
#define Q9_BLK_CREATE        0x1e
#define Q9_BLK_TABLE         0x14
#define Q9_BLK_GPRDSC        0x18
#define Q9_BLK_WORD          16
#define Q9_BLK_TIME          20
#define Q9_BLK_SLEEP         20
#define Q9_BLK_ATTACH        22
#define Q9_BLK_MAKDIR        22
#define Q9_BLK_LINK          28
#define Q9_BLK_CPYMEM        28
#define Q9_BLK_LOAD          34
#define Q9_BLK_GBLKMP        40

/* Byte offsets inside a parameter block */
#define Q9_OFS_MODE          16
#define Q9_OFS_RESULT        18
#define Q9_OFS_PERM          22
#define Q9_OFS_TYPE          24
#define Q9_OFS_ATTR          26
#define Q9_OFS_LOAD_TYPE     28
#define Q9_OFS_LOAD_ATTR     30
#define Q9_OFS_LOAD_COLOR    32

/* GetStat/SetStat codes */
#define Q9_SS_SIZE           2
#define Q9_SS_POS            5
#define Q9_SS_DEVNM          14
#define Q9_SS_FD             15
#define Q9_SS_ATTR           28
#define Q9_SS_FDADDR         0x7e

/* Error numbers */
#define Q9_ERR_EOF           211
#define Q9_ERR_NOACCESS      214
#define Q9_ERR_NOTFOUND      216

/* Access mode bits */
#define Q9_MODE_READ         1
#define Q9_MODE_WRITE        2
#define Q9_MODE_UPDATE       3
#define Q9_MODE_NOCREATE     0x400
#define Q9_MODE_INITSIZE     0x2000U
#define Q9_PERM_OWNER_RW     3

/* Memory map buffer of q9_gblkmp: 128 address/size pairs */
#define Q9_GBLKMP_BYTES      1024

#endif
