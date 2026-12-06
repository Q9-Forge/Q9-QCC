/*-------------------------------------------------------------------------------------------------
 * File:        args.c
 *
 * Description: Caller side: register window, stack order, narrow and unprototyped arguments.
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

/*-------------------------------------------------------------------------------------------------
 * Function:    c1
 * Description: Call with one int argument (first register slot).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void c1(void) { g = ei1(g); }
/*-------------------------------------------------------------------------------------------------
 * Function:    c2
 * Description: Call with two int arguments (full register window).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void c2(void) { g = ei2(g, g + 1); }
/*-------------------------------------------------------------------------------------------------
 * Function:    c3
 * Description: Call with three int arguments (first stack argument).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void c3(void) { g = ei3(g, g + 1, g + 2); }
/*-------------------------------------------------------------------------------------------------
 * Function:    c4
 * Description: Call with four int arguments (stack order of arguments 3 and 4).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void c4(void) { g = ei4(g, g + 1, g + 2, g + 3); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cp
 * Description: Call with a pointer and a long argument.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cp(void) { g = ep2(gp, (long)g); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cd1
 * Description: Call with one double argument.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cd1(void) { g = ed1(gd); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cid
 * Description: Call with an int followed by a double.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cid(void) { g = eid(g, gd); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cdi
 * Description: Call with a double followed by an int.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cdi(void) { g = edi(gd, g); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cidi
 * Description: Call with int, double, int.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cidi(void) { g = eidi(g, gd, g + 1); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cdd
 * Description: Call with two double arguments.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cdd(void) { g = edd(gd, gd + 1.0); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cf1
 * Description: Call with one float argument (width of a prototyped float).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cf1(void) { g = ef1(gf); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cif
 * Description: Call with an int followed by a float.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cif(void) { g = eif(g, gf); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cc
 * Description: Call with four narrow arguments (char, unsigned char, short, unsigned short).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cc(void) { g = ec(gc, guc, gs, gus); }
/*-------------------------------------------------------------------------------------------------
 * Function:    cc5
 * Description: Call with narrow arguments behind the register window (stack position of narrow values).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void cc5(void) { g = ec5(g, g, gc, gs, guc); }
/*-------------------------------------------------------------------------------------------------
 * Function:    ckr
 * Description: Call of an unprototyped function (default argument promotions).
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void ckr(void) { g = kr(g, gd, gc, gf); }
