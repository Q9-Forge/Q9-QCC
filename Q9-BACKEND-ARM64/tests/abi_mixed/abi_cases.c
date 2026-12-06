/*-------------------------------------------------------------------------------------------------
 * File:        abi_cases.c
 *
 * Description: Test functions of the mixed QCC/clang ABI test on Q9 ARM64. This one source is
 *              compiled twice: by QCC with -DABI_SIDE_QCC (functions q_*) and by clang (functions
 *              c_*). The clang driver calls both and compares the raw results, so every
 *              difference is a difference between the two compilers.
 *              The call_* functions call the clang functions c_* in both builds: in the QCC build
 *              they test calls from QCC code into clang code, in the clang build they give the
 *              reference result.
 *              Written in plain C89 without offsetof, because QCC compiles it too.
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
#ifndef ABI_SIDE_QCC
#include <stdarg.h>
#endif
#include "abi_cases.h"

/* Prototypes of the clang functions, called by the call_* functions. */
#define ABI_FN(name) c_##name
#include "abi_protos.h"
#undef ABI_FN

#ifdef ABI_SIDE_QCC
/* Prototypes of the QCC functions defined below. */
#define ABI_FN(name) q_##name
#include "abi_protos.h"
#undef ABI_FN
#define F(name) q_##name
#else
#define F(name) c_##name
#endif

/* Number of elements in the abi_big array. */
#define ABI_BIG_COUNT 4

/*-------------------------------------------------------------------------------------------------
 * Function:    layout
 *
 * Description: Returns one size or member offset selected by which (ABI_LAYOUT_*), or -1.
 *              Offsets are computed from member addresses, because QCC has no offsetof.
 *------------------------------------------------------------------------------------------------*/
