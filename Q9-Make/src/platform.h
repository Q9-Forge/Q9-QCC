/*-------------------------------------------------------------------------------------------------
 * File:        platform.h
 *
 * Description: Interface between qmake and its platform adapters (POSIX, Windows, Q9).
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-29| 0.10| Initial version                                                          | afoe
 * 26-11-29| 0.20| Header layout as in all files                                            | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef QMAKE_PLATFORM_H
#define QMAKE_PLATFORM_H
#include <stddef.h>
#include <stdio.h>
int qmake_file_info(const char *path, long *modified);
int qmake_run(const char *command);
int qmake_run_capture(const char *command, FILE *output);
int qmake_stdout_is_terminal(void);
double qmake_time_seconds(void);
int qmake_change_directory(const char *path);
int qmake_default_config_dir(const char *target_arch, char *out, size_t capacity);
int qmake_default_host_config_dir(char *out, size_t capacity);
#endif
