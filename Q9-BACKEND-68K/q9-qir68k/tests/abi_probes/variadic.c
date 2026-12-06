/*-------------------------------------------------------------------------------------------------
 * File:        variadic.c
 *
 * Description: Variadic functions: caller and callee, named parameters in registers and on the stack.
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

#include <stdarg.h>

extern int ev(char *, ...);
extern int ev2(int, int, ...);
int g;
double gd;
float gf;
char gc;
short gs;
char *gp;

int sum(int n, ...) { va_list ap; int s = 0; va_start(ap, n); while (n--) s += va_arg(ap, int); va_end(ap); return s; }
double dsum(int n, ...) { va_list ap; double s = 0; va_start(ap, n); while (n--) s += va_arg(ap, double); va_end(ap); return s; }
int two(int a, int b, ...) { va_list ap; int s; va_start(ap, b); s = a + b + va_arg(ap, int); va_end(ap); return s; }
int v3(int a, int b, int c, ...) { va_list ap; int s; va_start(ap, c); s = a + b + c + va_arg(ap, int); va_end(ap); return s; }
int vds(int a, double b, ...) { va_list ap; int s; va_start(ap, b); s = a + va_arg(ap, int); va_end(ap); return s; }
int vdi(double b, ...) { va_list ap; int s; va_start(ap, b); s = va_arg(ap, int); va_end(ap); return s; }
void cv(void) { g = ev(gp, g, gd, g + 1); }
void cv2(void) { g = ev2(g, g + 1, g + 2); }
void cv0(void) { g = ev(gp); }
void cvf(void) { g = ev(gp, gf, gc, gs); }
