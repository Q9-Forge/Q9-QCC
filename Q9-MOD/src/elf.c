/*-------------------------------------------------------------------------------------------------
 * File:        elf.c
 *
 * Description: Bounds-checked reader for linked ELF files (32 and 64 bit, little- and big-endian).
 *              Every offset taken from the file is checked against the file size before use.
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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "elf.h"

#define ELF_IDENT_SIZE   16UL
#define ELF_CLASS_32     1U
#define ELF_CLASS_64     2U
#define ELF_DATA_LITTLE  1U
#define ELF_DATA_BIG     2U
#define ELF_HEADER32     52UL
#define ELF_HEADER64     64UL
#define ELF_SECTION32    40UL
#define ELF_SECTION64    64UL
#define ELF_SYMBOL32     16UL
#define ELF_SYMBOL64     24UL
#define ELF_SECTION_UNDEF 0U
#define ELF_SECTION_LORESERVE 0xFF00U
#define LOW32_MASK       0xFFFFFFFFUL
#define SIGN32_BIT       0x80000000UL

/*-------------------------------------------------------------------------------------------------
 * Function:    fail
 * Description: Store an error message in the ELF descriptor.
 * Parameter:   ElfFile *elf                          descriptor
 *              const char *message                   message text
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
static int fail(ElfFile *elf, const char *message)
{
    strncpy(elf->error, message, ELF_MAX_ERROR - 1);
    elf->error[ELF_MAX_ERROR - 1] = '\0';
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    inside
 * Description: Check that a byte range lies inside the file.
 * Parameter:   const ElfFile *elf                    descriptor
 *              unsigned long offset                  start of the range
 *              unsigned long length                  length of the range
 * Return:      int                                   1 if the range is inside
 *-------------------------------------------------------------------------------------------------*/
