/*-------------------------------------------------------------------------------------------------
 * File:        elf.h
 *
 * Description: Bounds-checked reader for linked ELF files (32 and 64 bit, little- and big-endian):
 *              file header, sections, symbols and relocations. 64-bit fields are accepted only
 *              while they fit into 32 bits, so the reader stays C89 without a 64-bit type.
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
 * 26-12-11| 0.11| Section name of a symbol, symbol lookup by name                           | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef QMOD_ELF_H
#define QMOD_ELF_H

#include <stddef.h>

/* File types (e_type). */
#define ELF_TYPE_REL        1U
#define ELF_TYPE_EXEC       2U
#define ELF_TYPE_DYN        3U

/* Machines (e_machine). */
#define ELF_MACHINE_68K     4U
#define ELF_MACHINE_386     3U
#define ELF_MACHINE_XTENSA  94U
#define ELF_MACHINE_AARCH64 183U
#define ELF_MACHINE_RISCV   243U

/* Section types (sh_type) and flags (sh_flags). */
#define ELF_SECTION_PROGBITS 1U
#define ELF_SECTION_SYMTAB   2U
#define ELF_SECTION_RELA     4U
#define ELF_SECTION_NOBITS   8U
#define ELF_SECTION_REL      9U
#define ELF_FLAG_WRITE       1UL
#define ELF_FLAG_ALLOC       2UL
#define ELF_FLAG_EXEC        4UL

#define ELF_MAX_ERROR 160

typedef struct ElfSection {
    const char *label;          /* section name, points into the file */
    unsigned long type;
    unsigned long flags;
    unsigned long address;
    unsigned long offset;
    unsigned long size;
    unsigned long link;
    unsigned long info;
    unsigned long entry_size;
} ElfSection;

typedef struct ElfFile {
    const unsigned char *raw;
    unsigned long size;
    int wide;                   /* 1 for ELF64 */
    int big;                    /* 1 for big-endian */
    unsigned int type;
    unsigned int machine;
    unsigned long entry;
    unsigned int count;
    ElfSection *sections;
    char error[ELF_MAX_ERROR];
} ElfFile;

typedef struct ElfRelocation {
    unsigned long offset;       /* r_offset: address of the place */
    unsigned long kind;         /* relocation type */
    unsigned long symbol;       /* symbol table index */
    long addend;                /* explicit addend (RELA) or 0 */
} ElfRelocation;

typedef struct ElfSymbol {
    const char *label;
    unsigned long value;
    unsigned long size;
    unsigned int section;       /* st_shndx */
    unsigned int info;
} ElfSymbol;

int elf_open(ElfFile *elf, const unsigned char *raw, unsigned long size);
void elf_close(ElfFile *elf);
const ElfSection *elf_find_section(const ElfFile *elf, const char *label);
unsigned long elf_relocation_count(const ElfSection *section);
int elf_relocation(ElfFile *elf, const ElfSection *section, unsigned long index,
                   ElfRelocation *relocation);
int elf_symbol(ElfFile *elf, const ElfSection *table, unsigned long index, ElfSymbol *symbol);
const char *elf_section_label(const ElfFile *elf, unsigned int index);
int elf_find_symbol(ElfFile *elf, const char *label, ElfSymbol *symbol);

#endif
