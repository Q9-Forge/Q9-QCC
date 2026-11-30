/*-------------------------------------------------------------------------------------------------
 * File:        qcc_q9.c
 *
 * Description: Translation unit for the Q9-native compiler driver. Selects the native build and
 *              combines the process bridge with the driver source.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-29| 0.10| Initial version: native driver build with the Q9 process bridge            | afoe
 * 26-11-25| 0.20| Normalized source header                                                   | afoe
 * 26-11-29| 0.30| Header layout as in all files, bridge renamed to qcc_native_bridge_q9.c    | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#define _Q9OS 1
#define QCC_NATIVE_BRIDGE 1
#include "qcc_native_bridge_q9.c"
#include "qcc.c"
