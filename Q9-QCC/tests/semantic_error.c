/*-------------------------------------------------------------------------------------------------
 * File:        semantic_error.c
 *
 * Description: Deliberate semantic error (unknown variable) for the error-location test.
 *              qcc must name this file and the line of the error (Makefile, target test).
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-04| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Returns a variable that is not declared.
 * Parameter:   void
 * Return:      int                                   never reached
 *-------------------------------------------------------------------------------------------------*/
int main(void)
{
	return undefined_value;
}
