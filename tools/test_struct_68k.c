/*-------------------------------------------------------------------------------------------------
 * File:        test_struct_68k.c
 *
 * Description: Struct regression test for the REAL 68k target, run by tools/test_struct_68k.sh.
 *              Why it does not run against qccvm.py in Q9-PARSEC/runtests.sh: the host VM is no
 *              valid oracle for structs. Its pointer_index() computes offset // type_size(tag),
 *              so the cell index depends on the ACCESS TYPE: a byte copy and an int access land
 *              in different cells for arr[i]. The same IR is correct on the byte memory of the
 *              real 68k. Struct changes must therefore be checked in the emulator.
 *              Output format: one "<id>:<value>" line per case. The id is printed BEFORE the
 *              case, so a crash (PMMU, stack overflow) can be located at the last printed marker
 *              instead of appearing only as missing output. The last line "struct done" tells
 *              the emulator script that the program has finished.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-01| 0.10| Initial version                                                          | afoe
 * 26-12-01| 0.20| Configurable through tools/target_env.sh, English                        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

struct I { int a; int b; };
struct P { char base; unsigned char pointers; unsigned char structId; unsigned char pad; };

/* SELF-REFERENTIAL (2026-09-16): possible only since tcStructPredeclare -- before, the field
   reported "unknown struct or union 'N'", because the name was registered only AFTER the body.
   No linked list could be built that way. */
struct N { int v; struct N *next; };

/* GLOBAL STRUCT INITIALIZER (2026-09-16). The BYTE ORDER matters here: the block is a char
   array, and an int field lies in it big-endian on the 68k. The VM oracle cannot check that --
   it keeps typed cells, not bytes. */
struct I ginit = { 71, 72 };

struct I tab[4];
struct I *gtab;               /* for the global pointer index, case 37 */
static struct P grid[4][4];   /* for the 2D cases */
static int gi, gj;
struct I g;
static struct P vals[8];
static int depth;

/*-------------------------------------------------------------------------------------------------
 * Function:    mk
 * Description: Build a struct I by value ({v, v + 1}).
 * Parameter:   v                                     value of the first field
 * Return:      the struct
 *-------------------------------------------------------------------------------------------------
 */
static struct I mk(int v)        { struct I t; t.a = v; t.b = v + 1; return t; }

/*-------------------------------------------------------------------------------------------------
 * Function:    use
 * Description: Take a struct I by value and return its first field.
 * Parameter:   s                                     struct
 * Return:      s.a
 *-------------------------------------------------------------------------------------------------
 */
static int      use(struct I s)  { return s.a; }

/*-------------------------------------------------------------------------------------------------
 * Function:    listSum
 * Description: Sum the values of a linked list.
 * Parameter:   p                                     first element (0 = empty)
 * Return:      sum
 *-------------------------------------------------------------------------------------------------
 */
static int      listSum(struct N *p) { int s; s = 0; while (p) { s = s + p->v; p = p->next; } return s; }

/*-------------------------------------------------------------------------------------------------
 * Function:    listLen
 * Description: Count the elements of a linked list.
 * Parameter:   p                                     first element (0 = empty)
 * Return:      number of elements
 *-------------------------------------------------------------------------------------------------
 */
static int      listLen(struct N *p) { int n; n = 0; while (p) { n = n + 1; p = p->next; } return n; }

/*-------------------------------------------------------------------------------------------------
 * Function:    bad
 * Description: The value pop() returns for an empty stack (base 63).
 * Parameter:   none
 * Return:      the struct
 *-------------------------------------------------------------------------------------------------
 */
static struct P bad(void)        { struct P t; t.base = 63; t.pointers = 0; t.structId = 0; t.pad = 0; return t; }

/*-------------------------------------------------------------------------------------------------
 * Function:    pop
 * Description: Pop a struct from the stack vals[] (ternary + pre-decrement + return).
 * Parameter:   none
 * Return:      top element, or bad() if the stack is empty
 *-------------------------------------------------------------------------------------------------
 */
static struct P pop(void)        { return depth > 0 ? vals[--depth] : bad(); }

/*-------------------------------------------------------------------------------------------------
 * Function:    pointee
 * Description: Remove one pointer level from a type struct (works on the copy).
 * Parameter:   t                                     type struct by value
 * Return:      the changed copy
 *-------------------------------------------------------------------------------------------------
 */
static struct P pointee(struct P t) { if (t.pointers) t.pointers--; return t; }

/*-------------------------------------------------------------------------------------------------
 * Function:    isPtr
 * Description: Tell whether a type struct is a pointer.
 * Parameter:   t                                     type struct by value
 * Return:      1 if t.pointers is not 0, else 0
 *-------------------------------------------------------------------------------------------------
 */
