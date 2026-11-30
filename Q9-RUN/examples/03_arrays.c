/*-------------------------------------------------------------------------------------------------
 * File:        03_arrays.c
 *
 * Description: Demonstrate local and global arrays.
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
int global_table[4];

/*-------------------------------------------------------------------------------------------------
 * Function:    fill_and_sum
 * Description: Populate the arrays and sum their entries.
 * Parameter:   int n                                 number of entries, at most four
 * Return:      int                                   sum of the populated entries
 *-------------------------------------------------------------------------------------------------*/
int fill_and_sum(int n) {
    int local_table[4];
    int i, total;
    i = 0;
    while (i < n) {
        local_table[i] = i * 2;
        global_table[i] = i;
        i = i + 1;
    }
    total = 0;
    i = 0;
    while (i < n) {
        total = total + local_table[i] + global_table[i];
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
    putint(fill_and_sum(4)); /* local: 0+2+4+6=12, global: 0+1+2+3=6 -> 18 */
    return 0;
}
