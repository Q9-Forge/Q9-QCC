/*-------------------------------------------------------------------------------------------------
 * File:        module.c
 *
 * Description: Q9 module header of the 32- and 64-bit ports: size/parity/CRC finalisation and the
 *              validation the kernel loader applies (sync, size, name, entry, data offsets,
 *              parity, CRC residue).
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
#include <string.h>
#include "module.h"

#define CRC24_POLYNOMIAL 0x800063UL
#define CRC24_TOP_BIT    0x800000UL
#define CRC24_MASK       0xFFFFFFUL
#define WORD_MASK        0xFFFFUL
#define BYTE_MASK        0xFFUL
#define BITS_PER_BYTE    8

/*-------------------------------------------------------------------------------------------------
 * Function:    module_get16
 * Description: Read a little-endian 16-bit value.
 * Parameter:   const unsigned char *at               first byte
 * Return:      unsigned long                         value
 *-------------------------------------------------------------------------------------------------*/
unsigned long module_get16(const unsigned char *at)
{
    return ((unsigned long)at[1] << 8) | at[0];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_get32
 * Description: Read a little-endian 32-bit value.
 * Parameter:   const unsigned char *at               first byte
 * Return:      unsigned long                         value
 *-------------------------------------------------------------------------------------------------*/
unsigned long module_get32(const unsigned char *at)
{
    return ((unsigned long)at[3] << 24) | ((unsigned long)at[2] << 16) |
           ((unsigned long)at[1] << 8) | at[0];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_put16
 * Description: Write a little-endian 16-bit value.
 * Parameter:   unsigned char *at                     first byte
 *              unsigned long value                   value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void module_put16(unsigned char *at, unsigned long value)
{
    at[0] = (unsigned char)(value & BYTE_MASK);
    at[1] = (unsigned char)((value >> 8) & BYTE_MASK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_put32
 * Description: Write a little-endian 32-bit value.
 * Parameter:   unsigned char *at                     first byte
 *              unsigned long value                   value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void module_put32(unsigned char *at, unsigned long value)
{
    at[0] = (unsigned char)(value & BYTE_MASK);
    at[1] = (unsigned char)((value >> 8) & BYTE_MASK);
    at[2] = (unsigned char)((value >> 16) & BYTE_MASK);
    at[3] = (unsigned char)((value >> 24) & BYTE_MASK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_crc24
 * Description: Continue the module CRC-24 (polynomial $800063, most significant bit first).
 * Parameter:   const unsigned char *data             bytes
 *              unsigned long size                    number of bytes
 *              unsigned long crc                     running value (MODULE_CRC_START at first)
 * Return:      unsigned long                         new running value
 *-------------------------------------------------------------------------------------------------*/
unsigned long module_crc24(const unsigned char *data, unsigned long size, unsigned long crc)
{
    unsigned long i;
    int bit;
    for (i = 0; i < size; ++i) {
        crc ^= (unsigned long)data[i] << 16;
        for (bit = 0; bit < BITS_PER_BYTE; ++bit)
            crc = ((crc << 1) ^ ((crc & CRC24_TOP_BIT) ? CRC24_POLYNOMIAL : 0UL)) & CRC24_MASK;
    }
    return crc;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    header_parity
 * Description: Complement of the XOR of header words 0..42 (the parity word itself is excluded).
 * Parameter:   const unsigned char *image            module
 * Return:      unsigned long                         parity word
 *-------------------------------------------------------------------------------------------------*/
static unsigned long header_parity(const unsigned char *image)
{
    unsigned long parity = 0;
    unsigned long i;
    for (i = 0; i < MODULE_PARITY; i += 2)
        parity ^= module_get16(image + i);
    return ~parity & WORD_MASK;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_finalize
 * Description: Set the size field, the header parity and the CRC trailer. The image must already
 *              end with the MODULE_TRAILER_SIZE bytes reserved for the trailer.
 * Parameter:   unsigned char *image                  module, header filled in
 *              unsigned long size                    module size including the trailer
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void module_finalize(unsigned char *image, unsigned long size)
{
    unsigned long crc;
    module_put32(image + MODULE_SIZE, size);
    module_put16(image + MODULE_PARITY, header_parity(image));
    image[size - MODULE_TRAILER_SIZE] = 0;
    crc = module_crc24(image, size - (MODULE_TRAILER_SIZE - 1), MODULE_CRC_START) ^ CRC24_MASK;
    image[size - 3] = (unsigned char)((crc >> 16) & BYTE_MASK);
    image[size - 2] = (unsigned char)((crc >> 8) & BYTE_MASK);
    image[size - 1] = (unsigned char)(crc & BYTE_MASK);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    range_inside
 * Description: Check that a range lies inside the module.
 * Parameter:   unsigned long offset                  start
 *              unsigned long length                  length
 *              unsigned long size                    module size
 * Return:      int                                   1 if inside
 *-------------------------------------------------------------------------------------------------*/
static int range_inside(unsigned long offset, unsigned long length, unsigned long size)
{
    return offset <= size && length <= size - offset;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    module_validate
 * Description: Check a finished module as the kernel loader does and decode its summary.
 * Parameter:   const unsigned char *image            module
 *              unsigned long size                    bytes available
 *              unsigned long sync                    expected sync word
 *              ModuleInfo *info                      receives the summary
 * Return:      const char *                          NULL if valid, else the reason
 *-------------------------------------------------------------------------------------------------*/
const char *module_validate(const unsigned char *image, unsigned long size, unsigned long sync,
                            ModuleInfo *info)
{
    unsigned long name;
    unsigned long idata;
    unsigned long idref;
    unsigned long i;
    size_t length;

    memset(info, 0, sizeof(*info));
    if (size < MODULE_HEADER_SIZE + MODULE_TRAILER_SIZE)
        return "module too small";
    if (module_get16(image + MODULE_SYNC) != sync)
        return "wrong sync word";
    info->size = module_get32(image + MODULE_SIZE);
    if (info->size != size)
        return "size field does not match the module size";
    info->type = (unsigned int)(image[MODULE_TYLAN + 1]);
    info->language = (unsigned int)(image[MODULE_TYLAN]);
    info->exec = module_get32(image + MODULE_EXEC);
    info->parity = module_get16(image + MODULE_PARITY);
    name = module_get32(image + MODULE_NAME);
    if (!range_inside(name, 1, size))
        return "module name outside the module";
    for (i = name; i < size && image[i] != '\0'; ++i)
        ;
    if (i == size)
        return "module name not terminated";
    length = (size_t)(i - name);
    if (length >= MODULE_MAX_NAME)
        length = MODULE_MAX_NAME - 1;
    memcpy(info->name, image + name, length);
    info->name[length] = '\0';
    if (info->exec >= size)
        return "execution entry outside the module";
    idata = module_get32(image + MODULE_IDATA);
    idref = module_get32(image + MODULE_IDREF);
    if (idata != 0 && !range_inside(idata, 4, size))
        return "initialised data outside the module";
    if (idref != 0 && !range_inside(idref, 4, size))
        return "data references outside the module";
    if (idata != 0 && idref != 0 && idata >= idref)
        return "data references before the initialised data";
    if (header_parity(image) != info->parity)
        return "header parity wrong";
    if (module_crc24(image, size, MODULE_CRC_START) != MODULE_CRC_RESIDUE)
        return "CRC wrong";
    return NULL;
}
