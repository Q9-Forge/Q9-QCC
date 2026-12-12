/*-------------------------------------------------------------------------------------------------
 * File:        header.h
 *
 * Description: Module header from command-line options, for every target: the name appended to
 *              the code part (--name), a header written completely by qmod when the image starts
 *              with 88 reserved zero bytes, and the header fields given as options.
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
#ifndef QMOD_HEADER_H
#define QMOD_HEADER_H

#include "elf.h"
#include "idata.h"
#include "target.h"

int header_reserved(const unsigned char *head, unsigned long size);
int header_append_name(ByteBuffer *buffer, const char *name, unsigned long *offset);
int header_finish(ElfFile *elf, ModuleImage *image, const ModuleOptions *options,
                  unsigned long sync);

#endif