static int      isPtr(struct P t)   { return t.pointers != 0; }

/*-------------------------------------------------------------------------------------------------
 * Function:    fill
 * Description: tcTypePop4 pattern: write through a struct pointer into a caller-local struct.
 *              Requires &s, the block address rather than a scalar slot address.
 * Parameter:   out                                   target struct
 *              v                                     value
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void     fill(struct P* out, int v) { out->base = v; out->pointers = v + 1; }

/*-------------------------------------------------------------------------------------------------
 * Function:    same
 * Description: tcCompatible(tcFunctionParamTypes[f][n], got) pattern: a struct value from a
 *              TWO-dimensional array, passed directly as an argument.
 * Parameter:   a, b                                  structs by value
 * Return:      1 if base and pointers are equal, else 0
 *-------------------------------------------------------------------------------------------------
 */
static int      same(struct P a, struct P b) { return a.base == b.base && a.pointers == b.pointers; }

/* Pointer arrays as struct fields (since 2026-09-07). This is exactly where
   qcc_backend_c.cpp failed: "char* args[6]" in its Instr struct. The point is the STRIDE of the
   pointer elements; a wrong stride only shows at an index > 0, therefore every case here uses
   a non-zero index. Reading always goes through a local pointer: args[i][k] would be tab[i][k]
   on a pointer field, and QCC cannot do that. */
struct A { char op[4]; char* args[6]; int argc; };
static struct A ga;

/* Cases 29-35: a scalar POINTER field (not a pointer array) and a struct indexed through a
   pointer. */
struct Z { int *ip; char *cp; int n; };
union U2 { int a; int b; };
union U3 { int i; char c[4]; };
/* NESTED structs as FIELD VALUE (2026-09-17). On real hardware the BYTE LAYOUT matters here:
   "o.in.a" is a plain offset addition, one LOADIND too many would interpret the first four
   bytes of the field as an address. NE deliberately has a char BEFORE the int, so that a wrong
   inner offset yields a different value instead of the same one by chance. */
struct NI { int a; int b; };
struct NE { char c; int a; };
struct NO { struct NI in; int z; };
struct NP { int z; struct NI in; };
struct NM { struct NE in; int z; };
struct NN { struct NI a; struct NI b; };
struct ND { struct NI in; };
struct NL { struct ND d; };
static struct NO gno;

/* MULTI-DIMENSIONAL ARRAY AS PARAMETER (2026-09-17). On real hardware the STRIDE matters:
   "m[i][j]" becomes i*rowlength+j, and the access scales the result with the element size
   (int 4, char 1). The host VM does not see that -- it keeps typed cells instead of bytes. A
   first attempt was rolled back on 2026-09-16, because the indices were not combined at all;
   reading and writing were wrong in the same way and therefore agreed with each other. */

/*-------------------------------------------------------------------------------------------------
 * Function:    m2dRead
 * Description: Read m[1][2] through a 2D array parameter.
 * Parameter:   m                                     int[2][3]
 * Return:      m[1][2]
 *-------------------------------------------------------------------------------------------------
 */
static int m2dRead(int m[2][3])    { return m[1][2]; }

/* Pointer to array AS PARAMETER (2026-09-17), "int f(int (*p)[3])". Both orders (array pointer
   first/last) mixed with a function pointer parameter -- formerly a separate finding (two
   DIFFERENT functions with a structurally equal "int(*)(int)" parameter reported the second
   call wrongly as incompatible, see tcFnSigSame), fixed since. */

/*-------------------------------------------------------------------------------------------------
 * Function:    ptrArrParam
 * Description: Read through a pointer-to-array parameter.
 * Parameter:   p                                     int (*)[3]
 * Return:      p[0][0]*100 + p[1][2]
 *-------------------------------------------------------------------------------------------------
 */
static int ptrArrParam(int (*p)[3])  { return p[0][0]*100 + p[1][2]; }

/*-------------------------------------------------------------------------------------------------
 * Function:    fpParam
 * Description: Target of a function pointer parameter.
 * Parameter:   x                                     value
 * Return:      x*2
 *-------------------------------------------------------------------------------------------------
 */
static int fpParam(int x)            { return x*2; }

/*-------------------------------------------------------------------------------------------------
 * Function:    fpParam2
 * Description: Second target of a function pointer parameter (same signature as fpParam).
 * Parameter:   x                                     value
 * Return:      x*3
 *-------------------------------------------------------------------------------------------------
 */
static int fpParam2(int x)           { return x*3; }

