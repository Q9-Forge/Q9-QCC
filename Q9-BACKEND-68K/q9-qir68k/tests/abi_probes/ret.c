/*-------------------------------------------------------------------------------------------------
 * File:        ret.c
 *
 * Description: Return values: char, short, pointer, float, double; extension by the caller.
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

/*-------------------------------------------------------------------------------------------------
 * Function:    dc
 * Description: Return a char: width of the result register.
 * Parameter:   none
 * Return:      char                                  probe result
 *-------------------------------------------------------------------------------------------------*/
char dc(void) { return gc; }
/*-------------------------------------------------------------------------------------------------
 * Function:    duc
 * Description: Return an unsigned char.
 * Parameter:   none
 * Return:      unsigned char                         probe result
 *-------------------------------------------------------------------------------------------------*/
unsigned char duc(void) { return (unsigned char)g; }
/*-------------------------------------------------------------------------------------------------
 * Function:    ds
 * Description: Return a short.
 * Parameter:   none
 * Return:      short                                 probe result
 *-------------------------------------------------------------------------------------------------*/
short ds(void) { return gs; }
/*-------------------------------------------------------------------------------------------------
 * Function:    dus
 * Description: Return an unsigned short.
 * Parameter:   none
 * Return:      unsigned short                        probe result
 *-------------------------------------------------------------------------------------------------*/
unsigned short dus(void) { return (unsigned short)g; }
/*-------------------------------------------------------------------------------------------------
 * Function:    dd
 * Description: Return a double: result register of a double.
 * Parameter:   none
 * Return:      double                                probe result
 *-------------------------------------------------------------------------------------------------*/
double dd(void) { return gd; }
/*-------------------------------------------------------------------------------------------------
 * Function:    df
 * Description: Return a float.
 * Parameter:   none
 * Return:      float                                 probe result
 *-------------------------------------------------------------------------------------------------*/
float df(void) { return gf; }
/*-------------------------------------------------------------------------------------------------
 * Function:    dp
 * Description: Return a pointer: data or address register.
 * Parameter:   none
 * Return:      char *                                probe result
 *-------------------------------------------------------------------------------------------------*/
char *dp(void) { return gp; }
/*-------------------------------------------------------------------------------------------------
 * Function:    uc
 * Description: Use narrow results: whether the caller extends them.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void uc(void) { g = rc(); g += ruc(); g += rs(); g += rus(); }
/*-------------------------------------------------------------------------------------------------
 * Function:    ud
 * Description: Use double, float and pointer results.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void ud(void) { gd = rd(); gf = rf(); gp = rp(); }
