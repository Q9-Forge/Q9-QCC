/*-------------------------------------------------------------------------------------------------
 * File:        abi_cases.h
 *
 * Description: Types shared by the mixed QCC/clang ABI test on Q9 ARM64. Every structure here
 *              is used by code from both compilers, so its layout must be identical for both.
 *              The function prototypes are in abi_protos.h, which is included once per prefix.
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-05| 0.10| Initial version                                                          | ada
 * 26-12-05| 0.11| Case rev_rgba/call_rev_rgba: a 4-byte structure of chars by value        | cla
 *         |     | (alignment of the copy buffers)                                          |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef ABI_CASES_H
#define ABI_CASES_H

#ifndef ABI_SIDE_QCC
/* Q9 ARM64 shared modules have no GOT: with hidden visibility clang reaches external data and
   function addresses through ADRP/ADD, which the packager turns into x28- or code-relative
   references. Stays in effect for the rest of the translation unit, including abi_protos.h. */
#pragma GCC visibility push(hidden)
#endif

/* Pointer followed by three ints: AAPCS64 pads the tail to the pointer alignment. */
struct abi_s3 {
    char *p;
    int a;
    int b;
    int c;
};

/* char followed by long: shows the size and alignment of long. */
struct abi_cl {
    char c;
    long l;
};

/* char followed by double. */
struct abi_cd {
    char c;
    double d;
};

/* short followed by char: tail padding to the short alignment. */
struct abi_cs {
    short s;
    char c;
};

/* char followed by long long. */
struct abi_cll {
    char c;
    long long ll;
};

/* Four bytes of chars (alignment 1): passed and returned in one general register. */
struct abi_rgba {
    unsigned char r;
    unsigned char g;
    unsigned char b;
    unsigned char a;
};

/* Eight bytes: passed and returned in one general register. */
struct abi_pair {
    int a;
    int b;
};

/* Sixteen bytes: passed and returned in two general registers. */
struct abi_two {
    long a;
    long b;
};

/* More than sixteen bytes: passed by reference to a copy, returned through x8. */
struct abi_big {
    long v[4];
};

/* Homogeneous floating-point aggregate: passed and returned in d0 and d1. */
struct abi_point {
    double x;
    double y;
};

/* Layout values reported by abi_layout(); each one is a separate test case. */
#define ABI_LAYOUT_S3_SIZE      0
#define ABI_LAYOUT_S3_OFF_C     1
#define ABI_LAYOUT_LONG_SIZE    2
#define ABI_LAYOUT_CL_SIZE      3
#define ABI_LAYOUT_CL_OFF_L     4
#define ABI_LAYOUT_CD_SIZE      5
#define ABI_LAYOUT_CD_OFF_D     6
#define ABI_LAYOUT_CS_SIZE      7
#define ABI_LAYOUT_CLL_SIZE     8
#define ABI_LAYOUT_CLL_OFF_LL   9
#define ABI_LAYOUT_PTR_SIZE     10
#define ABI_LAYOUT_LL_SIZE      11

/* Result of q_idref_data() when QCC could not compile abi_idref.c (see abi_idref_stub.c). */
#define ABI_NOT_BUILT (-123456789L)

/* Function type used for callbacks in both directions. */
typedef long (*abi_binop)(long a, long b);

/* Global defined in the clang driver and changed by code from both compilers. */
extern long abi_shared;

#endif
