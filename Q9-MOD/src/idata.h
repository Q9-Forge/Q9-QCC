/*-------------------------------------------------------------------------------------------------
 * File:        idata.h
 *
 * Description: Building blocks shared by the converters that give a module initialised data:
 *              a growing byte buffer for the module image, a list of offsets, and the writers of
 *              the initialised data block (idata) and the data reference lists (idref) of the
 *              OS-9 module layout.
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
#ifndef QMOD_IDATA_H
#define QMOD_IDATA_H

typedef struct ByteBuffer {
    unsigned char *bytes;
    unsigned long size;
    unsigned long capacity;
} ByteBuffer;

typedef struct OffsetList {
    unsigned long *items;
    unsigned long count;
    unsigned long capacity;
} OffsetList;

void buffer_init(ByteBuffer *buffer);
void buffer_free(ByteBuffer *buffer);
int buffer_append(ByteBuffer *buffer, const unsigned char *bytes, unsigned long size);
int buffer_zero(ByteBuffer *buffer, unsigned long size);
int buffer_append32(ByteBuffer *buffer, unsigned long value);

void offsets_init(OffsetList *list);
void offsets_free(OffsetList *list);
int offsets_add(OffsetList *list, unsigned long offset);
void offsets_sort(OffsetList *list, int unique);

int idata_write(ByteBuffer *buffer, const unsigned char *init, unsigned long size);
int idref_write(ByteBuffer *buffer, OffsetList *offsets, int unique);
int module_pad(ByteBuffer *buffer);
void module_header64(unsigned char *image, unsigned long sync, unsigned long name,
                     unsigned long data_size, unsigned long stack, unsigned long idata,
                     unsigned long idref);

#endif
