/*-------------------------------------------------------------------------------------------------
 * File:        target_esp32.c
 *
 * Description: Q9/ESP32 (Xtensa LX6) converter, the module profile of Q9-OS
 *              (kernel_esp32/modules.py, relocations.py): the module is .text, which starts
 *              with the module header written by the entry source (sync $5854), followed by
 *              .rodata. Modules have no private data section; per-instance state comes from
 *              the kernel.
 *              Loadable modules (default) carry the table QXR1 after the constants: every
 *              absolute pointer (R_XTENSA_32) into text or constants becomes a pair (location,
 *              target) that the loader adds its addresses to; instruction relocations must stay
 *              inside text. Resident modules (--resident) are linked for their final flash
 *              address and are taken as linked, without a table.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version, layout as modules.py without its four extra zero bytes  | cla
 * 26-12-11| 0.11| Review: Xtensa relocation numbers as in binutils/LLVM; PLT refused, OP0-2 | cla
 *         |     | as instruction relocations, same-section differences (DIFF/PDIFF/NDIFF) |
 *         |     | skipped                                                                  |
 * 26-12-11| 0.20| Header from options: reserved head (88 zero bytes; resident: dbase from  | cla
 *         |     | .rodata), --name after the constants (resident: at the end); defaults   |
 *         |     | data 256, stack 4096 as kernel_esp32/modules.py                          |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "header.h"
#include "idata.h"
#include "module.h"
#include "target.h"

/* Xtensa relocation types (binutils include/elf/xtensa.h, LLVM ELFRelocs/Xtensa.def). */
#define R_XTENSA_NONE         0UL
#define R_XTENSA_32           1UL
#define R_XTENSA_PLT          6UL   /* refused: a module has no PLT */
#define R_XTENSA_OP0          8UL   /* OP0..OP2: instruction operands, like SLOTn_OP */
#define R_XTENSA_OP2          10UL
#define R_XTENSA_ASM_EXPAND   11UL  /* relaxation markers */
#define R_XTENSA_ASM_SIMPLIFY 12UL
#define R_XTENSA_DIFF8        17UL  /* DIFF/PDIFF/NDIFF: difference of two labels */
#define R_XTENSA_DIFF32       19UL
#define R_XTENSA_SLOT0_OP     20UL
#define R_XTENSA_SLOT14_OP    34UL
#define R_XTENSA_PDIFF8       57UL
#define R_XTENSA_NDIFF32      62UL

#define ES_SECTION_ABS       0xFFF1U
#define ES_TEXT              ".text"
#define ES_RODATA            ".rodata"
#define ES_PLATFORM_IRAM     ".platform_iram"   /* resident platform module only */
#define ES_QXR1_MARKER       0x31525851UL       /* "QXR1" */
#define ES_QXR1_FIELD        0x48UL             /* marker, text size, table offset */
#define ES_TARGET_TEXT       0x80000000UL       /* target bit: instruction RAM */
#define ES_PAIRS_START       64UL
#define ES_DBASE_FIELD       0x48UL             /* resident: data-bus address of the module */
#define ES_DEFAULT_DATA      256UL              /* defaults of a header written from options, */
#define ES_DEFAULT_STACK     4096UL             /* as in kernel_esp32/modules.py */

/* One entry of the QXR1 table. */
typedef struct EsFix {
    unsigned long location;
    unsigned long target;
} EsFix;

/* State of one conversion. */
typedef struct EsJob {
    ElfFile *elf;
    const ElfSection *text;
    const ElfSection *rodata;
    unsigned int text_index;
    unsigned int rodata_index;
    unsigned long rodata_size;
    int reserved;               /* .text starts with 88 reserved zero bytes */
    EsFix *fixes;
    unsigned long count;
    unsigned long capacity;
} EsJob;

/*-------------------------------------------------------------------------------------------------
 * Function:    es_check_sections
 * Description: Require .text with the module header; accept .rodata and, for resident modules,
 *              .platform_iram; refuse any other allocated section with contents.
 * Parameter:   EsJob *job                            conversion
 *              int resident                          1 for a resident module
 * Return:      int                                   1 if the layout is accepted
 *-------------------------------------------------------------------------------------------------*/
