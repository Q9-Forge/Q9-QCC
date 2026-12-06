/*-------------------------------------------------------------------------------------------------
 * File:        struct.c
 *
 * Description: Structures by value and as results, function pointers, static functions.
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

/*-------------------------------------------------------------------------------------------------
 * Function:    cs
 * Description: Pass structures of 2 to 12 bytes by value, also between int arguments.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cs(void) { g = as2(v2); g += as4(v4); g += as8(v8); g += as12(v12); g += as3(v3); g += ais8(g, v8, g); g += ess(v8, g); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cr
 * Description: Receive structure results of 2 to 12 bytes.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cr(void) { v2 = rs2(); v4 = rs4(); v8 = rs8(); v12 = rs12(); v8 = rs8a(g, g + 1); }
/*-------------------------------------------------------------------------------------------------
 * Function:    ds8
 * Description: Return an 8-byte structure built from two parameters.
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 * Return:      struct s8                             probe result
 *-------------------------------------------------------------------------------------------------*/
struct s8 ds8(int a, int b) { struct s8 r; r.a = a * 3; r.b = b * 5; return r; }
/*-------------------------------------------------------------------------------------------------
 * Function:    ds12
 * Description: Return a 12-byte structure.
 * Parameter:   none
 * Return:      struct s12                            probe result
 *-------------------------------------------------------------------------------------------------*/
struct s12 ds12(void) { return v12; }
/*-------------------------------------------------------------------------------------------------
 * Function:    ds4
 * Description: Return a 4-byte structure.
 * Parameter:   none
 * Return:      struct s4                             probe result
 *-------------------------------------------------------------------------------------------------*/
struct s4 ds4(void) { return v4; }
/*-------------------------------------------------------------------------------------------------
 * Function:    ps8
 * Description: Read an 8-byte structure parameter.
 * Parameter:   struct s8 s                           probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int ps8(struct s8 s) { return s.a + s.b; }
/*-------------------------------------------------------------------------------------------------
 * Function:    pis8
 * Description: Read a structure parameter between two int parameters.
 * Parameter:   int x                                 probe argument
 *              struct s8 s                           probe argument
 *              int y                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int pis8(int x, struct s8 s, int y) { return x + s.a + y; }
/*-------------------------------------------------------------------------------------------------
 * Function:    add
 * Description: Static function with two parameters (convention of local functions).
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
static int add(int a, int b) { g = a; return a + b + g; }
/*-------------------------------------------------------------------------------------------------
 * Function:    sadd3
 * Description: Static function with three parameters.
 * Parameter:   int a                                 probe argument
 *              int b                                 probe argument
 *              int c                                 probe argument
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
static int sadd3(int a, int b, int c) { g = a; return a + b + c + g; }
/*-------------------------------------------------------------------------------------------------
 * Function:    callfp
 * Description: Indirect call with two int arguments.
 * Parameter:   fn2 f                                 function to call
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int callfp(fn2 f) { return f(g, g + 1); }
/*-------------------------------------------------------------------------------------------------
 * Function:    callfp3
 * Description: Indirect call with int, double, int arguments.
 * Parameter:   int (*f)(int, double, int)            function to call
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int callfp3(int (*f)(int, double, int)) { return f(g, 1.5, g); }
/*-------------------------------------------------------------------------------------------------
 * Function:    passfn
 * Description: Pass the address of a static function as an argument.
 * Parameter:   none
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int passfn(void) { return takefn(add, 7); }
/*-------------------------------------------------------------------------------------------------
 * Function:    usestatic
 * Description: Direct calls of static functions.
 * Parameter:   none
 * Return:      int                                   probe result
 *-------------------------------------------------------------------------------------------------*/
int usestatic(void) { return sadd3(g, g + 1, g + 2) + add(g, 2); }
