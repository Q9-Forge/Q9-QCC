/*-------------------------------------------------------------------------------------------------
 * File:        abi_idref.c
 *
 * Description: Initialized pointers in private data for the mixed QCC/clang ABI test on Q9 ARM64:
 *              a pointer to a variable, an interior pointer into an array, a one-past pointer
 *              and a function pointer. The loader fills them from the m_idref lists. Compiled
 *              like abi_cases.c by QCC (-DABI_SIDE_QCC, function q_idref_data) and by clang
 *              (c_idref_data). Kept in a file of its own, because QCC cannot compile address
 *              constants in initializers yet; the test then reports this case as not built.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-05| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include "abi_cases.h"

#ifdef ABI_SIDE_QCC
#define F(name) q_##name
#else
#define F(name) c_##name
#endif

/* Number of elements in idref_table. */
#define IDREF_COUNT 3

long F(add_long)(long a, long b);
long F(idref_data)(void);

static long idref_value = 5;
static int idref_table[IDREF_COUNT] = { 10, 20, 30 };
static long *idref_value_ptr = &idref_value;
static int *idref_mid = &idref_table[1];
static int *idref_end = &idref_table[IDREF_COUNT];
static abi_binop idref_fn = F(add_long);

/*-------------------------------------------------------------------------------------------------
 * Function:    idref_data
 *
 * Description: Uses every initialized pointer once and folds the results into one value.
 *------------------------------------------------------------------------------------------------*/
long F(idref_data)(void)
{
    return *idref_value_ptr * 1000000L + idref_mid[1] * 1000L + (long)(idref_end - idref_mid) * 100L
         + idref_fn(3, 4);
}
