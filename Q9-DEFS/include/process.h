/* process.h -- process identification and process-table calls.
 *
 * Derived from the specification, no template used.
 * Status: the _os_* prototypes are belegt; process_id is derived. The 68k
 * process descriptor (struct pdsc) gives the fields that tools read, at the
 * offsets of the 68k system (checked against the descriptor of the Q9 68k
 * kernel, docs/KERNEL_PROCESS_DESCRIPTOR.md).
 */
#ifndef Q9_PROCESS_H
#define Q9_PROCESS_H

#include <types.h>

/* derived: a process ID is one word (16 bit); underlying type not documented */
#ifdef __Q9_X86__
typedef u_int32 process_id;
/* F$GPrDsc edition 1 returns this backward-compatible prefix, not the
 * native thread descriptor. SDK old_prdsc and kernel cpf_tab agree on
 * these offsets. Reserved bytes are not interpreted as kernel pointers. */
struct q9_os9000_process {
    u_int32 p_sync;
    u_int32 p_id;
    u_int32 p_pid;
    u_int32 p_owner;
    u_int32 p_reserved16[4];
    void *p_pmodul;
    u_int32 p_pdsize;
    u_int16 p_prior;
    u_int16 p_age;
    u_int32 p_sched;
    u_int32 p_state;
    unsigned char p_reserved52[20];
    u_int32 p_timbeg;
    u_int32 p_uticks;
    u_int32 p_sticks;
    unsigned char p_reserved84[132];
    u_int32 p_scall;
    u_int32 p_fcalls;
    u_int32 p_icalls;
    void *p_data;
    u_int32 p_datasz;
};
#else
typedef u_int16 process_id;
/* Process descriptor as _os_gprdsc copies it: the fields read by tools such as
 * procs, at their offsets; the gaps are reserved bytes. */
struct pdsc {
	u_int16 _id;                       /* @0   process ID */
	u_int16 _pid;                      /* @2   parent process ID */
	u_int16 _sid;                      /* @4   sibling process ID */
	u_int16 _cid;                      /* @6   child process ID */
	unsigned char *_sp;                /* @8   system stack pointer */
	unsigned char *_usp;               /* @12  user stack pointer */
	unsigned char *_pagcnt;            /* @16  memory size */
	u_int16 _group;                    /* @20  group number */
	u_int16 _user;                     /* @22  user number */
	u_int16 _prior;                    /* @24  priority */
	u_int16 _age;                      /* @26  age */
	u_int16 _state;                    /* @28  state flags */
	u_int16 _task;                     /* @30  task number */
	unsigned char _reserved32[24];     /* @32  */
	void *_pmodul;                     /* @56  primary module */
	unsigned char _reserved60[648];    /* @60  */
	u_int32 _fcalls;                   /* @708 number of system calls */
	u_int32 _icalls;                   /* @712 number of I/O calls */
	u_int32 _rbytes;                   /* @716 bytes read */
	u_int32 _wbytes;                   /* @720 bytes written */
};
typedef struct pdsc pr_desc, *Pr_desc;
#endif

extern error_code _os_get_prtbl(void *buffer, u_int32 *count);
extern error_code _os_gprdsc(process_id procid, void *buffer, u_int32 *count);
extern error_code _os_sysdbg(void *param1, void *param2);

#endif /* Q9_PROCESS_H */

