/*-------------------------------------------------------------------------------------------------
 * File:        qmake_arm64.c
 *
 * Description: Translation unit for qmake running on Q9 ARM64: qmake.c with the ARM64 platform
 *              adapter (built with qcc --target Q9-ARM64).
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-04| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#define _Q9OS 1                  /* host_platform() reports "q9" */
#include "qmake.c"
#include "platform_arm64.c"
