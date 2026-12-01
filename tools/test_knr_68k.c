/*-------------------------------------------------------------------------------------------------
 * File:        test_knr_68k.c
 *
 * Description: K&R function definitions (C89 6.7.1) on the REAL 68k target, run by
 *              tools/test_knr_68k.sh.
 *              Why in addition to Q9-PARSEC/runtests.sh: the host VM qccvm.py models memory as
 *              typed cells, not as bytes. A K&R parameter gets its type in tc_krend AFTERWARDS
 *              (from the declaration behind the parenthesis) -- a wrong WIDTH (char/short read
 *              as 4 bytes) or a wrong byte order therefore goes unnoticed in the VM. On the
 *              big-endian 68030 it shows at once.
 *              The cases are chosen so that a plausible error yields a DIFFERENT value and not
 *              the same one by chance: declarations in swapped order, mixed type widths in one
 *              list, negative values (sign extension), and an ANSI twin as direct comparison.
 *              Output format: one "<id>:<value>" line per case; the id is printed BEFORE the
 *              case, so a crash can be located at the last marker instead of showing up only as
 *              a missing line. The last line "knr done" tells the emulator script that the
 *              program has finished.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-17| 0.10| Initial version                                                          | afoe
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/*-------------------------------------------------------------------------------------------------
 * Function:    mark
 * Description: Print the id of a case and the separator ':'.
 * Parameter:   id                                    case number
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void mark(int id) { putint(id); putchar(58); }

/*-------------------------------------------------------------------------------------------------
 * Function:    val
 * Description: Print the value of a case and end the line.
 * Parameter:   v                                     value
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void val(int v)   { putint(v); putchar(10); }

/*-------------------------------------------------------------------------------------------------
 * Function:    say
 * Description: Print a text and end the line (for the end marker).
 * Parameter:   s                                     text
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void say(char *s)
{
	while (*s) {
		putchar(*s);
		s = s + 1;
	}
	putchar(10);
}

struct P { int x; int y; };

/* --- plain basic form --- */
int kadd(a, b)
int a;
int b;
{
	return a + b;
}

/* --- several declarators in ONE declaration --- */
int kmul(a, b)
int a, b;
{
	return a * b;
}

/* --- declarations in a DIFFERENT order than the parenthesis.
       An emitter that blindly allocates in declaration order computes
       7-30 = -23 here instead of 30-7 = 23. --- */
int ksub(a, b)
int b;
int a;
{
	return a - b;
}

/* --- mixed widths, order swapped as well.
       A wrong width or a wrong assignment gives a different value. --- */
int kmix(c, s, i)
short s;
int i;
char c;
{
	return (int)c * 100 + (int)s * 10 + i;
}

/* --- narrow types with a negative value. MEASURED (2026-09-16): QCC does NOT
       sign-extend here -- "(int)c" on a char parameter with -3 yields 253, not
       -3. That is a PRE-EXISTING, general defect: the ANSI twin aneg yields
       exactly the same. Therefore there is deliberately NO absolute expected
       value here (it would freeze a foreign error as K&R expectation), but the
       DIFFERENCE against ANSI. It must be 0: whatever QCC does with narrow
       types, through K&R it must do the same as through ANSI. If the defect is
       fixed later, this test stays green -- it checks equality, not the
       behavior. */
int kneg(c, s)
char c;
short s;
{
	return (int)c + (int)s;
}
int aneg(char c, short s) { return (int)c + (int)s; }

/* --- unsigned char, also checked against the ANSI twin --- */
int kuc(u)
unsigned char u;
{
	return (int)u;
}
int auc(unsigned char u) { return (int)u; }

/* --- pointer --- */
int klen(s)
char *s;
{
	int n;
	n = 0;
	while (*s) { n = n + 1; s = s + 1; }
	return n;
}

/* --- array notation is a pointer --- */
int kidx(b)
char b[];
{
	return b[1];
}

/* --- pointer to struct --- */
int kptr(p)
struct P *p;
{
	return p->x + p->y;
}

/* --- struct by value --- */
int kval(p)
struct P p;
{
	return p.x * 10 + p.y;
}

/* --- double as K&R parameter, with an ANSI twin for comparison --- */
int kdbl(d)
double d;
{
	return (int)(d * 4.0);
}
int adbl(double d) { return (int)(d * 4.0); }

/* --- a name WITHOUT declaration is implicitly int in C89 --- */
int kimp(a, b)
int a;
{
	return a + b;
}

/* --- recursion through a K&R function --- */
int kfak(n)
int n;
{
	if (n < 2) return 1;
	return n * kfak(n - 1);
}

/* --- K&R calls ANSI and vice versa --- */
int ansi3(int v) { return v * 3; }
int kcall(v)
int v;
{
	return ansi3(v) + 1;
}

/* --- void return as K&R --- */
static int gsum;
void kvoid(a)
int a;
{
	gsum = gsum + a;
}

/* --- unsigned int --- */
int kuns(u)
unsigned int u;
{
	return (int)(u / 2);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run all cases and print one "<id>:<value>" line per case, then the end marker.
 * Parameter:   none
 * Return:      0
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
	struct P s;
	char buf[4];

	s.x = 3; s.y = 4;
	buf[0] = 120; buf[1] = 121; buf[2] = 0;

	/* 1  basic form */
	mark(1);  val(kadd(3, 4));
	/* 2  several declarators in one line */
	mark(2);  val(kmul(6, 7));
	/* 3  declarations swapped -- the actual guard */
	mark(3);  val(ksub(30, 7));
	/* 4  mixed widths, swapped */
	mark(4);  val(kmix(5, 6, 7));
	/* 5  narrow types negative: K&R MUST behave like ANSI -> difference 0 */
	mark(5);  val(kneg(-3, -4) - aneg(-3, -4));
	/* 6  unsigned char: also equal to ANSI */
	mark(6);  val(kuc(200) - auc(200));
	/* 7  pointer */
	mark(7);  val(klen("hello"));
	/* 8  array notation */
	mark(8);  val(kidx(buf));
	/* 9  pointer to struct */
	mark(9);  val(kptr(&s));
	/* 10 struct by value */
	mark(10); val(kval(s));
	/* 11 double as K&R */
	mark(11); val(kdbl(1.5));
	/* 12 the same value through ANSI -- must be identical */
	mark(12); val(adbl(1.5));
	/* 13 implicitly int */
	mark(13); val(kimp(40, 2));
	/* 14 recursion */
	mark(14); val(kfak(5));
	/* 15 K&R calls ANSI */
	mark(15); val(kcall(5));
	/* 16 void return */
	gsum = 0;
	mark(16); kvoid(11); kvoid(22); val(gsum);
	/* 17 unsigned */
	mark(17); val(kuns(100));
	/* 18 K&R function as argument of another one */
	mark(18); val(kadd(kmul(2, 3), 4));
	/* 19 several parameters (order from the parenthesis) */
	mark(19); val(kmix(1, 2, 3));
	/* 20 negative int */
	mark(20); val(kadd(-10, 3));

	/* ONE end marker, so the emulator script knows the program has finished. */
	say("knr done");
	return 0;
}
