/*-------------------------------------------------------------------------------------------------
 * File:        regs.c
 *
 * Description: Registers a caller keeps live across a call, registers a callee saves.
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

struct s8 { long a, b; };
extern int ext(int);
extern void vv(void);
extern void v1(int);
extern void v2(int, int);
extern int r0(void);
extern double dr(void);
extern void vd(double);
extern struct s8 sr(void);
int g;
int gb;
int ga[16];
char *gp;
char *gq;
double gd;
struct s8 g8;

int press(int a, int b) {
    int x1 = ga[0], x2 = ga[1], x3 = ga[2], x4 = ga[3], x5 = ga[4], x6 = ga[5], x7 = ga[6], x8 = ga[7];
    char *p = gp, *q = gq, *r = gp + 1, *s = gq + 1;
    ext(a);
    x1 += ext(b); *p = x2; *q = x3; *r = x4; *s = x5;
    return x1 + x2 + x3 + x4 + x5 + x6 + x7 + x8 + a + b + (int)(p - q) + (int)(r - s);
}
int t0(int a) { vv(); return a; }
int t1(int a, int b) { v1(5); return a + b; }
int t2(int a, int b) { v2(5, 6); return a + b; }
int t3(int a, int b) { return r0() + a + b; }
double t4(double x) { vd(1.0); return x * 3.0; }
double t5(double x) { gd = dr(); return x * 3.0; }
int t6(int a, int b) { g8 = sr(); return a + b; }
int m(int a, int b) { b = b * 3 + a; gb = b; return a; }
int m1(int a) { a = a * 5; gb = a; return 0; }
void mv(int a, int b) { gb = a * 3 + b * 7; }
