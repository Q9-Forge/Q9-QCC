/*-------------------------------------------------------------------------------------------------
 * File:        target_rv64.c
 *
 * Description: Q9/RV64 converter, the shared program profile of Q9-OS
 *              (kernel_riscv64/shared_program.py): code and constants (.image) follow the 88-byte
 *              header; the private data (.data, .bss) becomes the initialised data block with
 *              reference lists. Code reaches private data through two windows of +-2 KiB: s11
 *              (x27) holds data base + dbias, gp (x3) data base + the second bias. Every
 *              AUIPC/LO12 pair that addresses private data becomes "addi rd,base,0" plus the
 *              load, store or addi with the offset inside the window.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version, byte-identical to shared_program.py                     | cla
 * 26-12-11| 0.11| Review: an AUIPC shared by several loads/stores is rewritten once; other | cla
 *         |     | allocated sections are refused; a window reaches -2048 (signed check)    |
 * 26-12-11| 0.20| Header from options: --name appended after .image (then no             | cla
 *         |     | q9a_module_name needed); name offset relative to .image                  |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "header.h"
#include "idata.h"
#include "module.h"
#include "target.h"

/* RISC-V relocation types. */
#define R_RISCV_64            2UL
#define R_RISCV_BRANCH        16UL
#define R_RISCV_JAL           17UL
#define R_RISCV_CALL          18UL
#define R_RISCV_CALL_PLT      19UL
#define R_RISCV_PCREL_HI20    23UL
#define R_RISCV_PCREL_LO12_I  24UL
#define R_RISCV_PCREL_LO12_S  25UL
#define R_RISCV_ALIGN         43UL
#define R_RISCV_RVC_BRANCH    44UL
#define R_RISCV_RVC_JUMP      45UL
#define R_RISCV_RELAX         51UL

#define RV_OPCODE_MASK        0x7FUL
#define RV_OPCODE_AUIPC       0x17UL
#define RV_OPCODE_ADDI        0x13UL
#define RV_REGISTER_MASK      31UL
#define RV_FIRST_BASE         27UL         /* s11: data base + dbias */
#define RV_SECOND_BASE        3UL          /* gp: data base + second bias */
#define RV_WINDOW_LOW         (-2048L)
#define RV_WINDOW_HIGH        2047L
#define RV_WINDOW_SPAN        4094UL       /* widest set of offsets one window covers */
#define RV_DATA_LIMIT         0x1000000UL  /* 16 MiB of private data */
#define RV_DEFAULT_DATA_START 0x10000000UL
#define RV_DEFAULT_STACK      32768UL

/* An AUIPC (PCREL_HI20) and the private data offset it addresses. */
typedef struct HighPart {
    unsigned long place;
    long offset;
    int private;
    int paired;
    int rewritten;              /* AUIPC already turned into "addi rd,base,0" */
    unsigned long rd;           /* its destination register */
} HighPart;

/* A load, store or addi (PCREL_LO12_I/S) and the AUIPC it belongs to. */
typedef struct LowPart {
    unsigned long place;
    unsigned long kind;
    unsigned long high_place;
} LowPart;

/* State of one conversion. */
typedef struct Rv64Job {
    ElfFile *elf;
    ByteBuffer module;          /* header, .image; later the whole module */
    unsigned long image_start;
    unsigned long image_size;
    unsigned char *data;        /* initial contents of .data */
    unsigned long data_length;
    unsigned long data_start;
    unsigned long data_size;    /* .data and .bss */
    HighPart *highs;
    unsigned long high_count;
    unsigned long high_capacity;
    LowPart *lows;
    unsigned long low_count;
    unsigned long low_capacity;
    OffsetList code_refs;
    OffsetList data_refs;
    unsigned long data_bias;
    unsigned long second_bias;
} Rv64Job;

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_private_data
 * Description: Check whether a section belongs to the private data.
 * Parameter:   const char *label                     section name
 * Return:      int                                   1 for .data and .bss
 *-------------------------------------------------------------------------------------------------*/