static int inside(const ElfFile *elf, unsigned long offset, unsigned long length)
{
    return offset <= elf->size && length <= elf->size - offset;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    read16
 * Description: Read an unsigned 16-bit value in the byte order of the file.
 * Parameter:   const ElfFile *elf                    descriptor
 *              unsigned long offset                  file offset (checked by the caller)
 * Return:      unsigned long                         value
 *-------------------------------------------------------------------------------------------------*/
static unsigned long read16(const ElfFile *elf, unsigned long offset)
{
    const unsigned char *p = elf->raw + offset;
    if (elf->big)
        return ((unsigned long)p[0] << 8) | p[1];
    return ((unsigned long)p[1] << 8) | p[0];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    read32
 * Description: Read an unsigned 32-bit value in the byte order of the file.
 * Parameter:   const ElfFile *elf                    descriptor
 *              unsigned long offset                  file offset (checked by the caller)
 * Return:      unsigned long                         value
 *-------------------------------------------------------------------------------------------------*/
static unsigned long read32(const ElfFile *elf, unsigned long offset)
{
    const unsigned char *p = elf->raw + offset;
    if (elf->big)
        return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
               ((unsigned long)p[2] << 8) | p[3];
    return ((unsigned long)p[3] << 24) | ((unsigned long)p[2] << 16) |
           ((unsigned long)p[1] << 8) | p[0];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    read64
 * Description: Read a 64-bit value that must fit into 32 bits.
 * Parameter:   const ElfFile *elf                    descriptor
 *              unsigned long offset                  file offset (checked by the caller)
 *              unsigned long *value                  receives the low 32 bits
 * Return:      int                                   1 if the high half is zero
 *-------------------------------------------------------------------------------------------------*/
static int read64(const ElfFile *elf, unsigned long offset, unsigned long *value)
{
    unsigned long low;
    unsigned long high;
    if (elf->big) {
        high = read32(elf, offset);
        low = read32(elf, offset + 4);
    } else {
        low = read32(elf, offset);
        high = read32(elf, offset + 4);
    }
    *value = low;
    return high == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    signed32
 * Description: Interpret the low 32 bits of a value as a signed number (portable for any width of
 *              long).
 * Parameter:   unsigned long value                   raw value
 * Return:      long                                  signed value
 *-------------------------------------------------------------------------------------------------*/
static long signed32(unsigned long value)
{
    value &= LOW32_MASK;
    if (value & SIGN32_BIT)
        return -(long)((~value & LOW32_MASK) + 1UL);
    return (long)value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    read_section
 * Description: Decode one section header.
 * Parameter:   ElfFile *elf                          descriptor
 *              unsigned long at                      file offset of the header
 *              ElfSection *section                   receives the section
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int read_section(ElfFile *elf, unsigned long at, ElfSection *section)
{
    section->label = "";
    section->type = read32(elf, at + 4);
    if (elf->wide) {
        if (!read64(elf, at + 8, &section->flags) || !read64(elf, at + 16, &section->address) ||
            !read64(elf, at + 24, &section->offset) || !read64(elf, at + 32, &section->size) ||
            !read64(elf, at + 56, &section->entry_size))
            return fail(elf, "section field exceeds 32 bits");
        section->link = read32(elf, at + 40);
        section->info = read32(elf, at + 44);
    } else {
        section->flags = read32(elf, at + 8);
        section->address = read32(elf, at + 12);
        section->offset = read32(elf, at + 16);
        section->size = read32(elf, at + 20);
        section->link = read32(elf, at + 24);
        section->info = read32(elf, at + 28);
        section->entry_size = read32(elf, at + 36);
    }
    if (section->type != ELF_SECTION_NOBITS && !inside(elf, section->offset, section->size))
        return fail(elf, "section contents outside the file");
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_open
 * Description: Check the file header and decode all section headers and their names.
 * Parameter:   ElfFile *elf                          descriptor to fill
 *              const unsigned char *raw              file contents (kept, not copied)
 *              unsigned long size                    file size
 * Return:      int                                   1 on success, 0 with elf->error set
 *-------------------------------------------------------------------------------------------------*/
int elf_open(ElfFile *elf, const unsigned char *raw, unsigned long size)
{
    unsigned long table;
    unsigned long stride;
    unsigned long names_index;
    unsigned long minimum;
    unsigned int i;
    const ElfSection *names;

    memset(elf, 0, sizeof(*elf));
    elf->raw = raw;
    elf->size = size;
    if (size < ELF_IDENT_SIZE || raw[0] != 0x7F || raw[1] != 'E' || raw[2] != 'L' || raw[3] != 'F')
        return fail(elf, "not an ELF file");
    if (raw[4] != ELF_CLASS_32 && raw[4] != ELF_CLASS_64)
        return fail(elf, "unknown ELF class");
    if (raw[5] != ELF_DATA_LITTLE && raw[5] != ELF_DATA_BIG)
        return fail(elf, "unknown ELF byte order");
    elf->wide = raw[4] == ELF_CLASS_64;
    elf->big = raw[5] == ELF_DATA_BIG;
    if (size < (elf->wide ? ELF_HEADER64 : ELF_HEADER32))
        return fail(elf, "ELF header truncated");
    elf->type = (unsigned int)read16(elf, 16);
    elf->machine = (unsigned int)read16(elf, 18);
    if (elf->wide) {
        if (!read64(elf, 24, &elf->entry) || !read64(elf, 40, &table))
            return fail(elf, "ELF header field exceeds 32 bits");
        stride = read16(elf, 58);
        elf->count = (unsigned int)read16(elf, 60);
        names_index = read16(elf, 62);
        minimum = ELF_SECTION64;
    } else {
        elf->entry = read32(elf, 24);
        table = read32(elf, 32);
        stride = read16(elf, 46);
        elf->count = (unsigned int)read16(elf, 48);
        names_index = read16(elf, 50);
        minimum = ELF_SECTION32;
    }
    if (elf->count == 0 || stride < minimum ||
        !inside(elf, table, stride * (unsigned long)elf->count))
        return fail(elf, "section header table missing or outside the file");
    if (names_index >= elf->count)
        return fail(elf, "section name table index out of range");
    elf->sections = (ElfSection *)calloc(elf->count, sizeof(ElfSection));
    if (elf->sections == NULL)
        return fail(elf, "out of memory");
    for (i = 0; i < elf->count; ++i)
        if (!read_section(elf, table + stride * i, elf->sections + i))
            return 0;
    names = elf->sections + names_index;
    for (i = 0; i < elf->count; ++i) {
        unsigned long name = read32(elf, table + stride * i);
        unsigned long end;
        ElfSection *section = elf->sections + i;
        if (name >= names->size)
            return fail(elf, "section name outside the name table");
        for (end = name; end < names->size && raw[names->offset + end] != '\0'; ++end)
            ;
        if (end == names->size)
            return fail(elf, "section name not terminated");
        section->label = (const char *)raw + names->offset + name;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_close
 * Description: Release the section table.
 * Parameter:   ElfFile *elf                          descriptor
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void elf_close(ElfFile *elf)
{
    free((char *)elf->sections);   /* stdlib.h of the Q9 SDK: free(char *) */
    elf->sections = NULL;
    elf->count = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_find_section
 * Description: Look up a section by name.
 * Parameter:   const ElfFile *elf                    descriptor
 *              const char *label                     section name
 * Return:      const ElfSection *                    section or NULL
 *-------------------------------------------------------------------------------------------------*/
const ElfSection *elf_find_section(const ElfFile *elf, const char *label)
{
    unsigned int i;
    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        if (strcmp(section->label, label) == 0)
            return section;
    }
    return NULL;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_relocation_count
 * Description: Number of entries of a REL or RELA section.
 * Parameter:   const ElfSection *section             relocation section
 * Return:      unsigned long                         entry count (0 for a bad entry size)
 *-------------------------------------------------------------------------------------------------*/
unsigned long elf_relocation_count(const ElfSection *section)
{
    if (section->entry_size == 0)
        return 0;
    return section->size / section->entry_size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_relocation
 * Description: Decode one entry of a REL or RELA section.
 * Parameter:   ElfFile *elf                          descriptor
 *              const ElfSection *section             relocation section
 *              unsigned long index                   entry number
 *              ElfRelocation *relocation             receives the entry
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int elf_relocation(ElfFile *elf, const ElfSection *section, unsigned long index,
                   ElfRelocation *relocation)
{
    unsigned long at = section->offset + index * section->entry_size;
    int rela = section->type == ELF_SECTION_RELA;
    unsigned long needed = elf->wide ? (rela ? 24UL : 16UL) : (rela ? 12UL : 8UL);
    unsigned long info;

    if (section->entry_size < needed || !inside(elf, at, needed))
        return fail(elf, "relocation entry outside the file");
    relocation->addend = 0;
    if (elf->wide) {
        unsigned long high;
        if (!read64(elf, at, &relocation->offset))
            return fail(elf, "relocation offset exceeds 32 bits");
        info = elf->big ? read32(elf, at + 12) : read32(elf, at + 8);
        high = elf->big ? read32(elf, at + 8) : read32(elf, at + 12);
        relocation->kind = info;
        relocation->symbol = high;
        if (rela) {
            unsigned long low = elf->big ? read32(elf, at + 20) : read32(elf, at + 16);
            unsigned long top = elf->big ? read32(elf, at + 16) : read32(elf, at + 20);
            if (!(top == 0 && !(low & SIGN32_BIT)) && !(top == LOW32_MASK && (low & SIGN32_BIT)))
                return fail(elf, "relocation addend exceeds 32 bits");
            relocation->addend = signed32(low);
        }
    } else {
        relocation->offset = read32(elf, at);
        info = read32(elf, at + 4);
        relocation->kind = info & 0xFFUL;
        relocation->symbol = info >> 8;
        if (rela)
            relocation->addend = signed32(read32(elf, at + 8));
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_symbol
 * Description: Decode one entry of a symbol table.
 * Parameter:   ElfFile *elf                          descriptor
 *              const ElfSection *table               symbol table section
 *              unsigned long index                   entry number
 *              ElfSymbol *symbol                     receives the entry
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int elf_symbol(ElfFile *elf, const ElfSection *table, unsigned long index, ElfSymbol *symbol)
{
    unsigned long size = elf->wide ? ELF_SYMBOL64 : ELF_SYMBOL32;
    unsigned long at = table->offset + index * size;
    unsigned long name;
    const ElfSection *strings;
    unsigned long end;

    if (!inside(elf, at, size) || index * size >= table->size)
        return fail(elf, "symbol outside the symbol table");
    if (table->link >= elf->count)
        return fail(elf, "symbol name table index out of range");
    strings = elf->sections + table->link;
    name = read32(elf, at);
    if (elf->wide) {
        symbol->info = elf->raw[at + 4];
        symbol->section = (unsigned int)read16(elf, at + 6);
        if (!read64(elf, at + 8, &symbol->value) || !read64(elf, at + 16, &symbol->size))
            return fail(elf, "symbol field exceeds 32 bits");
    } else {
        symbol->value = read32(elf, at + 4);
        symbol->size = read32(elf, at + 8);
        symbol->info = elf->raw[at + 12];
        symbol->section = (unsigned int)read16(elf, at + 14);
    }
    if (name >= strings->size)
        return fail(elf, "symbol name outside the name table");
    for (end = name; end < strings->size && elf->raw[strings->offset + end] != '\0'; ++end)
        ;
    if (end == strings->size)
        return fail(elf, "symbol name not terminated");
    symbol->label = (const char *)elf->raw + strings->offset + name;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_section_label
 * Description: Name of the section a symbol belongs to; "" for undefined, absolute and common
 *              symbols and other reserved indices.
 * Parameter:   const ElfFile *elf                    descriptor
 *              unsigned int index                    section index (st_shndx)
 * Return:      const char *                          section name
 *-------------------------------------------------------------------------------------------------*/
const char *elf_section_label(const ElfFile *elf, unsigned int index)
{
    const ElfSection *section;
    if (index >= elf->count)
        return "";
    section = elf->sections + index;
    return section->label;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    elf_find_symbol
 * Description: Look up a symbol by name in the first symbol table; the name must occur once.
 * Parameter:   ElfFile *elf                          descriptor
 *              const char *label                     symbol name
 *              ElfSymbol *symbol                     receives the symbol
 * Return:      int                                   1 if found once, 0 with elf->error set
 *-------------------------------------------------------------------------------------------------*/
int elf_find_symbol(ElfFile *elf, const char *label, ElfSymbol *symbol)
{
    const ElfSection *table = NULL;
    unsigned long size = elf->wide ? ELF_SYMBOL64 : ELF_SYMBOL32;
    unsigned long count;
    unsigned long i;
    int found = 0;
    ElfSymbol entry;

    for (i = 0; i < elf->count && table == NULL; ++i) {
        const ElfSection *section = elf->sections + i;
        if (section->type == ELF_SECTION_SYMTAB)
            table = section;
    }
    if (table == NULL)
        return fail(elf, "no symbol table");
    count = table->size / size;
    for (i = 0; i < count; ++i) {
        if (!elf_symbol(elf, table, i, &entry))
            return 0;
        if (strcmp(entry.label, label) != 0)
            continue;
        if (found)
            return fail(elf, "symbol defined more than once");
        *symbol = entry;
        found = 1;
    }
    if (!found)
        return fail(elf, "symbol not found");
    return 1;
}
