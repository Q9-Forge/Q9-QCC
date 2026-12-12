/*-------------------------------------------------------------------------------------------------
 * File:        target.h
 *
 * Description: Interface between the qmod driver and the per-target converters: each converter
 *              turns a linked ELF file into a module image whose header is filled in and whose
 *              last MODULE_TRAILER_SIZE bytes are reserved; the driver then finalises size,
 *              parity and CRC.
 * Owner:       afoe / cla
 * Version:     0.40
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
 * 26-12-11| 0.40| Header from options: name, type, language, attributes, revision,        | cla
 *         |     | edition, data, entry; base address and reserved head of the image       |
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
    const char *name;           /* module name to append, or NULL */
    const char *entry;          /* entry symbol, or NULL */
    unsigned long stack;
    unsigned long tylan;
    unsigned long attrev;
    unsigned long type;
    unsigned long language;
    unsigned long attributes;
    unsigned long revision;
    unsigned long edition;
    unsigned long data;
    unsigned long data_bias;
    int stack_set;
    int tylan_set;
    int attrev_set;
    int type_set;
    int language_set;
    int attributes_set;
    int revision_set;
    int edition_set;
    int data_set;
    int data_bias_set;
    int resident;               /* esp32: linked for its final address, no QXR1 table */
} ModuleOptions;

typedef struct ModuleImage {
    unsigned char *bytes;
    unsigned long size;         /* including the reserved trailer */
    unsigned long base;         /* link address of module offset 0 (code addresses) */
    unsigned long name_offset;  /* offset of a name appended for --name, 0 if none */
    unsigned long default_data; /* data size of a header written from options */
    unsigned long default_stack;/* stack size of a header written from options */
    unsigned long minimum_data; /* smallest data size the code needs */
    int reserved_head;          /* 1: the image starts with 88 zero bytes, qmod writes the header */
} ModuleImage;

int x86_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image);
int arm64_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image);
int rv64_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image);
int esp32_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image);

#endif
