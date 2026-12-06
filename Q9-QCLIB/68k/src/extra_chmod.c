/*****************************************************************************
 * File:        extra_chmod.c
 * Description: chmod(3): set the attribute bits of a file or directory
 *              (Ultra C library reference: chmod, modes.h).
 * Owner:       afoe, cla
 * Version:     2.0
 * Date:        2026-12-06
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-15  cla   Created (Q9-Tools attr).
 *   2   2026-12-06  ada   Built with -regabi: chmod itself with an ordinary
 *                         prototype, extra_chmod.a removed.
 *****************************************************************************/
#include <types.h>
#include <modes.h>

extern error_code _os_ss_attr(path_id path, u_int32 attr);

/*-------------------------------------------------------------------------------------------------
 * Function:    chmod
 * Description: Open the file (a directory with the directory bit) and write its attribute bits
 *              through I$SetStt SS_Attr.
 * Parameter:   char *path                            file or directory
 *              int perm                              attribute bits (modes.h)
 * Return:      int                                   0, or -1 when the file cannot be opened or changed
 *-------------------------------------------------------------------------------------------------*/
int chmod(char *path, int perm)
{
    path_id p;
    error_code err;

    err = _os_open(path, FAM_READ, &p);
    if (err != 0)
        err = _os_open(path, FAM_READ | FAM_DIR, &p);
    if (err != 0)
        return -1;
    err = _os_ss_attr(p, perm & 0xff);
    _os_close(p);
    return err != 0 ? -1 : 0;
}
