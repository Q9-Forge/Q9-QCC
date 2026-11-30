/*-------------------------------------------------------------------------------------------------
 * File:        process_native.c
 *
 * Description: x86 process termination: atexit with 32 handlers, exit (handlers, stream close,
 *              exit service) and _Exit. Experimental: not yet validated on the target system.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers, named constants            | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include "q9_x86_svc.h"

#define Q9_EXIT_HANDLERS 32

extern int q9_trap_block(int *);
extern void q9_x86_close_all_streams(void);

typedef void (*q9_exit_handler)(void);
q9_exit_handler q9_exit_handlers[Q9_EXIT_HANDLERS];
int q9_exit_handler_count;

/*-------------------------------------------------------------------------------------------------
 * Function:    atexit
 * Description: Register a function to be called by exit.
 * Parameter:   q9_exit_handler handler               function without arguments
 * Return:      int                                   0, or -1 if the table is full or the handler is 0
 *-------------------------------------------------------------------------------------------------*/
int atexit(q9_exit_handler handler)
{
	if (!handler || q9_exit_handler_count == Q9_EXIT_HANDLERS)
		return -1;
	q9_exit_handlers[q9_exit_handler_count++] = handler;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_run_exit_handlers
 * Description: Call the registered handlers in reverse order. Separate from the exit service so
 *              the order
 *              can be tested without terminating.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void q9_x86_run_exit_handlers(void)
{
	q9_exit_handler handler;

	while (q9_exit_handler_count) {
		--q9_exit_handler_count;
		handler = q9_exit_handlers[q9_exit_handler_count];
		handler();
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_exit_service
 * Description: Call the exit service.
 * Parameter:   int status                            exit status
 * Return:      int                                   error number; does not return on success
 *-------------------------------------------------------------------------------------------------*/
int q9_x86_exit_service(int status)
{
	unsigned int block[4];

	block[0] = Q9_HDR_EXIT;
	block[1] = 0;
	block[2] = Q9_BLK_WORD;
	block[3] = status;
	return q9_trap_block((int *)block);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    _Exit
 * Description: Terminate the process at once. Never returns to the caller, even if the service
 *              returns.
 * Parameter:   int status                            exit status
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void _Exit(int status)
{
	q9_x86_exit_service(status);
	for (;;) {
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exit
 * Description: Run the exit handlers, close all streams and terminate the process.
 * Parameter:   int status                            exit status
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void exit(int status)
{
	q9_x86_run_exit_handlers();
	q9_x86_close_all_streams();
	_Exit(status);
}
