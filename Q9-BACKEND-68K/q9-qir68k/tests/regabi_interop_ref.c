/*-------------------------------------------------------------------------------------------------
 * File:        regabi_interop_ref.c
 *
 * Description: Reference half of the register convention compatibility test (PLAN_REGISTER_ABI
 *              step 6). Compiled with the reference C compiler (tools/q9xcc, no stack check),
 *              linked together with regabi_interop_qcc.c (built with qcc) and run on
 *              the 68030 target by tests/test_regabi_interop.sh. Every function here either is
 *              called by the QCC half or calls into it. The file uses no header of the
 *              reference tool chain except <stdarg.h>, and no library function except
 *              sprintf, which comes from qclib.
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
 * 26-12-06| 0.11| The QCC half is built with qcc alone (register convention only mode)    | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdarg.h>

#define REF_TAB_LEN     16      /* entries of ref_tab */
#define REF_DIGIT       10      /* weight step of the argument order checks */

/* functions of the QCC half (register convention) */
extern int qcc_args1(int a);
extern int qcc_args2(int a, int b);
extern int qcc_args3(int a, int b, int c);
extern int qcc_args4(int a, int b, int c, int d);
extern int qcc_args5(int a, int b, int c, int d, int e);
extern int qcc_args6(int a, int b, int c, int d, int e, int f);
extern char *qcc_ptr_mix(char *p, int a, int *q, int b, char *r, int c);
extern int qcc_vsum(int n, ...);
extern int qcc_vfmt(char *out, const char *fmt, ...);
extern int qcc_twice(int x);

/* library function of qclib, declared here with its prototype only */
extern int sprintf(char *out, const char *fmt, ...);

int ref_counter;                        /* global of the reference half (static storage, a6) */
static int (*ref_hook)(int);            /* function pointer set by the QCC half */
int ref_tab[REF_TAB_LEN] = { 3, 1, 4, 1, 5, 9, 2, 6, 5, 3, 5, 8, 9, 7, 9, 3 };

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_args1 .. ref_args6
 * Description: Argument order checks: every argument gets its own decimal digit, so a swapped or
 *              lost argument shows in the result (ref_args6(1,2,3,4,5,6) = 654321).
 * Parameter:   int a .. f                           arguments
 * Return:      int                                  weighted sum
 *-------------------------------------------------------------------------------------------------
 */
int ref_args1(int a) { return a; }
int ref_args2(int a, int b) { return a + b * REF_DIGIT; }
int ref_args3(int a, int b, int c) { return ref_args2(a, b) + c * 100; }
int ref_args4(int a, int b, int c, int d) { return ref_args3(a, b, c) + d * 1000; }
int ref_args5(int a, int b, int c, int d, int e) { return ref_args4(a, b, c, d) + e * 10000; }
int ref_args6(int a, int b, int c, int d, int e, int f) { return ref_args5(a, b, c, d, e) + f * 100000; }

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_long3
 * Description: long arguments: the first two in d0/d1, the third on the stack.
 * Parameter:   long a, b, c                         values
 * Return:      long                                 a - b + c
 *-------------------------------------------------------------------------------------------------
 */
long ref_long3(long a, long b, long c) { return a - b + c; }

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_ptr_mix
 * Description: Six mixed pointer and int arguments; returns a pointer computed from all of them.
 * Parameter:   char *p, int a, int *q, int b, char *r, int c
 * Return:      char *                               p + a + *q + b + (r[0] - '0') + c
 *-------------------------------------------------------------------------------------------------
 */