long F(layout)(int which)
{
    struct abi_s3 s3;
    struct abi_cl cl;
    struct abi_cd cd;
    struct abi_cll cll;

    if (which == ABI_LAYOUT_S3_SIZE) return (long)sizeof(struct abi_s3);
    if (which == ABI_LAYOUT_S3_OFF_C) return (long)((char *)&s3.c - (char *)&s3);
    if (which == ABI_LAYOUT_LONG_SIZE) return (long)sizeof(long);
    if (which == ABI_LAYOUT_CL_SIZE) return (long)sizeof(struct abi_cl);
    if (which == ABI_LAYOUT_CL_OFF_L) return (long)((char *)&cl.l - (char *)&cl);
    if (which == ABI_LAYOUT_CD_SIZE) return (long)sizeof(struct abi_cd);
    if (which == ABI_LAYOUT_CD_OFF_D) return (long)((char *)&cd.d - (char *)&cd);
    if (which == ABI_LAYOUT_CS_SIZE) return (long)sizeof(struct abi_cs);
    if (which == ABI_LAYOUT_CLL_SIZE) return (long)sizeof(struct abi_cll);
    if (which == ABI_LAYOUT_CLL_OFF_LL) return (long)((char *)&cll.ll - (char *)&cll);
    if (which == ABI_LAYOUT_PTR_SIZE) return (long)sizeof(char *);
    if (which == ABI_LAYOUT_LL_SIZE) return (long)sizeof(long long);
    return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    add_long, add_ll
 *
 * Description: Integer arithmetic with long and long long arguments and results.
 *------------------------------------------------------------------------------------------------*/
long F(add_long)(long a, long b)
{
    return a + b;
}

long long F(add_ll)(long long a, long long b)
{
    return a + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    stack_args
 *
 * Description: Ten arguments: a9 and a10 are passed on the stack. Each argument gets its own
 *              weight, so a value in the wrong place changes the result.
 *------------------------------------------------------------------------------------------------*/
long F(stack_args)(int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8,
                   int a9, long a10)
{
    return a1 + 2L * a2 + 3L * a3 + 4L * a4 + 5L * a5 + 6L * a6 + 7L * a7 + 8L * a8
         + 9L * a9 + 10L * a10;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    narrow_args
 *
 * Description: Arguments narrower than a register: the callee must extend them itself.
 *------------------------------------------------------------------------------------------------*/
int F(narrow_args)(signed char c, unsigned char uc, short s, unsigned short us)
{
    return c * 1000 + uc * 100 + s * 10 + us;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    div_double, mixed_fp
 *
 * Description: Floating-point arguments and results, alone and mixed with integers.
 *------------------------------------------------------------------------------------------------*/
double F(div_double)(double a, double b)
{
    return a / b;
}

double F(mixed_fp)(int i, float f, long l, double d)
{
    return i + f * 2.0 + l * 3.0 + d * 4.0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    swap_pair, add_two, inc_big, scale_point
 *
 * Description: Structures as arguments and results: eight bytes, sixteen bytes, more than
 *              sixteen bytes, and a floating-point aggregate.
 *------------------------------------------------------------------------------------------------*/
struct abi_rgba F(rev_rgba)(struct abi_rgba p)
{
    struct abi_rgba r;

    r.r = p.a;
    r.g = p.b;
    r.b = p.g;
    r.a = p.r;
    return r;
}

struct abi_pair F(swap_pair)(struct abi_pair p)
{
    struct abi_pair r;

    r.a = p.b;
    r.b = p.a;
    return r;
}

struct abi_two F(add_two)(struct abi_two x, struct abi_two y)
{
    struct abi_two r;

    r.a = x.a + y.a;
    r.b = x.b + y.b;
    return r;
}

struct abi_big F(inc_big)(struct abi_big b)
{
    struct abi_big r;
    int i;

    for (i = 0; i < ABI_BIG_COUNT; i++) {
        r.v[i] = b.v[i] + i + 1;
    }
    return r;
}

struct abi_point F(scale_point)(struct abi_point p, double k)
{
    struct abi_point r;

    r.x = p.x * k;
    r.y = p.y * k;
    return r;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sum_s3_array
 *
 * Description: Walks an array of struct abi_s3 built by the caller. The element size must match
 *              between caller and callee.
 *------------------------------------------------------------------------------------------------*/
long F(sum_s3_array)(struct abi_s3 *s, int n)
{
    long sum;
    int i;

    sum = 0;
    for (i = 0; i < n; i++) {
        sum = sum * 31 + s[i].a + s[i].b * 7 + s[i].c * 13 + s[i].p[0];
    }
    return sum;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    var_long, var_double, var_mixed
 *
 * Description: Variadic functions. var_mixed takes pairs of (int, double) arguments.
 *------------------------------------------------------------------------------------------------*/
long F(var_long)(int n, ...)
{
    va_list ap;
    long sum;
    int i;

    sum = 0;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        sum = sum * 3 + va_arg(ap, long);
    }
    va_end(ap);
    return sum;
}

double F(var_double)(int n, ...)
{
    va_list ap;
    double sum;
    int i;

    sum = 0.0;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        sum = sum * 3.0 + va_arg(ap, double);
    }
    va_end(ap);
    return sum;
}

long F(var_mixed)(int n, ...)
{
    va_list ap;
    long sum;
    int i;
    int iv;
    double dv;

    sum = 0;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        iv = va_arg(ap, int);
        dv = va_arg(ap, double);
        sum = sum * 5 + iv + (long)(dv * 10.0);
    }
    va_end(ap);
    return sum;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    apply
 *
 * Description: Calls a function pointer that the caller passes in (callback across compilers).
 *------------------------------------------------------------------------------------------------*/
long F(apply)(abi_binop fn, long a, long b)
{
    return fn(a, b) * 2;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    private_data
 *
 * Description: Initialized private data (m_idata) with a pointer to a constant string (code
 *              pointer list of m_idref), plus a counter that keeps its value between calls. The
 *              counter makes the result depend on the call count, so the driver calls each side
 *              the same number of times. Pointers to data and functions are in abi_idref.c.
 *------------------------------------------------------------------------------------------------*/
static int abi_table[3] = { 10, 20, 30 };
static const char *abi_text = "xyz";
static long abi_counter = 100;

long F(private_data)(void)
{
    abi_counter = abi_counter + 1;
    return abi_table[2] * 1000000L + abi_text[2] * 1000L + abi_counter;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    touch_shared
 *
 * Description: Reads and writes a global variable that the clang driver defines.
 *------------------------------------------------------------------------------------------------*/
long F(touch_shared)(long delta)
{
    abi_shared = abi_shared + delta;
    return abi_shared;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    call_add_long, call_add_ll, call_div_double, call_swap_pair, call_inc_big,
 *              call_var_long, call_var_double
 *
 * Description: Call the clang functions c_*. In the QCC build these are calls from QCC code into
 *              clang code.
 *------------------------------------------------------------------------------------------------*/
long F(call_add_long)(long a, long b)
{
    return c_add_long(a, b);
}

long long F(call_add_ll)(long long a, long long b)
{
    return c_add_ll(a, b);
}

double F(call_div_double)(double a, double b)
{
    return c_div_double(a, b);
}

long F(call_swap_pair)(int a, int b)
{
    struct abi_pair p;
    struct abi_pair r;

    p.a = a;
    p.b = b;
    r = c_swap_pair(p);
    return r.a * 100000L + r.b;
}

/* One byte right before the call site: QCC places the copy buffer of the structure argument
   behind it, so without 8-byte buffers the 8-byte register load would be misaligned. */
static unsigned char F(rgba_pad)[1];

long F(call_rev_rgba)(int seed)
{
    struct abi_rgba p;
    struct abi_rgba r;

    F(rgba_pad)[0] = (unsigned char)seed;
    p.r = F(rgba_pad)[0];
    p.g = (unsigned char)(seed + 1);
    p.b = (unsigned char)(seed + 2);
    p.a = (unsigned char)(seed + 3);
    r = c_rev_rgba(p);
    return ((long)r.r << 24) | ((long)r.g << 16) | ((long)r.b << 8) | (long)r.a;
}

long F(call_inc_big)(long seed)
{
    struct abi_big b;
    struct abi_big r;
    int i;

    for (i = 0; i < ABI_BIG_COUNT; i++) {
        b.v[i] = seed * (i + 1);
    }
    r = c_inc_big(b);
    return r.v[0] + r.v[1] * 3 + r.v[2] * 5 + r.v[3] * 7;
}

long F(call_var_long)(long a, long b, long c)
{
    return c_var_long(3, a, b, c);
}

double F(call_var_double)(double a, double b)
{
    return c_var_double(2, a, b);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    var_struct, var_point
 *
 * Description: Variadic functions with a structure as a named parameter: an 8-byte structure in
 *              one general register, a double HFA in two d registers. The named structure must
 *              arrive intact and va_start must start behind the registers it used.
 *------------------------------------------------------------------------------------------------*/
long F(var_struct)(struct abi_pair p, int n, ...)
{
    va_list ap;
    long sum;
    int i;

    sum = p.a * 1000L + p.b;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        sum = sum * 3 + va_arg(ap, long);
    }
    va_end(ap);
    return sum;
}

double F(var_point)(struct abi_point p, int n, ...)
{
    va_list ap;
    double sum;
    int i;

    sum = p.x * 2.0 + p.y;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        sum = sum * 3.0 + va_arg(ap, double);
    }
    va_end(ap);
    return sum;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    var_two_lists
 *
 * Description: Two va_lists started independently: each has its own cursor, so b reads the
 *              first argument again after a has read all of them.
 *------------------------------------------------------------------------------------------------*/
long F(var_two_lists)(int n, ...)
{
    va_list a;
    va_list b;
    long sum;
    long first;
    int i;

    sum = 0;
    va_start(a, n);
    va_start(b, n);
    for (i = 0; i < n; i++) {
        sum = sum * 3 + va_arg(a, long);
    }
    first = va_arg(b, long);
    va_end(a);
    va_end(b);
    return sum * 100 + first;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    float_incdec
 *
 * Description: ++ and -- on float variables: four-byte accesses, results rounded to float.
 *------------------------------------------------------------------------------------------------*/
static float F(inc_global) = 2.5;

double F(float_incdec)(float x)
{
    float y;
    float z;

    y = x;
    z = y++;
    ++y;
    z = z + y--;
    F(inc_global)++;
    --F(inc_global);
    ++F(inc_global);
    return y * 1000.0 + z + F(inc_global) / 8.0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    float_globals, long_globals
 *
 * Description: Global initializers: float subnormals keep their bits, a 64-bit long keeps both
 *              halves.
 *------------------------------------------------------------------------------------------------*/
static float F(sub_small) = 1.401298464e-45;
static float F(sub_large) = 1e-40;
static long F(long_big) = 4294967296L;
static long F(long_neg) = -4294967297L;

double F(float_globals)(void)
{
    return (double)F(sub_large) + (double)F(sub_small) * 3.0;
}

long F(long_globals)(void)
{
    return F(long_big) + F(long_neg) * 3;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    call_div_float, call_var_float, call_var_struct, call_var_point
 *
 * Description: Calls into clang: float values for double parameters and as variadic arguments
 *              (promoted to double), structures before "...".
 *------------------------------------------------------------------------------------------------*/
double F(call_div_float)(float a, float b)
{
    return c_div_double(a, b);
}

double F(call_var_float)(float a, float b)
{
    return c_var_double(2, a, b);
}

long F(call_var_struct)(int a, int b)
{
    struct abi_pair p;

    p.a = a;
    p.b = b;
    return c_var_struct(p, 3, 7L, -2L, 5L);
}

double F(call_var_point)(double x, double y)
{
    struct abi_point p;

    p.x = x;
    p.y = y;
    return c_var_point(p, 2, 0.5, -0.25);
}
