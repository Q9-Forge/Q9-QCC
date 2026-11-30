/*-------------------------------------------------------------------------------------------------
 * File:        extra_chown.c
 *
 * Description: chown(): change the owner of a file through its file descriptor sector.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-10-02| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

#include <rbf.h>
#include <types.h>
#include <modes.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_chown
 * Description: Change the owner of a file. owner packs group and user into one int: high byte
 *              group, low byte user (the same order as the -gu=<group>.<user> option of the
 *              linker). Only the owner field is changed; attributes and dates are read back
 *              unmodified so that the write-back does not clear them.
 * Parameter:   char *path                            path name
 *              int owner                             group in bits 8..15, user in bits 0..7
 * Return:      int                                   0 on success, 1 on error
 *-------------------------------------------------------------------------------------------------*/
int qf_chown(char *path, int owner)
{
    path_id p;
    fd_stats fd;
    error_code err;

    err = _os_open(path, FAM_READ | FAM_WRITE, &p);
    if (err != 0)
        return 1;
    err = _os_gs_fd(p, sizeof(fd_stats), &fd);
    if (err == 0) {
        fd.fd_own_group = (owner >> 8) & 0xff;
        fd.fd_own_user = owner & 0xff;
        err = _os_ss_fd(p, &fd);
    }
    _os_close(p);
    return err != 0 ? 1 : 0;
}