/*-------------------------------------------------------------------------------------------------
 * Function:    mixedParamsA
 * Description: Pointer-to-array parameter first, then a function pointer parameter.
 * Parameter:   p                                     int (*)[2]
 *              fp                                    function pointer
 * Return:      p[0][1] + fp(3)
 *-------------------------------------------------------------------------------------------------
 */
static int mixedParamsA(int (*p)[2], int (*fp)(int)) { return p[0][1] + fp(3); }

/*-------------------------------------------------------------------------------------------------
 * Function:    mixedParamsB
 * Description: Function pointer parameter first, then a pointer-to-array parameter.
 * Parameter:   fp                                    function pointer
 *              p                                     int (*)[2]
 * Return:      fp(3) + p[0][1]
 *-------------------------------------------------------------------------------------------------
 */
static int mixedParamsB(int (*fp)(int), int (*p)[2]) { return fp(3) + p[0][1]; }

/* 75-78 (2026-09-17): pointer arithmetic on a row-length pointer must jump by the WHOLE row,
   not by a single element -- silently wrong before (see docs/FLOAT_PLAN_de.md, "pointer
   arithmetic scaling"). rowStepParam covers the DECAYED 2D ARRAY PARAMETER case (same storage
   as int(*p)[N], see tc_param). */

/*-------------------------------------------------------------------------------------------------
 * Function:    rowStepParam
 * Description: Advance a decayed 2D array parameter by one row and read that row.
 * Parameter:   p                                     int (*)[3]
 * Return:      p[1][0]*100 + p[1][1]*10 + p[1][2] of the original pointer
 *-------------------------------------------------------------------------------------------------
 */
static int rowStepParam(int (*p)[3]) { p = p + 1; return p[0][0]*100 + p[0][1]*10 + p[0][2]; }

/*-------------------------------------------------------------------------------------------------
 * Function:    fpInc
 * Description: Target of the pointer-to-function-pointer cases.
 * Parameter:   x                                     value
 * Return:      x + 1
 *-------------------------------------------------------------------------------------------------
 */
static int fpInc(int x) { return x + 1; }

/* 79-80 (2026-09-17): pointer to function pointer, "int (**q)(int)" -- rejected silently at
   three places before (local variable, parameter, typedef): the grammar knew only EXACTLY ONE
   "*" before the name. fpSetter covers the PARAMETER form (most frequent corpus pattern: a
   function pointer as "out" parameter). */

/*-------------------------------------------------------------------------------------------------
 * Function:    fpSetter
 * Description: Store fpInc through a pointer to a function pointer.
 * Parameter:   out                                   int (**)(int)
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void fpSetter(int (**out)(int)) { *out = fpInc; }

/* 87 (2026-09-17, struct ABI aligned with the reference compiler): global struct initializer
   with char BEFORE int -- b now lies at offset 2, no longer 4 (alignment at most 2, as measured
   with the reference compiler). qcc68sim.py cannot check this case (model limit for dc.b
   initialized globals outside a 4-byte grid), hence here on real hardware. */
struct AbiS { char a; int b; };
static struct AbiS abig = { 65, 300 };
/* 88-93 (2026-09-18): bit field extensions -- char/short as base type and indexed/linked access
   (arr[i].field, ptr[i].field, p->n->field), layout measured against the reference compiler. */
struct BFC { unsigned char a : 3; unsigned char b : 5; };
static struct BFC bfcg;
struct BFN { struct BFN *n; unsigned int a : 3; };
static struct BFN bfnx;
static struct BFN bfny;
/* 81-84 (2026-09-17): bit fields, layout measured against the reference compiler (big-endian
   bit order) -- BFLOAD/BFSTORE on the native 68020 instructions bfextu/bfexts/bfins. bfg shares
   byte 0 between a (3 bits) + b (5 bits), c (24 bits, signed) takes the rest. */
struct BF { unsigned int a : 3; unsigned int b : 5; int c : 24; };
static struct BF bfg;

/*-------------------------------------------------------------------------------------------------
 * Function:    m2dMix
 * Description: Read several cells of a 2D array parameter, each with its own weight.
 * Parameter:   m                                     int[2][3]
 * Return:      m[0][0]*100 + m[0][2]*10 + m[1][0]
 *-------------------------------------------------------------------------------------------------
 */
static int m2dMix(int m[2][3])      { return m[0][0]*100 + m[0][2]*10 + m[1][0]; }

/*-------------------------------------------------------------------------------------------------
 * Function:    m2dWrite
 * Description: Write m[1][1] through a 2D array parameter.
 * Parameter:   m                                     int[2][3]
 * Return:      none
 *-------------------------------------------------------------------------------------------------
 */
