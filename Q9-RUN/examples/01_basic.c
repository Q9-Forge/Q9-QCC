/*-------------------------------------------------------------------------------------------------
 * File:        01_basic.c
 *
 * Description: Demonstrate arithmetic, local variables, and function calls.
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
 * Function:    square
 * Description: Return the square of a value.
 * Parameter:   int x                                 value to square
 * Return:      int                                   square of x
 *-------------------------------------------------------------------------------------------------*/
int square(int x) {
    return x * x;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    add_and_square
 * Description: Add two values and return the square of the sum.
 * Parameter:   int a                                 first value
 *              int b                                 second value
 * Return:      int                                   square of the sum
 *-------------------------------------------------------------------------------------------------*/
int add_and_square(int a, int b) {
    int sum;
    sum = a + b;
    return square(sum);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the example.
 * Parameter:   void                                  no parameters
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(void) {
    putint(square(5));           /* expected: 25 */
    putint(add_and_square(2, 3)); /* expected: 25 */
    return 0;
}
