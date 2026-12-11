/*-------------------------------------------------------------------------------------------------
 * File:        idata.c
 *
 * Description: Byte buffer, offset lists and the writers of the initialised data block and the
 *              data reference lists. Layout as the Q9-OS 64-bit converters write it:
 *              idata = u32 0, u32 size, then the initial contents of the static data;
 *              idref = two reference lists (code pointers, then data pointers), each a series of
 *              groups (u16 high half of the offset, u16 count, count u16 low halves, at most
 *              65535 per group) closed by four zero bytes. Values little-endian.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version: ARM64 and RV64                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdlib.h>
#include <string.h>
#include "idata.h"
#include "module.h"

#define BUFFER_START    4096UL
#define OFFSETS_START   64UL
#define GROUP_LIMIT     65535UL
#define MODULE_ALIGN    16UL

/* Header defaults of the shared 64-bit module profile (Q9-OS module_format.py). */
#define FORMAT_REVISION 2UL
#define DEFAULT_ACCESS  0x0555UL    /* read/execute for owner, group and public */
#define DEFAULT_TYLAN   0x0101UL    /* program, object code */
#define DEFAULT_ATTREV  0x8000UL    /* re-entrant, revision 0 */
#define DEFAULT_EDITION 1UL

/*-------------------------------------------------------------------------------------------------
 * Function:    buffer_init
 * Description: Start an empty buffer.
 * Parameter:   ByteBuffer *buffer                    buffer
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void buffer_init(ByteBuffer *buffer)
{
    buffer->bytes = NULL;
    buffer->size = 0;
    buffer->capacity = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    buffer_free
 * Description: Release the contents of a buffer.
 * Parameter:   ByteBuffer *buffer                    buffer
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void buffer_free(ByteBuffer *buffer)
{
    free((char *)buffer->bytes);
    buffer_init(buffer);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    buffer_grow
 * Description: Make room for more bytes; new bytes are zero.
 * Parameter:   ByteBuffer *buffer                    buffer
 *              unsigned long size                    bytes to add
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int buffer_grow(ByteBuffer *buffer, unsigned long size)
{
    unsigned long wanted = buffer->size + size;
    unsigned long capacity = buffer->capacity ? buffer->capacity : BUFFER_START;
    unsigned char *bytes;
    if (wanted < buffer->size)
        return 0;
    if (wanted <= buffer->capacity)
        return 1;
    while (capacity < wanted)
        capacity *= 2;
    bytes = (unsigned char *)malloc((size_t)capacity);
    if (bytes == NULL)
        return 0;
    memset(bytes, 0, (size_t)capacity);
    if (buffer->size)
        memcpy(bytes, buffer->bytes, (size_t)buffer->size);
    free((char *)buffer->bytes);
    buffer->bytes = bytes;
    buffer->capacity = capacity;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    buffer_append
 * Description: Append bytes.
 * Parameter:   ByteBuffer *buffer                    buffer
 *              const unsigned char *bytes            bytes (NULL appends zeros)
 *              unsigned long size                    number of bytes
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int buffer_append(ByteBuffer *buffer, const unsigned char *bytes, unsigned long size)
{
    if (!buffer_grow(buffer, size))
        return 0;
    if (bytes != NULL && size)
        memcpy(buffer->bytes + buffer->size, bytes, (size_t)size);
    else if (size)
        memset(buffer->bytes + buffer->size, 0, (size_t)size);
    buffer->size += size;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    buffer_zero
 * Description: Append zero bytes.
 * Parameter:   ByteBuffer *buffer                    buffer
 *              unsigned long size                    number of bytes
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int buffer_zero(ByteBuffer *buffer, unsigned long size)
{
    return buffer_append(buffer, NULL, size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    buffer_append32
 * Description: Append a little-endian 32-bit value.
 * Parameter:   ByteBuffer *buffer                    buffer
 *              unsigned long value                   value
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int buffer_append32(ByteBuffer *buffer, unsigned long value)
{
    unsigned char word[4];
    module_put32(word, value);
    return buffer_append(buffer, word, 4);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    offsets_init
 * Description: Start an empty offset list.
 * Parameter:   OffsetList *list                      list
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void offsets_init(OffsetList *list)
{
    list->items = NULL;
    list->count = 0;
    list->capacity = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    offsets_free
 * Description: Release an offset list.
 * Parameter:   OffsetList *list                      list
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void offsets_free(OffsetList *list)
{
    free((char *)list->items);
    offsets_init(list);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    offsets_add
 * Description: Append an offset.
 * Parameter:   OffsetList *list                      list
 *              unsigned long offset                  offset
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int offsets_add(OffsetList *list, unsigned long offset)
{
    if (list->count == list->capacity) {
        unsigned long capacity = list->capacity ? list->capacity * 2 : OFFSETS_START;
        unsigned long *items = (unsigned long *)malloc((size_t)capacity * sizeof(unsigned long));
        if (items == NULL)
            return 0;
        if (list->count)
            memcpy(items, list->items, (size_t)list->count * sizeof(unsigned long));
        free((char *)list->items);
        list->items = items;
        list->capacity = capacity;
    }
    list->items[list->count] = offset;
    list->count++;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    offsets_sort
 * Description: Sort ascending (Shell sort, no library dependency), optionally dropping repeats.
 * Parameter:   OffsetList *list                      list
 *              int unique                            1 to keep each offset once
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void offsets_sort(OffsetList *list, int unique)
{
    unsigned long *items = list->items;
    unsigned long count = list->count;
    unsigned long gap;
    unsigned long i;
    unsigned long j;
    unsigned long kept;

    for (gap = count / 2; gap > 0; gap /= 2) {
        for (i = gap; i < count; ++i) {
            unsigned long value = items[i];
            for (j = i; j >= gap && items[j - gap] > value; j -= gap)
                items[j] = items[j - gap];
            items[j] = value;
        }
    }
    if (!unique || count == 0)
        return;
    kept = 1;
    for (i = 1; i < count; ++i)
        if (items[i] != items[kept - 1])
            items[kept++] = items[i];
    list->count = kept;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    idata_write
 * Description: Append the initialised data block: u32 0, u32 size, the initial contents.
 * Parameter:   ByteBuffer *buffer                    module image
 *              const unsigned char *init             initial contents of the static data
 *              unsigned long size                    their size
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int idata_write(ByteBuffer *buffer, const unsigned char *init, unsigned long size)
{
    return buffer_append32(buffer, 0) && buffer_append32(buffer, size) &&
           buffer_append(buffer, init, size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    idref_write
 * Description: Append one reference list: the offsets sorted, grouped by their high 16 bits, at
 *              most 65535 low halves per group, closed by four zero bytes.
 * Parameter:   ByteBuffer *buffer                    module image
 *              OffsetList *offsets                   offsets (sorted in place)
 *              int unique                            1 to write each offset once
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int idref_write(ByteBuffer *buffer, OffsetList *offsets, int unique)
{
    unsigned long first = 0;
    unsigned char word[2];

    offsets_sort(offsets, unique);
    while (first < offsets->count) {
        unsigned long high = offsets->items[first] >> 16;
        unsigned long end = first;
        unsigned long i;
        while (end < offsets->count && (offsets->items[end] >> 16) == high &&
               end - first < GROUP_LIMIT)
            ++end;
        module_put16(word, high);
        if (!buffer_append(buffer, word, 2))
            return 0;
        module_put16(word, end - first);
        if (!buffer_append(buffer, word, 2))
            return 0;
        for (i = first; i < end; ++i) {
            module_put16(word, offsets->items[i] & 0xFFFFUL);
            if (!buffer_append(buffer, word, 2))
                return 0;
        }
        first = end;
    }
    return buffer_zero(buffer, 4);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_pad
 * Description: Pad the module so that its size including the four-byte trailer is a multiple of
 *              16, and reserve the trailer (the padding always ends with it).
 * Parameter:   ByteBuffer *buffer                    module image
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int module_pad(ByteBuffer *buffer)
{
    unsigned long used = (buffer->size + MODULE_TRAILER_SIZE) % MODULE_ALIGN;
    return buffer_zero(buffer, (used ? MODULE_ALIGN - used : 0) + MODULE_TRAILER_SIZE);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_header64
 * Description: Fill in the header of the shared 64-bit module profile (ARM64, RV64): code follows
 *              the 88-byte header and is the execution entry. Size, parity and CRC are set later
 *              by module_finalize.
 * Parameter:   unsigned char *image                  module, at least MODULE_HEADER_SIZE bytes
 *              unsigned long sync                    sync word of the target
 *              unsigned long name                    offset of the module name
 *              unsigned long data_size               size of the static data
 *              unsigned long stack                   stack size
 *              unsigned long idata                   offset of the initialised data
 *              unsigned long idref                   offset of the data reference lists
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void module_header64(unsigned char *image, unsigned long sync, unsigned long name,
                     unsigned long data_size, unsigned long stack, unsigned long idata,
                     unsigned long idref)
{
    module_put16(image + MODULE_SYNC, sync);
    module_put16(image + MODULE_SYSREV, FORMAT_REVISION);
    module_put32(image + MODULE_NAME, name);
    module_put16(image + MODULE_ACCESS, DEFAULT_ACCESS);
    module_put16(image + MODULE_TYLAN, DEFAULT_TYLAN);
    module_put16(image + MODULE_ATTREV, DEFAULT_ATTREV);
    module_put16(image + MODULE_EDITION, DEFAULT_EDITION);
    module_put32(image + MODULE_EXEC, MODULE_HEADER_SIZE);
    module_put32(image + MODULE_DATA, data_size);
    module_put32(image + MODULE_STACK, stack);
    module_put32(image + MODULE_IDATA, idata);
    module_put32(image + MODULE_IDREF, idref);
}