char *ref_ptr_mix(char *p, int a, int *q, int b, char *r, int c)
{
	return p + a + *q + b + (r[0] - '0') + c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_strlen
 * Description: Length of a string (own loop, no library call).
 * Parameter:   const char *s                        string
 * Return:      int                                  length
 *-------------------------------------------------------------------------------------------------
 */
static int ref_strlen(const char *s)
{
	int n = 0;

	while (s[n] != '\0') {
		n++;
	}
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_vsum
 * Description: Variadic function: adds n int values of the "..." part.
 * Parameter:   int n                                number of values
 *              ...                                  int values
 * Return:      int                                  sum
 *-------------------------------------------------------------------------------------------------
 */
int ref_vsum(int n, ...)
{
	va_list ap;
	int s = 0;

	va_start(ap, n);
	while (n-- > 0) {
		s = s * REF_DIGIT + va_arg(ap, int);
	}
	va_end(ap);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_vmix
 * Description: Variadic function with a format: 'd' takes an int, 's' a string (adds its length
 *              times 100), 'p' an int pointer (adds the value it points to), 'f' a double (adds
 *              ten times its value). The fixed parameter and the first values stay apart.
 * Parameter:   const char *fmt                      one letter per value
 *              ...                                  values
 * Return:      int                                  combined value
 *-------------------------------------------------------------------------------------------------
 */
int ref_vmix(const char *fmt, ...)
{
	va_list ap;
	int s = 0;
	double d;

	va_start(ap, fmt);
	for (; *fmt != '\0'; fmt++) {
		switch (*fmt) {
		case 'd': s += va_arg(ap, int); break;
		case 's': s += 100 * ref_strlen(va_arg(ap, char *)); break;
		case 'p': s += *va_arg(ap, int *); break;
		case 'f': d = va_arg(ap, double); s += (int)(d * REF_DIGIT); break;
		default:  s = -1; break;
		}
	}
	va_end(ap);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_dpass / ref_dhi / ref_dlo
 * Description: double without arithmetic: ref_dpass returns its double argument (between two
 *              int arguments: x goes to the stack), ref_dhi/ref_dlo return the high/low long of
 *              the bit pattern (x in d0:d1).
 * Parameter:   int a, double x, int b
 * Return:      double / int
 *-------------------------------------------------------------------------------------------------
 */
double ref_dpass(int a, double x, int b) { ref_counter += a + b; return x; }
int ref_dhi(double x) { return ((int *)&x)[0]; }
int ref_dlo(double x) { return ((int *)&x)[1]; }

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_dscale
 * Description: double arithmetic in the reference half: x * k + y.
 * Parameter:   double x, int k, double y
 * Return:      double
 *-------------------------------------------------------------------------------------------------
 */
double ref_dscale(double x, int k, double y) { return x * k + y; }

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_sub / ref_mul / ref_pick
 * Description: Functions handed out as pointers; ref_pick returns one of them.
 * Parameter:   int which                            0: ref_sub, otherwise ref_mul
 * Return:      int (*)(int, int)
 *-------------------------------------------------------------------------------------------------
 */
static int ref_sub(int a, int b) { return a - b; }
int ref_mul(int a, int b) { return a * b; }
int (*ref_pick(int which))(int, int)
{
	return which == 0 ? ref_sub : ref_mul;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_apply
 * Description: Calls a function pointer handed in by the caller.
 * Parameter:   int (*fn)(int, int)                  function to call
 *              int a, int b                         arguments
 * Return:      int                                  fn(a, b) + 1
 *-------------------------------------------------------------------------------------------------
 */
int ref_apply(int (*fn)(int, int), int a, int b)
{
	return fn(a, b) + 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_call_qargs
 * Description: Calls qcc_args<k> with the arguments 1 .. k.
 * Parameter:   int k                                number of arguments (1 .. 6)
 * Return:      int                                  result of the QCC function, -1 for a bad k
 *-------------------------------------------------------------------------------------------------
 */
int ref_call_qargs(int k)
{
	switch (k) {
	case 1: return qcc_args1(1);
	case 2: return qcc_args2(1, 2);
	case 3: return qcc_args3(1, 2, 3);
	case 4: return qcc_args4(1, 2, 3, 4);
	case 5: return qcc_args5(1, 2, 3, 4, 5);
	case 6: return qcc_args6(1, 2, 3, 4, 5, 6);
	default: return -1;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_call_qptr
 * Description: Calls qcc_ptr_mix with six mixed arguments and returns the offset of its result.
 * Parameter:   none
 * Return:      int                                  result - base
 *-------------------------------------------------------------------------------------------------
 */
int ref_call_qptr(void)
{
	static char base[64];
	int v = 7;

	return (int)(qcc_ptr_mix(base, 1, &v, 3, "5", 11) - base);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_call_qvar
 * Description: Calls the variadic QCC functions: qcc_vsum with int values, qcc_vfmt with ints,
 *              strings and pointers.
 * Parameter:   int which                            0: qcc_vsum, 1: qcc_vfmt
 * Return:      int                                  result of the call
 *-------------------------------------------------------------------------------------------------
 */
int ref_call_qvar(int which)
{
	static char out[64];
	int v = 40;

	if (which == 0) {
		return qcc_vsum(5, 1, 2, 3, 4, 5);
	}
	return qcc_vfmt(out, "dspd", 9, "abc", &v, -2) * 1000 + (out[0] - '0');
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_keep_regs
 * Description: Register keeping across calls into the QCC half: many values stay live in
 *              registers (data and address registers) while fn is called in a loop. A callee
 *              that changes a register it must keep makes the result wrong.
 * Parameter:   int (*fn)(int, int)                  callback of the QCC half
 *              int n                                loop count (at most REF_TAB_LEN - 2)
 * Return:      int                                  combined value
 *-------------------------------------------------------------------------------------------------
 */
int ref_keep_regs(int (*fn)(int, int), int n)
{
	register int a = n + 1;
	register int b = n + 2;
	register int c = n + 3;
	register int d = n + 4;
	register int e = n + 5;
	register int f = n + 6;
	register int *p = ref_tab;
	register int *q = ref_tab + 1;
	register int *r = ref_tab + 2;
	int i;
	int acc = 0;

	for (i = 0; i < n; i++) {
		acc += fn(i, a);
		a += b;
		b ^= c;
		c += d;
		d -= e;
		e += f;
		f += *p + *q * 2 + *r * 3;
		p++;
		q++;
		r++;
	}
	return acc + a + b + c + d + e + f + (int)(p - ref_tab) + (int)(q - ref_tab) + (int)(r - ref_tab);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_set_hook
 * Description: Stores a function pointer of the QCC half in ref_hook (a global of this half).
 * Parameter:   int (*fn)(int)                       function to store
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
void ref_set_hook(int (*fn)(int))
{
	ref_hook = fn;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_call_hook
 * Description: Calls the function pointer the QCC half stored in ref_hook, and qcc_twice
 *              through a pointer taken here.
 * Parameter:   int x                                argument
 * Return:      int                                  ref_hook(x) * 1000 + (*qcc_twice)(x)
 *-------------------------------------------------------------------------------------------------
 */
int ref_call_hook(int x)
{
	int (*own)(int) = qcc_twice;

	return ref_hook(x) * 1000 + own(x);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_get_qcc
 * Description: Returns a pointer to a QCC function, taken in the reference half.
 * Parameter:   none
 * Return:      int (*)(int)                         qcc_twice
 *-------------------------------------------------------------------------------------------------
 */
int (*ref_get_qcc(void))(int)
{
	return qcc_twice;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_globals
 * Description: Data of both halves through pointers (a global of one half cannot be named
 *              in the other one yet, see the test script): reads and changes a global of the
 *              QCC half and adds to ref_counter.
 * Parameter:   int *shared                          global of the QCC half
 *              int add                              value added to ref_counter and *shared
 * Return:      int                                  old value of *shared
 *-------------------------------------------------------------------------------------------------
 */
int ref_globals(int *shared, int add)
{
	int old = *shared;

	ref_counter += add;
	*shared += add;
	return old;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_counter_addr
 * Description: Address of ref_counter (static storage of this half) for the QCC half.
 * Parameter:   none
 * Return:      int *                                &ref_counter
 *-------------------------------------------------------------------------------------------------
 */
int *ref_counter_addr(void)
{
	return &ref_counter;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ref_printf_lib
 * Description: Calls the variadic library function sprintf of qclib from reference code.
 * Parameter:   char *out                            result buffer
 *              int a                                number
 *              const char *s                        string
 * Return:      int                                  result of sprintf
 *-------------------------------------------------------------------------------------------------
 */
int ref_printf_lib(char *out, int a, const char *s)
{
	return sprintf(out, "%d-%s-%x-%c", a, s, a, 'z');
}
