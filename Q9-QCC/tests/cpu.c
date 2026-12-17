/*-------------------------------------------------------------------------------------------------
 * File:        cpu.c
 *
 * Description: --cpu for the 68k: the call of a function outside the file becomes bsr.l from the
 *              68020 on, and stays bsr for the 68000.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-17| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int ext_fn(int a, int b, int c);

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Call the external function.
 * Parameter:   none
 * Return:      int                                    its result
 *-------------------------------------------------------------------------------------------------*/
int main(void) { return ext_fn(1, 2, 3); }
