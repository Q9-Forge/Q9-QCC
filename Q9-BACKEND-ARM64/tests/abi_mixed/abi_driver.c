/*-------------------------------------------------------------------------------------------------
 * File:        abi_driver.c
 *
 * Description: Driver of the mixed QCC/clang ABI test on Q9 ARM64, compiled by clang. Each case
 *              runs the QCC function q_* and the clang function c_* with the same arguments and
 *              compares the raw 64-bit results. Floating-point results are compared bit by bit.
 *
 *              Usage: abimix -l          list the case names
 *                     abimix <case>...   run the named cases
 *                     abimix             run all cases
 *              Output per case: "PASS <case>" or "FAIL <case> qcc=<hex> clang=<hex>", then
 *              "ABI_MIXED_DONE pass=<n> fail=<n>". The exit status is the number of failures.
 * Owner:       afoe / cla
 * Version:     0.12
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
 * 26-12-06| 0.12| Cases from the review of Q9-QCC #67: structures before "...", two        | cla
 *         |     | va_lists, float ++/--, float to double arguments, float subnormal and    |
 *         |     | 64-bit long initializers                                                 |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
#include "abi_cases.h"

#define ABI_FN(name) q_##name
#include "abi_protos.h"
#undef ABI_FN
#define ABI_FN(name) c_##name
#include "abi_protos.h"
#undef ABI_FN

long q_idref_data(void);
long c_idref_data(void);

/* Raw result of one side of a case. */
typedef unsigned long abi_raw;

/* Selects the side a case function runs. */
#define SIDE_CLANG 0
#define SIDE_QCC   1

/* Calls q_fn or c_fn with the same arguments. */
#define BOTH(side, fn, args) ((side) == SIDE_QCC ? q_##fn args : c_##fn args)

/* Values above 32 bits, so a 32-bit long loses them. */
#define BIG_A 0x123456789L
#define BIG_B 0x0ABCDEF01L

/* Number of elements of the struct abi_s3 array. */
#define S3_COUNT 3

/* Start value of abi_shared before each side runs. */
#define SHARED_START 1000L

long abi_shared;

/*-------------------------------------------------------------------------------------------------
 * Function:    raw_double
 *
 * Description: Returns the bit pattern of a double.
 *------------------------------------------------------------------------------------------------*/
static abi_raw raw_double(double d)
{
    abi_raw r;

    memcpy(&r, &d, sizeof(r));
    return r;
}

/*-------------------------------------------------------------------------------------------------
 * Layout cases: sizes and member offsets.
 *------------------------------------------------------------------------------------------------*/
static abi_raw case_s3_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_S3_SIZE)); }
static abi_raw case_s3_off_c(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_S3_OFF_C)); }
static abi_raw case_long_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_LONG_SIZE)); }
static abi_raw case_cl_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_CL_SIZE)); }
static abi_raw case_cl_off_l(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_CL_OFF_L)); }
static abi_raw case_cd_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_CD_SIZE)); }
static abi_raw case_cd_off_d(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_CD_OFF_D)); }
static abi_raw case_cs_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_CS_SIZE)); }
static abi_raw case_cll_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_CLL_SIZE)); }
static abi_raw case_cll_off_ll(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_CLL_OFF_LL)); }
static abi_raw case_ptr_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_PTR_SIZE)); }
static abi_raw case_ll_size(int side) { return (abi_raw)BOTH(side, layout, (ABI_LAYOUT_LL_SIZE)); }

/*-------------------------------------------------------------------------------------------------
 * Calls from clang into QCC: scalars.
 *------------------------------------------------------------------------------------------------*/
static abi_raw case_add_long(int side) { return (abi_raw)BOTH(side, add_long, (BIG_A, BIG_B)); }
static abi_raw case_add_ll(int side) { return (abi_raw)BOTH(side, add_ll, (BIG_A, -BIG_B)); }

static abi_raw case_stack_args(int side)
{
    return (abi_raw)BOTH(side, stack_args, (1, -2, 3, -4, 5, -6, 7, -8, 9, BIG_A));
}

static abi_raw case_narrow_args(int side)
{
    return (abi_raw)BOTH(side, narrow_args, ((signed char)-5, (unsigned char)200, (short)-300,
                                             (unsigned short)60000));
}

static abi_raw case_div_double(int side) { return raw_double(BOTH(side, div_double, (7.0, 2.0))); }

static abi_raw case_mixed_fp(int side)
{
    return raw_double(BOTH(side, mixed_fp, (3, 1.25f, 1000L, 0.5)));
}

/*-------------------------------------------------------------------------------------------------
 * Calls from clang into QCC: structures.
 *------------------------------------------------------------------------------------------------*/
static abi_raw case_swap_pair(int side)
{
    struct abi_pair p;
    struct abi_pair r;

    p.a = 11;
    p.b = -22;
    r = BOTH(side, swap_pair, (p));
    return (abi_raw)(r.a * 100000L + r.b);
}