static void m2dWrite(int m[2][3])   { m[1][1] = 42; }

/*-------------------------------------------------------------------------------------------------
 * Function:    m2dOpen
 * Description: Read m[1][0] through a parameter with an open first dimension.
 * Parameter:   m                                     int[][3]
 * Return:      m[1][0]
 *-------------------------------------------------------------------------------------------------
 */
static int m2dOpen(int m[][3])      { return m[1][0]; }

/*-------------------------------------------------------------------------------------------------
 * Function:    m3d
 * Description: Read m[1][2][3] through a 3D array parameter.
 * Parameter:   m                                     int[2][3][4]
 * Return:      m[1][2][3]
 *-------------------------------------------------------------------------------------------------
 */
static int m3d(int m[2][3][4])      { return m[1][2][3]; }

/*-------------------------------------------------------------------------------------------------
 * Function:    m2dChar
 * Description: Read m[1][2] through a char matrix parameter (stride 1).
 * Parameter:   m                                     char[2][3]
 * Return:      m[1][2]
 *-------------------------------------------------------------------------------------------------
 */
static int m2dChar(char m[2][3])    { return m[1][2]; }

/*-------------------------------------------------------------------------------------------------
 * Function:    m2dSum
 * Description: Sum all cells of a 2D array parameter over two loops.
 * Parameter:   m                                     int[2][3]
 * Return:      sum
 *-------------------------------------------------------------------------------------------------
 */
static int m2dSum(int m[2][3])
{
	int i; int j; int t;
	t = 0;
	for (i = 0; i < 2; i = i + 1)
		for (j = 0; j < 3; j = j + 1)
			t = t + m[i][j];
	return t;
}
static struct Z gz;
static int zints[8];
static char ztxt[8];
static char txt[8];

/*-------------------------------------------------------------------------------------------------
 * Function:    giveTab
 * Description: Return the global struct array (for f()[i]).
 * Parameter:   none
 * Return:      tab
 *-------------------------------------------------------------------------------------------------
 */
static struct I *giveTab(void) { return tab; }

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

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run all cases and print one "<id>:<value>" line per case, then the end marker.
 * Parameter:   none
 * Return:      0
 *-------------------------------------------------------------------------------------------------
 */