static int rv_private_data(const char *label)
{
    return strcmp(label, ".data") == 0 || strcmp(label, ".bss") == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_allowed_code
 * Description: Relocations accepted in code besides the PC-relative data pairs.
 * Parameter:   unsigned long kind                    relocation type
 * Return:      int                                   1 if accepted
 *-------------------------------------------------------------------------------------------------*/
static int rv_allowed_code(unsigned long kind)
{
    switch (kind) {
    case R_RISCV_BRANCH:
    case R_RISCV_JAL:
    case R_RISCV_CALL:
    case R_RISCV_CALL_PLT:
    case R_RISCV_RVC_BRANCH:
    case R_RISCV_RVC_JUMP:
    case R_RISCV_ALIGN:
    case R_RISCV_RELAX:
        return 1;
    default:
        return 0;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_add_high
 * Description: Note an AUIPC; a later one at the same place replaces the earlier.
 * Parameter:   Rv64Job *job                          conversion
 *              unsigned long place                   address of the AUIPC
 *              long offset                           target minus data start
 *              int private                           1 if the target is private data
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_add_high(Rv64Job *job, unsigned long place, long offset, int private)
{
    HighPart *entry;
    unsigned long i;
    for (i = 0; i < job->high_count; ++i) {
        entry = job->highs + i;
        if (entry->place == place) {
            entry->offset = offset;
            entry->private = private;
            return 1;
        }
    }
    if (job->high_count == job->high_capacity) {
        unsigned long capacity = job->high_capacity ? job->high_capacity * 2 : 64UL;
        HighPart *items = (HighPart *)malloc((size_t)capacity * sizeof(HighPart));
        if (items == NULL)
            return 0;
        if (job->high_count)
            memcpy(items, job->highs, (size_t)job->high_count * sizeof(HighPart));
        free((char *)job->highs);
        job->highs = items;
        job->high_capacity = capacity;
    }
    entry = job->highs + job->high_count;
    entry->place = place;
    entry->offset = offset;
    entry->private = private;
    entry->paired = 0;
    entry->rewritten = 0;
    entry->rd = 0;
    job->high_count++;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_find_high
 * Description: Look up the AUIPC at a place.
 * Parameter:   Rv64Job *job                          conversion
 *              unsigned long place                   address of the AUIPC
 * Return:      HighPart *                            entry or NULL
 *-------------------------------------------------------------------------------------------------*/
static HighPart *rv_find_high(Rv64Job *job, unsigned long place)
{
    unsigned long i;
    for (i = 0; i < job->high_count; ++i) {
        HighPart *entry = job->highs + i;
        if (entry->place == place)
            return entry;
    }
    return NULL;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_add_low
 * Description: Note a low-12 relocation.
 * Parameter:   Rv64Job *job                          conversion
 *              unsigned long place                   address of the instruction
 *              unsigned long kind                    PCREL_LO12_I or PCREL_LO12_S
 *              unsigned long high_place              address of its AUIPC (symbol value)
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_add_low(Rv64Job *job, unsigned long place, unsigned long kind,
                   unsigned long high_place)
{
    LowPart *entry;
    if (job->low_count == job->low_capacity) {
        unsigned long capacity = job->low_capacity ? job->low_capacity * 2 : 64UL;
        LowPart *items = (LowPart *)malloc((size_t)capacity * sizeof(LowPart));
        if (items == NULL)
            return 0;
        if (job->low_count)
            memcpy(items, job->lows, (size_t)job->low_count * sizeof(LowPart));
        free((char *)job->lows);
        job->lows = items;
        job->low_capacity = capacity;
    }
    entry = job->lows + job->low_count;
    entry->place = place;
    entry->kind = kind;
    entry->high_place = high_place;
    job->low_count++;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_load_sections
 * Description: Header space and .image, then the private data: .data and .bss (both optional).
 * Parameter:   Rv64Job *job                          conversion
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_load_sections(Rv64Job *job)
{
    ElfFile *elf = job->elf;
    const ElfSection *image = elf_find_section(elf, ".image");
    const ElfSection *data = elf_find_section(elf, ".data");
    const ElfSection *bss = elf_find_section(elf, ".bss");
    unsigned long end;
    unsigned int i;

    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        if ((section->flags & ELF_FLAG_ALLOC) && section->size != 0 &&
            strcmp(section->label, ".image") != 0 && !rv_private_data(section->label)) {
            fprintf(stderr, "qmod: unsupported allocated section %s (%lu bytes): RV64 modules "
                    "have .image, .data and .bss only\n", section->label, section->size);
            return 0;
        }
    }
    if (image == NULL) {
        fprintf(stderr, "qmod: no section .image\n");
        return 0;
    }
    job->image_start = image->address;
    job->image_size = image->type == ELF_SECTION_NOBITS ? 0 : image->size;
    if (!buffer_zero(&job->module, MODULE_HEADER_SIZE) ||
        !buffer_append(&job->module, elf->raw + image->offset, job->image_size))
        return 0;
    if (data != NULL)
        job->data_start = data->address;
    else if (bss != NULL)
        job->data_start = bss->address;
    else
        job->data_start = RV_DEFAULT_DATA_START;
    job->data_length = data != NULL && data->type != ELF_SECTION_NOBITS ? data->size : 0;
    job->data = (unsigned char *)malloc(job->data_length ? (size_t)job->data_length : 1U);
    if (job->data == NULL)
        return 0;
    if (job->data_length)
        memcpy(job->data, elf->raw + data->offset, (size_t)job->data_length);
    end = data != NULL ? data->address + data->size : job->data_start;
    if (bss != NULL && bss->address + bss->size > end)
        end = bss->address + bss->size;
    if (end < job->data_start)
        end = job->data_start;
    job->data_size = end - job->data_start;
    if (job->data_size > RV_DATA_LIMIT) {
        fprintf(stderr, "qmod: program private data exceeds Q9 limits\n");
        return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_data_relocation
 * Description: Turn an initialised pointer in .data into an offset (from the data base, or from
 *              the module start for code) and note it in the matching reference list.
 * Parameter:   Rv64Job *job                          conversion
 *              const ElfRelocation *relocation       relocation
 *              long target                           symbol value plus addend
 *              const char *target_section            section of the symbol
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_data_relocation(Rv64Job *job, const ElfRelocation *relocation, long target,
                           const char *target_section)
{
    long offset = (long)relocation->offset - (long)job->data_start;
    long value;
    OffsetList *list;

    if (relocation->kind != R_RISCV_64) {
        fprintf(stderr, "qmod: unsupported initialized-data relocation %lu\n", relocation->kind);
        return 0;
    }
    if (offset % 8 != 0 || offset < 0 || offset + 8 > (long)job->data_length) {
        fprintf(stderr, "qmod: initialized pointer is outside aligned .data (at 0x%lx)\n",
                relocation->offset);
        return 0;
    }
    if (rv_private_data(target_section)) {
        value = target - (long)job->data_start;
        if (value < 0 || (unsigned long)value > job->data_size) {
            fprintf(stderr, "qmod: private data pointer leaves data area (at 0x%lx)\n",
                    relocation->offset);
            return 0;
        }
        list = &job->data_refs;
    } else if (strcmp(target_section, ".image") == 0) {
        value = target - (long)job->image_start + (long)MODULE_HEADER_SIZE;
        if (value < 0 || (unsigned long)value >= job->image_size + MODULE_HEADER_SIZE) {
            fprintf(stderr, "qmod: code pointer leaves module image (at 0x%lx)\n",
                    relocation->offset);
            return 0;
        }
        list = &job->code_refs;
    } else {
        fprintf(stderr, "qmod: unsupported initialized pointer target %s\n", target_section);
        return 0;
    }
    module_put32(job->data + offset, (unsigned long)value);
    module_put32(job->data + offset + 4, 0);
    return offsets_add(list, (unsigned long)offset);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_collect
 * Description: Walk the relocations: note the AUIPC/LO12 pairs of code, check the other code
 *              relocations, resolve the initialised pointers. Debug sections are skipped.
 * Parameter:   Rv64Job *job                          conversion
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_collect(Rv64Job *job)
{
    ElfFile *elf = job->elf;
    unsigned int i;
    int seen = 0;

    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        const ElfSection *symbols;
        const char *label;
        int in_code;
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
        label = elf_section_label(elf, (unsigned int)section->info);
        in_code = strcmp(label, ".image") == 0;
        if (!in_code && strcmp(label, ".data") != 0) {
            if (strncmp(label, ".debug", 6) == 0)
                continue;
            fprintf(stderr, "qmod: relocation in unsupported section %s\n", label);
            return 0;
        }
        symbols = elf->sections + section->link;
        count = elf_relocation_count(section);
        for (j = 0; j < count; ++j) {
            ElfRelocation relocation;
            ElfSymbol symbol;
            const char *target_section;
            long target;
            int ok = 1;
            if (!elf_relocation(elf, section, j, &relocation) ||
                !elf_symbol(elf, symbols, relocation.symbol, &symbol)) {
                fprintf(stderr, "qmod: %s\n", elf->error);
                return 0;
            }
            target = (long)symbol.value + relocation.addend;
            target_section = elf_section_label(elf, symbol.section);
            if (!in_code) {
                ok = rv_data_relocation(job, &relocation, target, target_section);
            } else if (relocation.kind == R_RISCV_PCREL_HI20) {
                ok = rv_add_high(job, relocation.offset, target - (long)job->data_start,
                              rv_private_data(target_section));
            } else if (relocation.kind == R_RISCV_PCREL_LO12_I ||
                       relocation.kind == R_RISCV_PCREL_LO12_S) {
                ok = rv_add_low(job, relocation.offset, relocation.kind, symbol.value);
            } else if (!rv_allowed_code(relocation.kind)) {
                fprintf(stderr, "qmod: unsupported code relocation %lu at 0x%lx\n",
                        relocation.kind, relocation.offset);
                return 0;
            }
            if (!ok)
                return 0;
        }
    }
    if (!seen) {
        fprintf(stderr, "qmod: no relocations in the file; link with --emit-relocs so data "
                "accesses can be rewritten\n");
        return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_choose_windows
 * Description: Choose the biases of the two data windows: one window when all private data
 *              offsets fit into one, else the split at the widest gap that leaves both halves
 *              within reach; each bias is the middle of its offsets. A bias given on the command
 *              line is used as is, with a second bias of 0.
 * Parameter:   Rv64Job *job                          conversion
 *              const ModuleOptions *options          command-line values
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_choose_windows(Rv64Job *job, const ModuleOptions *options)
{
    OffsetList references;
    unsigned long *items;
    unsigned long count;
    unsigned long split = 0;
    unsigned long best = 0;
    unsigned long i;
    int ok = 1;

    offsets_init(&references);
    for (i = 0; i < job->high_count && ok; ++i) {
        HighPart *entry = job->highs + i;
        if (!entry->private)
            continue;
        if (entry->offset < 0) {
            fprintf(stderr, "qmod: private data reference before the data area at 0x%lx\n",
                    entry->place);
            ok = 0;
        } else {
            ok = offsets_add(&references, (unsigned long)entry->offset);
        }
    }
    if (!ok) {
        offsets_free(&references);
        return 0;
    }
    offsets_sort(&references, 1);
    items = references.items;
    count = references.count;
    job->second_bias = 0;
    if (options->data_bias_set) {
        job->data_bias = options->data_bias;
    } else if (count == 0 || items[count - 1] - items[0] <= RV_WINDOW_SPAN) {
        job->data_bias = count ? (items[0] + items[count - 1]) / 2 : 0;
    } else {
        for (i = 1; i < count; ++i) {
            if (items[i - 1] - items[0] <= RV_WINDOW_SPAN &&
                items[count - 1] - items[i] <= RV_WINDOW_SPAN &&
                (split == 0 || items[i] - items[i - 1] > best)) {
                best = items[i] - items[i - 1];
                split = i;
            }
        }
        if (split == 0) {
            fprintf(stderr, "qmod: private data references do not fit two RV64 data windows\n");
            offsets_free(&references);
            return 0;
        }
        job->data_bias = (items[0] + items[split - 1]) / 2;
        job->second_bias = (items[split] + items[count - 1]) / 2;
    }
    if (job->data_bias > job->data_size || job->second_bias > job->data_size)
        ok = 0;
    for (i = 0; i < count && ok; ++i) {
        long first = (long)items[i] - (long)job->data_bias;
        long second = (long)items[i] - (long)job->second_bias;
        if ((first < RV_WINDOW_LOW || first > RV_WINDOW_HIGH) &&
            (second < RV_WINDOW_LOW || second > RV_WINDOW_HIGH))
            ok = 0;
    }
    if (!ok)
        fprintf(stderr, "qmod: private data bias is outside the two RV64 reference windows\n");
    offsets_free(&references);
    return ok;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_rewrite_pairs
 * Description: Rewrite every AUIPC/LO12 pair that addresses private data to use a window base.
 * Parameter:   Rv64Job *job                          conversion
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_rewrite_pairs(Rv64Job *job)
{
    unsigned long i;

    for (i = 0; i < job->low_count; ++i) {
        LowPart *low = job->lows + i;
        HighPart *high = rv_find_high(job, low->high_place);
        unsigned long base = RV_FIRST_BASE;
        unsigned long upper;
        unsigned long lower;
        unsigned long auipc;
        unsigned long rd;
        unsigned long instruction;
        unsigned long field;
        long relative;
        unsigned char *at;

        if (high == NULL) {
            fprintf(stderr, "qmod: PC-relative low relocation at 0x%lx has no matching high "
                    "relocation\n", low->place);
            return 0;
        }
        high->paired = 1;
        if (!high->private)
            continue;
        relative = high->offset - (long)job->data_bias;
        if (relative < RV_WINDOW_LOW || relative > RV_WINDOW_HIGH) {
            base = RV_SECOND_BASE;
            relative = high->offset - (long)job->second_bias;
        }
        if (relative < RV_WINDOW_LOW || relative > RV_WINDOW_HIGH) {
            fprintf(stderr, "qmod: private data reference exceeds RV64 data windows\n");
            return 0;
        }
        upper = low->high_place - job->image_start;
        lower = low->place - job->image_start;
        if (low->high_place < job->image_start || upper + 4 > job->image_size ||
            low->place < job->image_start || lower + 4 > job->image_size) {
            fprintf(stderr, "qmod: data reference instruction leaves executable image\n");
            return 0;
        }
        if (!high->rewritten) {
            at = job->module.bytes + MODULE_HEADER_SIZE + upper;
            auipc = module_get32(at);
            rd = (auipc >> 7) & RV_REGISTER_MASK;
            if ((auipc & RV_OPCODE_MASK) != RV_OPCODE_AUIPC) {
                fprintf(stderr, "qmod: expected AUIPC for private data reference at 0x%lx\n",
                        low->high_place);
                return 0;
            }
            module_put32(at, (base << 15) | (rd << 7) | RV_OPCODE_ADDI);
            high->rewritten = 1;
            high->rd = rd;
        }
        rd = high->rd;
        at = job->module.bytes + MODULE_HEADER_SIZE + lower;
        instruction = module_get32(at);
        if (((instruction >> 15) & RV_REGISTER_MASK) != rd) {
            fprintf(stderr, "qmod: private-data %s-type pair uses a different base register at "
                    "0x%lx\n", low->kind == R_RISCV_PCREL_LO12_I ? "I" : "S", low->place);
            return 0;
        }
        field = (unsigned long)relative;
        if (low->kind == R_RISCV_PCREL_LO12_I)
            instruction = (instruction & 0x000FFFFFUL) | ((field & 0xFFFUL) << 20);
        else
            instruction = (instruction & 0x01FFF07FUL) | ((field & 0xFE0UL) << 20) |
                          ((field & 0x1FUL) << 7);
        module_put32(at, instruction);
    }
    for (i = 0; i < job->high_count; ++i) {
        HighPart *high = job->highs + i;
        if (high->private && !high->paired) {
            fprintf(stderr, "qmod: private-data AUIPC at 0x%lx has no matching low relocation\n",
                    high->place);
            return 0;
        }
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv_module_name
 * Description: Offset of the module name: the symbol q9a_module_name, defined once in .image.
 * Parameter:   Rv64Job *job                          conversion
 *              unsigned long *offset                 receives the offset
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int rv_module_name(Rv64Job *job, unsigned long *offset)
{
    ElfSymbol name;
    if (!elf_find_symbol(job->elf, "q9a_module_name", &name)) {
        fprintf(stderr, "qmod: q9a_module_name: %s\n", job->elf->error);
        return 0;
    }
    if (strcmp(elf_section_label(job->elf, name.section), ".image") != 0) {
        fprintf(stderr, "qmod: module name must be in immutable image\n");
        return 0;
    }
    if (name.value < job->image_start || name.value >= job->image_start + job->image_size) {
        fprintf(stderr, "qmod: module name is outside immutable image\n");
        return 0;
    }
    *offset = name.value - job->image_start + MODULE_HEADER_SIZE;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rv64_convert
 * Description: Build the module image of a linked Q9/RV64 shared program, driver or tool.
 * Parameter:   ElfFile *elf                          linked file
 *              const ModuleOptions *options          header values from the command line
 *              ModuleImage *image                    receives the image (caller frees bytes)
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int rv64_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image)
{
    Rv64Job job;
    unsigned long name = 0;
    unsigned long idata = 0;
    unsigned long idref = 0;
    int ok;

    if (!elf->wide || elf->big || elf->machine != ELF_MACHINE_RISCV) {
        fprintf(stderr, "qmod: rv64 needs a little-endian ELF64 file for RISC-V\n");
        return 0;
    }
    if (elf->type != ELF_TYPE_EXEC) {
        fprintf(stderr, "qmod: rv64 needs a linked file (ELF type EXEC), not an object file\n");
        return 0;
    }
    memset(&job, 0, sizeof(job));
    job.elf = elf;
    buffer_init(&job.module);
    offsets_init(&job.code_refs);
    offsets_init(&job.data_refs);
    ok = rv_load_sections(&job) && rv_collect(&job) && rv_choose_windows(&job, options) &&
         rv_rewrite_pairs(&job);
    if (ok && job.data_length > job.data_size) {
        fprintf(stderr, "qmod: initialized data exceeds private data area\n");
        ok = 0;
    }
    image->name_offset = 0;
    if (ok && options->name != NULL) {
        ok = header_append_name(&job.module, options->name, &image->name_offset);
        name = image->name_offset;
    } else {
        ok = ok && rv_module_name(&job, &name);
    }
    if (ok) {
        unsigned long rest = job.module.size % 4;
        ok = buffer_zero(&job.module, rest ? 4 - rest : 0);
        idata = job.module.size;
        ok = ok && idata_write(&job.module, job.data, job.data_length);
        idref = job.module.size;
        ok = ok && idref_write(&job.module, &job.code_refs, 1) &&
             idref_write(&job.module, &job.data_refs, 1) && module_pad(&job.module);
        if (!ok)
            fprintf(stderr, "qmod: out of memory\n");
    }
    if (ok) {
        module_header64(job.module.bytes, TARGET_RV64_SYNC, name, job.data_size,
                        RV_DEFAULT_STACK, idata, idref);
        module_put32(job.module.bytes + MODULE_DBIAS, job.data_bias);
        module_put32(job.module.bytes + MODULE_DBIAS2, job.second_bias);
        image->bytes = job.module.bytes;
        image->size = job.module.size;
        image->base = job.image_start - MODULE_HEADER_SIZE;
        image->reserved_head = 0;
        image->minimum_data = job.data_size;
        buffer_init(&job.module);
    }
    free((char *)job.data);
    free((char *)job.highs);
    free((char *)job.lows);
    buffer_free(&job.module);
    offsets_free(&job.code_refs);
    offsets_free(&job.data_refs);
    return ok;
}
