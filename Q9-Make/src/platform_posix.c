/*-------------------------------------------------------------------------------------------------
 * File:        platform_posix.c
 *
 * Description: qmake platform adapter for POSIX hosts (macOS, Linux, Raspberry Pi): file times,
 *              command execution with output capture, timing and SDK directory lookup.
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
 * 26-11-25| 0.11| Shared host configuration directory Q9/SYS                               | afoe
 * 26-11-29| 0.20| Header layout as in all files, function headers                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include "platform.h"

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_file_info
 * Description: Report whether a file exists and return a value for comparing modification times.
 * Parameter:   const char *path                      file name
 *              long *modified                        receives the modification time
 * Return:      int                                   1 if the file exists
 *-------------------------------------------------------------------------------------------------*/
int qmake_file_info(const char *path, long *modified)
{
    struct stat info;
    if (stat(path, &info) != 0) return 0;
    *modified = (long)info.st_mtime;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_run
 * Description: Run one recipe command line.
 * Parameter:   const char *command                   command line
 * Return:      int                                   exit status of the command
 *-------------------------------------------------------------------------------------------------*/
int qmake_run(const char *command)
{
    return system(command);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_run_capture
 * Description: Run one recipe command line and copy its output into a stream.
 * Parameter:   const char *command                   command line
 *              FILE *output                          stream that receives the output
 * Return:      int                                   exit status, -1 if the command could not be run
 *-------------------------------------------------------------------------------------------------*/
int qmake_run_capture(const char *command, FILE *output)
{
    FILE *pipe;
    char buffer[512];
    size_t count;
    int status;
    pipe = popen(command, "r");
    if (pipe == (FILE *)0) return -1;
    while ((count = fread(buffer, 1, sizeof(buffer), pipe)) > 0)
        if (fwrite(buffer, 1, count, output) != count) {
            pclose(pipe);
            return -1;
        }
    status = pclose(pipe);
    return status;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_stdout_is_terminal
 * Description: Report whether standard output is a terminal, which enables colored status marks.
 * Parameter:   none
 * Return:      int                                   non-zero for a terminal
 *-------------------------------------------------------------------------------------------------*/
int qmake_stdout_is_terminal(void)
{
    return isatty(STDOUT_FILENO);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_time_seconds
 * Description: Return a monotonic time in seconds for build-duration output.
 * Parameter:   none
 * Return:      double                                time in seconds
 *-------------------------------------------------------------------------------------------------*/
double qmake_time_seconds(void)
{
    struct timeval now;
    if (gettimeofday(&now, (struct timezone *)0) != 0) return 0.0;
    return (double)now.tv_sec + (double)now.tv_usec / 1000000.0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_change_directory
 * Description: Change the current working directory.
 * Parameter:   const char *path                      directory
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int qmake_change_directory(const char *path)
{
    return chdir(path) == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_default_config_dir
 * Description: Build the default toolchain directory for a target architecture:
 *              $Q9SDK/Q9/<arch>/SYS, or below the home directory when Q9SDK is not set.
 * Parameter:   const char *target_arch               target architecture, e.g. 68k
 *              char *out                             receives the directory
 *              size_t capacity                       size of out
 * Return:      int                                   1 when out was set
 *-------------------------------------------------------------------------------------------------*/
int qmake_default_config_dir(const char *target_arch, char *out, size_t capacity)
{
    const char *root = getenv("Q9SDK");
    size_t needed;
    if (target_arch == (const char *)0 || *target_arch == '\0') return 0;
    if (root == (const char *)0 || *root == '\0') {
        root = getenv("HOME");
        if (root == (const char *)0 || *root == '\0') return 0;
        needed = strlen(root) + sizeof("/Q9SDK/Q9/") - 1 +
                 strlen(target_arch) + sizeof("/SYS");
        if (needed > capacity) return 0;
        sprintf(out, "%s/Q9SDK/Q9/%s/SYS", root, target_arch);
    } else {
        needed = strlen(root) + sizeof("/Q9/") - 1 +
                 strlen(target_arch) + sizeof("/SYS");
        if (needed > capacity) return 0;
        sprintf(out, "%s/Q9/%s/SYS", root, target_arch);
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_default_host_config_dir
 * Description: Find the host configuration directory: $Q9SDK/Q9/SYS when it holds a qmake.conf
 *              (the shared configuration of the Q9 SDK); on macOS otherwise the per-host
 *              directory $Q9SDK/macOS/<arch>/SYS.
 * Parameter:   char *out                             receives the directory
 *              size_t capacity                       size of out
 * Return:      int                                   1 when out was set
 *-------------------------------------------------------------------------------------------------*/
int qmake_default_host_config_dir(char *out, size_t capacity)
{
    const char *arch;
    const char *root;
    size_t needed;
    long modified;

    root = getenv("Q9SDK");
    if (root != (const char *)0 && *root != '\0' &&
        strlen(root) + sizeof("/Q9/SYS/qmake.conf") <= capacity) {
        sprintf(out, "%s/Q9/SYS/qmake.conf", root);
        if (qmake_file_info(out, &modified)) {
            sprintf(out, "%s/Q9/SYS", root);
            return 1;
        }
    }
#if defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
    arch = "ARM64";
#elif defined(__APPLE__) && defined(__x86_64__)
    arch = "x86_64";
#else
    (void)out;
    (void)capacity;
    return 0;
#endif
    root = getenv("Q9SDK");
    if (root == (const char *)0 || *root == '\0') return 0;
    needed = strlen(root) + sizeof("/macOS//SYS") - 1 + strlen(arch);
    if (needed > capacity) return 0;
    sprintf(out, "%s/macOS/%s/SYS", root, arch);
    return 1;
}
