/* setsys.h -- system global offsets for _getsys().
 *
 * Derived from the specification, no template used.
 * Status: the device table offsets are those of the 68k system.
 */
#ifndef Q9_SETSYS_H
#define Q9_SETSYS_H

#include <types.h>

#ifndef __Q9_X86__
/* System global offsets (68k) for _getsys(offset, size | 0x80000000). */
#define D_DevTbl    0x0080   /* device table pointer (4 bytes) */
#define D_DevSiz    0x08a4   /* size of a device table entry (2 bytes) */
#define D_DevCnt    0x08f6   /* number of device table entries (2 bytes) */

extern int _getsys(int offset, int size);
#endif

#ifdef __Q9_X86__
/* I$GetDL returns a kernel address; callers must not dereference it. */
extern error_code q9_x86_device_list(u_int32 *address);
#endif

#endif /* Q9_SETSYS_H */

