/*-------------------------------------------------------------------------------------------------
 * File:        regabi_interop_qcc.c
 *
 * Description: QCC half of the register convention compatibility test (PLAN_REGISTER_ABI step 6).
 *              Built with qcc, linked together with regabi_interop_ref.c (built with the
 *              reference C compiler) and qclib, run on the 68030 target by
 *              tests/test_regabi_interop.sh. main calls the reference half in every way the
 *              convention allows today and prints one line "<id>:<value>" per case; the script
 *              compares the values. The end marker "interop done" shows that the program ran
 *              to its end.
 * Owner:       cla / afoe
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version (register convention step 6)                             | ada
 * 26-12-06| 0.11| Built with qcc alone, the register convention is its only mode           | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>

#define QCC_DIGIT       10      /* weight step of the argument order checks */
#define KEEP_LOOPS      12      /* loop count of ref_keep_regs */

typedef int (*binop_t)(int, int);
typedef int (*unop_t)(int);

/* functions and globals of the reference half */
extern int ref_args1(int a);
extern int ref_args2(int a, int b);
extern int ref_args3(int a, int b, int c);
extern int ref_args4(int a, int b, int c, int d);
extern int ref_args5(int a, int b, int c, int d, int e);
extern int ref_args6(int a, int b, int c, int d, int e, int f);
extern long ref_long3(long a, long b, long c);
extern char *ref_ptr_mix(char *p, int a, int *q, int b, char *r, int c);
extern int ref_vsum(int n, ...);
extern int ref_vmix(const char *fmt, ...);
extern double ref_dpass(int a, double x, int b);
extern int ref_dhi(double x);
extern int ref_dlo(double x);
extern double ref_dscale(double x, int k, double y);
extern int ref_mul(int a, int b);
extern binop_t ref_pick(int which);
extern int ref_apply(binop_t fn, int a, int b);
extern int ref_call_qargs(int k);
extern int ref_call_qptr(void);
extern int ref_call_qvar(int which);
extern int ref_keep_regs(binop_t fn, int n);
extern int ref_call_hook(int x);
extern unop_t ref_get_qcc(void);
extern void ref_set_hook(unop_t fn);
extern int ref_globals(int *shared, int add);
extern int *ref_counter_addr(void);
extern int ref_printf_lib(char *out, int a, const char *s);

int qcc_shared = 1234;                  /* read and changed by the reference half */
static int qcc_calls;                   /* number of callback calls */

/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_args1 .. qcc_args6
 * Description: Argument order checks for calls from the reference half (same weights as
 *              ref_args<k>: qcc_args6(1,2,3,4,5,6) = 654321).
 * Parameter:   int a .. f                           arguments
 * Return:      int                                  weighted sum
 *-------------------------------------------------------------------------------------------------
 */
