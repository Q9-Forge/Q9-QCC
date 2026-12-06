/*-------------------------------------------------------------------------------------------------
 * File:        test_short_68k.c
 *
 * Description: short regression test for the REAL 68k target, run by tools/test_short_68k.sh.
 *              Why not only qccvm.py (host VM): pointer_index() computes
 *              offset // type_size(tag), so a struct layout with 2-byte and 4-byte fields can map
 *              two fields to the same Python list slot. For example, in
 *              "short a; short b; int c;", b has offset 2 and c offset 4, but both produce slot 1.
 *              The host oracle cannot validate this. Cases 8-11 below cover exactly this layout
 *              and are meaningful only here, not in Q9-PARSEC/runtests.sh.
 *              Output format matches test_struct_68k.c: one "<id>:<value>" line per case. The
 *              last line "short done" tells the emulator script that the program has finished.
 * Owner:       afoe / cla
 * Version:     0.21
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-10| 0.10| Initial version                                                          | afoe
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 * 26-12-06| 0.21| Cases 16-20 from the review of Q9-QCC #67: arrays of unsigned short and  | cla
 *         |     | signed char (tags H and C), value of an element assignment               |
 *---------+-----+--------------------------------------------------------------------------+------
 */

struct M { int c; short a; short b; };
struct N { short a; short b; int c; };

static short g = 300;

/*-------------------------------------------------------------------------------------------------
 * Function:    retTooBig
 * Description: Return a value that does not fit into a short (narrowing on return).
 * Parameter:   none
 * Return:      100000 narrowed to short
 *-------------------------------------------------------------------------------------------------
 */
static short retTooBig(void) { return 100000; }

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
 * Function:    byval
 * Description: Case 12: a short passed by value.
 * Parameter:   x                                     value
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void byval(short x) { mark(12); val(x); }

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

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run all cases and print one "<id>:<value>" line per case, then the end marker.
 * Parameter:   none
 * Return:      0
 *-------------------------------------------------------------------------------------------------
 */
int main(void) {
	short a;
	short arr[3];
	unsigned short uarr[2];
	signed char carr[2];
	unsigned char ucarr[2];
	int k;
	short x;
	short *p;
	struct M m;
	struct N n;
	short y;
	unsigned short u;
	int i;

	mark(1); val(sizeof(short));

	a = -1;
	mark(2); val(a);

	g = g + 1;
	mark(3); val(g);

	for (i = 0; i < 3; i = i + 1) arr[i] = i * 10;
	mark(4); val(arr[1]);

	x = 42;
	p = &x;
	*p = 7;
	mark(5); val(x);

	m.c = 99999;
	m.a = 100;
	m.b = 200;
	mark(6); val(m.b);
	mark(7); val(sizeof(struct M));

	n.a = 11;
	n.b = 22;
	n.c = 99999;
	mark(8);  val(n.a);
	mark(9);  val(n.b);
	mark(10); val(n.c);
	mark(11); val(sizeof(struct N));

	y = -3;
	byval(y);

	mark(13); val(retTooBig());

	u = 40000;
	mark(14); val(u);

	/* Own emission site (NARROWH in the castExpr branch of the grammar), independent of the
	   two return narrowing sites (case 13 above), which hit a DIFFERENT branch. Keeping both
	   distinguishable was the purpose of this separate case. */
	mark(15); val((short)100000);

	/* Arrays with the tags H and C: the backend admits them in LOADIDX/STOREIDX */
	uarr[0] = 65535;
	mark(16); val(uarr[0]);
	carr[1] = -3;
	mark(17); val(carr[1]);
	/* the value of an element assignment is the stored element */
	k = (carr[0] = -2);
	mark(18); val(k);
	k = (arr[0] = -5);
	mark(19); val(k);
	k = (ucarr[0] = 300);
	mark(20); val(k);

	/* ONE end marker, so the emulator script knows the program has finished. */
	say("short done");
	return 0;
}
