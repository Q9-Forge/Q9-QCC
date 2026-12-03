/* events.h -- event calls.
 *
 * Derived from the specification, no template used.
 * Status: _os_ev_delete, _os9_ev_info and the event table entry belegt.
 */
#ifndef Q9_EVENTS_H
#define Q9_EVENTS_H

#include <types.h>

extern error_code _os_ev_delete(const char *name);

/* One entry of the event table, as copied by _os9_ev_info (32 bytes; QCC lays it out with 2-byte
   alignment like the kernel: value at 14, link at 22). The shown event ID is
   (eid << 16) | table index. */
#define EV_SIZE 32
typedef struct _evstr {
	u_int16 _ev_eid;      /* @0  event number */
	char    _ev_name[12]; /* @2  name */
	int     _ev_value;    /* @14 current value */
	short   _ev_winc;     /* @18 wait increment */
	short   _ev_sinc;     /* @20 signal increment */
	u_int16 _ev_link;     /* @22 use count */
	void   *queN;         /* @24 next process in the queue */
	void   *queP;         /* @28 previous process in the queue */
} ev_infostr, *Ev_infostr;

/* Copy the first used event table entry at or after *index; *index receives its index. An
   error (no further entry) ends a scan of the table. */
extern error_code _os9_ev_info(u_int32 *index, ev_infostr *buffer);

#endif /* Q9_EVENTS_H */

/* not defined (no documented value): none */
