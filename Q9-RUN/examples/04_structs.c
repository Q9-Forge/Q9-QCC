/*-------------------------------------------------------------------------------------------------
 * File:        04_structs.c
 *
 * Description: Demonstrate structures, arrays, and field access.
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
struct Point {
    int x;
    int y;
};

struct Point points[4];

/*-------------------------------------------------------------------------------------------------
 * Function:    move_point
 * Description: Update one point and return its coordinate sum.
 * Parameter:   int i                                 point index
 *              int dx                                x adjustment
 *              int dy                                y adjustment
 * Return:      int                                   sum of the updated coordinates
 *-------------------------------------------------------------------------------------------------*/
int move_point(int i, int dx, int dy) {
    struct Point p;
    p = points[i];
    p.x = p.x + dx;
    p.y = p.y + dy;
    points[i] = p;
    return points[i].x + points[i].y;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the example.
 * Parameter:   void                                  no parameters
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(void) {
    points[0].x = 10;
    points[0].y = 20;
    putint(move_point(0, 1, 2)); /* expected: 11 + 22 = 33 */
    return 0;
}
