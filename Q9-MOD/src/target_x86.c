/*-------------------------------------------------------------------------------------------------
 * File:        target_x86.c
 *
 * Description: Q9/x86 converter. Profile of today's Q9-OS x86 modules: the program is linked at
 *              address 0 into one section .text that starts with the module header (written by
 *              the entry source); code is position-independent and has no private data section
 *              (per-instance state comes from the kernel in EBX). Only relocations that stay
 *              valid when the whole module moves are accepted.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version                                                          | cla
 * 26-12-11| 0.20| Header from options: reserved head (88 zero bytes), --name appended to   | cla
 *         |     | .text; defaults data 256, stack 8192 as cmds/x86/q9rt_x86_entry.S        |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "header.h"
#include "module.h"
#include "target.h"

/* i386 relocation types. */
#define R_386_NONE      0UL
#define R_386_32        1UL
#define R_386_PC32      2UL
#define R_386_GOT32     3UL
#define R_386_PLT32     4UL
#define R_386_GLOB_DAT  6UL
#define R_386_JUMP_SLOT 7UL
#define R_386_RELATIVE  8UL
#define R_386_GOTOFF    9UL
#define R_386_GOTPC     10UL
#define R_386_GOT32X    43UL

#define IMAGE_SECTION   ".text"
#define GOT_SECTION     ".got.plt"
#define GOT_RESERVED    12UL    /* three reserved words of the GOT, no entries */
#define DEFAULT_DATA    256UL   /* defaults of a header written from options, as in */
#define DEFAULT_STACK   8192UL  /* cmds/x86/q9rt_x86_entry.S */

/*-------------------------------------------------------------------------------------------------
 * Function:    relocation_name
 * Description: Name of an i386 relocation type for messages.
 * Parameter:   unsigned long kind                    relocation type
 * Return:      const char *                          name
 *-------------------------------------------------------------------------------------------------*/