static abi_raw case_rev_rgba(int side)
{
    struct abi_rgba p;
    struct abi_rgba r;

    p.r = 1;
    p.g = 2;
    p.b = 3;
    p.a = 250;
    r = BOTH(side, rev_rgba, (p));
    return (abi_raw)(((long)r.r << 24) | ((long)r.g << 16) | ((long)r.b << 8) | (long)r.a);
}

static abi_raw case_add_two(int side)
{
    struct abi_two x;
    struct abi_two y;
    struct abi_two r;

    x.a = BIG_A;
    x.b = 5;
    y.a = 7;
    y.b = BIG_B;
    r = BOTH(side, add_two, (x, y));
    return (abi_raw)(r.a * 3 + r.b);
}

static abi_raw case_inc_big(int side)
{
    struct abi_big b;
    struct abi_big r;

    b.v[0] = 100;
    b.v[1] = 200;
    b.v[2] = BIG_A;
    b.v[3] = -400;
    r = BOTH(side, inc_big, (b));
    return (abi_raw)(r.v[0] + r.v[1] * 3 + r.v[2] * 5 + r.v[3] * 7);
}

static abi_raw case_scale_point(int side)
{
    struct abi_point p;
    struct abi_point r;

    p.x = 1.5;
    p.y = -2.25;
    r = BOTH(side, scale_point, (p, 4.0));
    return raw_double(r.x * 1000.0 + r.y);
}

static abi_raw case_s3_array(int side)
{
    static char text[S3_COUNT][2] = { "a", "b", "c" };
    struct abi_s3 s[S3_COUNT];
    int i;

    for (i = 0; i < S3_COUNT; i++) {
        s[i].p = text[i];
        s[i].a = i + 1;
        s[i].b = (i + 1) * 10;
        s[i].c = (i + 1) * 100;
    }
    return (abi_raw)BOTH(side, sum_s3_array, (s, S3_COUNT));
}

/*-------------------------------------------------------------------------------------------------
 * Calls from clang into QCC: variadic functions and callbacks.
 *------------------------------------------------------------------------------------------------*/
static abi_raw case_var_long(int side)
{
    return (abi_raw)BOTH(side, var_long, (3, BIG_A, -2L, BIG_B));
}

static abi_raw case_var_double(int side)
{
    return raw_double(BOTH(side, var_double, (3, 1.5, -0.25, 1024.0)));
}

static abi_raw case_var_mixed(int side)
{
    return (abi_raw)BOTH(side, var_mixed, (2, 7, 1.5, 9, 2.25));
}

static abi_raw case_qcc_calls_back(int side)
{
    return (abi_raw)BOTH(side, apply, (c_add_long, BIG_A, 9L));
}

static abi_raw case_clang_calls_back(int side)
{
    return (abi_raw)c_apply(side == SIDE_QCC ? q_add_long : c_add_long, BIG_A, 9L);
}

/*-------------------------------------------------------------------------------------------------
 * Private data and globals.
 *------------------------------------------------------------------------------------------------*/
static abi_raw case_private_data(int side) { return (abi_raw)BOTH(side, private_data, ()); }
static abi_raw case_idref_data(int side) { return (abi_raw)BOTH(side, idref_data, ()); }

static abi_raw case_shared_global(int side)
{
    long r;

    abi_shared = SHARED_START;
    r = BOTH(side, touch_shared, (BIG_A));
    return (abi_raw)(r * 7 + abi_shared);
}

/*-------------------------------------------------------------------------------------------------
 * Calls from QCC into clang.
 *------------------------------------------------------------------------------------------------*/
static abi_raw case_call_add_long(int side) { return (abi_raw)BOTH(side, call_add_long, (BIG_A, BIG_B)); }
static abi_raw case_call_add_ll(int side) { return (abi_raw)BOTH(side, call_add_ll, (BIG_A, -BIG_B)); }
static abi_raw case_call_div_double(int side) { return raw_double(BOTH(side, call_div_double, (7.0, 2.0))); }
static abi_raw case_call_swap_pair(int side) { return (abi_raw)BOTH(side, call_swap_pair, (11, -22)); }
static abi_raw case_call_rev_rgba(int side) { return (abi_raw)BOTH(side, call_rev_rgba, (40)); }
static abi_raw case_call_inc_big(int side) { return (abi_raw)BOTH(side, call_inc_big, (BIG_A)); }
static abi_raw case_call_var_long(int side) { return (abi_raw)BOTH(side, call_var_long, (BIG_A, -2L, BIG_B)); }
static abi_raw case_call_var_double(int side) { return raw_double(BOTH(side, call_var_double, (1.5, -0.25))); }
static abi_raw case_call_div_float(int side) { return raw_double(BOTH(side, call_div_float, (7.0f, 3.0f))); }
static abi_raw case_call_var_float(int side) { return raw_double(BOTH(side, call_var_float, (1.25f, -0.375f))); }
static abi_raw case_call_var_struct(int side) { return (abi_raw)BOTH(side, call_var_struct, (12, -34)); }
static abi_raw case_call_var_point(int side) { return raw_double(BOTH(side, call_var_point, (1.5, -2.25))); }

/*-------------------------------------------------------------------------------------------------
 * Review cases of Q9-QCC #67: structures before "...", two va_lists, float and long details.
 *------------------------------------------------------------------------------------------------*/
