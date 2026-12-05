/*-------------------------------------------------------------------------------------------------
 * File:        abi_idref_stub.c
 *
 * Description: Stand-in for the QCC build of abi_idref.c, compiled by clang when QCC cannot
 *              compile that file. q_idref_data() returns ABI_NOT_BUILT, and the driver reports
 *              the case as not built instead of failing to link.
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

long q_idref_data(void);

/*-------------------------------------------------------------------------------------------------
 * Function:    q_idref_data
 *
 * Description: Marks the QCC build of abi_idref.c as missing.
 *------------------------------------------------------------------------------------------------*/
long q_idref_data(void)
{
    return ABI_NOT_BUILT;
}
