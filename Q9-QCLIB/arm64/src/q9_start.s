//-------------------------------------------------------------------------------------------------
// File:        q9_start.s
//
// Description: Q9-OS ARM64 process entry trampoline (ABI 0xa647).
//              Receives x0 = struct q9a_fork_params* on the private stack and x28 = private data
//              base. Loads params string (offset 24) into x0, passes startup pointer in x1,
//              calls q9a_start_c(params, startup), and invokes Q9A_EXIT (svc #0, x8=17) with
//              the integer return value.
// Owner:       afoe / cla
// Version:     0.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-03| 0.10| Initial ARM64 startup trampoline for Q9-OS ABI 0xa647                    | agy
//---------+-----+--------------------------------------------------------------------------+------
	.text
	.p2align 2
	.globl _start
_start:
	mov	x1,x0
	ldr	x0,[x1,#24]
	bl	q9a_start_c
	mov	x8,#17
	svc	#0
	brk	#0
