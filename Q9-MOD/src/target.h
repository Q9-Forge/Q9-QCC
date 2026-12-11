/*-------------------------------------------------------------------------------------------------
 * File:        target.h
 *
 * Description: Interface between the qmod driver and the per-target converters: each converter
 *              turns a linked ELF file into a module image whose header is filled in and whose
 *              last MODULE_TRAILER_SIZE bytes are reserved; the driver then finalises size,
 *              parity and CRC.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version: x86                                                     | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef QMOD_TARGET_H
#define QMOD_TARGET_H

#include "elf.h"

#define TARGET_X86_SYNC 0x4AFCUL

typedef struct ModuleImage {
    unsigned char *bytes;
    unsigned long size;         /* including the reserved trailer */
} ModuleImage;

int x86_convert(ElfFile *elf, ModuleImage *image);

#endif
