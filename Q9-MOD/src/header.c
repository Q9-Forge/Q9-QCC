/*-------------------------------------------------------------------------------------------------
 * File:        header.c
 *
 * Description: Module header from command-line options, for every target. A converter hands
 *              over the image with the link address of its offset 0 (base) and tells whether the
 *              image starts with 88 reserved zero bytes; in that case qmod writes the whole header
 *              (sync, revision 2, access $555, program/object, re-entrant, edition 1, data and
 *              stack defaults of the target, name, entry). Options then replace single fields.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
#include "header.h"
#include "module.h"

#define HEADER_REVISION  2UL
#define HEADER_ACCESS    0x0555UL
#define HEADER_TYLAN     0x0101UL
#define HEADER_ATTREV    0x8000UL
#define HEADER_EDITION   1UL
#define NAME_SYMBOL      "q9a_module_name"
#define BYTE_MASK        0xFFUL

/*-------------------------------------------------------------------------------------------------
 * Function:    header_reserved
 * Description: Check whether an image starts with the 88 reserved zero bytes of a header that
 *              qmod is to write.
 * Parameter:   const unsigned char *head             start of the image
 *              unsigned long size                    bytes available
 * Return:      int                                   1 if the head is reserved
 *-------------------------------------------------------------------------------------------------*/
int header_reserved(const unsigned char *head, unsigned long size)
{
    unsigned long i;
    if (size < MODULE_HEADER_SIZE)
        return 0;
    for (i = 0; i < MODULE_HEADER_SIZE; ++i)
        if (head[i] != 0)
            return 0;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    header_append_name
 * Description: Append a module name (with its terminating zero) and pad to a multiple of four.
 * Parameter:   ByteBuffer *buffer                    module image so far
 *              const char *name                      name
 *              unsigned long *offset                 receives the offset of the name
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int header_append_name(ByteBuffer *buffer, const char *name, unsigned long *offset)
{
    unsigned long length = (unsigned long)strlen(name);
    unsigned long rest;
    unsigned long i;

    if (length == 0 || length >= MODULE_MAX_NAME) {
        fprintf(stderr, "qmod: --name needs 1 to %d characters\n", MODULE_MAX_NAME - 1);
        return 0;
    }
    for (i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c <= ' ' || c >= 0x7F || c == '/') {
            fprintf(stderr, "qmod: --name: character %lu is not allowed in a module name\n",
                    i + 1);
            return 0;
        }
    }
    *offset = buffer->size;
    if (!buffer_append(buffer, (const unsigned char *)name, length + 1))
        return 0;
    rest = buffer->size % 4;
    return buffer_zero(buffer, rest ? 4 - rest : 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    code_offset
 * Description: Module offset of a symbol in the code part.
 * Parameter:   ElfFile *elf                          linked file
 *              const ModuleImage *image              image (base, size)
 *              const char *label                     symbol name
 *              unsigned long *offset                 receives the offset
 * Return:      int                                   1 if found inside the module after the header
 *-------------------------------------------------------------------------------------------------*/
static int code_offset(ElfFile *elf, const ModuleImage *image, const char *label,
                       unsigned long *offset)
{
    ElfSymbol symbol;
    if (!elf_find_symbol(elf, label, &symbol)) {
        fprintf(stderr, "qmod: %s: %s\n", label, elf->error);
        return 0;
    }
    if (symbol.value < image->base + MODULE_HEADER_SIZE ||
        symbol.value - image->base >= image->size - MODULE_TRAILER_SIZE) {
        fprintf(stderr, "qmod: %s is not inside the module after the header\n", label);
        return 0;
    }
    *offset = symbol.value - image->base;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    write_reserved
 * Description: Write the whole header into the reserved head: fixed fields and target defaults,
 *              the name (appended or q9a_module_name) and the entry (--entry or the ELF entry).
 * Parameter:   ElfFile *elf                          linked file
 *              ModuleImage *image                    image
 *              const ModuleOptions *options          command-line values
 *              unsigned long sync                    sync word of the target
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int write_reserved(ElfFile *elf, ModuleImage *image, const ModuleOptions *options,
                          unsigned long sync)
{
    unsigned char *head = image->bytes;
    unsigned long name = image->name_offset;

    module_put16(head + MODULE_SYNC, sync);
    module_put16(head + MODULE_SYSREV, HEADER_REVISION);
    module_put16(head + MODULE_ACCESS, HEADER_ACCESS);
    module_put16(head + MODULE_TYLAN, HEADER_TYLAN);
    module_put16(head + MODULE_ATTREV, HEADER_ATTREV);
    module_put16(head + MODULE_EDITION, HEADER_EDITION);
    module_put32(head + MODULE_DATA, image->default_data);
    module_put32(head + MODULE_STACK, image->default_stack);
    if (name == 0 && !code_offset(elf, image, NAME_SYMBOL, &name)) {
        fprintf(stderr, "qmod: the header is reserved: give --name or define %s\n", NAME_SYMBOL);
        return 0;
    }
    module_put32(head + MODULE_NAME, name);
    if (options->entry == NULL) {
        if (elf->entry < image->base + MODULE_HEADER_SIZE ||
            elf->entry - image->base >= image->size - MODULE_TRAILER_SIZE) {
            fprintf(stderr, "qmod: the header is reserved and the ELF entry 0x%lx is not inside "
                    "the module after the header: give --entry\n", elf->entry);
            return 0;
        }
        module_put32(head + MODULE_EXEC, elf->entry - image->base);
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    header_finish
 * Description: Complete the header of a converted image: write a reserved head, then put the
 *              fields given as options (name, entry, type/language, attributes/revision, edition,
 *              data, stack). Size, parity and CRC follow in module_finalize.
 * Parameter:   ElfFile *elf                          linked file
 *              ModuleImage *image                    image from the converter
 *              const ModuleOptions *options          command-line values
 *              unsigned long sync                    sync word of the target
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int header_finish(ElfFile *elf, ModuleImage *image, const ModuleOptions *options,
                  unsigned long sync)
{
    unsigned char *head = image->bytes;
    unsigned long value;

    if (image->reserved_head && !write_reserved(elf, image, options, sync))
        return 0;
    if (image->name_offset != 0)
        module_put32(head + MODULE_NAME, image->name_offset);
    if (options->entry != NULL) {
        if (!code_offset(elf, image, options->entry, &value))
            return 0;
        module_put32(head + MODULE_EXEC, value);
    }
    if (options->tylan_set)
        module_put16(head + MODULE_TYLAN, options->tylan);
    if (options->type_set)
        head[MODULE_TYLAN + 1] = (unsigned char)(options->type & BYTE_MASK);
    if (options->language_set)
        head[MODULE_TYLAN] = (unsigned char)(options->language & BYTE_MASK);
    if (options->attrev_set)
        module_put16(head + MODULE_ATTREV, options->attrev);
    if (options->attributes_set)
        head[MODULE_ATTREV + 1] = (unsigned char)(options->attributes & BYTE_MASK);
    if (options->revision_set)
        head[MODULE_ATTREV] = (unsigned char)(options->revision & BYTE_MASK);
    if (options->edition_set)
        module_put16(head + MODULE_EDITION, options->edition);
    if (options->data_set) {
        if (options->data < image->minimum_data) {
            fprintf(stderr, "qmod: --data %lu is smaller than the private data of the program "
                    "(%lu bytes)\n", options->data, image->minimum_data);
            return 0;
        }
        module_put32(head + MODULE_DATA, options->data);
    }
    if (options->stack_set)
        module_put32(head + MODULE_STACK, options->stack);
    return 1;
}
