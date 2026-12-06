/*-------------------------------------------------------------------------------------------------
 * File:        args.c
 *
 * Description: Caller side: register window, stack order, narrow and unprototyped arguments.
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

extern int ei1(int);
extern int ei2(int, int);
extern int ei3(int, int, int);
extern int ei4(int, int, int, int);
extern int ep2(char *, long);
extern int ed1(double);
extern int eid(int, double);
extern int edi(double, int);
extern int eidi(int, double, int);
extern int edd(double, double);
extern int ef1(float);
extern int eif(int, float);
extern int ec(char, unsigned char, short, unsigned short);
extern int ec5(int, int, char, short, unsigned char);
extern int kr();
int g;
char gc;
unsigned char guc;
short gs;
unsigned short gus;
double gd;
float gf;
char *gp;

void c1(void) { g = ei1(g); }
void c2(void) { g = ei2(g, g + 1); }
void c3(void) { g = ei3(g, g + 1, g + 2); }
void c4(void) { g = ei4(g, g + 1, g + 2, g + 3); }
void cp(void) { g = ep2(gp, (long)g); }
void cd1(void) { g = ed1(gd); }
void cid(void) { g = eid(g, gd); }
void cdi(void) { g = edi(gd, g); }
void cidi(void) { g = eidi(g, gd, g + 1); }
void cdd(void) { g = edd(gd, gd + 1.0); }
void cf1(void) { g = ef1(gf); }
void cif(void) { g = eif(g, gf); }
void cc(void) { g = ec(gc, guc, gs, gus); }
void cc5(void) { g = ec5(g, g, gc, gs, guc); }
void ckr(void) { g = kr(g, gd, gc, gf); }
