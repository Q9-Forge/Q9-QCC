/*****************************************************************************
 * File:        extra_file.c
 * Description: fflush for qclib. Streams are unbuffered for writes and
 *              printf flushes at the end of every call, so there is
 *              nothing to flush.
 * Owner:       afoe, cla
 * Version:     1.1
 * Date:        2026-11-15
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-09-27  -     clearerr/fflush/freopen stubs.
 *   2   2026-11-15  cla   clearerr and freopen moved to file.c (the stubs
 *                         here shadowed the real versions at link time).
 *****************************************************************************/

/* Function: qf_flush
 * Parameters: a IR argument frame containing the handle.
 * Returns: 0. */
int qf_flush(int *a)
{
    return 0;
}
