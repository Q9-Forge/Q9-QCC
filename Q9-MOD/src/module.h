/*-------------------------------------------------------------------------------------------------
 * File:        module.h
 *
 * Description: Q9 module header of the 32- and 64-bit ports (88 bytes, little-endian): field
 *              offsets, size/parity/CRC finalisation and validation. Layout as in Q9-OS
 *              kernel/kernel_common/q9k_module.h.
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version                                                          | cla
 * 26-12-11| 0.11| Access, attribute/revision, edition and data bias fields                 | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef QMOD_MODULE_H
#define QMOD_MODULE_H

#include <stddef.h>

#define MODULE_HEADER_SIZE   0x58UL
#define MODULE_TRAILER_SIZE  4UL     /* one zero byte, then the complemented CRC-24 */

/* Byte offsets of the common module header. */
#define MODULE_SYNC          0x00UL  /* u16 architecture sync word */
#define MODULE_SYSREV        0x02UL  /* u16 system revision */
#define MODULE_SIZE          0x04UL  /* u32 module size */
#define MODULE_NAME          0x0CUL  /* u32 offset to the module name */
#define MODULE_ACCESS        0x10UL  /* u16 access permissions */
#define MODULE_TYLAN         0x12UL  /* u16 type (high byte) / language (low byte) */
#define MODULE_ATTREV        0x14UL  /* u16 attributes (high byte) / revision (low byte) */
#define MODULE_EDITION       0x16UL  /* u16 edition */
#define MODULE_EXEC          0x24UL  /* u32 offset to the execution entry */
#define MODULE_DATA          0x2CUL  /* u32 static data size */
#define MODULE_STACK         0x30UL  /* u32 stack size */
#define MODULE_IDATA         0x34UL  /* u32 offset to the initialised data */
#define MODULE_IDREF         0x38UL  /* u32 offset to the data reference lists */
#define MODULE_DBIAS         0x44UL  /* u32 bias of the static data pointer */
#define MODULE_DBIAS2        0x48UL  /* u32 bias of the second data window (RV64) */
#define MODULE_PARITY        0x56UL  /* u16 complement of the XOR of header words 0..42 */

#define MODULE_CRC_START     0xFFFFFFUL
#define MODULE_CRC_RESIDUE   0x800FE3UL
#define MODULE_MAX_NAME      64

typedef struct ModuleInfo {
    unsigned long size;
    unsigned int type;
    unsigned int language;
    unsigned long exec;
    unsigned long parity;
    char name[MODULE_MAX_NAME];
} ModuleInfo;

unsigned long module_get16(const unsigned char *at);
unsigned long module_get32(const unsigned char *at);
void module_put16(unsigned char *at, unsigned long value);
void module_put32(unsigned char *at, unsigned long value);
unsigned long module_crc24(const unsigned char *data, unsigned long size, unsigned long crc);
void module_finalize(unsigned char *image, unsigned long size);
const char *module_validate(const unsigned char *image, unsigned long size, unsigned long sync,
                            ModuleInfo *info);

#endif
