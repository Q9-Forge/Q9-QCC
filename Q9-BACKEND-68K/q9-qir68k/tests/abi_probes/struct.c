/*-------------------------------------------------------------------------------------------------
 * File:        struct.c
 *
 * Description: Structures by value and as results, function pointers, static functions.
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

struct s2 { short a; };
struct s3 { char a, b, c; };
struct s4 { short a, b; };
struct s8 { long a, b; };
struct s12 { long a, b, c; };
typedef int (*fn2)(int, int);
extern int as2(struct s2);
extern int as3(struct s3);
extern int as4(struct s4);
extern int as8(struct s8);
extern int as12(struct s12);
extern int ais8(int, struct s8, int);
extern int ess(struct s8, int);
extern struct s2 rs2(void);
extern struct s4 rs4(void);
extern struct s8 rs8(void);
extern struct s12 rs12(void);
extern struct s8 rs8a(int, int);
extern int takefn(fn2, int);
int g;
struct s2 v2;
struct s3 v3;
struct s4 v4;
struct s8 v8;
struct s12 v12;

void cs(void) { g = as2(v2); g += as4(v4); g += as8(v8); g += as12(v12); g += as3(v3); g += ais8(g, v8, g); g += ess(v8, g); }
void cr(void) { v2 = rs2(); v4 = rs4(); v8 = rs8(); v12 = rs12(); v8 = rs8a(g, g + 1); }
struct s8 ds8(int a, int b) { struct s8 r; r.a = a * 3; r.b = b * 5; return r; }
struct s12 ds12(void) { return v12; }
struct s4 ds4(void) { return v4; }
int ps8(struct s8 s) { return s.a + s.b; }
int pis8(int x, struct s8 s, int y) { return x + s.a + y; }
static int add(int a, int b) { g = a; return a + b + g; }
static int sadd3(int a, int b, int c) { g = a; return a + b + c + g; }
int callfp(fn2 f) { return f(g, g + 1); }
int callfp3(int (*f)(int, double, int)) { return f(g, 1.5, g); }
int passfn(void) { return takefn(add, 7); }
int usestatic(void) { return sadd3(g, g + 1, g + 2) + add(g, 2); }
