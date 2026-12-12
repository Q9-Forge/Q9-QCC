/*-------------------------------------------------------------------------------------------------
 * File:        target_arm64.c
 *
 * Description: Q9/ARM64 converter, the shared module profile of Q9-OS
 *              (kernel_arm64/shared_module.py): code and constants (.image, .code) follow the
 *              88-byte header at their link addresses; the private data (.data, .bss) is linked
 *              at its own address and becomes the initialised data block with reference lists.
 *              Code reaches private data through x28, the page-aligned data base: every ADRP of
 *              a data address becomes ADD Xd,X28,#page,LSL #12; the paired low-12 relocation
 *              stays as linked.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version, byte-identical to shared_module.py                      | cla
 * 26-12-11| 0.11| Review: refuse a data page that does not fit the 12-bit ADD immediate    | cla
 * 26-12-11| 0.20| Header from options: --name appended after the code (then no            | cla
 *         |     | q9a_module_name needed); --data at least the private data                |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "header.h"
#include "idata.h"
#include "module.h"
#include "target.h"

/* AArch64 relocation types. */
#define R_AARCH64_ABS64              257UL
#define R_AARCH64_PREL64             260UL
#define R_AARCH64_PREL32             261UL
#define R_AARCH64_LD_PREL_LO19       273UL
#define R_AARCH64_ADR_PREL_LO21      274UL
#define R_AARCH64_ADR_PREL_PG_HI21   275UL
#define R_AARCH64_ADD_ABS_LO12_NC    277UL
#define R_AARCH64_LDST8_ABS_LO12_NC  278UL
#define R_AARCH64_TSTBR14            279UL
#define R_AARCH64_CONDBR19           280UL
#define R_AARCH64_JUMP26             282UL
#define R_AARCH64_CALL26             283UL
#define R_AARCH64_LDST16_ABS_LO12_NC 284UL
#define R_AARCH64_LDST32_ABS_LO12_NC 285UL
#define R_AARCH64_LDST64_ABS_LO12_NC 286UL
#define R_AARCH64_LDST128_ABS_LO12_NC 299UL
#define R_AARCH64_ADR_GOT_PAGE       311UL
#define R_AARCH64_LD64_GOT_LO12_NC   312UL

#define A64_ADRP_MASK          0x9F000000UL
#define A64_ADRP_OPCODE        0x90000000UL
#define A64_ADD_X_LSL12        0x91400000UL /* ADD Xd,Xn,#imm,LSL #12 */
#define A64_DATA_BASE_REGISTER 28UL         /* x28 holds the page-aligned private data base */
#define A64_REGISTER_MASK      31UL
#define A64_DATA_LIMIT         0x1000000UL  /* 16 MiB of private data */
#define A64_ADD_IMMEDIATE      0xFFFUL      /* largest page number of ADD ...,LSL #12 */
#define A64_DEFAULT_STACK      16384UL

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_immutable
 * Description: Check whether a section belongs to the code part of the module.
 * Parameter:   const char *label                     section name
 * Return:      int                                   1 for .image and .code
 *-------------------------------------------------------------------------------------------------*/
