/*-------------------------------------------------------------------------------------------------
 * File:        ret.c
 *
 * Description: Return values: char, short, pointer, float, double; extension by the caller.
 *              Probe of tools/abi68k_probe.sh for the calling convention of the 68k reference
 *              compiler (docs/ABI_68K.md); compiled to assembler source only, never run.
 * Owner:       cla / afoe
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */

extern char rc(void);
extern unsigned char ruc(void);
extern short rs(void);
extern unsigned short rus(void);
extern double rd(void);
extern float rf(void);
extern char *rp(void);
int g;
double gd;
float gf;
char gc;
short gs;
char *gp;

char dc(void) { return gc; }
unsigned char duc(void) { return (unsigned char)g; }
short ds(void) { return gs; }
unsigned short dus(void) { return (unsigned short)g; }
double dd(void) { return gd; }
float df(void) { return gf; }
char *dp(void) { return gp; }
void uc(void) { g = rc(); g += ruc(); g += rs(); g += rus(); }
void ud(void) { gd = rd(); gf = rf(); gp = rp(); }