static int es_check_sections(EsJob *job, int resident)
{
    ElfFile *elf = job->elf;
    unsigned int i;

    job->text = NULL;
    job->rodata = NULL;
    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        if (strcmp(section->label, ES_TEXT) == 0) {
            job->text = section;
            job->text_index = i;
        } else if (strcmp(section->label, ES_RODATA) == 0) {
            job->rodata = section;
            job->rodata_index = i;
        } else if ((section->flags & ELF_FLAG_ALLOC) && section->size != 0 &&
                   !(resident && strcmp(section->label, ES_PLATFORM_IRAM) == 0)) {
            fprintf(stderr, "qmod: allocated section %s (%lu bytes) outside %s/%s: ESP32 "
                    "modules keep their state in the per-instance area\n", section->label,
                    section->size, ES_TEXT, ES_RODATA);
            return 0;
        }
    }
    if (job->text == NULL || job->text->type != ELF_SECTION_PROGBITS) {
        fprintf(stderr, "qmod: no loadable section %s\n", ES_TEXT);
        return 0;
    }
    job->reserved = header_reserved(elf->raw + job->text->offset, job->text->size);
    if (!job->reserved && (job->text->size < MODULE_HEADER_SIZE ||
        module_get16(elf->raw + job->text->offset + MODULE_SYNC) != TARGET_ESP32_SYNC)) {
        fprintf(stderr, "qmod: %s does not start with an ESP32 module header or 88 reserved "
                "zero bytes\n", ES_TEXT);
        return 0;
    }
    job->rodata_size = 0;
    if (job->rodata != NULL && job->rodata->type != ELF_SECTION_NOBITS)
        job->rodata_size = job->rodata->size;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    es_add_fix
 * Description: Note one table entry; a location may occur only once.
 * Parameter:   EsJob *job                            conversion
 *              unsigned long location                byte offset in text/constants
 *              unsigned long target                  tagged target offset
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int es_add_fix(EsJob *job, unsigned long location, unsigned long target)
{
    EsFix *entry;
    unsigned long i;
    for (i = 0; i < job->count; ++i) {
        entry = job->fixes + i;
        if (entry->location == location) {
            fprintf(stderr, "qmod: duplicate relocation at offset 0x%lx\n", location);
            return 0;
        }
    }
    if (job->count == job->capacity) {
        unsigned long capacity = job->capacity ? job->capacity * 2 : ES_PAIRS_START;
        EsFix *items = (EsFix *)malloc((size_t)capacity * sizeof(EsFix));
        if (items == NULL) {
            fprintf(stderr, "qmod: out of memory\n");
            return 0;
        }
        if (job->count)
            memcpy(items, job->fixes, (size_t)job->count * sizeof(EsFix));
        free((char *)job->fixes);
        job->fixes = items;
        job->capacity = capacity;
    }
    entry = job->fixes + job->count;
    entry->location = location;
    entry->target = target;
    job->count++;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    es_pointer
 * Description: Turn one absolute pointer (R_XTENSA_32) into a table entry. The target is the
 *              linked word at the place, taken relative to the base of its section.
 * Parameter:   EsJob *job                            conversion
 *              const ElfSection *place_section       .text or .rodata
 *              const ElfRelocation *relocation       relocation
 *              unsigned int symbol_section           section index of the symbol
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int es_pointer(EsJob *job, const ElfSection *place_section,
                      const ElfRelocation *relocation, unsigned int symbol_section)
{
    unsigned long inside;
    unsigned long location;
    unsigned long resolved;
    const ElfSection *base;
    unsigned long tag;

    if (relocation->offset < place_section->address ||
        relocation->offset - place_section->address + 4 > place_section->size) {
        fprintf(stderr, "qmod: pointer relocation at 0x%lx outside %s\n", relocation->offset,
                place_section->label);
        return 0;
    }
    inside = relocation->offset - place_section->address;
    location = inside + (place_section == job->rodata ? job->text->size : 0);
    resolved = module_get32(job->elf->raw + place_section->offset + inside);
    if (symbol_section == job->text_index) {
        base = job->text;
        tag = ES_TARGET_TEXT;
    } else if (job->rodata != NULL && symbol_section == job->rodata_index) {
        base = job->rodata;
        tag = 0;
    } else {
        fprintf(stderr, "qmod: absolute pointer at 0x%lx references an unsupported section\n",
                relocation->offset);
        return 0;
    }
    if (resolved < base->address || resolved - base->address >= base->size ||
        (location & 3UL) != 0) {
        fprintf(stderr, "qmod: out-of-range or unaligned pointer relocation: %lx -> %lx\n",
                location, resolved);
        return 0;
    }
    return es_add_fix(job, location, tag | (resolved - base->address));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    es_collect
 * Description: Walk the relocations of text and constants: skip relaxation metadata, keep
 *              instruction relocations inside text, collect the absolute pointers.
 * Parameter:   EsJob *job                            conversion
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int es_collect(EsJob *job)
{
    ElfFile *elf = job->elf;
    unsigned int i;
    int seen = 0;

    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        const ElfSection *target;
        const ElfSection *symbols;
        unsigned long count;
        unsigned long j;

        if (section->type == ELF_SECTION_REL)
            seen = 1;
        if (section->type != ELF_SECTION_RELA)
            continue;
        seen = 1;
        if (section->info >= elf->count || section->link >= elf->count) {
            fprintf(stderr, "qmod: relocation section %s has bad links\n", section->label);
            return 0;
        }
        target = elf->sections + section->info;
        if (!(target->flags & ELF_FLAG_ALLOC))
            continue;
        if (target != job->text && target != job->rodata) {
            fprintf(stderr, "qmod: relocations for section %s are not supported\n",
                    target->label);
            return 0;
        }
        symbols = elf->sections + section->link;
        count = elf_relocation_count(section);
        for (j = 0; j < count; ++j) {
            ElfRelocation relocation;
            ElfSymbol symbol;
            unsigned long kind;
            if (!elf_relocation(elf, section, j, &relocation) ||
                !elf_symbol(elf, symbols, relocation.symbol, &symbol)) {
                fprintf(stderr, "qmod: %s\n", elf->error);
                return 0;
            }
            kind = relocation.kind;
            if (kind == R_XTENSA_NONE || kind == R_XTENSA_ASM_EXPAND ||
                kind == R_XTENSA_ASM_SIMPLIFY)
                continue;
            if ((kind >= R_XTENSA_DIFF8 && kind <= R_XTENSA_DIFF32) ||
                (kind >= R_XTENSA_PDIFF8 && kind <= R_XTENSA_NDIFF32)) {
                /* A difference inside one section stays valid when the section moves. */
                if (symbol.section != section->info) {
                    fprintf(stderr, "qmod: label difference at 0x%lx spans two sections\n",
                            relocation.offset);
                    return 0;
                }
                continue;
            }
            if ((kind >= R_XTENSA_SLOT0_OP && kind <= R_XTENSA_SLOT14_OP) ||
                (kind >= R_XTENSA_OP0 && kind <= R_XTENSA_OP2)) {
                if (target != job->text || symbol.section != job->text_index) {
                    fprintf(stderr, "qmod: instruction at 0x%lx references outside %s\n",
                            relocation.offset, ES_TEXT);
                    return 0;
                }
                continue;
            }
            if (kind != R_XTENSA_32) {
                fprintf(stderr, "qmod: unsupported Xtensa relocation %lu at 0x%lx\n", kind,
                        relocation.offset);
                return 0;
            }
            if (symbol.section == ES_SECTION_ABS)
                continue;
            if (!es_pointer(job, target, &relocation, symbol.section))
                return 0;
        }
    }
    if (!seen) {
        fprintf(stderr, "qmod: no relocations in the file; link with --emit-relocs so the "
                "pointer table can be built\n");
        return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    es_write_table
 * Description: Append the QXR1 table (count, then the pairs sorted by location) and fill in the
 *              QXR1 header fields.
 * Parameter:   EsJob *job                            conversion
 *              ByteBuffer *module                    module: text and constants so far
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int es_write_table(EsJob *job, ByteBuffer *module)
{
    unsigned long table = module->size;
    unsigned long gap;
    unsigned long i;
    unsigned long k;

    for (gap = job->count / 2; gap > 0; gap /= 2) {
        for (i = gap; i < job->count; ++i) {
            EsFix *slot = job->fixes + i;
            unsigned long location = slot->location;
            unsigned long target = slot->target;
            for (k = i; k >= gap; k -= gap) {
                EsFix *before = job->fixes + (k - gap);
                if (before->location <= location)
                    break;
                slot = job->fixes + k;
                slot->location = before->location;
                slot->target = before->target;
            }
            slot = job->fixes + k;
            slot->location = location;
            slot->target = target;
        }
    }
    if (!buffer_append32(module, job->count))
        return 0;
    for (i = 0; i < job->count; ++i) {
        EsFix *entry = job->fixes + i;
        if (!buffer_append32(module, entry->location) || !buffer_append32(module, entry->target))
            return 0;
    }
    module_put32(module->bytes + ES_QXR1_FIELD, ES_QXR1_MARKER);
    module_put32(module->bytes + ES_QXR1_FIELD + 4, job->text->size);
    module_put32(module->bytes + ES_QXR1_FIELD + 8, table);
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    esp32_convert
 * Description: Build the module image of a linked Q9/ESP32 module: text, constants, for loadable
 *              modules the QXR1 table, then the reserved trailer.
 * Parameter:   ElfFile *elf                          linked file
 *              const ModuleOptions *options          command-line values (resident)
 *              ModuleImage *image                    receives the image (caller frees bytes)
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int esp32_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image)
{
    EsJob job;
    ByteBuffer module;
    const ElfSection *iram;
    int ok;

    if (elf->wide || elf->big || elf->machine != ELF_MACHINE_XTENSA) {
        fprintf(stderr, "qmod: esp32 needs a little-endian ELF32 file for Xtensa\n");
        return 0;
    }
    if (elf->type != ELF_TYPE_EXEC) {
        fprintf(stderr, "qmod: esp32 needs a linked file (ELF type EXEC), not an object file\n");
        return 0;
    }
    memset(&job, 0, sizeof(job));
    job.elf = elf;
    buffer_init(&module);
    image->name_offset = 0;
    ok = es_check_sections(&job, options->resident);
    if (ok && job.reserved && options->resident && job.rodata == NULL) {
        fprintf(stderr, "qmod: a resident module with a reserved header needs .rodata to find "
                "its data-bus address\n");
        ok = 0;
    }
    ok = ok && buffer_append(&module, elf->raw + job.text->offset, job.text->size);
    if (ok && job.rodata_size)
        ok = buffer_append(&module, elf->raw + job.rodata->offset, job.rodata_size);
    if (ok && options->resident) {
        /* .platform_iram is loaded right after the constants: the name goes to the end. */
        iram = elf_find_section(elf, ES_PLATFORM_IRAM);
        if (iram != NULL && iram->type != ELF_SECTION_NOBITS)
            ok = buffer_append(&module, elf->raw + iram->offset, iram->size);
        if (ok && options->name != NULL)
            ok = header_append_name(&module, options->name, &image->name_offset);
        if (ok && job.reserved)
            module_put32(module.bytes + ES_DBASE_FIELD, job.rodata->address - job.text->size);
    } else if (ok) {
        /* The name belongs to the constants, which the loader copies up to the table. */
        if (options->name != NULL)
            ok = header_append_name(&module, options->name, &image->name_offset);
        ok = ok && es_collect(&job) && es_write_table(&job, &module);
    }
    ok = ok && buffer_zero(&module, MODULE_TRAILER_SIZE);
    if (ok) {
        image->bytes = module.bytes;
        image->size = module.size;
        image->base = job.text->address;
        image->reserved_head = job.reserved;
        image->default_data = ES_DEFAULT_DATA;
        image->default_stack = ES_DEFAULT_STACK;
        image->minimum_data = 0;
        buffer_init(&module);
    }
    free((char *)job.fixes);
    buffer_free(&module);
    return ok;
}
