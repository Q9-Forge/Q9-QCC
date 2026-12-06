/*-------------------------------------------------------------------------------------------------
 * File:        extra_file.c
 *
 * Description: fflush for qclib. Streams are unbuffered for writes and printf flushes at the end
 *              of every call, so there is nothing to flush.
 * Owner:       afoe / cla
 * Version:     0.50
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge/Q9-QCC.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-19| 0.10| Initial version                                                          | afoe
 * 26-11-15| 0.20| clearerr and freopen moved to file.c (the stubs shadowed the real ones)  | cla
 * 26-11-30| 0.30| Migration: English, neutral wording, headers                             | cla
 * 26-12-02| 0.40| Only qf_flush remains here; the stdio state helpers live in file.c       | cla
 * 26-12-06| 0.50| Built with -regabi: fflush with an ordinary prototype, extra_file.a gone | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */

/*-------------------------------------------------------------------------------------------------
 * Function:    fflush
 * Description: Flush pending stream output; output is unbuffered, so there is nothing to do.
 * Parameter:   char *fp                              stream, or 0 for all streams
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
int fflush(char *fp)
{
    (void) fp;
    return 0;
}
