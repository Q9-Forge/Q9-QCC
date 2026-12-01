/*-------------------------------------------------------------------------------------------------
 * File:        double68k.c
 *
 * Description: double from C, compiled with QCC, computed on a real 68030 (tests/double68k.sh).
 *              Every expected value is chosen so that a wrong computation does NOT produce it:
 *              3 instead of 4 for 7.0/2.0 shows that (int) truncates toward zero instead of
 *              rounding; (0.1+0.2)*10 catches whether the fraction digits get through the chain
 *              at all. The whole chain is the own one (qcpp, qcir, qir68k, qr68k, ql68k), and
 *              the arithmetic is done by the target system's F-line trap: the 68030 has no FPU.
 *              Prints "ok <case>" or "WRONG <case>" per check and finally
 *              "double68k done: <n> of 85 wrong".
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-16| 0.10| Initial version                                                          | afoe
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

extern int printf(char*, ...);

double g;
/* Initializers of global doubles: the value is a bit pattern in the data -- on the 68k
   big-endian, two dc.l, high word first. Only the real machine shows whether the order is
   right: in the VM oracle Python assembles the double itself. */
double gi = 4.5;
double gneg = -2.5;
double gpi = 3.14159;
double gint = 5;
/* exponent notation, also in a global initializer */
double gexp = 1.5e3;
double gexpneg = 2.5E-2;
/* initializer list: one GINITD per element, bit pattern in the data */
double gtab[3] = {1.5, -2.5, 0.25};
double gtab2[4] = {1.0, 2.0};

/*-------------------------------------------------------------------------------------------------
 * Function:    check
 * Description: Compare a result with its expected value and print "ok <name>" or "WRONG <name>".
 * Parameter:   name                                  description of the case
 *              actual                                computed value
 *              expected                              expected value
 * Return:      0 if equal, 1 otherwise
 *-------------------------------------------------------------------------------------------------
 */
