/*-------------------------------------------------------------------------------------------------
 * File:        q9_rof64.h
 *
 * Description: Binary format definitions for Q9 ROF64 (64-bit little-endian Relocatable Object
 *              Format), shared between qrarm64 (assembler) and qlarm64 (linker).
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial ROF64 format specification for Q9 ARM64                          | agy
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_ROF64_H
#define Q9_ROF64_H

#define ROF64_MAGIC       0x36464F52u /* "ROF6" in little-endian bytes: 52 4F 46 36 */
#define ROF64_VERSION     1u
#define ROF64_ARCH_ARM64  0x0004u
#define ROF64_NO_ENTRY    0xFFFFFFFFu
#define ROF64_HEADER_SIZE 64u
#define ROF64_SYM_SIZE    20u
#define ROF64_RELOC_SIZE  20u

/* CPU profile IDs */
#define ROF64_CPU_CORTEX_A72    0u
#define ROF64_CPU_APPLE_SILICON 1u
#define ROF64_CPU_APPLE_M1      2u
#define ROF64_CPU_APPLE_M2      3u
#define ROF64_CPU_APPLE_M3      4u
#define ROF64_CPU_APPLE_M4      5u
#define ROF64_CPU_APPLE_M5      6u
#define ROF64_CPU_APPLE_M6      7u

/* Section IDs */
#define ROF64_SEC_UNDEF 0u
#define ROF64_SEC_TEXT  1u
#define ROF64_SEC_DATA  2u
#define ROF64_SEC_BSS   3u

/* Symbol bindings */
#define ROF64_BIND_LOCAL  0u
#define ROF64_BIND_GLOBAL 1u

/* AArch64 relocation types */
#define R_Q9A64_NONE              0u
#define R_Q9A64_CALL26            1u /* B / BL: 26-bit signed word PC-relative offset */
#define R_Q9A64_CONDBR19          2u /* B.cond / CBZ / CBNZ: 19-bit signed word PC-relative */
#define R_Q9A64_ADR_PREL_PG_HI21  3u /* ADRP: 21-bit signed 4 KiB page offset */
#define R_Q9A64_ADD_ABS_LO12_NC   4u /* ADD xd, xn, :lo12:sym (12-bit page offset) */
#define R_Q9A64_X28_LO12          5u /* ADD xd, x28, :lo12:sym (12-bit offset from x28 data base) */
#define R_Q9A64_ABS64             6u /* 64-bit pointer in .data -> Q9 m_idref fixup */
#define R_Q9A64_ABS32             7u /* 32-bit offset */

/* Default Q9 ARM64 module header attributes (matching Q9-OS kernel_arm64/MODULE_FORMAT.md) */
#define ROF64_DEFAULT_TYLAN   0x0101u /* Program / Object */
#define ROF64_DEFAULT_ATTREV  0x8000u /* Reentrant, user-state, rev 0 */
#define ROF64_DEFAULT_STACK   8192u

#endif /* Q9_ROF64_H */
