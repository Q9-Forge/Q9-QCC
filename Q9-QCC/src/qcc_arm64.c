/*-------------------------------------------------------------------------------------------------
 * File:        qcc_arm64.c
 *
 * Description: Translation unit for the compiler driver running on Q9 ARM64. Selects the native
 *              build and combines the ARM64 process bridge with the driver source.
 *              Build (in Q9-QCC): build/qcc --target Q9-ARM64 -mcpu=cortex-a72 -o qcc src/qcc_arm64.c
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-04| 0.10| Initial version: native driver build with the ARM64 process bridge       | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#define _Q9OS 1
#define QCC_NATIVE_BRIDGE 1
#define QCC_NATIVE_ARM64 1
#include "qcc_native_bridge_arm64.c"
#include "qcc.c"