static abi_raw case_var_struct(int side)
{
    struct abi_pair p;

    p.a = 12;
    p.b = -34;
    return (abi_raw)BOTH(side, var_struct, (p, 3, 7L, -2L, 5L));
}

static abi_raw case_var_point(int side)
{
    struct abi_point p;

    p.x = 1.5;
    p.y = -2.25;
    return raw_double(BOTH(side, var_point, (p, 2, 0.5, -0.25)));
}

static abi_raw case_var_two_lists(int side) { return (abi_raw)BOTH(side, var_two_lists, (3, 4L, -5L, 6L)); }
static abi_raw case_float_incdec(int side) { return raw_double(BOTH(side, float_incdec, (1.75f))); }
static abi_raw case_float_globals(int side) { return raw_double(BOTH(side, float_globals, ())); }
static abi_raw case_long_globals(int side) { return (abi_raw)BOTH(side, long_globals, ()); }

/* One test case: name and the function that runs one side. */
struct abi_case {
    const char *name;
    abi_raw (*run)(int side);
};

static const struct abi_case cases[] = {
    { "s3_size", case_s3_size },
    { "s3_off_c", case_s3_off_c },
    { "long_size", case_long_size },
    { "cl_size", case_cl_size },
    { "cl_off_l", case_cl_off_l },
    { "cd_size", case_cd_size },
    { "cd_off_d", case_cd_off_d },
    { "cs_size", case_cs_size },
    { "cll_size", case_cll_size },
    { "cll_off_ll", case_cll_off_ll },
    { "ptr_size", case_ptr_size },
    { "ll_size", case_ll_size },
    { "add_long", case_add_long },
    { "add_ll", case_add_ll },
    { "stack_args", case_stack_args },
    { "narrow_args", case_narrow_args },
    { "div_double", case_div_double },
    { "mixed_fp", case_mixed_fp },
    { "swap_pair", case_swap_pair },
    { "rev_rgba", case_rev_rgba },
    { "add_two", case_add_two },
    { "inc_big", case_inc_big },
    { "scale_point", case_scale_point },
    { "s3_array", case_s3_array },
    { "var_long", case_var_long },
    { "var_double", case_var_double },
    { "var_mixed", case_var_mixed },
    { "qcc_calls_back", case_qcc_calls_back },
    { "clang_calls_back", case_clang_calls_back },
    { "private_data", case_private_data },
    { "idref_data", case_idref_data },
    { "shared_global", case_shared_global },
    { "call_add_long", case_call_add_long },
    { "call_add_ll", case_call_add_ll },
    { "call_div_double", case_call_div_double },
    { "call_swap_pair", case_call_swap_pair },
    { "call_rev_rgba", case_call_rev_rgba },
    { "call_inc_big", case_call_inc_big },
    { "call_var_long", case_call_var_long },
    { "call_var_double", case_call_var_double },
    { "var_struct", case_var_struct },
    { "var_point", case_var_point },
    { "var_two_lists", case_var_two_lists },
    { "float_incdec", case_float_incdec },
    { "float_globals", case_float_globals },
    { "long_globals", case_long_globals },
    { "call_div_float", case_call_div_float },
    { "call_var_float", case_call_var_float },
    { "call_var_struct", case_call_var_struct },
    { "call_var_point", case_call_var_point },
};

#define CASE_COUNT (sizeof(cases) / sizeof(cases[0]))

/*-------------------------------------------------------------------------------------------------
 * Function:    run_case
 *
 * Description: Runs both sides of one case and prints the result line. Returns 1 on a failure.
 *------------------------------------------------------------------------------------------------*/
static int run_case(const struct abi_case *c)
{
    abi_raw q;
    abi_raw r;

    r = c->run(SIDE_CLANG);
    q = c->run(SIDE_QCC);
    if (q == (abi_raw)ABI_NOT_BUILT) {
        printf("FAIL %s not built by QCC\n", c->name);
        return 1;
    }
    if (q != r) {
        printf("FAIL %s qcc=%lx clang=%lx\n", c->name, q, r);
        return 1;
    }
    printf("PASS %s\n", c->name);
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 *
 * Description: Lists or runs the cases (see the file header).
 *------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
    unsigned int i;
    int a;
    int fail;
    int pass;
    int found;

    if (argc == 2 && strcmp(argv[1], "-l") == 0) {
        for (i = 0; i < CASE_COUNT; i++) {
            printf("CASE %s\n", cases[i].name);
        }
        printf("ABI_MIXED_LIST_DONE\n");
        return 0;
    }
    fail = 0;
    pass = 0;
    for (i = 0; i < CASE_COUNT; i++) {
        found = argc < 2;
        for (a = 1; a < argc && !found; a++) {
            found = strcmp(argv[a], cases[i].name) == 0;
        }
        if (!found) {
            continue;
        }
        if (run_case(&cases[i])) {
            fail++;
        } else {
            pass++;
        }
    }
    printf("ABI_MIXED_DONE pass=%d fail=%d\n", pass, fail);
    return fail;
}
