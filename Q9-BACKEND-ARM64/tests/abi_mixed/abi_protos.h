/*-------------------------------------------------------------------------------------------------
 * File:        abi_protos.h
 *
 * Description: Prototypes of the functions in abi_cases.c. Included once for each prefix: the
 *              includer defines ABI_FN(name) as q_name (QCC build) or c_name (clang build) and
 *              undefines it afterwards. No include guard on purpose.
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

long ABI_FN(layout)(int which);
long ABI_FN(add_long)(long a, long b);
long long ABI_FN(add_ll)(long long a, long long b);
long ABI_FN(stack_args)(int a1, int a2, int a3, int a4, int a5, int a6, int a7, int a8,
                        int a9, long a10);
int ABI_FN(narrow_args)(signed char c, unsigned char uc, short s, unsigned short us);
double ABI_FN(div_double)(double a, double b);
double ABI_FN(mixed_fp)(int i, float f, long l, double d);
struct abi_pair ABI_FN(swap_pair)(struct abi_pair p);
struct abi_rgba ABI_FN(rev_rgba)(struct abi_rgba p);
struct abi_two ABI_FN(add_two)(struct abi_two x, struct abi_two y);
struct abi_big ABI_FN(inc_big)(struct abi_big b);
struct abi_point ABI_FN(scale_point)(struct abi_point p, double k);
long ABI_FN(sum_s3_array)(struct abi_s3 *s, int n);
long ABI_FN(var_long)(int n, ...);
double ABI_FN(var_double)(int n, ...);
long ABI_FN(var_mixed)(int n, ...);
long ABI_FN(apply)(abi_binop fn, long a, long b);
long ABI_FN(private_data)(void);
long ABI_FN(touch_shared)(long delta);
long ABI_FN(call_add_long)(long a, long b);
long long ABI_FN(call_add_ll)(long long a, long long b);
double ABI_FN(call_div_double)(double a, double b);
long ABI_FN(call_swap_pair)(int a, int b);
long ABI_FN(call_rev_rgba)(int seed);
long ABI_FN(call_inc_big)(long seed);
long ABI_FN(call_var_long)(long a, long b, long c);
double ABI_FN(call_var_double)(double a, double b);
long ABI_FN(var_struct)(struct abi_pair p, int n, ...);
double ABI_FN(var_point)(struct abi_point p, int n, ...);
long ABI_FN(var_two_lists)(int n, ...);
double ABI_FN(float_incdec)(float x);
double ABI_FN(float_globals)(void);
long ABI_FN(long_globals)(void);
double ABI_FN(call_div_float)(float a, float b);
double ABI_FN(call_var_float)(float a, float b);
long ABI_FN(call_var_struct)(int a, int b);
double ABI_FN(call_var_point)(double x, double y);
