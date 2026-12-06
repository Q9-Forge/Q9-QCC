/*-------------------------------------------------------------------------------------------------
 * File:        params.c
 *
 * Description: Callee side: where each parameter is read from, extension of narrow parameters.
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

int g;
double gd;
float gf;
long gl;

int i1(int a) { g = a; return 0; }
int i2(int a, int b) { g = a; gl = b; return 0; }
int i3(int a, int b, int c) { g = a; gl = b; g += c; return 0; }
int i4(int a, int b, int c, int d) { g = a; gl = b; g += c; g += d; return 0; }
int d1(double a) { gd = a; return 0; }
int id(int a, double b) { g = a; gd = b; return 0; }
int di(double a, int b) { gd = a; g = b; return 0; }
int idi(int a, double b, int c) { g = a; gd = b; gl = c; return 0; }
int f1(float a) { gf = a; return 0; }
int ifl(int a, float b) { g = a; gf = b; return 0; }
int cc(char a, unsigned char b, short c, unsigned short d) { g = a; g += b; g += c; g += d; return 0; }
int c5(int a, int b, char c, short d, unsigned char e) { g = a + b; g += c; g += d; g += e; return 0; }
int knr(a, b, c) char a; short b; float c; { g = a + b; gd = c; return 0; }
