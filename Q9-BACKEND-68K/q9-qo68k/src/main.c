/*-------------------------------------------------------------------------------------------------
 * File:        main.c
 *
 * Description: Command line entry point of qo68k; includes the optimizer qo68.c.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-08| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.20| English source header format                                             | cla
 * 26-11-29| 0.30| Header layout as in all files, function headers                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print an error message prefixed with the tool name and terminate with exit status
 *              1.
 * Parameter:   const char *message                   message text
 * Return:      void                                  does not return
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char *message)
{
	fprintf(stderr, "qo68k: %s\n", message);
	exit(1);
}

#include "qo68.c"

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Command line entry: qo68k <input.s68k> <output.opt.s68k>; runs the peephole
 *              optimizer on one file.
 * Parameter:   int argc                              argument count
 *              char **argv                           arguments
 * Return:      int                                   0 on success, 2 on a usage error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: qo68k <input.s68k> <output.opt.s68k>\n");
		return 2;
	}
	peepholeRun(argv[1], argv[2]);
	return 0;
}
