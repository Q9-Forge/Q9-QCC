//-------------------------------------------------------------------------------------------------
// File:        q9_syscall.s
//
// Description: Q9-OS ARM64 system call wrappers (ABI 0xa647: svc #0, service number in x8,
//              arguments in x0..x3, signed result or negative error in x0).
// Owner:       afoe / cla
// Version:     0.12
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-12-03| 0.10| Initial ARM64 syscall entry stubs                                        | agy
// 26-12-04| 0.11| q9a_svc2_x1: two arguments, x0 returned and x1 stored (Q$Wait status)   | ada
// 26-12-04| 0.12| q9a_svc4_iipi: alias of q9a_svc4 with a pointer in x2 (I$GetStt SS_FD)  | ada
//---------+-----+--------------------------------------------------------------------------+------
	.text
	.p2align 2

	.globl q9a_svc0
q9a_svc0:
	mov	x8,x0
	svc	#0
	ret

	.globl q9a_svc1
	.globl q9a_svc1_retp
q9a_svc1:
q9a_svc1_retp:
	mov	x8,x0
	mov	x0,x1
	svc	#0
	ret

	.globl q9a_svc2
	.globl q9a_svc2_pi
q9a_svc2:
q9a_svc2_pi:
	mov	x8,x0
	mov	x0,x1
	mov	x1,x2
	svc	#0
	ret

	.globl q9a_svc2_retp
q9a_svc2_retp:
	mov	x8,x0
	mov	x0,x1
	mov	x1,x2
	svc	#0
	cmp	x0,#0
	csel	x0,xzr,x0,lt
	ret

	.globl q9a_svc3
	.globl q9a_svc3_pii
	.globl q9a_svc3_ipi
q9a_svc3:
q9a_svc3_pii:
q9a_svc3_ipi:
	mov	x8,x0
	mov	x0,x1
	mov	x1,x2
	mov	x2,x3
	svc	#0
	ret

// q9a_svc4 and q9a_svc4_iipi are one entry; the names only give C two prototypes.
	.globl q9a_svc4
	.globl q9a_svc4_iipi
q9a_svc4:
q9a_svc4_iipi:
	mov	x8,x0
	mov	x0,x1
	mov	x1,x2
	mov	x2,x3
	mov	x3,x4
	svc	#0
	ret

// int q9a_svc2_x1(int code, int a, int b, int *x1out): like q9a_svc2, and stores the low half
// of the second result register x1 (Q$Wait returns the PID in x0 and the exit status in x1).
	.globl q9a_svc2_x1
q9a_svc2_x1:
	mov	x8,x0
	mov	x0,x1
	mov	x1,x2
	mov	x9,x3
	svc	#0
	str	w1,[x9]
	ret