int check(char* name, int actual, int expected)
{
	if (actual == expected) {
		printf("ok %s\n", name);
		return 0;
	}
	printf("WRONG %s\n", name);
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_param
 * Description: double parameter.
 * Parameter:   x                                     value
 * Return:      (int)(x * 10)
 *-------------------------------------------------------------------------------------------------
 */
int d_param(double x)
{
	return (int)(x * 10.0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_two
 * Description: Two double parameters.
 * Parameter:   a, b                                  values
 * Return:      (int)((a + b) * 10)
 *-------------------------------------------------------------------------------------------------
 */
int d_two(double a, double b)
{
	return (int)((a + b) * 10.0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_mixed
 * Description: double and int parameter.
 * Parameter:   a                                     double value
 *              b                                     int value
 * Return:      (int)(a * 10) + b
 *-------------------------------------------------------------------------------------------------
 */
int d_mixed(double a, int b)
{
	return (int)(a * 10.0) + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_write
 * Description: Writes to its double parameter.
 * Parameter:   x                                     value
 * Return:      (int)((x + 1) * 10)
 *-------------------------------------------------------------------------------------------------
 */
int d_write(double x)
{
	x = x + 1.0;
	return (int)(x * 10.0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_ret
 * Description: double as return value.
 * Parameter:   none
 * Return:      3.5
 *-------------------------------------------------------------------------------------------------
 */
double d_ret()
{
	return 3.5;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_double
 * Description: double in and out.
 * Parameter:   x                                     value
 * Return:      x * 2
 *-------------------------------------------------------------------------------------------------
 */
double d_double(double x)
{
	return x * 2.0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_sum
 * Description: Sum of two doubles.
 * Parameter:   a, b                                  values
 * Return:      a + b
 *-------------------------------------------------------------------------------------------------
 */
double d_sum(double a, double b)
{
	return a + b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_fact
 * Description: Recursive factorial on double.
 * Parameter:   x                                     value
 * Return:      x!
 *-------------------------------------------------------------------------------------------------
 */
double d_fact(double x)
{
	if (x < 1.5) return 1.0;
	return x * d_fact(x - 1.0);
}

/* Structs with a double field. The VM oracle cannot model the MIXED case: it keeps a block as
   a list of typed cells and computes the index as offset/size -- a double at offset 4 cannot be
   told from an int there. On the target exactly this layout is right: the reference compiler
   aligns double to TWO bytes (68k word alignment), and QCC agrees. So it is checked here on
   real hardware -- the only place where it can show. */
struct DblOnly { double d; };
struct IntDbl  { int n; double d; };
struct DblInt  { double d; int n; };

/*-------------------------------------------------------------------------------------------------
 * Function:    s_take
 * Description: struct with a double as parameter.
 * Parameter:   s                                     struct
 * Return:      (int)(s.d * 10)
 *-------------------------------------------------------------------------------------------------
 */
int s_take(struct DblOnly s)
{
	return (int)(s.d * 10.0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    s_give
 * Description: struct with a double as return value.
 * Parameter:   none
 * Return:      struct with d = 3.5
 *-------------------------------------------------------------------------------------------------
 */
struct DblOnly s_give()
{
	struct DblOnly s;
	s.d = 3.5;
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_ptr
 * Description: Read a double through a pointer.
 * Parameter:   p                                     pointer to double
 * Return:      (int)(*p * 10)
 *-------------------------------------------------------------------------------------------------
 */
int d_ptr(double* p)
{
	return (int)((*p) * 10.0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    d_set
 * Description: Write 9.5 through a pointer.
 * Parameter:   p                                     pointer to double
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
void d_set(double* p)
{
	*p = 9.5;
}

struct FS { float x; int n; };
float gfloat;
float gfinit = 2.5;

/* float helpers: local, parameter, return, struct field, array and pointer */
static float ffLocal(void)   { float f; f = 1.5; return f; }
static float ffParam(float x) { return x * 2.0; }
static float ffReturn(void)  { return 3.5; }
static float ffStruct(void)  { struct FS s; s.x = 6.5; s.n = 1; return s.x; }
static float ffArray(void)   { float a[3]; a[1] = 7.5; return a[1]; }
static float ffPointer(void) { float f; float *p; f = 8.5; p = &f; return *p; }

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run all double/float checks and print the summary line.
 * Parameter:   none
 * Return:      0
 *-------------------------------------------------------------------------------------------------
 */
int main()
{
	double a;
	double* dp;
	double b;
	double s;
	int i;
	int bad;

	bad = 0;

	a = 1.5;
	b = 2.5;
	bad = bad + check("1.5*2.5=3.75 -> 3", (int)(a * b), 3);
	bad = bad + check("1.5+2.5=4", (int)(a + b), 4);
	bad = bad + check("2.5-1.5=1", (int)(b - a), 1);

	a = 7.0;
	b = 2.0;
	bad = bad + check("7.0/2.0=3.5 -> 3", (int)(a / b), 3);

	a = -2.5;
	bad = bad + check("(int)-2.5 = -2, not -3", (int)a, -2);

	a = 0.1;
	b = 0.2;
	s = a + b;
	bad = bad + check("(0.1+0.2)*10 -> 3", (int)(s * 10.0), 3);

	a = 1.5;
	b = 2.5;
	if (a < b) bad = bad + check("1.5 < 2.5", 1, 1);
	else bad = bad + check("1.5 < 2.5", 0, 1);
	if (b > a) bad = bad + check("2.5 > 1.5", 1, 1);
	else bad = bad + check("2.5 > 1.5", 0, 1);
	if (a == 1.5) bad = bad + check("1.5 == 1.5", 1, 1);
	else bad = bad + check("1.5 == 1.5", 0, 1);

	/* global variable */
	g = 3.75;
	bad = bad + check("global double", (int)g, 3);

	/* across a loop -- the value has to survive in the frame */
	s = 0.0;
	i = 0;
	while (i < 4) {
		s = s + 1.5;
		i = i + 1;
	}
	bad = bad + check("1.5 added four times = 6", (int)s, 6);

	/* conversion in both directions */
	i = 7;
	a = (double)i;
	a = a * 0.5;
	bad = bad + check("(double)7 * 0.5 -> 3", (int)a, 3);

	/* MIXED WITH INTEGERS. Both positions, because the left operand is already below the right
	   one when emitting: once I2D, once I2DUNDER. The cases with "-" and "/" are not
	   commutative -- a swapped conversion shows there. */
	a = 1.5;
	bad = bad + check("a+1 = 2.5 -> 2", (int)(a + 1), 2);
	bad = bad + check("1+a = 2.5 -> 2", (int)(1 + a), 2);
	a = 8.0;
	bad = bad + check("a-10 = -2", (int)(a - 10), -2);
	bad = bad + check("10-a = 2", (int)(10 - a), 2);
	bad = bad + check("32/a = 4", (int)(32 / a), 4);
	bad = bad + check("a*4 = 32", (int)(a * 4), 32);
	if (a > 7) bad = bad + check("8.0 > 7", 1, 1);
	else bad = bad + check("8.0 > 7", 0, 1);

	/* assignment converts, in both directions */
	a = 5;
	bad = bad + check("double a = 5", (int)a, 5);
	i = 0;
	i = 2.9;
	bad = bad + check("int i = 2.9 -> 2", i, 2);

	/* ++/-- ON double. The bug behind it: 'd' fell into the char fallback branch of the
	   front end (LOADC/STOREC) and the increment had NO EFFECT -- without any message. The
	   expected values use *10 so the fraction digit is checked too: a plain (int)a would
	   still have matched the wrong result. On the 68030 this counts twice, because the F-line
	   trap computes with 80 bits, not Python's 64 -- the VM oracle alone is not enough. */
	a = 1.5;
	a++;
	bad = bad + check("a++ on 1.5 -> 2.5", (int)(a * 10.0), 25);
	a = 1.5;
	++a;
	bad = bad + check("++a on 1.5 -> 2.5", (int)(a * 10.0), 25);
	a = 5.5;
	a--;
	bad = bad + check("a-- on 5.5 -> 4.5", (int)(a * 10.0), 45);

	/* postfix yields the OLD, prefix the NEW value -- without these two cases the
	   choreography is unchecked. */
	a = 1.5;
	b = a++;
	bad = bad + check("b = a++ yields old (1.5)", (int)(b * 10.0), 15);
	a = 1.5;
	b = ++a;
	bad = bad + check("b = ++a yields new (2.5)", (int)(b * 10.0), 25);

	/* global: LOADGD/STOREGD is an emission point of its own */
	g = 1.5;
	g++;
	bad = bad + check("global g++ -> 2.5", (int)(g * 10.0), 25);

	/* Discarded as a STATEMENT, DDROP has to clear eight bytes, not DROP one slot -- the
	   stack only goes wrong when computing on. */
	a = 1.5;
	a++;
	a++;
	a++;
	b = a + 4.5;
	bad = bad + check("a++ three times, then +4.5 = 9.0", (int)(b * 10.0), 90);

	/* DOUBLE AT FUNCTION BOUNDARIES. Eight bytes do not fit into a parameter slot (fixed four
	   bytes in the frame), so the value goes through a global buffer and its address is
	   passed; the callee unpacks it into a local block on entry. On real hardware this counts
	   twice: the buffer lives in the -remotedata vsect and the F-line trap does the math. */
	bad = bad + check("f(double) accepts 3.5", d_param(3.5), 35);
	bad = bad + check("two double parameters", d_two(1.5, 2.5), 40);
	bad = bad + check("double and int mixed", d_mixed(1.5, 7), 22);
	bad = bad + check("int argument is converted", d_param(3), 30);
	bad = bad + check("parameter is writable", d_write(3.5), 45);
	a = d_ret();
	bad = bad + check("double as return value", (int)(a * 10.0), 35);
	a = d_double(1.25);
	bad = bad + check("double in and out", (int)(a * 10.0), 25);
	a = d_double(d_double(1.25));
	bad = bad + check("nested f(f(x))", (int)(a * 10.0), 50);
	/* One buffer per CALL SITE: otherwise evaluating the second argument would overwrite the
	   first one already stored. */
	a = d_sum(1.0, d_double(2.0));
	bad = bad + check("f(1.0, g(2.0)) without collision", (int)(a * 10.0), 50);
	/* recursion only works because the callee copies on entry */
	a = d_fact(4.0);
	bad = bad + check("recursion 4*3*2*1", (int)a, 24);

	/* COMPOUND ASSIGNMENT (C89 3.3.16.2) */
	a = 1.5;
	a += 2.0;
	bad = bad + check("a += 2.0", (int)(a * 10.0), 35);
	a = 9.0;
	a /= 2.0;
	bad = bad + check("a /= 2.0", (int)(a * 10.0), 45);
	a = 1.5;
	a *= 4;
	bad = bad + check("a *= 4 (int on the right)", (int)(a * 10.0), 60);
	i = 7;
	i += 1.5;
	bad = bad + check("int i += 1.5 -> 8", i, 8);

	bad = bad + check("global initializer 4.5", (int)(gi * 10.0), 45);
	bad = bad + check("global initializer -2.5", (int)(gneg * 10.0), -25);
	bad = bad + check("global initializer 3.14159", (int)(gpi * 100.0), 314);
	bad = bad + check("global initializer 5 (integer)", (int)(gint * 10.0), 50);
	/* it stays writable */
	gi = gi + 1.0;
	bad = bad + check("initialized global is writable", (int)(gi * 10.0), 55);

	/* EXPONENT NOTATION. It failed in the lexer, not in the converter -- "TOKEN floatLit" was
	   missing, and "1e2" fell apart into a number and an ident token. The form WITH a sign
	   ("1e-2") already worked before; both belong into the test. */
	a = 1e2;
	bad = bad + check("1e2 = 100", (int)a, 100);
	a = 1.5e3;
	bad = bad + check("1.5e3 = 1500", (int)a, 1500);
	a = 5e-1;
	bad = bad + check("5e-1 = 0.5", (int)(a * 10.0), 5);
	a = 2.5E-2;
	bad = bad + check("2.5E-2 = 0.025", (int)(a * 1000.0), 25);
	bad = bad + check("global init 1.5e3", (int)gexp, 1500);
	bad = bad + check("global init 2.5E-2", (int)(gexpneg * 1000.0), 25);

	/* POINTER TO A LOCAL double. "&a" yielded the SLOT address instead of the block's -- the
	   pointer pointed nowhere, without a message. On real hardware this counts twice: the
	   frame is a real frame, and a wrong address hits foreign data instead of a Python list. */
	a = 1.5;
	dp = &a;
	bad = bad + check("*p reads 1.5", (int)((*dp) * 10.0), 15);
	*dp = 2.5;
	bad = bad + check("*p = 2.5 writes through", (int)(a * 10.0), 25);
	bad = bad + check("f(&a) takes the pointer", d_ptr(&a), 25);
	d_set(&a);
	bad = bad + check("callee writes back", (int)(a * 10.0), 95);
	gi = 1.5;
	dp = &gi;
	bad = bad + check("pointer to global double", (int)((*dp) * 10.0), 15);

	{
		struct DblOnly s1;
		struct DblOnly s2;
		struct IntDbl m1;
		struct IntDbl m2;
		struct DblInt r1;

		s1.d = 1.5;
		s2 = s1;
		bad = bad + check("struct{double} copy", (int)(s2.d * 10.0), 15);
		bad = bad + check("struct{double} as parameter", s_take(s1), 15);
		s2 = s_give();
		bad = bad + check("struct{double} as return value", (int)(s2.d * 10.0), 35);

		/* the mixed case -- the double is at offset 4 */
		m1.n = 7;
		m1.d = 2.5;
		bad = bad + check("struct{int,double} read", m1.n * 100 + (int)(m1.d * 10.0), 725);
		m2 = m1;
		bad = bad + check("struct{int,double} copy", m2.n * 100 + (int)(m2.d * 10.0), 725);
		r1.d = 1.5;
		r1.n = 9;
		bad = bad + check("struct{double,int} read", r1.n * 100 + (int)(r1.d * 10.0), 915);
		bad = bad + check("sizeof struct{int,double}", (int)sizeof(struct IntDbl), 12);
	}

	/* ARRAYS OF double: LOADIDX/STOREIDX only knew i/p/h/c/b and stopped with "unknown array
	   type" -- "double a[3];" could not be compiled for ANY real target, only in the VM
	   oracle. */
	{
		double arr[3];
		int i;
		double s;

		arr[1] = 2.5;
		bad = bad + check("double array write/read", (int)(arr[1] * 10.0), 25);
		for (i = 0; i < 3; i = i + 1) arr[i] = i * 1.5;
		s = 0.0;
		for (i = 0; i < 3; i = i + 1) s = s + arr[i];
		bad = bad + check("double array fill and sum", (int)(s * 10.0), 45);

		/* ++/-- through the three ADDRESS FORMS. With postfix the old value has to stay as the
		   result below the address -- hence the new opcode DSWAP, which on the 68k swaps
		   eight bytes with a long word. */
		{
			struct DblOnly q;
			double x;
			double* xp;
			double b;

			q.d = 1.5;
			b = q.d++;
			bad = bad + check("b = s.d++ yields old", (int)(b * 10.0), 15);
			bad = bad + check("s.d++ has incremented", (int)(q.d * 10.0), 25);
			b = ++q.d;
			bad = bad + check("b = ++s.d yields new", (int)(b * 10.0), 35);

			arr[0] = 1.5;
			b = arr[0]++;
			bad = bad + check("b = a[0]++ yields old", (int)(b * 10.0), 15);
			bad = bad + check("a[0]++ has incremented", (int)(arr[0] * 10.0), 25);
			arr[0] = 5.5;
			b = arr[0]--;
			bad = bad + check("b = a[0]-- yields old", (int)(b * 10.0), 55);

			x = 1.5;
			xp = &x;
			b = (*xp)++;
			bad = bad + check("b = (*p)++ yields old", (int)(b * 10.0), 15);
			bad = bad + check("(*p)++ has incremented", (int)(x * 10.0), 25);
		}
	}

	/* --- float ---------------------------------------------------------------------------
	   float gets the same type as double (C89 6.2.1.2 allows that). On real hardware what
	   counts is that FPU passing of parameters and return values, the struct field and the
	   global initializer (GINITD) work with the keyword "float" JUST AS with "double" -- a
	   front end that passes the type on only halfway shows exactly at these points, not in a
	   local computation. */
	gfloat = 4.5;
	bad = bad + check("float local", (int)(ffLocal() * 10.0), 15);
	bad = bad + check("float as parameter", (int)(ffParam(2.5) * 10.0), 50);
	bad = bad + check("float as return value", (int)(ffReturn() * 10.0), 35);
	bad = bad + check("float global", (int)(gfloat * 10.0), 45);
	bad = bad + check("float global with initializer", (int)(gfinit * 10.0), 25);
	bad = bad + check("float in a struct", (int)(ffStruct() * 10.0), 65);
	bad = bad + check("float array local", (int)(ffArray() * 10.0), 75);
	bad = bad + check("float through a pointer", (int)(ffPointer() * 10.0), 85);

	bad = bad + check("array initializer list", (int)((gtab[0] + gtab[1] + gtab[2]) * 100.0), -75);
	bad = bad + check("list shorter than array -> rest zero", (int)((gtab2[0] + gtab2[1] + gtab2[2] + gtab2[3]) * 10.0), 30);

	printf("double68k done: %d of 85 wrong\n", bad);
	return 0;
}
