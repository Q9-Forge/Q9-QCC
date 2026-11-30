/*-------------------------------------------------------------------------------------------------
 * File:        07_multifile_b.c
 *
 * Description: Define the shared data and function for the multi-file example.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document the example and its functions                                   | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
int shared_counter;

/*-------------------------------------------------------------------------------------------------
 * Function:    step
 * Description: Return the next integer.
 * Parameter:   int n                                 input value
 * Return:      int                                   input plus one
 *-------------------------------------------------------------------------------------------------*/
int step(int n) {
    return n + 1;
}
