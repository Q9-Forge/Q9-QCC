/*-------------------------------------------------------------------------------------------------
 * File:        variadic.c
 *
 * Description: Variadic functions: caller and callee, named parameters in registers and on the stack.
 *              Probe of tools/abi68k_probe.sh for the calling convention of the 68k reference
 *              compiler (docs/ABI_68K.md); compiled to assembler source only, never run.
 * Owner:       cla / afoe
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version                                                          | ada
 * 26-12-06| 0.11| Function headers                                                         | ada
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

/*-------------------------------------------------------------------------------------------------
 * Function:    sum
 * Description: Variadic callee with one named int parameter, reads int values.
 * Parameter:   int n                                 probe argument
 *              ...                                   further probe arguments
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int sum(int n, ...) { va_list ap; int s = 0; va_start(ap, n); while (n--) s += va_arg(ap, int); va_end(ap); return s; }
/*-------------------------------------------------------------------------------------------------
 * Function:    dsum
 * Description: Variadic callee that reads double values.
 * Parameter:   int n                                 probe argument
 *              ...                                   further probe arguments
 * Return:      double                                probe result
 *-------------------------------------------------------------------------------------------------*/
double dsum(int n, ...) { va_list ap; double s = 0; va_start(ap, n); while (n--) s += va_arg(ap, double); va_end(ap); return s; }
/*-------------------------------------------------------------------------------------------------
 * Function:    two
 * Description: Variadic callee with two named parameters.
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 *              ...                                   further probe arguments
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int two(int a, int b, ...) { va_list ap; int s; va_start(ap, b); s = a + b + va_arg(ap, int); va_end(ap); return s; }
/*-------------------------------------------------------------------------------------------------
 * Function:    v3
 * Description: Variadic callee with three named parameters (one named parameter on the stack).
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 *              int c                                 probe argument
 *              ...                                   further probe arguments
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int v3(int a, int b, int c, ...) { va_list ap; int s; va_start(ap, c); s = a + b + c + va_arg(ap, int); va_end(ap); return s; }
/*-------------------------------------------------------------------------------------------------
 * Function:    vds
 * Description: Variadic callee with a named int and a named double.
 * Parameter:   int a                                 probe argument
 *              double b                              probe argument
 *              ...                                   further probe arguments
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int vds(int a, double b, ...) { va_list ap; int s; va_start(ap, b); s = a + va_arg(ap, int); va_end(ap); return s; }
/*-------------------------------------------------------------------------------------------------
 * Function:    vdi
 * Description: Variadic callee whose only named parameter is a double.
 * Parameter:   double b                              probe argument
 *              ...                                   further probe arguments
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int vdi(double b, ...) { va_list ap; int s; va_start(ap, b); s = va_arg(ap, int); va_end(ap); return s; }
/*-------------------------------------------------------------------------------------------------
 * Function:    cv
 * Description: Call a variadic function with int and double values behind a pointer.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cv(void) { g = ev(gp, g, gd, g + 1); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cv2
 * Description: Call a variadic function with two named arguments.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cv2(void) { g = ev2(g, g + 1, g + 2); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cv0
 * Description: Call a variadic function with no variable arguments.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cv0(void) { g = ev(gp); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cvf
 * Description: Call a variadic function with float, char and short values (promotions).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cvf(void) { g = ev(gp, gf, gc, gs); }
