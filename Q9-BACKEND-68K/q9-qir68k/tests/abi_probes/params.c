/*-------------------------------------------------------------------------------------------------
 * File:        params.c
 *
 * Description: Callee side: where each parameter is read from, extension of narrow parameters.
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

int g;
double gd;
float gf;
long gl;

/*-------------------------------------------------------------------------------------------------
 * Function:    i1
 * Description: Callee with one int parameter: where it is read from.
 * Parameter:   int a                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int i1(int a) { g = a; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    i2
 * Description: Callee with two int parameters.
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int i2(int a, int b) { g = a; gl = b; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    i3
 * Description: Callee with three int parameters (first stack parameter).
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 *              int c                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int i3(int a, int b, int c) { g = a; gl = b; g += c; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    i4
 * Description: Callee with four int parameters.
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 *              int c                                 probe argument
 *              int d                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int i4(int a, int b, int c, int d) { g = a; gl = b; g += c; g += d; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    d1
 * Description: Callee with one double parameter.
 * Parameter:   double a                              probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int d1(double a) { gd = a; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    id
 * Description: Callee with an int and a double parameter.
 * Parameter:   int a                                 probe argument
 *              double b                              probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int id(int a, double b) { g = a; gd = b; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    di
 * Description: Callee with a double and an int parameter.
 * Parameter:   double a                              probe argument
 *              int b                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int di(double a, int b) { gd = a; g = b; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    idi
 * Description: Callee with int, double, int parameters.
 * Parameter:   int a                                 probe argument
 *              double b                              probe argument
 *              int c                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int idi(int a, double b, int c) { g = a; gd = b; gl = c; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    f1
 * Description: Callee with one float parameter.
 * Parameter:   float a                               probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int f1(float a) { gf = a; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    ifl
 * Description: Callee with an int and a float parameter.
 * Parameter:   int a                                 probe argument
 *              float b                               probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int ifl(int a, float b) { g = a; gf = b; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    cc
 * Description: Callee with four narrow parameters: extension of char/short values.
 * Parameter:   char a                                probe argument
 *              unsigned char b                       probe argument
 *              short c                               probe argument
 *              unsigned short d                      probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int cc(char a, unsigned char b, short c, unsigned short d) { g = a; g += b; g += c; g += d; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    c5
 * Description: Callee with narrow parameters on the stack.
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 *              char c                                probe argument
 *              short d                               probe argument
 *              unsigned char e                       probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int c5(int a, int b, char c, short d, unsigned char e) { g = a + b; g += c; g += d; g += e; return 0; }
/*-------------------------------------------------------------------------------------------------
 * Function:    knr
 * Description: Old-style definition with char, short and float parameters (promoted widths).
 * Parameter:   char a                                probe argument
 *              short b                               probe argument
 *              float c                               probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int knr(a, b, c) char a; short b; float c; { g = a + b; gd = c; return 0; }
