/*-------------------------------------------------------------------------------------------------
 * File:        target.h
 *
 * Description: Interface between the qmod driver and the per-target converters: each converter
 *              turns a linked ELF file into a module image whose header is filled in and whose
 *              last MODULE_TRAILER_SIZE bytes are reserved; the driver then finalises size,
 *              parity and CRC.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version: x86                                                     | cla
 * 26-12-11| 0.20| ARM64 and RV64; header options for every converter                       | cla
 * 26-12-11| 0.30| ESP32                                                                    | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef QMOD_TARGET_H
#define QMOD_TARGET_H

#include "elf.h"

#define TARGET_X86_SYNC   0x4AFCUL
#define TARGET_ARM64_SYNC 0xFF79UL
#define TARGET_RV64_SYNC  0x5652UL
#define TARGET_ESP32_SYNC 0x5854UL

/* Header values given on the command line; a field is used only when its flag is set. */
typedef struct ModuleOptions {
    unsigned long stack;
    unsigned long tylan;
    unsigned long attrev;
    unsigned long data_bias;
    int stack_set;
    int tylan_set;
    int attrev_set;
    int data_bias_set;
    int resident;               /* esp32: linked for its final address, no QXR1 table */
} ModuleOptions;

typedef struct ModuleImage {
    unsigned char *bytes;
    unsigned long size;         /* including the reserved trailer */
} ModuleImage;

int x86_convert(ElfFile *elf, ModuleImage *image);
int arm64_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image);
int rv64_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image);
int esp32_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image);

#endif
