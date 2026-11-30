/*-------------------------------------------------------------------------------------------------
 * File:        extra_file.c
 *
 * Description: Small stdio state and reopen helpers.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-19| 0.10| Initial version                                                          | afoe
 * 26-11-26| 0.20| Call the Q9 runtime symbols from the shared library                      | cla
 * 26-11-30| 0.30| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_clearerr
 * Description: Clear the state of a stream (no state is kept here).
 * Parameter:   int *a                                argument frame: a[0] = stream
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
int qf_clearerr(int *a)
{
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_flush
 * Description: Flush pending stream output; output is unbuffered, so there is nothing to do.
 * Parameter:   int *a                                argument frame: a[0] = stream
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
int qf_flush(int *a)
{
    return 0;
}

extern char *tc_qf_open(int *a);
extern int tc_qf_close(int *a);

/*-------------------------------------------------------------------------------------------------
 * Function:    qf_reopen
 * Description: Close a stream and open another file in its place.
 * Parameter:   int *a                                argument frame: a[0] = path name, a[1] =
 *                                                    mode, a[2] = stream
 * Return:      char *                                new stream handle, or NULL on failure
 *-------------------------------------------------------------------------------------------------*/
char *qf_reopen(int *a)
{
    int close_args[1];
    int open_args[2];
    close_args[0] = a[2];
    tc_qf_close(close_args);
    open_args[0] = a[0];
    open_args[1] = a[1];
    return tc_qf_open(open_args);
}