static int a64_immutable(const char *label)
{
    return strcmp(label, ".image") == 0 || strcmp(label, ".code") == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_private_data
 * Description: Check whether a section belongs to the private data.
 * Parameter:   const char *label                     section name
 * Return:      int                                   1 for .data and .bss
 *-------------------------------------------------------------------------------------------------*/
static int a64_private_data(const char *label)
{
    return strcmp(label, ".data") == 0 || strcmp(label, ".bss") == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_pc_relative
 * Description: Relocations accepted in code: they stay valid when the code moves.
 * Parameter:   unsigned long kind                    relocation type
 * Return:      int                                   1 if accepted
 *-------------------------------------------------------------------------------------------------*/
static int a64_pc_relative(unsigned long kind)
{
    switch (kind) {
    case R_AARCH64_PREL64:
    case R_AARCH64_PREL32:
    case R_AARCH64_LD_PREL_LO19:
    case R_AARCH64_ADR_PREL_LO21:
    case R_AARCH64_ADR_PREL_PG_HI21:
    case R_AARCH64_ADD_ABS_LO12_NC:
    case R_AARCH64_LDST8_ABS_LO12_NC:
    case R_AARCH64_TSTBR14:
    case R_AARCH64_CONDBR19:
    case R_AARCH64_JUMP26:
    case R_AARCH64_CALL26:
    case R_AARCH64_LDST16_ABS_LO12_NC:
    case R_AARCH64_LDST32_ABS_LO12_NC:
    case R_AARCH64_LDST64_ABS_LO12_NC:
    case R_AARCH64_LDST128_ABS_LO12_NC:
        return 1;
    default:
        return 0;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_low12
 * Description: Low-12 relocations: unchanged, as the data base is page-aligned.
 * Parameter:   unsigned long kind                    relocation type
 * Return:      int                                   1 for a low-12 relocation
 *-------------------------------------------------------------------------------------------------*/
static int a64_low12(unsigned long kind)
{
    return kind == R_AARCH64_ADD_ABS_LO12_NC || kind == R_AARCH64_LDST8_ABS_LO12_NC ||
           kind == R_AARCH64_LDST16_ABS_LO12_NC || kind == R_AARCH64_LDST32_ABS_LO12_NC ||
           kind == R_AARCH64_LDST64_ABS_LO12_NC || kind == R_AARCH64_LDST128_ABS_LO12_NC;
}

/* State of one conversion. */
typedef struct Arm64Job {
    ElfFile *elf;
    ByteBuffer code;            /* header, .image, .code; later the whole module */
    unsigned char *data;        /* initial contents of .data */
    unsigned long data_length;
    unsigned long data_start;
    unsigned long data_size;    /* .data and .bss */
    OffsetList code_refs;
    OffsetList data_refs;
} Arm64Job;

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_load_code
 * Description: Header space, then .image and .code at their link addresses.
 * Parameter:   Arm64Job *job                         conversion
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int a64_load_code(Arm64Job *job)
{
    static const char *const labels[2] = { ".image", ".code" };
    int i;
    if (!buffer_zero(&job->code, MODULE_HEADER_SIZE))
        return 0;
    for (i = 0; i < 2; ++i) {
        const ElfSection *section = elf_find_section(job->elf, labels[i]);
        if (section == NULL)
            continue;
        if (section->address < job->code.size) {
            fprintf(stderr, "qmod: section %s overlaps the header or the code before it\n",
                    labels[i]);
            return 0;
        }
        if (!buffer_zero(&job->code, section->address - job->code.size))
            return 0;
        if (section->type != ELF_SECTION_NOBITS &&
            !buffer_append(&job->code, job->elf->raw + section->offset, section->size))
            return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_load_data
 * Description: Check the allocated sections and take the private data: .data (required), .bss.
 * Parameter:   Arm64Job *job                         conversion
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int a64_load_data(Arm64Job *job)
{
    ElfFile *elf = job->elf;
    const ElfSection *data;
    const ElfSection *bss;
    unsigned long end;
    unsigned int i;

    for (i = 0; i < elf->count; ++i) {
        const ElfSection *section = elf->sections + i;
        if ((section->flags & ELF_FLAG_ALLOC) && section->size && !a64_immutable(section->label) &&
            !a64_private_data(section->label)) {
            fprintf(stderr, "qmod: unsupported allocated section %s\n", section->label);
            return 0;
        }
    }
    data = elf_find_section(elf, ".data");
    if (data == NULL) {
        fprintf(stderr, "qmod: no section .data (link with the shared program script)\n");
        return 0;
    }
    bss = elf_find_section(elf, ".bss");
    job->data_start = data->address;
    job->data_length = data->type == ELF_SECTION_NOBITS ? 0 : data->size;
    job->data = (unsigned char *)malloc(job->data_length ? (size_t)job->data_length : 1U);
    if (job->data == NULL) {
        fprintf(stderr, "qmod: out of memory\n");
        return 0;
    }
    if (job->data_length)
        memcpy(job->data, elf->raw + data->offset, (size_t)job->data_length);
    end = data->address + data->size;
    if (bss != NULL && bss->address + bss->size > end)
        end = bss->address + bss->size;
    job->data_size = end - job->data_start;
    if (job->data_size > A64_DATA_LIMIT) {
        fprintf(stderr, "qmod: private data exceeds 16 MiB\n");
        return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_code_relocation
 * Description: Check one relocation in code; turn an ADRP of a private data address into an ADD
 *              from the data base register.
 * Parameter:   Arm64Job *job                         conversion
 *              const ElfRelocation *relocation       relocation
 *              long target                           symbol value plus addend
 *              int private                           1 if the target is private data
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int a64_code_relocation(Arm64Job *job, const ElfRelocation *relocation, long target,
                           int private)
{
    unsigned long kind = relocation->kind;
    long offset;
    unsigned long instruction;
    unsigned char *at;

    if (kind == R_AARCH64_ADR_GOT_PAGE || kind == R_AARCH64_LD64_GOT_LO12_NC) {
        fprintf(stderr, "qmod: GOT code references are unsupported; compile all module objects "
                "with -fvisibility=hidden and mark external data/address-taken function "
                "declarations hidden\n");
        return 0;
    }
    if (!a64_pc_relative(kind)) {
        fprintf(stderr, "qmod: unsupported code relocation %lu at 0x%lx\n", kind,
                relocation->offset);
        return 0;
    }
    if (!private)
        return 1;
    offset = target - (long)job->data_start;
    if (offset < 0 || (unsigned long)offset > job->data_size) {
        fprintf(stderr, "qmod: data reference outside the private area at 0x%lx\n",
                relocation->offset);
        return 0;
    }
    if (kind == R_AARCH64_ADR_PREL_PG_HI21) {
        if (relocation->offset + 4 > job->code.size) {
            fprintf(stderr, "qmod: relocation at 0x%lx outside the code\n", relocation->offset);
            return 0;
        }
        at = job->code.bytes + relocation->offset;
        instruction = module_get32(at);
        if ((instruction & A64_ADRP_MASK) != A64_ADRP_OPCODE ||
            (instruction & A64_REGISTER_MASK) == A64_REGISTER_MASK) {
            fprintf(stderr, "qmod: expected ADRP at 0x%lx\n", relocation->offset);
            return 0;
        }
        if (((unsigned long)offset >> 12) > A64_ADD_IMMEDIATE) {
            fprintf(stderr, "qmod: data page of the reference at 0x%lx does not fit the ADD "
                    "immediate (end of a 16 MiB data area)\n", relocation->offset);
            return 0;
        }
        module_put32(at, A64_ADD_X_LSL12 | (((unsigned long)offset >> 12) << 10) |
                         (A64_DATA_BASE_REGISTER << 5) | (instruction & A64_REGISTER_MASK));
    } else if (!a64_low12(kind)) {
        fprintf(stderr, "qmod: unsupported PC-relative private-data relocation %lu at 0x%lx\n",
                kind, relocation->offset);
        return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_data_relocation
 * Description: Turn an initialised pointer in .data into an offset (from the data base or from the
 *              module start) and note it in the matching reference list.
 * Parameter:   Arm64Job *job                         conversion
 *              const ElfRelocation *relocation       relocation
 *              long target                           symbol value plus addend
 *              const char *target_section            section of the symbol
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int a64_data_relocation(Arm64Job *job, const ElfRelocation *relocation, long target,
                           const char *target_section)
{
    long offset = (long)relocation->offset - (long)job->data_start;
    int private = a64_private_data(target_section);
    long value;
    unsigned long limit;

    if (relocation->kind != R_AARCH64_ABS64 || offset % 8 != 0 || offset < 0 ||
        offset + 8 > (long)job->data_length) {
        fprintf(stderr, "qmod: initialized pointers require aligned ABS64 relocations "
                "(at 0x%lx)\n", relocation->offset);
        return 0;
    }
    if (!private && !a64_immutable(target_section)) {
        fprintf(stderr, "qmod: unsupported initialized pointer symbol (at 0x%lx)\n",
                relocation->offset);
        return 0;
    }
    value = private ? target - (long)job->data_start : target;
    limit = private ? job->data_size : job->code.size;
    if (value < 0 || (unsigned long)value > limit) {
        fprintf(stderr, "qmod: initialized pointer target outside image/data (at 0x%lx)\n",
                relocation->offset);
        return 0;
    }
    module_put32(job->data + offset, (unsigned long)value);
    module_put32(job->data + offset + 4, 0);
    return offsets_add(private ? &job->data_refs : &job->code_refs, (unsigned long)offset);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    a64_relocate
 * Description: Walk the relocations of code and initialised data.
 * Parameter:   Arm64Job *job                         conversion
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int a64_relocate(Arm64Job *job)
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
        in_code = a64_immutable(label);
        if (!in_code && strcmp(label, ".data") != 0)
            continue;
        symbols = elf->sections + section->link;
        count = elf_relocation_count(section);
        for (j = 0; j < count; ++j) {
            ElfRelocation relocation;
            ElfSymbol symbol;
            const char *target_section;
            long target;
            if (!elf_relocation(elf, section, j, &relocation) ||
                !elf_symbol(elf, symbols, relocation.symbol, &symbol)) {
                fprintf(stderr, "qmod: %s\n", elf->error);
                return 0;
            }
            target = (long)symbol.value + relocation.addend;
            target_section = elf_section_label(elf, symbol.section);
            if (in_code) {
                if (!a64_code_relocation(job, &relocation, target, a64_private_data(target_section)))
                    return 0;
            } else if (!a64_data_relocation(job, &relocation, target, target_section)) {
                return 0;
            }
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
 * Function:    arm64_convert
 * Description: Build the module image of a linked Q9/ARM64 shared program or driver.
 * Parameter:   ElfFile *elf                          linked file
 *              const ModuleOptions *options          header values from the command line
 *              ModuleImage *image                    receives the image (caller frees bytes)
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int arm64_convert(ElfFile *elf, const ModuleOptions *options, ModuleImage *image)
{
    Arm64Job job;
    ElfSymbol symbol;
    unsigned long name = 0;
    unsigned long idata;
    unsigned long idref;
    int ok = 0;

    if (!elf->wide || elf->big || elf->machine != ELF_MACHINE_AARCH64) {
        fprintf(stderr, "qmod: arm64 needs a little-endian ELF64 file for the AArch64\n");
        return 0;
    }
    if (elf->type != ELF_TYPE_EXEC) {
        fprintf(stderr, "qmod: arm64 needs a linked file (ELF type EXEC), not an object file\n");
        return 0;
    }
    memset(&job, 0, sizeof(job));
    job.elf = elf;
    buffer_init(&job.code);
    offsets_init(&job.code_refs);
    offsets_init(&job.data_refs);
    image->name_offset = 0;
    if (options->name == NULL && !elf_find_symbol(elf, "q9a_module_name", &symbol)) {
        fprintf(stderr, "qmod: q9a_module_name: %s (or give --name)\n", elf->error);
    } else if (a64_load_code(&job) && a64_load_data(&job) && a64_relocate(&job)) {
        if (options->name != NULL) {
            ok = header_append_name(&job.code, options->name, &image->name_offset);
            name = image->name_offset;
        } else if (symbol.value >= job.code.size) {
            fprintf(stderr, "qmod: module name is outside the code\n");
        } else {
            name = symbol.value;
            ok = 1;
        }
        if (ok) {
            idata = job.code.size;
            ok = idata_write(&job.code, job.data, job.data_length);
            idref = job.code.size;
            ok = ok && idref_write(&job.code, &job.code_refs, 0) &&
                 idref_write(&job.code, &job.data_refs, 0) && module_pad(&job.code);
            if (!ok) {
                fprintf(stderr, "qmod: out of memory\n");
            } else {
                module_header64(job.code.bytes, TARGET_ARM64_SYNC, name, job.data_size,
                                A64_DEFAULT_STACK, idata, idref);
                image->bytes = job.code.bytes;
                image->size = job.code.size;
                image->base = 0;
                image->reserved_head = 0;
                image->minimum_data = job.data_size;
                buffer_init(&job.code);
            }
        }
    }
    free((char *)job.data);
    buffer_free(&job.code);
    offsets_free(&job.code_refs);
    offsets_free(&job.data_refs);
    return ok;
}
