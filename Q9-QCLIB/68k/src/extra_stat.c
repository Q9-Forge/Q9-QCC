/*****************************************************************************
 * File:        extra_stat.c
 * Description: stat(2) for RBF files: fills struct stat (UNIX/stat.h) from
 *              the file descriptor sector (I$GetStt SS_FD).
 * Owner:       afoe, cla
 * Version:     1.4
 * Date:        2026-12-06
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-15  cla   Created (Q9-Tools attr, makdir). Times stay 0
 *                         until qclib converts FD dates (plan K2).
 *   2   2026-11-15  cla   st_mtime/st_atime from FD_DAT, st_ctime from
 *                         FD_CREAT (qt_days, extra_ctime.c).
 *   3   2026-12-02  cla   The day number comes from q9_time_days in
 *                         ../../common/time.c.
 *   4   2026-12-06  ada   q9_time_days declared extern: ../common is built
 *                         with -regabi and has no tc_ entry any more.
 *   5   2026-12-06  ada   Built with -regabi: stat with an ordinary
 *                         prototype, extra_stat.a removed.
 *****************************************************************************/
#include <types.h>
#include <modes.h>
#include <rbf.h>
#include <UNIX/stat.h>

extern long q9_time_days(long y, long m, long d);  /* ../../common/time.c */

/* Function: qf_fdtime
 * time_t of an FD date: year since 1900, month, day, hour, minute.
 * Parameters: y m d h mi fields as stored in the FD.
 * Returns: Seconds since 1970, or 0 for an empty date. */
long qf_fdtime(int y, int m, int d, int h, int mi)
{
    if (m < 1 || m > 12 || d < 1)
        return 0;
    return (q9_time_days(y + 1900, m, d) * 86400) + h * 3600L + mi * 60L;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    stat
 * Description: Read the file descriptor of a file or directory into a struct stat.
 * Parameter:   char *path                            file or directory
 *              struct stat *st                       receives the data
 * Return:      int                                   0, or -1 when the file cannot be opened or read
 *-------------------------------------------------------------------------------------------------*/
int stat(char *path, struct stat *st)
{
    path_id p;
    fd_stats fd;
    error_code err;
    unsigned long size;

    err = _os_open(path, FAM_READ, &p);
    if (err != 0)
        err = _os_open(path, FAM_READ | FAM_DIR, &p);
    if (err != 0)
        return -1;
    err = _os_gs_fd(p, sizeof(fd_stats), &fd);
    _os_close(p);
    if (err != 0)
        return -1;
    /* FD: attributes @0, owner group/user @1/@2, link count @8, size @9..12 */
    size = fd._filler_8[1] & 0xff;
    size = (size << 8) | (fd._filler_8[2] & 0xff);
    size = (size << 8) | (fd._filler_8[3] & 0xff);
    size = (size << 8) | (fd._filler_8[4] & 0xff);
    st->st_mode = fd.fd_att & 0xff;
    st->st_nlink = fd._filler_8[0] & 0xff;
    st->st_uid = fd.fd_own_user & 0xff;
    st->st_gid = fd.fd_own_group & 0xff;
    st->st_size = size;
    /* FD_DAT @3..7: Y M D h m; FD_CREAT @13..15: Y M D */
    st->st_mtime = qf_fdtime(fd.fd_date[0] & 0xff, fd.fd_date[1] & 0xff,
                             fd.fd_date[2] & 0xff, fd.fd_date[3] & 0xff,
                             fd.fd_date[4] & 0xff);
    st->st_atime = st->st_mtime;
    st->st_ctime = qf_fdtime(fd._filler_8[5] & 0xff, fd._filler_8[6] & 0xff,
                             fd._filler_8[7] & 0xff, 0, 0);
    st->st_ino = 0;
    st->st_dev = 0;
    st->st_rdev = 0;
    return 0;
}
