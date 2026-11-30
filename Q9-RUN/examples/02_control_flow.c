/*-------------------------------------------------------------------------------------------------
 * File:        02_control_flow.c
 *
 * Description: Demonstrate conditional branches and loops.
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
/*-------------------------------------------------------------------------------------------------
 * Function:    max
 * Description: Return the larger of two values.
 * Parameter:   int a                                 first value
 *              int b                                 second value
 * Return:      int                                   larger value
 *-------------------------------------------------------------------------------------------------*/
int max(int a, int b) {
    if (a > b) {
        return a;
    }
    return b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sum_below
 * Description: Sum the nonnegative integers below a limit.
 * Parameter:   int n                                 exclusive upper limit
 * Return:      int                                   sum of the values
 *-------------------------------------------------------------------------------------------------*/
int sum_below(int n) {
    int i, total;
    total = 0;
    i = 0;
    while (i < n) {
        total = total + i;
        i = i + 1;
    }
    return total;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the example.
 * Parameter:   void                                  no parameters
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(void) {
    putint(max(3, 7));      /* expected: 7 */
    putint(sum_below(5));   /* expected: 0+1+2+3+4 = 10 */
    return 0;
}
