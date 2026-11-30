/*-------------------------------------------------------------------------------------------------
 * File:        07_multifile_a.c
 *
 * Description: Call a function and access a variable from another file.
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
extern int shared_counter;
int step(int n);

/*-------------------------------------------------------------------------------------------------
 * Function:    run
 * Description: Set the shared counter and call the other file.
 * Parameter:   int start                             initial counter value
 * Return:      int                                   result returned by step
 *-------------------------------------------------------------------------------------------------*/
int run(int start) {
    shared_counter = start;
    return step(shared_counter);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the example.
 * Parameter:   void                                  no parameters
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(void) {
    putint(run(41)); /* expected: 42 */
    return 0;
}