int qcc_args1(int a) { return a; }
int qcc_args2(int a, int b) { return a + b * QCC_DIGIT; }
int qcc_args3(int a, int b, int c) { return a + b * QCC_DIGIT + c * 100; }
int qcc_args4(int a, int b, int c, int d) { return a + b * QCC_DIGIT + c * 100 + d * 1000; }
int qcc_args5(int a, int b, int c, int d, int e)
{
	return a + b * QCC_DIGIT + c * 100 + d * 1000 + e * 10000;
}
int qcc_args6(int a, int b, int c, int d, int e, int f)
{
	return a + b * QCC_DIGIT + c * 100 + d * 1000 + e * 10000 + f * 100000;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_ptr_mix
 * Description: Six mixed pointer and int arguments, called from the reference half.
 * Parameter:   char *p, int a, int *q, int b, char *r, int c
 * Return:      char *                               p + a + *q + b + (r[0] - '0') + c
 *-------------------------------------------------------------------------------------------------
 */
char *qcc_ptr_mix(char *p, int a, int *q, int b, char *r, int c)
{
	return p + a + *q + b + (r[0] - '0') + c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_vsum
 * Description: Variadic function called from the reference half: n int values, each one a digit.
 * Parameter:   int n                                number of values
 *              ...                                  int values
 * Return:      int                                  the values as decimal digits
 *-------------------------------------------------------------------------------------------------
 */
int qcc_vsum(int n, ...)
{
	va_list ap;
	int s = 0;

	va_start(ap, n);
	while (n > 0) {
		s = s * QCC_DIGIT + va_arg(ap, int);
		n--;
	}
	va_end(ap);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_vfmt
 * Description: Variadic function with a format, called from the reference half: 'd' takes an
 *              int, 's' a string, 'p' an int pointer; all values are added and the sum is
 *              written to out with sprintf.
 * Parameter:   char *out                            result text
 *              const char *fmt                      one letter per value
 *              ...                                  values
 * Return:      int                                  sum
 *-------------------------------------------------------------------------------------------------
 */
int qcc_vfmt(char *out, const char *fmt, ...)
{
	va_list ap;
	int s = 0;
	int *ip;
	char *sp;

	va_start(ap, fmt);
	while (*fmt != '\0') {
		if (*fmt == 'd') {
			s = s + va_arg(ap, int);
		} else if (*fmt == 's') {
			sp = va_arg(ap, char *);
			s = s + 100 * (int)strlen(sp);
		} else if (*fmt == 'p') {
			ip = va_arg(ap, int *);
			s = s + *ip;
		} else {
			s = -1;
		}
		fmt++;
	}
	va_end(ap);
	sprintf(out, "%d", s);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_twice
 * Description: Simple callback: 2 * x.
 * Parameter:   int x                                value
 * Return:      int                                  2 * x
 *-------------------------------------------------------------------------------------------------
 */
int qcc_twice(int x)
{
	return 2 * x;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_diff
 * Description: Callback with two arguments (static: handed out only as a pointer).
 * Parameter:   int a, int b                         values
 * Return:      int                                  a * 100 - b
 *-------------------------------------------------------------------------------------------------
 */
static int qcc_diff(int a, int b)
{
	return a * 100 - b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_busy
 * Description: Callback for ref_keep_regs that uses many registers itself: an expression with
 *              many temporaries and a library call (sprintf/strlen), so that a register the
 *              callee does not restore would change the caller's live values.
 * Parameter:   int i                                loop index
 *              int a                                live value of the caller
 * Return:      int                                  value derived from both
 *-------------------------------------------------------------------------------------------------
 */
static int qcc_busy(int i, int a)
{
	char buf[32];
	int x;
	int y;
	int z;

	qcc_calls++;
	x = i * 7 + (a & 255);
	y = (x ^ 0x5A) + (i << 3) - (a >> 4);
	z = x * 3 - y + (i % 5) * (a % 7);
	sprintf(buf, "%d:%d:%d", x, y, z);
	return (int)strlen(buf) + (z & 1023);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    show
 * Description: Prints one result line "<id>:<value>".
 * Parameter:   int id                               case number
 *              long v                               value
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void show(int id, long v)
{
	printf("%d:%ld\n", id, v);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Runs all cases in order and prints the end marker.
 * Parameter:   none
 * Return:      int                                  0
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
	char buf[64];
	char *p;
	int v;
	int w;
	int *rc;
	binop_t bf;
	unop_t uf;
	double d;

	printf("interop start\n");

	/* 1. QCC calls the reference half: 1 .. 6 int arguments */
	show(1, ref_args1(1));
	show(2, ref_args2(1, 2));
	show(3, ref_args3(1, 2, 3));
	show(4, ref_args4(1, 2, 3, 4));
	show(5, ref_args5(1, 2, 3, 4, 5));
	show(6, ref_args6(1, 2, 3, 4, 5, 6));
	show(7, ref_long3(100000L, 1L, 23L));

	/* pointer arguments and pointer result */
	v = 7;
	p = ref_ptr_mix(buf, 1, &v, 3, "5", 11);
	show(8, (long)(p - buf));

	/* variadic reference functions: fixed parameter in d0, all "..." values on the stack */
	show(9, ref_vsum(1, 7));
	show(10, ref_vsum(6, 1, 2, 3, 4, 5, 6));
	v = 40;
	show(11, ref_vmix("dsdp", 3, "hello", 4, &v));

	/* double: QCC calls into the reference half (external call, real 8-byte values) */
	rc = ref_counter_addr();
	*rc = 0;
	d = 2.5;
	show(12, ref_dhi(d));
	show(13, ref_dlo(0.1));
	d = ref_dpass(5, 6.25, 6);
	show(14, (long)(d * 100.0));
	show(15, *rc);
	d = ref_dscale(1.5, 4, 0.25);
	show(16, (long)(d * 100.0));
	show(17, ref_vmix("fdf", 1.5, 2, 0.5));

	/* 2. the reference half calls QCC functions: 1 .. 6 arguments */
	show(21, ref_call_qargs(1));
	show(22, ref_call_qargs(2));
	show(23, ref_call_qargs(3));
	show(24, ref_call_qargs(4));
	show(25, ref_call_qargs(5));
	show(26, ref_call_qargs(6));
	show(27, ref_call_qptr());

	/* variadic QCC functions called from reference code */
	show(28, ref_call_qvar(0));
	show(29, ref_call_qvar(1));

	/* callback: register keeping in the reference caller */
	qcc_calls = 0;
	show(30, ref_keep_regs(qcc_busy, KEEP_LOOPS));
	show(31, qcc_calls);

	/* function pointers in both directions */
	show(32, ref_apply(qcc_diff, 5, 3));
	bf = ref_pick(0);
	show(33, bf(10, 4));
	bf = ref_pick(1);
	show(34, bf(6, 7));
	bf = ref_mul;
	show(35, ref_apply(bf, 8, 9));
	ref_set_hook(qcc_twice);
	show(36, ref_call_hook(21));
	uf = ref_get_qcc();
	show(37, uf(50));

	/* data of both halves through pointers */
	*rc = 100;
	w = ref_globals(&qcc_shared, 17);
	show(38, w);
	show(39, qcc_shared);
	show(40, *rc);

	/* library call from the reference half (variadic sprintf of qclib) */
	v = ref_printf_lib(buf, 255, "ok");
	printf("41:%s\n", buf);
	show(42, v);

	printf("interop done\n");
	return 0;
}