int main(void)
{
	struct I y;
	struct I q;

	y.a = 98; y.b = 3;

	/* 1  local -> local assignment */
	mark(1);  { struct I x; x = y; val(x.a); }
	/* 2  initialization from variable (tc_varinit, not tcAssignStore) */
	mark(2);  { struct I x = y; val(x.b); }
	/* 3  initialization from function return */
	mark(3);  { struct I x = mk(10); val(x.b); }
	/* 4  local -> global assignment */
	mark(4);  g = y; val(g.a);
	/* 5  initialization from global */
	mark(5);  { struct I x = g; val(x.a); }
	/* 6  assignment to array element */
	mark(6);  tab[2] = y; val(tab[2].a);
	/* 7  read complete array element */
	mark(7);  q = tab[2]; val(q.b);
	/* 8  struct passed by value */
	mark(8);  val(use(y));
	/* 9  value semantics: callee must not change the original */
	mark(9);  { struct P p; p.base = 1; p.pointers = 5; p.structId = 0; p.pad = 0;
	            pointee(p); val(p.pointers); }
	/* 10 ternary + array element with pre-decrement + return (tcTypePop) */
	mark(10); vals[0].base = 105; vals[0].pointers = 0; vals[0].structId = 0; vals[0].pad = 0;
	          vals[1].base = 99;  vals[1].pointers = 7; vals[1].structId = 0; vals[1].pad = 0;
	          depth = 2;
	          { struct P p = pop(); val(p.pointers); }
	/* 11 same path, second pop */
	mark(11); { struct P p = pop(); val(p.base); }
	/* 12 empty stack -> the other ternary branch */
	mark(12); { struct P p = pop(); val(p.base); }
	/* 13 field access DIRECTLY on a function return (f().field) */
	mark(13); { struct P p; p.base = 105; p.pointers = 1; p.structId = 0; p.pad = 0;
	            val(pointee(p).base); }
	/* 14 same, different field. pointers=3 makes the expected value 2, not 0;
	      0 is what the broken path would produce. */
	mark(14); { struct P p; p.base = 105; p.pointers = 3; p.structId = 0; p.pad = 0;
	            val(pointee(p).pointers); }
	/* 15 return passed directly as argument (expected value 1, not 0) */
	mark(15); { struct P p; p.base = 105; p.pointers = 2; p.structId = 0; p.pad = 0;
	            val(isPtr(pointee(p))); }

	/* 16 &structVar: callee must access the caller's object */
	mark(16); { struct P p; p.base = 0; p.pointers = 0; p.structId = 0; p.pad = 0;
	            fill(&p, 41); val(p.base); }
	/* 17 same, second field -- proves that more than one byte arrives */
	mark(17); { struct P p; p.base = 0; p.pointers = 0; p.structId = 0; p.pad = 0;
	            fill(&p, 41); val(p.pointers); }
	/* 18 && -- trigger case: tcLogicBegin obtains its type through tcTypePop4(&left) */
	mark(18); { int a; int b; a = 1; b = 1; if (a && b) val(7); else val(0); }

	/* 19 read complete struct from a 2D array */
	mark(19); grid[1][2].base = 88; grid[1][2].pointers = 4;
	          grid[1][2].structId = 0; grid[1][2].pad = 0;
	          gi = 1; gj = 2;
	          { struct P x = grid[gi][gj]; val(x.base); }
	/* 20 same, passed directly as an argument (where tc_arg checks it) */
	mark(20); { struct P x; x.base = 88; x.pointers = 4; x.structId = 0; x.pad = 0;
	            val(same(grid[gi][gj], x)); }


	/* 21 pointer-array field: write and read, fixed index */
	mark(21); { struct A x; char *p; txt[0] = 71; x.args[0] = txt;
	            p = x.args[0]; val(p[0]); }
	/* 22 same with VARIABLE index; stride matters here */
	mark(22); { struct A x; char *p; int i; txt[1] = 72;
	            x.args[2] = txt + 1; i = 2;
	            p = x.args[i]; val(p[0]); }
	/* 23 WRITE with variable index, read with fixed index */
	mark(23); { struct A x; char *p; int i; txt[2] = 73; i = 3;
	            x.args[i] = txt + 2;
	            p = x.args[3]; val(p[0]); }
	/* 24 through a pointer to the struct; the -> path has its own emission site */
	mark(24); { struct A x; struct A *xp; char *p; txt[3] = 74;
	            xp = &x; xp->args[1] = txt + 3;
	            p = xp->args[1]; val(p[0]); }
	/* 25 GLOBAL struct: separate emission sites again (LOADGP/PUSHADDR G) */
	mark(25); { char *p; txt[4] = 75; ga.args[4] = txt + 4;
	            p = ga.args[4]; val(p[0]); }
	/* One case is intentionally missing: aarr[k].args[5], combining struct and field stride in
	   one expression. QCC rejects that with "arr[i].field[j] not supported in this version";
	   that is a limit of its OWN and cleanly reported. It is not needed: qcc_backend_c.cpp
	   accesses exclusively through a pointer (insP->args[i], case 24), and nothing else in the
	   chain uses the pattern. Hence no test here for something that is missing on purpose.

	   26 the size pins the layout down (op[4], the six pointers, argc) -- measured on the
	      generated IR, not computed */
	mark(26); val(sizeof(struct A));

	/* 27 &arr[i] on an array of structs -- GLOBAL.
	      There was a SILENT wrong-code error here (found 2026-09-07): tc_addressref emitted
	      PTRINDEX with the type tag, and tcTypeTag returns 'i' for a struct, i.e. a stride of
	      four bytes. With struct I (eight bytes) &tab[2] thus points to tab[1].
	      It showed up in QCC's back end on the 68030: it fetches its IR instructions with
	      "insP = &ir[irCount]", and all 80-byte instructions landed four bytes apart, on top of
	      each other. THE EXPECTED VALUE DISCRIMINATES: with the wrong stride tab[2].a stays 0. */
	mark(27); { struct I *ip; int k; k = 2;
	            tab[2].a = 0; ip = &tab[k]; ip->a = 55;
	            val(tab[2].a); }
	/* 28 same case LOCAL -- a separate emission site */
	mark(28); { struct I loc[3]; struct I *ip; int k; k = 2;
	            loc[2].a = 0; ip = &loc[k]; ip->a = 56;
	            val(loc[2].a); }

	/* 29-34 INDEXING THROUGH A SCALAR POINTER FIELD (2026-09-07).
	      Rejected before at six emission sites ("scalar struct field cannot be indexed"). The
	      point is that the pointer IN the field must be fetched first (LOADIND p) -- the
	      callers only have the ADDRESS of the field on the stack. Every case uses a non-zero
	      index, otherwise a wrong stride does not show. */
	/* 29 global struct, read through an int* field */
	mark(29); { int k; k = 3; zints[3] = 81; gz.ip = zints;
	            val(gz.ip[k]); }
	/* 30 global struct, write */
	mark(30); { int k; k = 3; zints[3] = 0; gz.ip = zints;
	            gz.ip[k] = 82; val(zints[3]); }
	/* 31 read through a struct pointer, char* field (stride 1) */
	mark(31); { struct Z *zp; int k; k = 2; ztxt[2] = 83;
	            zp = &gz; zp->cp = ztxt;
	            val(zp->cp[k] & 255); }
	/* 32 write through a struct pointer */
	mark(32); { struct Z *zp; int k; k = 2; zints[2] = 0;
	            zp = &gz; zp->ip = zints;
	            zp->ip[k] = 84; val(zints[2]); }
	/* 33 LOCAL struct, read -- another separate site */
	mark(33); { struct Z lz; int k; k = 5; zints[5] = 85; lz.ip = zints;
	            val(lz.ip[k]); }
	/* 34 LOCAL struct, write */
	mark(34); { struct Z lz; int k; k = 5; zints[5] = 0; lz.ip = zints;
	            lz.ip[k] = 86; val(zints[5]); }

	/* 35 COPY COMPLETE STRUCT THROUGH A POINTER (v = p[i]).
	      That was a SILENT wrong-code error (2026-09-07): LOADP/PTRINDEX i/LOADIND i -- a
	      stride of four bytes AND a load instruction that reads four bytes of the struct as a
	      number and passes them on as source address. For the ARRAY case (v = arr[i]) the same
	      construction had been repaired on 2026-09-01, the pointer case remained. With k=3 and
	      eight bytes per struct the expected value discriminates. */
	mark(35); { struct I *ip2; struct I cv; int k; k = 3;
	            tab[3].a = 87; tab[3].b = 0;
	            ip2 = &tab[0]; cv = ip2[k]; val(cv.a); }

	/* 36-38 THE SAME RULE, THREE OVERLOOKED SIBLING SITES (2026-09-14).
	      Case 35 had repaired "v = p[i]", "*p", "gp[i]" and "f()[i]" remained: all three
	      emitted LOADIND on a WHOLE struct, so they read four bytes of its content as a number
	      and passed them on as an address. In the self-compiled compiler this became a PMMU
	      fault at $69000000 -- that is a TCType {'i',0,0,0}. It became visible only when
	      tcCompatible4 was switched to tcIsInteger(*wanted). Every case uses a non-zero index,
	      otherwise a wrong stride does not show. */
	/* 36 whole struct by VALUE from a dereference: f(*p) */
	mark(36); { struct I *ip3; int k; k = 2;
	            tab[2].a = 91; ip3 = &tab[k]; val(use(*ip3)); }
	/* 37 whole struct by VALUE from a GLOBAL pointer index: f(gp[i]) */
	mark(37); { int k; k = 1; tab[1].a = 92; gtab = tab;
	            val(use(gtab[k])); }
	/* 38 whole struct by VALUE from an indexed CALL RESULT: f(g()[i]) */
	mark(38); { int k; k = 3; tab[3].a = 93;
	            val(use(giveTab()[k])); }
	/* 39-42 UNION (2026-09-15). Internally a struct whose fields all lie at offset 0. Case 42
	   checks the BYTE ORDER and can therefore only be HERE and not in runtests.sh: the 68k is
	   big-endian, the VM oracle computes little-endian. u.i = 5 thus puts the 5 into the LAST
	   byte, c[3], and c[0] stays 0. */
	/* 39 two fields of equal size share the memory */
	mark(39); { union U2 u; u.a = 94; val(u.b); }
	/* 40 the size is the largest field, not the sum */
	mark(40); { val(sizeof(union U3)); }
	/* 41 through a pointer, with -> */
	mark(41); { union U2 u; union U2 *up; up = &u; up->a = 95; val(up->b); }
	/* 42 big-endian: the least significant byte is at the END */
	mark(42); { union U3 u; u.i = 5; val(u.c[3] * 10 + u.c[0]); }

	/* 43-46 SELF-REFERENTIAL STRUCTS (2026-09-16). On real hardware it matters that the
	   pointer in the field really takes four bytes and the chain runs through real memory --
	   in the VM oracle a pointer is a Python object and says nothing about that. */
	/* 43 declare and read the own field */
	mark(43); { struct N a; a.v = 96; a.next = 0; val(a.v); }
	/* 44 access the neighbor through the pointer */
	mark(44); { struct N a; struct N b; struct N *p;
	            a.v = 1; b.v = 97; a.next = &b; p = a.next; val(p->v); }
	/* 45 walk the chain and sum up -- the core idiom */
	mark(45); { struct N a; struct N b; struct N c;
	            a.v = 1; b.v = 2; c.v = 3;
	            a.next = &b; b.next = &c; c.next = 0;
	            val(listSum(&a)); }
	/* 46 length of the same chain */
	mark(46); { struct N a; struct N b; struct N c;
	            a.v = 1; b.v = 2; c.v = 3;
	            a.next = &b; b.next = &c; c.next = 0;
	            val(listLen(&a)); }

	/* 49-51 CHAINED MEMBER ACCESSES (2026-09-16). On real hardware it matters that the
	   intermediate stage really loads a pointer from memory (LOADIND p) and the address
	   computation runs over real bytes. */
	mark(49); { struct N x; struct N y; struct N *q;
	            y.v = 81; x.next = &y; q = &x; val(q->next->v); }
	mark(50); { struct N x; struct N y; struct N z;
	            z.v = 82; x.next = &y; y.next = &z; val(x.next->next->v); }
	mark(51); { struct N x; struct N y; struct N *q;
	            x.next = &y; q = &x; q->next->v = 83; val(y.v); }

	/* 52-60 NESTED structs as FIELD VALUE (2026-09-17) */
	mark(52); { struct NO o; o.in.a = 52; o.in.b = 1; o.z = 2; val(o.in.a); }
	mark(53); { struct NO o; o.in.a = 1; o.in.b = 53; o.z = 2; val(o.in.b); }
	/* The field BEHIND the embedded struct -- its offset depends on the size of that struct;
	   a wrong size hits exactly here. */
	mark(54); { struct NO o; o.in.a = 1; o.in.b = 2; o.z = 54; val(o.z); }
	/* and before it: then the inner offset is shifted */
	mark(55); { struct NP o; o.z = 1; o.in.a = 55; val(o.in.a); }
	/* char before int in the INNER struct: checks its own layout */
	mark(56); { struct NM o; o.in.c = 7; o.in.a = 56; o.z = 8; val(o.in.a); }
	mark(57); { struct NM o; o.in.c = 57; o.in.a = 1; o.z = 2; val(o.in.c); }
	/* two equal structs side by side -- the second must not overwrite the first */
	mark(58); { struct NN o; o.a.a = 1; o.a.b = 2; o.b.a = 58; o.b.b = 3;
	            val(o.b.a); }
	/* three levels and a pointer to the outer struct */
	mark(59); { struct NL l; struct NL *p; l.d.in.a = 59; p = &l;
	            val(p->d.in.a); }
	/* global nested struct */
	mark(60); { gno.in.a = 60; gno.z = 1; val(gno.in.a); }

	/* 61-68 MULTI-DIMENSIONAL ARRAY AS PARAMETER (2026-09-17) */
	mark(61); { int a[2][3]; a[1][2] = 61; val(m2dRead(a)); }
	/* discriminating: every cell contributes to a different digit, a swapped or missing row
	   computation yields a different number */
	mark(62); { int a[2][3];
	            a[0][0]=1; a[0][1]=9; a[0][2]=2; a[1][0]=3; a[1][1]=9; a[1][2]=9;
	            val(m2dMix(a)); }
	/* writing through the parameter -- and the NEIGHBORS must stay untouched; a test that only
	   reads back the same cell would not find the old error */
	mark(63); { int a[2][3]; int i; int j;
	            for (i=0;i<2;i=i+1) for (j=0;j<3;j=j+1) a[i][j] = 0;
	            m2dWrite(a);
	            val(a[1][1] + a[1][0]*1000 + a[0][1]*100); }
	mark(64); { int a[2][3]; a[1][0] = 64; val(m2dOpen(a)); }
	mark(65); { int a[2][3]; int i; int j;
	            for (i=0;i<2;i=i+1) for (j=0;j<3;j=j+1) a[i][j] = i*3+j;
	            val(m2dSum(a) + 50); }
	mark(66); { int a[2][3][4]; a[1][2][3] = 66; val(m3d(a)); }
	/* char matrix: stride 1 instead of 4 -- a wrong scaling accesses somewhere else entirely */
	mark(67); { char a[2][3]; a[1][2] = 67; val(m2dChar(a)); }
	/* the one-dimensional neighbor form must not have changed */
	mark(68); { int a[2][3]; a[0][1] = 68; val(m2dRead(a) + a[0][1]); }

	/* 47-48 global struct initializer, stored big-endian */
	mark(47); { val(ginit.a); }
	mark(48); { val(ginit.b); }

	/* 69-71 POINTER TO ARRAY, "int (*p)[3];" (2026-09-17) -- p is a pointer (ONE slot) and
	   carries the row length through the same mechanism as a multi-dimensional array
	   parameter above. Only local variables in this version. */
	mark(69); { int a[2][3]; int (*p)[3];
	            a[0][0]=1; a[1][0]=2; p=a; p[1][0]=99; val(a[1][0]); }
	mark(70); { int a[2][3][4]; int (*p)[3][4];
	            a[1][2][3]=70; p=a; val(p[1][2][3]); }
	mark(71); { int a[2][3]; int (*p)[3];
	            a[0][0]=1; a[0][1]=9; a[0][2]=3; a[1][0]=9; a[1][1]=9; a[1][2]=6;
	            p=a; val(p[0][0]*100+p[0][2]*10+p[1][2]); }

	/* 72-74 pointer to array AS PARAMETER (2026-09-17) -- shares the prefix "type ( *" with
	   the function pointer parameter rule, therefore BOTH orders mixed in addition (72 is
	   critical for the backtracking separation, see docs/FLOAT_PLAN_de.md and the
	   K&R-vs-normalParams finding). */
	mark(72); { int a[2][3]; a[0][0]=7; a[1][2]=2; val(ptrArrParam(a)); }
	mark(73); { int a[1][2]; a[0][1]=10; val(mixedParamsA(a, fpParam)); }
	mark(74); { int a[1][2]; a[0][1]=10; val(mixedParamsB(fpParam2, a)); }

	/* 75-78 pointer arithmetic scaled by the row length (2026-09-17) */
	mark(75); { int a[2][3]; int (*p)[3];
	            a[0][0]=1; a[0][1]=2; a[0][2]=3; a[1][0]=4; a[1][1]=5; a[1][2]=6;
	            p = a; p = p + 1;
	            val(p[0][0]*100 + p[0][1]*10 + p[0][2]); }
	mark(76); { int a[2][3];
	            a[0][0]=1; a[0][1]=2; a[0][2]=3; a[1][0]=4; a[1][1]=5; a[1][2]=6;
	            val(rowStepParam(a)); }
	mark(77); { int a[3][3]; int (*p)[3];
	            a[0][0]=1;a[0][1]=2;a[0][2]=3; a[1][0]=4;a[1][1]=5;a[1][2]=6;
	            a[2][0]=7;a[2][1]=8;a[2][2]=9;
	            p = a; p = p + 2; p = p - 1;
	            val(p[0][0]*100 + p[0][1]*10 + p[0][2]); }
	/* 78 CROSS-CHECK: ordinary pointer arithmetic without row length must stay unchanged
	   (regression guard for the frequent case). */
	mark(78); { int a[5]; int *q; int i;
	            for (i = 0; i < 5; i = i + 1) a[i] = i * 11;
	            q = a; q = q + 2;
	            val(*q); }

	/* 79-80 pointer to function pointer, "int (**q)(int)" */
	mark(79); { int (*f)(int); int (**q)(int); int (*g)(int);
	            f = fpInc; q = &f; g = *q;
	            val(g(4)); }
	mark(80); { int (*f)(int); fpSetter(&f); val(f(4)); }

	/* 81-86 bit fields */
	mark(81); { bfg.a = 5; bfg.b = 17; bfg.c = -1; val(bfg.a); }
	mark(82); val(bfg.b);
	mark(83); val(bfg.c);
	mark(84); { struct BF *bp; bp = &bfg; val(bp->a); }
	mark(85); { bfg.a = 7; bfg.b = 31; bfg.c = 8388607; val(bfg.c); }
	mark(86); val((int) sizeof(bfg));

	/* 87 struct ABI: char+int global, offset/size measured against the reference compiler */
	mark(87); val(abig.a * 1000 + abig.b);

	/* 88-93 bit field extensions */
	mark(88); { bfcg.a = 5; bfcg.b = 17; val(bfcg.a); }
	mark(89); val(bfcg.b);
	mark(90); { struct BF arr[2]; int i; i = 1; arr[0].a = 0; arr[0].b = 0; arr[0].c = 0;
	            arr[i].a = 5; val(arr[i].a); }
	mark(91); { struct BF buf[2]; struct BF *p; int i;
	            buf[0].a = 0; buf[0].b = 0; buf[0].c = 0;
	            p = buf; i = 1; p[i].a = 6; val(p[i].a); }
	mark(92); { bfnx.n = &bfny; bfnx.n->a = 6; val(bfny.a); }
	mark(93); { bfnx.n = &bfny; bfny.a = 5; val(bfnx.n->a); }

	/* ONE end marker, so the emulator script knows the program has finished. */
	say("struct done");
	return 0;
}