static const char *relocation_name(unsigned long kind)
{
    switch (kind) {
    case R_386_32:        return "R_386_32 (absolute address)";
    case R_386_GOT32:     return "R_386_GOT32 (GOT entry)";
    case R_386_GLOB_DAT:  return "R_386_GLOB_DAT (GOT entry)";
    case R_386_JUMP_SLOT: return "R_386_JUMP_SLOT (PLT entry)";
    case R_386_RELATIVE:  return "R_386_RELATIVE (absolute address)";
    case R_386_GOT32X:    return "R_386_GOT32X (GOT entry)";
    default:              return "unsupported type";
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:    position_independent
 * Description: Check whether a relocation stays valid when the whole module moves: PC-relative
 *              references and offsets from the GOT base, which lies inside the module.
 * Parameter:   unsigned long kind                    relocation type
 * Return:      int                                   1 if allowed
 *-------------------------------------------------------------------------------------------------*/
static int position_independent(unsigned long kind)
{
    return kind == R_386_NONE || kind == R_386_PC32 || kind == R_386_PLT32 ||
           kind == R_386_GOTOFF || kind == R_386_GOTPC;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    check_sections
 * Description: Require the image section at address 0 and reject any other allocated section with
 *              contents (data, BSS, GOT entries): programs keep their state in the per-instance
 *              area. The linker always emits the reserved head of the GOT once code refers to
 *              _GLOBAL_OFFSET_TABLE_; it only supplies the base address of GOTOFF/GOTPC, its
 *              contents are never read and are left out like any section outside .text.
 * Parameter:   const ElfFile *elf                    linked file
 *              const ElfSection *text                image section
 * Return:      int                                   1 if the layout is accepted
 *-------------------------------------------------------------------------------------------------*/
static int check_sections(const ElfFile *elf, const ElfSection *text)
{
    unsigned int i;
    if (text->type != ELF_SECTION_PROGBITS || !(text->flags & ELF_FLAG_ALLOC)) {
        fprintf(stderr, "qmod: section %s is not loadable\n", IMAGE_SECTION);
        return 0;
    }
    if (text->address != 0) {
        fprintf(stderr, "qmod: section %s must be linked at address 0 (is at 0x%lx)\n",
                IMAGE_SECTION, text->address);
        return 0;
    }
    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        if (section == text || !(section->flags & ELF_FLAG_ALLOC) || section->size == 0)
            continue;
        if (strcmp(section->label, GOT_SECTION) == 0 && section->size <= GOT_RESERVED)
            continue;
        fprintf(stderr, "qmod: allocated section %s (%lu bytes) outside %s: x86 programs keep "
                "their state in the per-instance area\n", section->label, section->size,
                IMAGE_SECTION);
        return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    check_relocations
 * Description: Walk every relocation of an allocated section (kept with --emit-relocs) and reject
 *              those that would need fixing when the module is loaded.
 * Parameter:   ElfFile *elf                          linked file
 * Return:      int                                   1 if all relocations are position-independent
 *-------------------------------------------------------------------------------------------------*/
static int check_relocations(ElfFile *elf)
{
    unsigned int i;
    int seen = 0;
    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        const ElfSection *target;
        unsigned long count;
        unsigned long j;
        if (section->type != ELF_SECTION_REL && section->type != ELF_SECTION_RELA)
            continue;
        if (section->info >= elf->count)
            continue;
        target = elf->sections + section->info;
        if (!(target->flags & ELF_FLAG_ALLOC))
            continue;
        seen = 1;
        count = elf_relocation_count(section);
        for (j = 0; j < count; ++j) {
            ElfRelocation relocation;
            if (!elf_relocation(elf, section, j, &relocation)) {
                fprintf(stderr, "qmod: %s\n", elf->error);
                return 0;
            }
            if (!position_independent(relocation.kind)) {
                fprintf(stderr, "qmod: %s at 0x%lx in %s: %s; compile with -fpie "
                        "-fvisibility=hidden\n", relocation_name(relocation.kind),
                        relocation.offset, target->label,
                        relocation.kind == R_386_32 || relocation.kind == R_386_RELATIVE ?
                        "absolute addresses are not allowed" : "GOT/PLT entries are not allowed");
                return 0;
            }
        }
    }
    if (!seen) {
        fprintf(stderr, "qmod: no relocations in the file; link with --emit-relocs so the "
                "relocations can be checked\n");
        return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    x86_convert
 * Description: Build the module image of a linked Q9/x86 program, driver, file manager or
 *              descriptor: the contents of .text plus the reserved trailer.
 * Parameter:   ElfFile *elf                          linked file
 *              const ModuleOptions *options          command-line values (name)
 *              ModuleImage *image                    receives the image (caller frees bytes)
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int x86_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image)
{
    const ElfSection *text;
    const unsigned char *head;
    ByteBuffer module;
    int ok;

    if (elf->wide || elf->big || elf->machine != ELF_MACHINE_386) {
        fprintf(stderr, "qmod: x86 needs a little-endian ELF32 file for the i386\n");
        return 0;
    }
    if (elf->type != ELF_TYPE_EXEC) {
        fprintf(stderr, "qmod: x86 needs a linked file (ELF type EXEC), not an object file\n");
        return 0;
    }
    text = elf_find_section(elf, IMAGE_SECTION);
    if (text == NULL) {
        fprintf(stderr, "qmod: no section %s\n", IMAGE_SECTION);
        return 0;
    }
    if (!check_sections(elf, text) || !check_relocations(elf))
        return 0;
    head = elf->raw + text->offset;
    image->reserved_head = header_reserved(head, text->size);
    if (!image->reserved_head && (text->size < MODULE_HEADER_SIZE ||
                                  module_get16(head + MODULE_SYNC) != TARGET_X86_SYNC)) {
        fprintf(stderr, "qmod: %s does not start with an x86 module header or 88 reserved zero "
                "bytes\n", IMAGE_SECTION);
        return 0;
    }
    image->base = 0;
    image->name_offset = 0;
    image->default_data = DEFAULT_DATA;
    image->default_stack = DEFAULT_STACK;
    image->minimum_data = 0;
    buffer_init(&module);
    ok = buffer_append(&module, head, text->size);
    if (ok && options->name != NULL)
        ok = header_append_name(&module, options->name, &image->name_offset);
    ok = ok && buffer_zero(&module, MODULE_TRAILER_SIZE);
    if (!ok) {
        buffer_free(&module);
        return 0;
    }
    image->bytes = module.bytes;
    image->size = module.size;
    return 1;
}
