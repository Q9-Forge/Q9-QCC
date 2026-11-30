/*-------------------------------------------------------------------------------------------------
 * File:        math.h
 *
 * Description: Declare the mathematical functions used by the toolchain.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document file purpose and edition history                                 | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#ifndef Q9_MATH_H
#define Q9_MATH_H
extern double fabs(double);
extern double sqrt(double);
extern double floor(double);
extern double ceil(double);
extern double frexp(double, int*);
extern double fmod(double, double);
extern double ldexp(double, int);
extern double modf(double, double*);
extern double log(double);
extern double cos(double);
extern double sin(double);
extern double exp(double);
extern double atan(double);
extern double pow(double, double);
extern double cosh(double);
extern double log10(double);
extern double tan(double);
extern double sinh(double);
extern double acos(double);
extern double asin(double);
extern double tanh(double);
extern double atan2(double, double);
#endif
