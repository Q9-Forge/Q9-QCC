/*-------------------------------------------------------------------------------------------------
 * File:        qcc_backend_c.cpp
 *
 * Description: qir68k: 68k backend of the Q9 C compiler. Translates Q9 stack IR into position-
 *              independent 68k assembly, either vasm-compatible or in the native assembler format
 *              (-native), including the memory models -largedata/-remotedata, driver/manager
 *              modules and an optional peephole pass.
 * Owner:       afoe / cla
 * Version:     0.82
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-07-21| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.20| English source header format                                             | cla
 * 26-11-25| 0.30| Q9 module dispatch support and strict-build cleanup                      | cla
 * 26-11-29| 0.40| File and function headers, all comments and messages in English          | cla
 * 26-11-30| 0.50| GINITADDR inside a function body (static local pointer array lists)      | cla
 * 26-12-01| 0.60| Argument text pool in malloc chunks instead of a fixed megabyte          | ada
 * 26-12-02| 0.61| Indirect calls also load arguments 1 and 2 into d0/d1; address of an     | cla
 *         |     | external function PC-relative                                            |
 * 26-12-03| 0.62| -largedata: the extern wrapper keeps the return address on a small own   | ada
 *         |     | stack instead of d7, so a library callback may call the library (bug 14) |
 * 26-12-05| 0.63| IR table in malloc blocks of 4096 lines instead of a static table of     | cla
 *         |     | 163840 lines: no fixed limit, no large contiguous allocation             |
 * 26-12-05| 0.64| Stream function bodies from the IR file                                  | luc
 * 26-12-05| 0.65| Avoid position queries inside functions and preserve diagnostics         | luc
 * 26-12-05| 0.66| Use fixed-width integer types in the backend                           | luc
 * 26-12-05| 0.67| Signed and unsigned char/short (KNOWN_BUGS 15): tags C (signed char) and | cla
 *         |     | H (unsigned short), h and C load sign-extended;                          |
 *         |     | LOADCS/LOADLHU/LOADGCS/LOADGHU, NARROWCS/NARROWHU                        |
 * 26-12-05| 0.68| float as a 4-byte type: tag f (fmove.s), LOADF/STOREF, LOADGF/STOREGF,   | cla
 *         |     | GINITF, FROUND                                                           |
 * 26-12-06| 0.69| LOADIDX/STOREIDX admit the tags C and H; the kept value of a signed      | cla
 *         |     | narrow store is sign-extended                                            |
 * 26-12-06| 0.70| Option -regabi: every function is entered with the register convention  | ada
 *         |     | of CALLEXT (d0/d1 window, rest on the stack, callee keeps d1-d7/a0-a4),  |
 *         |     | names without tc_, no main wrapper; the default output is unchanged      |
 * 26-12-06| 0.71| -regabi, variadic functions (step 3): named parameters in the d0:d1      | ada
 *         |     | window, every "..." argument on the stack, VAARG ascends from the first  |
 *         |     | of them; CALLEXT keeps its window over all arguments until step 5        |
 * 26-12-06| 0.72| CALLEXT/CALLEXTP/CALLEXTD: the d0:d1 window covers only the fixedCount   | ada
 *         |     | named arguments, every "..." argument goes on the stack (step 5), in    |
 *         |     | the default mode and with -regabi; tc_extcall_tmp grows from 32 to 64    |
 *         |     | bytes, because a printf call now has every argument after the format    |
 *         |     | on the stack                                                             |
 * 26-12-06| 0.73| long long opcodes moved from emitIR() into emitQuadOp(): the qir68k      | ada
 *         |     | self-translated with -regabi broke the word branch reach of emitIR()     |
 * 26-12-06| 0.74| Register convention is the only mode (step 8): option -regabi, the old   | cla
 *         |     | stack entry, the tc_ prefix of function names, the native main wrapper   |
 *         |     | and the d0/d1 copy of the old indirect call removed                      |
 * 26-12-06| 0.75| Merge #67 (4-byte float, C/H) with register convention: functionUsesFpu  | isa
 *         |     | also covers LOADF/STOREF/LOADGF/STOREGF/FROUND and tag "f"               |
 * 26-12-08| 0.76| unsigned long long: QUDIV/QUMOD (tc_udiv_u64), QUSHR, QCMPU*, U2Q, UQ2D, | ada
 *         |     | D2UQ; D2Q over the full 64-bit range (16-bit pieces, emitD2QSplit)       |
 * 26-12-08| 0.77| GINITADDR with a byte offset and function targets; GINITADDRAT (pointer  | ada
 *         |     | fields in structure byte blocks, emitted as dc.b/dc.l in the vsect)      |
 * 26-12-08| 0.78| MAX_GLOBALS 5120: self-hosting needs 3453 globals after the C99 work     | ada
 * 26-12-08| 0.79| long long/double by value (KNOWN_BUGS 32): FUNC/CALL/CALLIND signature,  | ada
 *         |     | 8-byte arguments in d0:d1 or on the stack, result in d0:d1               |
 * 26-12-08| 0.80| Dynamic tables: functions, globals (hash grows), initializers (no        | ada
 *         |     | MAX_ARRAY_LEN, no pool), address initializers, IR blocks, externs        |
 * 26-12-17| 0.81| Option -cpu=<cpu>: from the 68020 on (and CPU32), calls to a function    | cla
 *         |     | outside this file become bsr.l (32-bit distance, any size of program),   |
 *         |     | addresses of functions and globals of other files "(name,pc)"           |
 * 26-12-17| 0.82| Stack arguments of CALLEXT and signature calls reordered on the machine  | cla
 *         |     | stack instead of through tc_extcall_tmp (reentrant: preemptive kernel)   |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>

#define OP_LEN          24
#define ARG_LEN         512
#define NAME_LEN        64
#define CONV_LEN        64  /* Function.convention -- the compiler has no field-size operator */
#define FUNC_ATTR_VARIADIC 1
#define FUNC_ATTR_CONV_MASK 6
#define FUNC_ATTR_CONV_INTERRUPT 2
#define FUNC_ATTR_CONV_TRAP 4
#define FUNC_ATTR_CONV_NAKED 6
#define FUNC_ATTR_DRIVER 8 /* modul driver: register ABI (a1,a2,d0,d2), carry return */
#define LINE_LEN        512
#define MAX_ARGS        8  /* DISPATCHTAB carries seven slots (drivers) */
/* 2026-07-25: increased from 8192; the -largedata function-call mode
   (a4/a2 indirection table instead of bsr) made this cap too small for
   realistic programs (150 generated functions already produced over 36,000
   IR lines). It was already guarded by fatal(), but the limit was too low.

   2026-09-15: increased from 98304. Self-hosting needed 97,822 lines, or
   99.5% of the cap; it had already been at 98.6% before the symbolic
   pointer size work, so this was tight independently of it. The cap grows
   with the frontend source itself, because QCC compiles its own parser.
   The cost is target RAM, not module size: ir[] is a static table of
   MAX_IR_LINES * 56 bytes on 68k (Instr = 24 + 6*4 + 8), so this step adds
   1.75 MB, taking the table from 5.25 to 7.0 MB against the 16 MB of the
   Q9. Verified on the real 68030 afterwards (qccb_68k.sh, qcc_68k.sh).
   If it gets tight again, the honest fix is a grown table rather than a
   larger literal: the 101 read sites use ir[i] and would not change if
   ir became a pointer grown with realloc, exactly as the parser already
   does for its action log. */
/* Raised from 131072 to 163840 on 2026-09-27: translating qcc_p.c with
   itself now needs 133889 IR lines (measured, tools/test_selfhost_build.sh).
   The table is now 163840 * 56 bytes = 8.75 MB on the 68k (7.0 MB before)
   with a good 14 MB of free RAM in the Q9 -- next time really switch to an
   ir[] that grows with realloc (see above).
   2026-12-05: done, but with blocks instead of realloc (see irBlocks): the
   self-translated qcir had passed 163840 lines, and realloc would need the
   old and the new table at the same time. */
/* 2026-08-10 increased from 256 to 1024: Data/qcc_p.c alone has 354
   functions, so self-hosting reached this limit. */
#define MAX_SIG_LEN         40   /* type signature "R:A1A2..." of FUNC/CALL (at most 32 arguments) */
/* 2026-07-25: increased from 256. During the SourceQCC/codegen.tc
   self-hosting test, this cap blocked verification: every string literal in
   the QCC source becomes an anonymous __strN global, and the cumulative
   compilation already contains well over 256 such literals, in addition to
   real globals such as nodes[8192]. It was already guarded by fatal(), but
   the limit was too low, just like MAX_IR_LINES above. */
/* The complete generated qcc_p parser contains about 1,053 globals, mostly
   string literals. 1024 was therefore an artificial bootstrap limit, not a
   memory limit. */
/* Raised from 2048 to 3072 on 2026-09-16. MEASURED, not estimated:
   self-hosting (QCC translating its own parser) needed 2053 and thus broke
   the old limit by five. The growth comes almost exclusively from string
   literals -- every new diagnostic in the frontend is a __strN global of its
   own, and the floating-point work brought many.
   Deliberately NOT the measured need here: a limit that fits exactly breaks
   again with the next error message (the same reasoning as for
   TC_MAX_CTRL). Price: the global table is a static array of a good 100
   bytes per entry, so the increase costs about 110 KB in the backend module
   -- acceptable next to the 16 MB of the Q9, and far away from the 16.8 MB
   at which the old init[]-in-the-global-array design had failed.
   Raised from 3072 to 5120 on 2026-12-08: after the C99 work the self-hosting
   build needs 3453 (measured), again mostly string literals; about 200 KB more.
   GLOBAL_HASH_SIZE stays above the limit.
   Since 2026-12-08 (later the same day) there is no limit at all: functions, globals, their
   hash index, initializers, address initializers, IR blocks and externs live in tables that
   grow on demand (growTable); a fixed limit broke again with every new string literal. */

/* 2026-08-11: `args` used to be `char args[MAX_ARGS][ARG_LEN]`, or 6x64 = 384
   bytes, making each instruction 416 bytes. At MAX_IR_LINES=65536 this
   required a 26 MB static field. On the Q9 (16 MB RAM), the compiler was
   therefore unusable regardless of language limitations. The entries now
   point into a shared text pool (see argPool), reducing Instr to
   24 + 6*sizeof(char*) + 8 bytes, or 56 bytes with 4-byte 68k pointers.
   The complete field is now about 3.7 MB.

   The entries deliberately remain POINTERS rather than offset indices, so
   all 101 read sites (`insP->args[i]` as `const char*`) remain valid. Only the
   single write site in readIR() needed adjustment. Unused arguments point to
   an empty string, preserving the former behavior of the zero-initialized
   array and allowing readers to rely on "" rather than NULL. */
typedef struct {
	char op[OP_LEN];
	char* args[MAX_ARGS];
	int argc;
	int line;
} Instr;

typedef struct {
	char name[NAME_LEN];
	int nargs, first, last, locals, frameBytes;
	/* Multi-file translation (2026-07-25): declOnly is registered by FUNCDECL,
	   without a body in this file (defined in another QCC file); first/last/
	   locals/frameBytes remain unused (0/-1). isStatic controls name mangling.
	   The native assembler/linker have no visibility concept, so mangling is the only way for two
	   files to use the same private helper name without a duplicate symbol. */
	int declOnly, isStatic;
	/* Own variadic function definitions (2026-09-23), fourth FUNC field.
	   Changes ONLY the direction of the parameter offset formula in
	   slotAddress() (ascending instead of descending) -- see there. Without
	   this reversal the last named parameter would have a different address
	   depending on the call site, because it would otherwise depend on the
	   (variable) total number of arguments; the caller compensates with
	   VAREVERSE (see tc_call in qcc.lextab). */
	int isVariadic;
	char convention[CONV_LEN];
	/* Register convention (docs/ABI_68K.md, the only mode since step 8 of
	   docs/PLAN_REGISTER_ABI.md): regAbi is 1 when the function is entered with it, which is
	   every function of the default and the driver convention; interrupt, trap and naked
	   functions keep their own entry and the stack layout of their parameters. regArgs is the
	   number of leading parameters that arrive in d0/d1 and get a frame slot of their own. For
	   a variadic function only the named parameters count (nargs is their number), so regArgs
	   is at most 2 there as well and every "..." argument stays on the stack. Both are 0 for
	   interrupt, trap and naked functions. */
	int regAbi;
	int regArgs;
	int usesFpu;  /* the body touches fp0/fp1, so the register entry saves them as well */
	/* ILP32 by value (2026-12-08, KNOWN_BUGS 32): the type signature "R:A1A2..." of FUNC, present
	   when a long long or double is involved. With it (wideLayout) every parameter has its own
	   place by the byte window of the ABI (docs/ABI_68K.md section 3): paramKind 1 d0, 2 d1,
	   3 d0:d1 (8 bytes), 0 stack at paramStack. The slot of an 8-byte parameter holds its
	   ADDRESS (the body reads it with LOADP/LOADIND): the value lies in the 8-byte box of the
	   frame (from d0:d1, boxOff) or on the stack of the caller. paramOff is the frame offset of
	   every slot; regArgs counts the slots inside the frame. retWide: the result is 8 bytes and
	   returns in d0:d1. */
	char sig[MAX_SIG_LEN];
	int wideLayout;
	int retWide;
	int boxOff;
	signed char paramKind[MAX_SIG_LEN];
	int paramOff[MAX_SIG_LEN];
	int paramStack[MAX_SIG_LEN];
} Function;

typedef struct {
	char name[NAME_LEN];
	int initialValue;
	/* 2026-09-09: formerly "isChar" (bool), now the actual size with short in
	   bytes (1/2/4); see tagSize(). Readers use a three-way switch instead of
	   "isChar ? X : Y". */
	int elemSize;
	int isArray;
	int length;
	/* 2026-08-11: formerly `int init[MAX_ARRAY_LEN]`, or 16 KB per global; with
	   MAX_GLOBALS=1024 required a 16.8 MB static field, the backend's largest
	   single allocation and already too large for the Q9's 16 MB RAM. It is now
	   allocated (malloc since 2026-12-08) only at the FIRST GINIT: arrays without
	   initializers cost nothing. Measured actual usage: ebnf.tc 20.5 KB and
	   codegen.tc 34.9 KB.
	   initLen is the number of actually allocated elements (the array length);
	   init == NULL means "no initializer; all values are zero". */
	int* init;
	int initLen;
	int hasGinit; /* 2026-07-25: at least one GINIT was seen for this array */
	int hasInitAddr; /* 2026-09-15: at least one GINITADDR -- forces the vsect */
	int declOnly, isStatic; /* see Function */
} Global;

/* GINITADDR carries the ADDRESS of another global as an initial value; it
   comes from a string literal inside an initializer list
   (char *tab[] = {"a","b"}). Such a value is only known at LOAD time: the
   loader relocates it through the module's initialized-reference table, and
   the only place that happens is an initialized (NON-remote) vsect -- a
   "dc.l <label>" in the psect is NOT a relocated address on the target.
   Globals with such an initializer therefore move into the vsect. */
static int* initAddrGidx;
static int* initAddrIdx;    /* slot (GINITADDR) or byte offset (GINITADDRAT) */
static char** initAddrSym;  /* target: a global or a function (2026-12-08) */
static int* initAddrAdd;    /* byte offset into the target ("&t[2]") */
static int* initAddrAt;     /* 1: GINITADDRAT, initAddrIdx is a byte offset */
static int initAddrCount;
static int initAddrCap[5];  /* capacities of the five tables above */

/* Instructions are retained in blocks for the metadata pass or one function.
   resetIR() reuses these blocks in the next phase. */
#define IR_BLOCK_SHIFT  12
#define IR_BLOCK_LINES  (1 << IR_BLOCK_SHIFT)
#define IR_BLOCK_MASK   (IR_BLOCK_LINES - 1)
static Instr** irBlocks;
static int irBlockCap;
static int irBlockCount = 0;

/* Operand chunks have the same lifetime as the current instruction table. */
#define ARG_POOL_CHUNK  16384
typedef struct {
	char* next;
	char data[ARG_POOL_CHUNK];
} ArgChunk;
static ArgChunk* argChunks;
static ArgChunk* argChunkCurrent;
static char* argPool;          /* current chunk, 0 before the first operand */
static int  argPoolUsed;       /* bytes used in the current chunk */
/* Target for unused argument slots; see the Instr comment. */
static char argEmpty[1];

static int irCount = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    irAt
 * Description: Return the IR instruction with the given index.
 * Parameter:   int i                                 index, 0 .. irCount-1
 * Return:      Instr*                                instruction
 *-------------------------------------------------------------------------------------------------*/
static Instr* irAt(int i) {
	Instr* block = irBlocks[i >> IR_BLOCK_SHIFT];
	return &block[i & IR_BLOCK_MASK];
}

static Function* funcs;
static int funcCount = 0;
static int funcCap;

static Global* globals;
static int globalCount = 0;
static int globalCap;
/* The backend resolves globals both while collecting thousands of GINIT
   records and again while emitting instructions. A linear scan here made
   large self-host inputs quadratic in (initializers x globals). Keep a small
   open-addressed index; entry zero means empty, otherwise index+1. */
static int* globalHash;
static int globalHashSize;   /* power of two, at least twice the number of globals */

static void fatal(const char* msg); /* Defined below; forward declaration for registerExtern()/externTableOffset(). */

/*-------------------------------------------------------------------------------------------------
 * Function:    growTable
 * Description: Make a table hold at least need elements: the capacity doubles (64 at first) and
 *              the new part is cleared, as a static array would be.
 * Parameter:   char* p                               table, 0 at first
 *              int* cap                              capacity in elements, updated
 *              int need                              number of elements needed
 *              int elemSize                          size of one element in bytes
 *              const char* what                      name of the table for the message
 * Return:      char*                                 the (possibly moved) table
 *-------------------------------------------------------------------------------------------------*/
static char* growTable(char* p, int* cap, int need, int elemSize, const char* what) {
	int n;
	char* q;
	char msg[120];
	if (need <= *cap) return p;
	n = *cap > 0 ? *cap * 2 : 64;
	while (n < need) n = n * 2;
	q = (char*)realloc(p, n * elemSize);
	if (!q) { sprintf(msg, "out of memory for the %s table", what); fatal(msg); }
	memset(q + *cap * elemSize, 0, (n - *cap) * elemSize);
	*cap = n;
	return q;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    argIntern
 * Description: Store an IR operand in the argument text pool and return a pointer to the copy;
 *              takes a new chunk from malloc when the current one is full.
 * Parameter:   const char* tok                       operand text
 *              int irLine                            IR line for the error message
 * Return:      char*                                 pooled copy
 *-------------------------------------------------------------------------------------------------*/
static char* argIntern(const char* tok, int irLine)
{
	int len;
	char msg[160];
	char* dst;

	len = (int)strlen(tok);
	if (len > ARG_LEN - 1) len = ARG_LEN - 1;   /* as formerly strncpy(.., ARG_LEN-1) */
	if (argPool == 0 || argPoolUsed + len + 1 > ARG_POOL_CHUNK) {
		ArgChunk* chunk;
		chunk = argChunkCurrent ? (ArgChunk*)argChunkCurrent->next : argChunks;
		if (!chunk) {
			chunk = (ArgChunk*)malloc(sizeof(ArgChunk));
			if (!chunk) {
				sprintf(msg, "IR line %d: out of memory for the argument text pool", irLine);
				fatal(msg);
			}
			chunk->next = 0;
			if (argChunkCurrent) argChunkCurrent->next = (char*)chunk;
			else argChunks = chunk;
		}
		argChunkCurrent = chunk;
		argPool = chunk->data;
		argPoolUsed = 0;
	}
	dst = &argPool[argPoolUsed];
	memcpy(dst, tok, len);   /* No (size_t) cast: QCC does not yet support "(unsigned)" without "int"; implicit conversion is sufficient. */
	dst[len] = '\0';
	argPoolUsed += len + 1;
	return dst;
}

/* Initializer storage of a global array (see the Global.init comment): since 2026-12-08 from
   malloc, as large as the array, instead of a fixed pool of 65536 elements. */
static int* initAlloc(int n, int irLine)
{
	char msg[160];
	int* dst;
	int k;

	dst = (int*)malloc(n * (int)sizeof(int));
	if (!dst) {
		sprintf(msg, "IR line %d: out of memory for an initializer (%d elements)", irLine, n);
		fatal(msg);
	}
	for (k = 0; k < n; k++) dst[k] = 0;
	return dst;
}

/* 2026-07-26, found live on Q9 (see the emitLeaGlobal()/emitCall() comments
   in qcc_backend_c.cpp): every CALLEXT/CALLEXTP call previously used a raw
   "bsr <rawname>" directly to the external C library function, corrupting a3/a4
   (temporary registers of the target C ABI).
   Refreshing a3/a4 directly at the call site with "lea (pc)" also fails in
   the assembler with "value out of range" once the call site is more than 32 KB from
   tc_functab/tc_gadata. The entire a3/a4 indirection exists specifically to
   overcome that limit. SOLUTION: every real external function called through
   CALLEXT/CALLEXTP receives its own small wrapper stub
   ("tc_extwrap_<name>", placed directly beside tc_gadata; see emitIR()).
   The wrapper performs the real "bsr <rawname>" (PC-relative and safe because
   it is close to the other early code) and then refreshes a3/a4. Call sites
   invoke the wrapper through the same a4 table-indirection mechanism used for
   internal QCC functions (emitCall()), which supports arbitrary distances via
   register-indirect jsr without a PC-relative distance limit. */
/* Return-address stack of the extern wrappers (2026-12-03, KNOWN_BUGS 14, see emitIR()): one
   slot per nesting level of "program -> library -> callback in the program -> library". A
   wrapper that finds it full ends the program with QErr$StkOvf. */
#define EXTRET_SLOTS 64
#define EXTRET_FULL_STATUS 166  /* QErr$StkOvf: exit status when the stack is full */
static char** externNames;
static int externCount = 0;
static int externCap;

/*-------------------------------------------------------------------------------------------------
 * Function:    findExtern
 * Description: Look up an external function registered for this file.
 * Parameter:   const char* name                      raw external name
 * Return:      int                                   index into externNames[], -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int findExtern(const char* name) {
	int i;
	for (i = 0; i < externCount; i++) if (strcmp(externNames[i], name) == 0) return i;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    registerExtern
 * Description: Register an external function called through CALLEXT/CALLEXTP so that it gets a
 *              wrapper stub and a table entry.
 * Parameter:   const char* name                      raw external name
 * Return:      int                                   index of the entry
 *-------------------------------------------------------------------------------------------------*/
static int registerExtern(const char* name) {
	int idx = findExtern(name);
	if (idx >= 0) return idx;
	externNames = (char**)growTable((char*)externNames, &externCap, externCount + 1, (int)sizeof(char*), "extern");
	externNames[externCount] = (char*)malloc(strlen(name) + 1);
	if (!externNames[externCount]) fatal("out of memory for an extern name");
	strcpy(externNames[externCount], name);
	return externCount++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    externTableOffset
 * Description: Return the table offset of an external wrapper; the wrappers follow directly after
 *              the fixed helpers and the QCC functions.
 * Parameter:   const char* name                      raw external name
 * Return:      int                                   byte offset in tc_functab
 *-------------------------------------------------------------------------------------------------*/
static int externTableOffset(const char* name) {
	int idx = findExtern(name);
	if (idx < 0) fatal("internal error: external function not registered");
	return 8 * 4 + idx * 4;
}

/* -native: native assembler output format instead of vasm-compatible "bare"
   Motorola syntax (see genParser68kTo in src/codegen.cpp for the same
   parser-codegen technique). The native assembler accepts label colons and
   trailing ';' comments unchanged, but requires '*' instead of ';' for full
   comment lines plus a nam/psect/ends wrapper. Instruction generation in the
   emitIR dispatch below is therefore mostly identical for both formats, with
   one important exception: the frame-pointer register (see framePtr()). */
static int nativeMode = 0;
/* -part (2026-07-25, multi-file translation): this file is ONE PART of a
   multi-file program, not a complete program by itself; the main/funcCount
   requirement is relaxed (see collectFunctions()/emitIR()). */
static int partMode = 0;
/* -runtime (2026-07-25, multi-file translation): the 68k core (mul/div,
   emitM68kCore) and putint/putuint/putchar/tc_io_write plus their scratch
   storage (tc_extcall_tmp/tc_io_buf/tc_io_cnt) are ALWAYS emitted without
   -part (complete-program assumption, unchanged). With -part, EVERY file
   would contain its OWN copy of these symbols, and the linker reliably rejects that
   at link time as "duplicate symbol" (verified
   empirically). Therefore, under -part they are emitted ONLY when -runtime is
   also set: EXACTLY ONE file in the multi-file program carries the shared
   anchor, while all others reference it as an undefined symbol resolved by
   the linker, like any other cross-file call. */
static int runtimeMode = 0;
/* -cpu=<cpu> (2026-12-17): target CPU. 0 = 68000 (default), 1 = 68010, 2 = 68020 and CPU32,
   3 = 68030, 4 = 68040, 6 = 68060 -- the numbers of the assembler option -m<n>. From 2 on, a
   call to a function that is NOT defined in this file (FUNCDECL, CALLEXT, the runtime helpers of
   another part, main in another part) is written as "bsr.l": its distance is only known to the
   linker, and the 32-bit form reaches any distance, position-independent and without a
   register or a data area. Calls inside the file stay "bsr"; the assembler (with -m2 and above)
   makes a too far one long by itself. Below 2 the output is unchanged. */
static int cpuLevel = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    callInsn
 * Description: Return the call instruction for a target: "bsr.l" for a target outside this file
 *              from the 68020 on (native format), "bsr" otherwise.
 * Parameter:   int targetLocal                       1 = the target is defined in this file
 * Return:      const char*                           mnemonic
 *-------------------------------------------------------------------------------------------------*/
static const char* callInsn(int targetLocal) {
	return (nativeMode && cpuLevel >= 2 && !targetLocal) ? "bsr.l" : "bsr";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    helpersLocal
 * Description: Tell whether the runtime helpers (tc_mul_i32 ...) are emitted into this file.
 * Parameter:   none
 * Return:      int                                   1 = helpers are local
 *-------------------------------------------------------------------------------------------------*/
static int helpersLocal(void) {
	return !partMode || runtimeMode;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    pcOperand
 * Description: Write the PC-relative operand of a name: "(name,pc)" with a 32-bit distance for a
 *              name outside this file from the 68020 on (native format), "name(pc)" otherwise.
 * Parameter:   char* buf                             result buffer (name length + 8)
 *              const char* name                      assembler name
 *              int targetLocal                       1 = the name is defined in this file
 * Return:      const char*                           buf
 *-------------------------------------------------------------------------------------------------*/
static const char* pcOperand(char* buf, const char* name, int targetLocal) {
	if (nativeMode && cpuLevel >= 2 && !targetLocal) sprintf(buf, "(%s,pc)", name);
	else sprintf(buf, "%s(pc)", name);
	return buf;
}
/* -largedata (2026-07-25, memory-model switch): see the detailed comment at
   emitLeaGlobal() below. The default model addresses every global exclusively
   PC-relatively (real 68000 limit: 16-bit displacement, +/-32 KB). This switch
   adds an indirection table with linker-resolved addresses, making globals at
   arbitrary distances reachable at the cost of one additional memory access
   per reference. */
static int largeDataMode = 0;
/* -remotedata (2026-09-08): zero-initialized globals are emitted in a
   "vsect remote" instead of as dc.l 0 in the psect. The system clears that
   data area itself (measured on 2026-09-07), so the module does not need to
   carry the zero bytes. Access is a full 32-bit a6-relative operation
   (movea.l #sym,reg / adda.l a6,reg, the same pattern used by the
   production startup module), avoiding both the 32 KB PC-relative limit and
   the 64 KB limit of a non-remote vsect. */
static int remoteDataMode = 0;
/* Experimental long-call path; without -trampolines the tested table path
   remains unchanged. */
static int trampolineMode = 0;
/* -peephole (2026-09-08): post-process the generated assembly text; see
   qcc_backend_peephole.c. Independent of -native/-largedata/-remotedata, it
   operates purely on the output file. */
static int peepholeMode = 0;
/* Register convention (rules in docs/ABI_68K.md; introduced behind the option -regabi in step 2
   of docs/PLAN_REGISTER_ABI.md, the only mode since step 8): every function of this file is
   entered with the register convention that CALLEXT uses for the library. The IR carries every
   internal argument as one 4-byte slot (a double travels boxed, as the address of a buffer), so
   the window of an internal call is simply: argument 1 in d0, argument 2 in d1, every further
   one on the stack, the first of them at the lowest address. The callee keeps every register
   except d0 (section 2 of the ABI description). Function labels are the plain C names (as in
   the reference system), PUSHFN gives the function itself, and main is entered like every other
   function, so the native C runtime calls it directly. */
#define REGABI_WINDOW_ARGS   2   /* 4-byte arguments that fit into the d0:d1 window */
#define REGABI_SAVE_REGS     "d1-d7/a0-a4"
#define REGABI_SAVE_BYTES    48  /* 12 long registers saved by REGABI_SAVE_REGS */
#define EXTCALL_TMP_BYTES   128  /* size of tc_extcall_tmp: stack bytes of one call (window path) */
#define REGABI_FPSAVE_BYTES  24  /* fp0/fp1 in extended format, 12 bytes each */
#define FUNC_PREFIX          ""  /* assembler prefix of a QCC function name: the plain C name */
/*-------------------------------------------------------------------------------------------------
 * Function:    isRegisterName
 * Description: Check whether a name is spelled like a 68k register (d0-d7, a0-a7, fp0-fp7, sp, pc,
 *              sr, ccr, usp, vbr, ...), in any mix of upper and lower case, as the assembler
 *              accepts register names case-insensitively. Function labels carry no prefix, so such
 *              a function name would turn "bsr d4" into a register operand; the backend rejects it.
 * Parameter:   const char* name                      source name
 * Return:      int                                   1 for a register name
 *-------------------------------------------------------------------------------------------------*/
static int isRegisterName(const char* name) {
	static const char* const special[] = {
		"sp", "pc", "sr", "ccr", "usp", "ssp", "msp", "isp", "vbr", "sfc", "dfc", "cacr", "caar",
		"fpcr", "fpsr", "fpiar", NULL
	};
	char low[8];
	size_t n = strlen(name);
	size_t i;
	if (n >= sizeof(low)) return 0;
	for (i = 0; i <= n; i++)
		low[i] = (name[i] >= 'A' && name[i] <= 'Z') ? (char)(name[i] - 'A' + 'a') : name[i];
	if ((low[0] == 'd' || low[0] == 'a') && low[1] >= '0' && low[1] <= '7' && low[2] == '\0') return 1;
	if (low[0] == 'f' && low[1] == 'p' && low[2] >= '0' && low[2] <= '7' && low[3] == '\0') return 1;
	for (i = 0; special[i] != NULL; i++)
		if (strcmp(low, special[i]) == 0) return 1;
	return 0;
}
/* QCC-DEFMODUL phase 4 (2026-11-10): driver/manager modules. MODHEADER and
   DISPATCHTAB are evaluated; implemented only in the -native format
   (psect). */
#define DISPATCH_SLOTS 32
static int  modIsDriver = 0;                       /* MODHEADER type=DRIVER */
static int  modIsManager = 0;                      /* MODHEADER type=MANAGER */
static char modName[NAME_LEN] = "";
static char modAttr[24] = "0x8000";
static int  modEdition = 1;
static int32_t modStack = 0;                       /* for drivers: static storage size */
static int  dispatchCount = 0;
static char dispatchSym[DISPATCH_SLOTS][NAME_LEN]; /* "0" = empty slot */
static char psectName[NAME_LEN] = "tc_prog";
/* -unit=<name> groups artificially split IR parts that originated from one
   translation unit.  It deliberately affects only static-symbol mangling:
   normal multi-file builds keep using their individual psect name. */
static char staticUnit[NAME_LEN] = "";
/*-------------------------------------------------------------------------------------------------
 * Function:    fullCommentPrefix
 * Description: Return the prefix for full comment lines of the output format ('*' native, ';'
 *              vasm).
 * Parameter:   none
 * Return:      const char*                           comment prefix
 *-------------------------------------------------------------------------------------------------*/
static const char* fullCommentPrefix(void) { return nativeMode ? "*" : ";"; }
/* Register use of the target C ABI on the 68K: a5 = frame/local pointer, a6 = STATIC STORAGE
   POINTER (not the frame pointer!). The C runtime (cstart.r and the C library) uses a6 as a
   pointer to its own static data area THROUGHOUT the lifetime of the program
   (our code is linked into the same module). If our code overwrites it, as
   the default/vasm format does with "link a6,#N", every later real clib call
   fails with a PMMU error. This was verified on the real Q9 on 2026-07-24:
   a test module using a6 as its frame pointer and then calling _os_write
   crashed the emulator because a6 pointed to our frame instead of the real
   static data area. Therefore, only -native uses a5 as frame pointer; a6 remains
   untouched. The default/vasm format continues using a6, with no need to
   change the QCCVM/simulator tests. */
/*-------------------------------------------------------------------------------------------------
 * Function:    framePtr
 * Description: Return the frame pointer register: a5 in -native mode (a6 belongs to the C
 *              runtime), a6 otherwise.
 * Parameter:   none
 * Return:      const char*                           register name
 *-------------------------------------------------------------------------------------------------*/
static const char* framePtr(void) { return nativeMode ? "a5" : "a6"; }
/* Name mangling for static symbols (multi-file translation, 2026-07-25):
   the native assembler/linker have NO visibility concept (no xdef/xref; every label is visible to
   every other linked file -- verified empirically). Without
   mangling, "static" would fail its main purpose: independently compiled
   files could each define a private helper with the SAME name, such as their
   own "static int init()", which the linker otherwise rejects as a duplicate symbol.
   This is a convention, not enforcement; the psect name derived from the
   output filename (see main()) provides the natural per-file uniqueness. */
/*-------------------------------------------------------------------------------------------------
 * Function:    mangledName
 * Description: Build the assembler name of a QCC symbol: prefix + name, for static symbols with
 *              the per-file psect suffix.
 * Parameter:   char* buf                             receives the name
 *              const char* prefix                    symbol prefix such as "" or "tc_g_"
 *              const char* name                      source name
 *              int isStatic                          1 for a static symbol
 * Return:      char*                                 buf
 *-------------------------------------------------------------------------------------------------*/
static char* mangledName(char* buf, const char* prefix, const char* name, int isStatic) {
	if (nativeMode && isStatic) sprintf(buf, "%s%s__%s", prefix, name,
		staticUnit[0] ? staticUnit : psectName);
	else sprintf(buf, "%s%s", prefix, name);
	return buf;
}
/* vasm supports "even" (alignment to an even address), but the native
   assembler syntax has no "even" ("bad mnemonic"). It does support
   "align 4", which is stricter than "even" but is the intended alignment
   for dc.l data. */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitAlign
 * Description: Emit an alignment directive suitable for dc.l data in the current output format.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitAlign(FILE* out) {
	fputs(nativeMode ? "\talign\t4\n" : "\teven\n", out);
}

/* Memory-model switch (2026-07-25, see -largedata in main()/usage()):
   the standard model ("small") addresses EVERY global exclusively
   PC-relative ("lea tc_g_X(pc),a0") -- that is a REAL 68000 hardware limit
   (16-bit displacement, +-32 KB reach from the respective instruction), not
   an arbitrary software limit. Confirmed with the native assembler: an
   8192-element array (458 KB) is rejected with "value out of range".
   "-largedata" switches to an additional indirection table (tc_gadata, one
   4-byte entry "dc.l tc_g_X" per global IN globals[] ORDER, see emitIR()
   further down) -- the linker resolves "dc.l tc_g_X" as an ABSOLUTE address
   (normal relocation, no distance limit).
   The ORIGINAL design (until the evening of 2026-07-25) loaded EVERY table
   entry via its OWN PC-relative label "movea.l tc_ga_X(pc),reg" -- that
   broke in the first genParserC-like scaling test (codegen.tc with many
   functions BEFORE the table, which itself lies AFTER all the function
   code): "main" (always emitted first since the function table fix) could
   no longer reach the table via a PC-relative label as soon as the WHOLE
   function code between main and the table exceeded 32 KB -- the same
   limit, only this time for the TABLE ACCESS ITSELF instead of for the data
   behind it. FIXED following EXACTLY the same pattern as tc_functab/a4 (see
   the emitCall() comment): ONE register (a3) is set ONCE at program start to
   the absolute address of tc_gadata ("lea tc_gadata(pc),a3" -- the table
   deliberately lies DIRECTLY after tc_functab, i.e. BEFORE all function
   body texts, so it always stays reachable). Every global access then
   becomes "move.l <gidx*4>(a3),reg" -- a3-relative addressing also has only
   a 16-bit displacement, but the table grows only with the NUMBER of globals
   (4 bytes per entry), not with the code SIZE. a3 was not used anywhere in
   the backend before (a0=scalar scratch, a1=buffer in
   tc_putint/tc_putuint/tc_putchar, a2=call scratch for emitCall,
   a4=function table, a5/a6=frame pointer depending on nativeMode). */
	/* IMPORTANT (2026-07-26, found live on Q9; see emitCall()): tc_gadata now
	   contains link-time offsets (target minus table base), not absolute
	   addresses. move.l loads the offset and adda.l a3,reg forms the runtime
	   address; reg is always an address register (a0).
	   SECOND FINDING: according to the target C library ABI, a3 (like a4 and
	   a0-a2) is a temporary register. Only d0/d1, a5, a6, and a7 are reserved.
	   Any external library function may overwrite a3. The original design,
	   which initialized a3 once at program start, therefore failed after the
	   first external call. Reloading with lea X(pc) before every access was
	   also rejected by the assembler when the table was beyond the 16-bit
	   PC-relative range. The fix is to reload a3/a4 immediately after every
	   CALLEXT/CALLEXTP, where corruption can occur; the refresh is always close
	   to the call. emitLeaGlobal()/emitCall() remain unchanged and use the most
	   recently refreshed bases. */
/* A global is ALL ZERO when no initializer assigns a value: an array without
   any GINIT or a scalar with initial value 0. These belong
   in the remote vsect; arrays WITH GINIT remain in the psect or their values
   would be lost. */
/*-------------------------------------------------------------------------------------------------
 * Function:    globalAllZero
 * Description: Check whether a global is completely zero-initialized (array without GINIT or
 *              scalar with value 0).
 * Parameter:   Global* g                             global variable
 * Return:      int                                   1 if all zero
 *-------------------------------------------------------------------------------------------------*/
static int globalAllZero(Global* g) {
	if (g->isArray) return !g->hasGinit;
	return g->initialValue == 0;
}
/* Does this global reside in the remote vsect? Keep the decision in one place
   because it is needed by several emission sites (data output, tables, and
   eight access forms); an addressing rule must not be duplicated. */
/*-------------------------------------------------------------------------------------------------
 * Function:    globalRemote
 * Description: Check whether a global is placed in the remote vsect (-remotedata).
 * Parameter:   int gidx                              index into globals[]
 * Return:      int                                   1 for the remote vsect
 *-------------------------------------------------------------------------------------------------*/
static int globalRemote(int gidx) {
	if (!remoteDataMode) return 0;
	if (globals[gidx].declOnly) return 0;
	if (globals[gidx].hasInitAddr) return 0;   /* initialized, so not "remote" */
	return globalAllZero(&globals[gidx]);
}
/* Does this global live in the DATA AREA (addressed a6-relative) rather than
   in the psect? Two reasons lead there and they must not be confused: a
   zeroed global under -remotedata (vsect remote, "ds"), and a global with a
   GINITADDR (initialized vsect, "dc.l <symbol>"). The ACCESS path is the same
   for both, the OUTPUT is not -- which is why there are two predicates. */
/*-------------------------------------------------------------------------------------------------
 * Function:    globalInDataArea
 * Description: Check whether a global lives in the a6-relative data area instead of the psect.
 * Parameter:   int gidx                              index into globals[]
 * Return:      int                                   1 for the data area
 *-------------------------------------------------------------------------------------------------*/
static int globalInDataArea(int gidx) {
	if (globals[gidx].hasInitAddr) return 1;
	return globalRemote(gidx);
}
/*-------------------------------------------------------------------------------------------------
 * Function:    emitLeaGlobal
 * Description: Load the address of a global into an address register: a6-relative for the data
 *              area, via the tc_gadata table with -largedata, PC-relative otherwise.
 * Parameter:   FILE* out                             output file
 *              int gidx                              index into globals[]
 *              const char* reg                       destination address register
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLeaGlobal(FILE* out, int gidx, const char* reg) {
	if (globalInDataArea(gidx)) {
		/* a6 = process data base (static storage pointer of the C ABI). In
		   -native mode a5 is the frame pointer, so a6 remains untouched. A vsect
		   symbol value is an offset within this area, inserted by the linker at
		   link time; no runtime relocation or distance limit is needed because
		   the immediate is 32 bits wide. */
		char gAsmName[NAME_LEN + 40];
		mangledName(gAsmName, "tc_g_", globals[gidx].name, globals[gidx].isStatic);
		fprintf(out, "\tmovea.l\t#%s,%s\n\tadda.l\ta6,%s\n", gAsmName, reg, reg);
	} else if (largeDataMode) {
		fprintf(out, "\tmove.l\t%d(a3),%s\n\tadda.l\ta3,%s\n", gidx * 4, reg, reg);
	} else {
		char gAsmName[NAME_LEN + 40];
		mangledName(gAsmName, "tc_g_", globals[gidx].name, globals[gidx].isStatic);
		char op[NAME_LEN + 48];
		fprintf(out, "\tlea\t%s,%s\n", pcOperand(op, gAsmName, !globals[gidx].declOnly), reg);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print an error message and terminate with exit status 1.
 * Parameter:   const char* msg                       message text
 * Return:      void                                  does not return
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char* msg) {
	fprintf(stderr, "qcc_backend: %s\n", msg);
	exit(1);
}
#include "qcc_backend_peephole.c"

/*-------------------------------------------------------------------------------------------------
 * Function:    findFunction
 * Description: Look up a function by name.
 * Parameter:   const char* name                      function name
 * Return:      int                                   index into funcs[], -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int findFunction(const char* name) {
	int i;
	for (i = 0; i < funcCount; i++) if (strcmp(funcs[i].name, name) == 0) return i;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    findGlobal
 * Description: Look up a global variable by name via the hash index.
 * Parameter:   const char* name                      variable name
 * Return:      int                                   index into globals[], -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int findGlobal(const char* name) {
	unsigned int hash = 5381u;
	unsigned int slot;
	int i;
	for (i = 0; name[i] != '\0'; i++)
		hash = ((hash << 5) + hash) ^ (unsigned char)name[i];
	if (globalHashSize == 0) return -1;
	slot = hash & (globalHashSize - 1);
	for (i = 0; i < globalHashSize; i++) {
		int entry = globalHash[slot];
		if (entry == 0) return -1;
		if (strcmp(globals[entry - 1].name, name) == 0) return entry - 1;
		slot = (slot + 1) & (globalHashSize - 1);
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    indexGlobal
 * Description: Enter a global variable into the open-addressed hash index.
 * Parameter:   int idx                               index into globals[]
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void indexGlobalSlot(int idx) {
	unsigned int hash = 5381u;
	unsigned int slot;
	int i;
	const char* name = globals[idx].name;
	for (i = 0; name[i] != '\0'; i++)
		hash = ((hash << 5) + hash) ^ (unsigned char)name[i];
	slot = hash & (globalHashSize - 1);
	for (i = 0; i < globalHashSize; i++) {
		if (globalHash[slot] == 0) {
			globalHash[slot] = idx + 1;
			return;
		}
		slot = (slot + 1) & (globalHashSize - 1);
	}
	fatal("internal error: global index full");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    indexGlobal
 * Description: Enter a global variable into the hash index; the index doubles and is rebuilt
 *              when it would become more than half full.
 * Parameter:   int idx                               index into globals[]
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void indexGlobal(int idx) {
	if ((idx + 1) * 2 > globalHashSize) {
		int n = globalHashSize > 0 ? globalHashSize * 2 : 1024;
		int k;
		while ((idx + 1) * 2 > n) n = n * 2;
		free((char*)globalHash);
		globalHash = (int*)malloc(n * (int)sizeof(int));
		if (!globalHash) fatal("out of memory for the global index");
		for (k = 0; k < n; k++) globalHash[k] = 0;
		globalHashSize = n;
		for (k = 0; k < idx; k++) indexGlobalSlot(k);
	}
	indexGlobalSlot(idx);
}

/* -largedata (function-call part, 2026-07-25, requested as "automatically
   build a jump table when calls are too far away"): like lea(pc), bsr uses a
   16-bit PC-relative displacement. This does NOT affect internal bra/beq/bne
   targets within one function (LABEL/JMP/JZ/JNZ are bounded by one function),
   but it does affect cross-function calls (CALL/CALLP and runtime helpers such
   as tc_mul_i32) whose call sites may be spread across an arbitrarily large
   program.
   Solution: one register (a4) is initialized ONCE at program start with the
   address of a small table (tc_functab), deliberately placed directly after
   tc_start/main so it remains reachable regardless of the size of the rest of
   the program. Each call becomes "move.l N(a4),a2\njsr (a2)" instead of
   "bsr X". The table grows only with the NUMBER of functions (4 bytes per
   entry), not with code size, so a4-relative addressing remains practical.
   a2 is used as scratch (NOT a0/a1): a0 carries a pointer across IPADDN's bsr,
   while a1 is used as a buffer pointer by tc_putint/tc_putuint/tc_putchar;
   a2 is demonstrably free at every affected call site. */
/*-------------------------------------------------------------------------------------------------
 * Function:    helperTableOffset
 * Description: Return the table offset of a runtime helper (tc_mul_i32, tc_div_i32, ...) in
 *              tc_functab.
 * Parameter:   const char* rawName                   helper name
 * Return:      int                                   byte offset, -1 if the name is not a helper
 *-------------------------------------------------------------------------------------------------*/
static int helperTableOffset(const char* rawName) {
	/* WRITTEN OUT INSTEAD OF A TABLE so QCC can compile this file
	   (2026-09-07): QCC's subset does not support a pointer array with an
	   initializer list, and a preceding "static" inside the function also
	   fails silently (final status FAIL, no diagnostic). The backend must be
	   self-compilable or it can never run on the 68030. This order is the table
	   order and determines the returned offset i * 4; inserting an entry shifts
	   all offsets in the -largedata function table. */
	if (strcmp(rawName, "tc_mul_i32")  == 0) return 0;
	if (strcmp(rawName, "tc_div_i32")  == 0) return 4;
	if (strcmp(rawName, "tc_udiv_u32") == 0) return 8;
	if (strcmp(rawName, "tc_mod_i32")  == 0) return 12;
	if (strcmp(rawName, "tc_umod_u32") == 0) return 16;
	if (strcmp(rawName, "tc_putint")   == 0) return 20;
	if (strcmp(rawName, "tc_putuint")  == 0) return 24;
	if (strcmp(rawName, "tc_putchar")  == 0) return 28;
	/* long long (2026-09-23): tc_mul_i64/tc_div_i64/tc_mod_i64 are
	   DELIBERATELY NOT entered here -- their call sites (QMUL/QDIV/QMOD) always
	   use a plain "bsr", never emitCall()/this table, see the comment
	   there. */
	fatal("internal error: unknown runtime helper for -largedata function table");
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitTableBases
 * Description: Rebuild the large-data table bases a4/a3 of this psect from an instruction-local
 *              anchor. The anchor is deliberately close to its use: a function name or a
 *              synthetic return label can never exceed the 68000's PC-relative range.
 * Parameter:   FILE* out                             output file
 *              const char* anchor                    label near the current position
 *              const char* psect                     psect name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitTableBases(FILE* out, const char* anchor, const char* psect) {
	fprintf(out, "\tlea\t%s(pc),a4\n", anchor);
	fprintf(out, "\tadda.l\t#(tc_functab__%s-%s),a4\n", psect, anchor);
	fprintf(out, "\tlea\t%s(pc),a3\n", anchor);
	fprintf(out, "\tadda.l\t#(tc_gadata__%s-%s),a3\n", psect, anchor);
}

/* Emits a call to an ALREADY MANGLED assembler name (for QCC functions,
   tableOffset = funcIndex*4) OR to a raw runtime-helper name
   (tableOffset = helperTableOffset(...)). In small mode it emits the unchanged
   "bsr asmName"; in large mode it uses a4/a2 table indirection as described
   above.
   IMPORTANT (2026-07-26, found live on Q9): the table NO longer contains
   absolute addresses (see the tc_functab emission comment) -- after the
   move.l, a2 first holds the link-time offset (target minus table base);
   "adda.l a4,a2" turns it into the real runtime address (a4 is already
   loaded correctly via "lea (pc)").
   SECOND FINDING (2026-07-26, see the emitLeaGlobal() comment): according
   to the target C library ABI, a4 is just as much a pure temporary register
   as a3 -- every external library function may destroy it. Fix (after the
   rejected attempt to reload a4 here on EVERY call -- which broke the
   assembler with "value out of range", see the emitLeaGlobal() comment):
   a4 is instead reloaded ONLY directly AFTER every CALLEXT/CALLEXTP (where
   it can get broken). */
/* BUG 5 (2026-07-26, found live on Q9, the fifth -largedata bug in this
   session): since the bug-4 fix every function refreshes a3/a4 RIGHT AFTER
   its own "link" to ITS OWN table -- which also means: AFTER returning from
   ANY internal call (CALL/CALLP, also runtime helpers such as tc_putint)
   a3/a4 point to the table of the CALLED function, NO longer to the own one!
   With a same-file call this does not show (same table); with a cross-file
   call (FUNCDECL target in ANOTHER file, e.g. tcCopyBounded in codegen.tc
   called from ebnf.tc) a4 then points to the TABLE OF THE FOREIGN FILE --
   the next table access in the caller (e.g. a simple putchar(...) directly
   after the call) thus loads a completely wrong function pointer and crashes
   ("PMMU: Unhandled Table C/D mode 0", immediate complete crash of the
   emulator). Proven live by targeted bisection: entering tcCopyBounded AND
   its complete function body (including the loop) demonstrably run without
   errors -- the error occurs exactly between its return and the next table
   access in the caller. FIX: after EVERY internal call (jsr via the table)
   the CALLER immediately refreshes a3/a4 to ITS OWN table again -- via a
   self-referencing lea+adda to a NEW local label emitted right at this spot
   (not to the function name itself, which could be too far away for a call
   in the middle of a long function -- exactly the same distance problem the
   bug-4 fix already had to solve once). */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitCall
 * Description: Emit a call to an already mangled assembler name: bsr in the small model, table
 *              indirection via a4/a2 with -largedata, followed by the refresh of the table bases.
 * Parameter:   FILE* out                             output file
 *              const char* asmName                   assembler name of the target
 *              int tableOffset                       offset of the target in tc_functab
 *              int* serial                           label counter
 *              const char* psectName                 psect name of this file
 *              int targetLocal                       1 = the target is defined in this file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitCall(FILE* out, const char* asmName, int tableOffset, int* serial, const char* psectName,
                     int targetLocal) {
	if (largeDataMode) {
		int id = (*serial)++;
		if (trampolineMode) fprintf(out, "\tbsr\t%s\n", asmName);
		else fprintf(out, "\tmove.l\t%d(a4),a2\n\tadda.l\ta4,a2\n\tjsr\t(a2)\n", tableOffset);
		fprintf(out, "tc_callret_%d__%s:\n", id, psectName);
		/* The callee may use a3/a4 as ABI scratch registers.  Rebuild both
		   table bases from this nearby return label before the caller continues. */
		{
			char anchor[NAME_LEN + 40];
			sprintf(anchor, "tc_callret_%d__%s", id, psectName);
			emitTableBases(out, anchor, psectName);
		}
	} else {
		fprintf(out, "\t%s\t%s\n", callInsn(targetLocal), asmName);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isNumWord
 * Description: Check whether an IR type word denotes a scalar value type.
 * Parameter:   const char* w                         IR type word
 * Return:      int                                   1 for a scalar type word
 *-------------------------------------------------------------------------------------------------*/
static int isNumWord(const char* w) {
	return strcmp(w, "i") == 0 || strcmp(w, "u") == 0 || strcmp(w, "c") == 0 || strcmp(w, "b") == 0 ||
	       strcmp(w, "h") == 0 || strcmp(w, "p") == 0 || strcmp(w, "d") == 0 || strcmp(w, "q") == 0 ||
	       strcmp(w, "C") == 0 || strcmp(w, "H") == 0 || strcmp(w, "f") == 0;
}

/* Byte size of a type tag for LOAD/STORE width and pointer/index scaling
   (2026-09-09, replacing the former isByteWord(): short adds a third size, so
   a boolean is no longer sufficient). 'h' -> 2; everything else remains as
   before (pointer 'p' and all 32-bit scalars 'i'/'u' -> 4). */
/*-------------------------------------------------------------------------------------------------
 * Function:    tagSize
 * Description: Return the size in bytes of an IR type tag on the 68k.
 * Parameter:   const char* w                         IR type tag
 * Return:      int                                   size in bytes
 *-------------------------------------------------------------------------------------------------*/
static int tagSize(const char* w) {
	if (strcmp(w, "c") == 0 || strcmp(w, "C") == 0 || strcmp(w, "b") == 0) return 1;
	if (strcmp(w, "h") == 0 || strcmp(w, "H") == 0) return 2;
	/* 'd' = double, 8 bytes (2026-09-16). A double always lives as a BLOCK,
	   never in a slot -- see docs/FLOAT_IR_ENTWURF_de.md. */
	if (strcmp(w, "d") == 0) return 8;
	/* 'q' = long long, also 8 bytes (2026-09-23) -- the same block necessity
	   as 'd'. WITHOUT this branch 'q' would fall back to the 4-byte default
	   size: wrong array stride, wrong GARRAY allocation, wrong scaling
	   everywhere tagSize() determines the element distance. */
	if (strcmp(w, "q") == 0) return 8;
	return 4;
}
/* Sign extension after a zero-extending 1- or 2-byte load into d0 (KNOWN_BUGS 15): 'C' signed
   char and 'h' short are signed, 'c' char/unsigned char and 'H' unsigned short are not.
   ext.w + ext.l instead of extb.l, which the 68000 does not have. */
static void emitLoadSignExt(FILE* out, const char* w) {
	if (strcmp(w, "C") == 0) fputs("\text.w\td0\n\text.l\td0\n", out);
	else if (strcmp(w, "h") == 0) fputs("\text.l\td0\n", out);
}
/* Shift amount for lsl.l/asr.l scaling in pointer arithmetic/indexing:
   Byte 1x (no shift), word 2x, long 4x. */
static int tagShift(const char* w) { int s = tagSize(w); return s == 1 ? 0 : s == 2 ? 1 : s == 8 ? 3 : 2; }
/* 68k size suffix for move/dc/ds. */
/*-------------------------------------------------------------------------------------------------
 * Function:    tagSuffix
 * Description: Return the 68k size suffix for a size in bytes (b, w, l).
 * Parameter:   int size                              size in bytes
 * Return:      char                                  size suffix
 *-------------------------------------------------------------------------------------------------*/
static char tagSuffix(int size) { return size == 1 ? 'b' : size == 2 ? 'w' : 'l'; }

/* Like number(), but unsigned: the two halves of a double bit pattern
   (GINITD) reach up to $FFFFFFFF and would overflow with strtol. The bit
   pattern is stored, not the numeric value. */
/*-------------------------------------------------------------------------------------------------
 * Function:    numberU
 * Description: Convert an IR operand to an unsigned value (halves of a double bit pattern).
 * Parameter:   const char* text                      operand text
 *              int line                              IR line for the error message
 * Return:      int                                   bit pattern
 *-------------------------------------------------------------------------------------------------*/
static int numberU(const char* text, int line) {
	char* end;
	uint32_t v;
	char msg[160];
	if (text[0] == '\0') { sprintf(msg, "IR line %d: number expected: %s", line, text); fatal(msg); }
	v = (uint32_t)strtoul(text, &end, 10);
	if (*end != '\0') { sprintf(msg, "IR line %d: number expected: %s", line, text); fatal(msg); }
	return (int)(unsigned int)v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    number
 * Description: Convert an IR operand to an int; aborts with the IR line number if it is not a
 *              complete number.
 * Parameter:   const char* text                      operand text
 *              int line                              IR line for the error message
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int number(const char* text, int line) {
	char* end;
	int32_t v;
	char msg[160];
	if (text[0] == '\0') { sprintf(msg, "IR line %d: number expected: %s", line, text); fatal(msg); }
	v = (int32_t)strtol(text, &end, 10);
	if (*end != '\0') { sprintf(msg, "IR line %d: number expected: %s", line, text); fatal(msg); }
	return (int)v;
}

/* POINTER SIZE OF THIS BACKEND.
   Sizes and offsets with a pointer part come from the frontend as "k+nP"
   (tcEmitNum in data/qcc.lextab): k is the pointer-free part in bytes, n the
   number of pointer sizes in it. Our own P is inserted here -- that is why
   the same IR applies to 68k and ARM64 without the frontend knowing the
   target. The resolution sits at READING time and not at the places of use:
   otherwise every number(args[i]) would have to know about it, and a
   forgotten place would be a silent computation error instead of an
   abort. */
#define QIR_PTR_SIZE 4

/* Resolve "k+nP" to its number; leave every other word unchanged.
   Deliberately parsed by hand instead of with sscanf: this source must stay
   within the subset that QCC itself can read. */
/*-------------------------------------------------------------------------------------------------
 * Function:    resolvePtrExpr
 * Description: Resolve a size or offset of the form "k+nP" to k + n * pointer size; every other
 *              word is returned unchanged.
 * Parameter:   const char* tok                       IR operand
 *              char* buf                             buffer for the resolved number
 * Return:      const char*                           tok itself or buf
 *-------------------------------------------------------------------------------------------------*/
static const char* resolvePtrExpr(const char* tok, char* buf)
{
	int i;
	int k;
	int n;
	int digits;
	i = 0; k = 0; n = 0; digits = 0;
	if (tok[0] < '0' || tok[0] > '9') return tok;
	while (tok[i] >= '0' && tok[i] <= '9') { k = k * 10 + (tok[i] - '0'); i++; }
	if (tok[i] != '+') return tok;
	i++;
	while (tok[i] >= '0' && tok[i] <= '9') { n = n * 10 + (tok[i] - '0'); i++; digits++; }
	if (digits == 0) return tok;
	if (tok[i] != 'P') return tok;
	if (tok[i + 1] != 0) return tok;
	sprintf(buf, "%d", k + QIR_PTR_SIZE * n);
	return buf;
}

/* Offsets and source line numbers are retained in definition order. */
static int64_t* functionOffsets;
static int* functionLines;
static int functionOffsetCount;
static int* functionHighest;
static int* functionArrayBytes;
static int functionOffsetCap[4];  /* capacities of the four tables above */
static FILE* irFile;

/*-------------------------------------------------------------------------------------------------
 * Function:    resetIR
 * Description: Reset instruction and operand storage for reuse by the next function.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void resetIR(void) {
	irCount = 0;
	argChunkCurrent = 0;
	argPool = 0;
	argPoolUsed = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    scanFrameInstruction
 * Description: Collect local slot and array sizes while scanning a function body.
 * Parameter:   const char* op                        instruction opcode
 *              int line                              source line
 *              int index                             function definition index
 * Return:      int                                   nonzero if the instruction was consumed
 *-------------------------------------------------------------------------------------------------*/
static int scanFrameInstruction(const char* op, int line, int index) {
	char* args[MAX_ARGS];
	char ptrBuf[32];
	char msg[300];
	char* tok;
	int argc = 0;
	int slot;
	int len;
	int align;
	int size;
	int isArray = strcmp(op, "LARRAY") == 0;
	if (!isArray && strcmp(op, "LOADL") != 0 && strcmp(op, "STOREL") != 0 &&
		strcmp(op, "LOADC") != 0 && strcmp(op, "STOREC") != 0 &&
		strcmp(op, "LOADCS") != 0 && strcmp(op, "STORECS") != 0 &&
		strcmp(op, "LOADLH") != 0 && strcmp(op, "STORELH") != 0 &&
		strcmp(op, "LOADLHU") != 0 && strcmp(op, "STORELHU") != 0 &&
		strcmp(op, "LOADP") != 0 && strcmp(op, "STOREP") != 0 &&
		strcmp(op, "ADDRL") != 0 && strcmp(op, "VASTART") != 0 &&
		strcmp(op, "VAARG") != 0) return 0;
	while ((tok = strtok(NULL, " \t\r\n")) != 0) {
		if (argc < MAX_ARGS) args[argc] = tok;
		argc++;
	}
	if (argc > 0) {
		slot = number(resolvePtrExpr(args[0], ptrBuf), line);
		if (slot < 0) { sprintf(msg, "IR line %d: negative local slot", line); fatal(msg); }
		if (slot > functionHighest[index]) functionHighest[index] = slot;
	}
	if (isArray) {
		if (argc != 3) fatal("invalid LARRAY");
		len = number(resolvePtrExpr(args[2], ptrBuf), line);
		if (len <= 0) fatal("LARRAY length must be positive");
		size = tagSize(args[1]);
		align = size == 1 ? 1 : 2;
		functionArrayBytes[index] = (functionArrayBytes[index] + align - 1) & ~(align - 1);
		functionArrayBytes[index] += len * size;
	}
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    readIR
 * Description: Read permanent directives on the first pass or one function on the second pass.
 *              Resolve pointer-size operands and record positions before function markers.
 * Parameter:   const char* path                      IR file on the first pass
 *              int functionIndex                    function index, or -1 on the first pass
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void readIR(const char* path, int functionIndex) {
	char ptrBuf[32];
	FILE* fp;
	char raw[LINE_LEN];
	int line = 0;
	char* tok;
	Instr* insP;
	char msg[300];
	int ai;
	int inFunction = 0;
	int64_t markerOffset = -1;
	int markerLine = 0;
	int64_t offset = 0;

	if (functionIndex < 0) {
		fp = fopen(path, "r");
		if (!fp) { sprintf(msg, "cannot read IR: %s", path); fatal(msg); }
		irFile = fp;
	} else {
		fp = irFile;
		if (fseek(fp, functionOffsets[functionIndex], SEEK_SET) != 0) fatal("cannot seek IR");
		line = functionLines[functionIndex] - 1;
	}
	for (;;) {
		if (functionIndex < 0 && !inFunction) {
			offset = (int64_t)ftell(fp);
			if (offset < 0) fatal("cannot locate IR position");
		}
		if (!fgets(raw, sizeof(raw), fp)) break;
		line++;
		tok = strtok(raw, " \t\r\n");
		if (!tok || tok[0] == '#') continue;
		if (tok[0] == ';' && strncmp(tok, ";@Q9SRC", 7) != 0) continue;
		if (strcmp(tok, "OK") == 0 || strcmp(tok, "FAIL") == 0) continue;
		if (functionIndex < 0) {
			if (inFunction && strcmp(tok, ";@Q9SRC") == 0) continue;
			if (strcmp(tok, ";@Q9SRC") == 0) {
				if (markerOffset < 0) { markerOffset = offset; markerLine = line; }
			} else {
				if (strcmp(tok, "FUNC") == 0) {
					functionOffsets = (int64_t*)growTable((char*)functionOffsets, &functionOffsetCap[0], functionOffsetCount + 1, (int)sizeof(int64_t), "function offset");
					functionLines = (int*)growTable((char*)functionLines, &functionOffsetCap[1], functionOffsetCount + 1, (int)sizeof(int), "function line");
					functionHighest = (int*)growTable((char*)functionHighest, &functionOffsetCap[2], functionOffsetCount + 1, (int)sizeof(int), "function slot");
					functionArrayBytes = (int*)growTable((char*)functionArrayBytes, &functionOffsetCap[3], functionOffsetCount + 1, (int)sizeof(int), "function array");
					functionHighest[functionOffsetCount] = -1;
					functionArrayBytes[functionOffsetCount] = 0;
					functionOffsets[functionOffsetCount] = markerOffset >= 0 ? markerOffset : offset;
					functionLines[functionOffsetCount++] = markerOffset >= 0 ? markerLine : line;
					inFunction = 1;
				}
				markerOffset = -1;
			}
			if (inFunction && functionOffsetCount > 0 &&
				scanFrameInstruction(tok, line, functionOffsetCount - 1)) continue;
			if (inFunction && strcmp(tok, "FUNC") != 0 && strcmp(tok, "ENDFUNC") != 0 &&
				strcmp(tok, "GLOBAL") != 0 && strcmp(tok, "GARRAY") != 0 &&
				strncmp(tok, "GINIT", 5) != 0 && strcmp(tok, "GLOBALDECL") != 0 &&
				strcmp(tok, "FUNCDECL") != 0 && strcmp(tok, "CALLEXT") != 0 &&
				strcmp(tok, "CALLEXTP") != 0 && strcmp(tok, "CALLEXTD") != 0 &&
				strcmp(tok, ";@Q9SRC") != 0) continue;
			if (strcmp(tok, "ENDFUNC") == 0) inFunction = 0;
		} else {
			if (strcmp(tok, "FUNC") == 0) inFunction = 1;
			if (strcmp(tok, "ENDFUNC") == 0 && inFunction) {
				/* Parse the closing instruction, then stop after this iteration. */
				inFunction = 2;
			}
		}
		if ((irCount >> IR_BLOCK_SHIFT) >= irBlockCount) {
			irBlocks = (Instr**)growTable((char*)irBlocks, &irBlockCap, irBlockCount + 1, (int)sizeof(char*), "IR block");
			irBlocks[irBlockCount] = (Instr*)malloc(IR_BLOCK_LINES * sizeof(Instr));
			if (!irBlocks[irBlockCount]) fatal("IR: out of memory");
			irBlockCount++;
		}
		if (strcmp(tok, "DISPATCHTAB") == 0) {
			int slot = 0;
			insP = irAt(irCount++);
			strncpy(insP->op, tok, OP_LEN - 1); insP->op[OP_LEN - 1] = '\0';
			insP->line = line;
			insP->argc = 0;
			for (ai = 0; ai < MAX_ARGS; ai++) insP->args[ai] = argEmpty;
			while ((tok = strtok(NULL, " \t\r\n")) != NULL) {
				if (slot < DISPATCH_SLOTS) {
					const char* v = strchr(tok, '=');
					v = v ? v + 1 : tok;
					if (!*v) { sprintf(msg, "IR line %d: empty DISPATCHTAB slot", line); fatal(msg); }
					strncpy(dispatchSym[slot], v, NAME_LEN - 1);
					dispatchSym[slot][NAME_LEN - 1] = '\0';
					slot++;
				}
				insP->argc++;
			}
			dispatchCount = slot;
			continue;
		}
		insP = irAt(irCount++);
		if (strcmp(tok, ";@Q9SRC") == 0) {
			char* sourceLine = strtok(NULL, " \t\r\n");
			char* sourceFile = strtok(NULL, " \t\r\n");
			strcpy(insP->op, "Q9SRC"); insP->line = line; insP->argc = 0;
			for (ai = 0; ai < MAX_ARGS; ai++) insP->args[ai] = argEmpty;
			if (sourceLine && sourceFile) {
				insP->args[0] = argIntern(sourceLine, line); insP->args[1] = argIntern(sourceFile, line); insP->argc = 2;
			}
			continue;
		}
		strncpy(insP->op, tok, OP_LEN - 1); insP->op[OP_LEN - 1] = '\0';
		insP->line = line;
		insP->argc = 0;
		/* Initialize every slot to the empty string. Unused arguments formerly
		   contained "" in the zero-initialized array, and readers may continue
		   relying on that behavior. */
		for (ai = 0; ai < MAX_ARGS; ai++) insP->args[ai] = argEmpty;
		while ((tok = strtok(NULL, " \t\r\n")) != NULL) {
			if (insP->argc < MAX_ARGS) {
				insP->args[insP->argc] = argIntern(resolvePtrExpr(tok, ptrBuf), line);
			}
			insP->argc++;
		}
		if (functionIndex >= 0 && inFunction == 2) break;
	}
	if (ferror(fp)) fatal("cannot read IR");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    collectGlobals
 * Description: Collect all global variables and their initializers from the IR into globals[].
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void collectGlobals(void) {
	/* GLOBAL/GARRAY/GINIT may now appear INSIDE a function: a "static" local
	   variable (Data/qcc.lextab, tc_staticlocal) is registered as an ordinary
	   GLOBAL at the exact source position of its declaration, possibly in the
	   middle of a FUNC...ENDFUNC span. collectFunctions() still verifies that
	   every line is either GLOBAL/GARRAY/GINIT or inside an open function, so a
	   line between functions and outside every FUNC span remains an error. */
	int i, gi, idx, len;
	char msg[300];
	globalCount = 0;
	for (i = 0; i < globalHashSize; i++) globalHash[i] = 0;
	for (i = 0; i < irCount; i++) {
		Instr* insP = irAt(i);
		if (strcmp(insP->op, "GINITADDR") == 0 || strcmp(insP->op, "GINITADDRAT") == 0) {
			/* GINITADDR <name> <slot> <target> [<offset>]: the slot of a pointer array or a
			   pointer; GINITADDRAT <name> <byte offset> <target> [<offset>]: a pointer field in
			   the byte block of a structure (2026-12-08). The target is a global or a
			   function, the optional offset a byte offset into it. */
			int found = 0;
			int at = strcmp(insP->op, "GINITADDRAT") == 0;
			if (insP->argc != 3 && insP->argc != 4) fatal("invalid GINITADDR");
			gi = findGlobal(insP->args[0]);
			if (gi >= 0) {
					idx = number(insP->args[1], insP->line);
					if (at && (globals[gi].elemSize != 1 || idx < 0 || idx + 4 > globals[gi].length))
						fatal("GINITADDRAT offset outside the object");
					if (!at && (idx < 0 || (globals[gi].isArray && idx >= globals[gi].length)))
						fatal("GINITADDR index outside the array");
					initAddrGidx = (int*)growTable((char*)initAddrGidx, &initAddrCap[0], initAddrCount + 1, (int)sizeof(int), "GINITADDR");
					initAddrIdx = (int*)growTable((char*)initAddrIdx, &initAddrCap[1], initAddrCount + 1, (int)sizeof(int), "GINITADDR");
					initAddrSym = (char**)growTable((char*)initAddrSym, &initAddrCap[2], initAddrCount + 1, (int)sizeof(char*), "GINITADDR");
					initAddrAdd = (int*)growTable((char*)initAddrAdd, &initAddrCap[3], initAddrCount + 1, (int)sizeof(int), "GINITADDR");
					initAddrAt = (int*)growTable((char*)initAddrAt, &initAddrCap[4], initAddrCount + 1, (int)sizeof(int), "GINITADDR");
					initAddrGidx[initAddrCount] = gi;
					initAddrIdx[initAddrCount] = idx;
					initAddrSym[initAddrCount] = (char*)malloc(strlen(insP->args[2]) + 1);
					if (!initAddrSym[initAddrCount]) fatal("out of memory for initializer");
					strcpy(initAddrSym[initAddrCount], insP->args[2]);
					initAddrAdd[initAddrCount] = insP->argc == 4 ? number(insP->args[3], insP->line) : 0;
					initAddrAt[initAddrCount] = at;
					initAddrCount++;
					globals[gi].hasInitAddr = 1;
					found = 1;
			}
			if (!found) fatal("GINITADDR for unknown global variable");
			continue;
		}
		/* GINITF: a float initial value, one 32-bit IEEE single bit pattern (2026-12-05) */
		if (strcmp(insP->op, "GINIT") == 0 || strcmp(insP->op, "GINITF") == 0) {
			int found = 0;
			if (insP->argc != 3) fatal("invalid GINIT");
			gi = findGlobal(insP->args[0]);
			if (gi >= 0 && globals[gi].isArray) {
					int* initP;
					idx = number(insP->args[1], insP->line);
					if (idx < 0 || idx >= globals[gi].length) fatal("GINIT index outside the array");
					/* An array without GINIT needs no initializer storage (see the zero
					   fill in emitIR()); with the first GINIT it gets storage for its
					   whole length (2026-12-08, before: at most MAX_ARRAY_LEN elements). */
					if (globals[gi].init == NULL) {
						globals[gi].init = initAlloc(globals[gi].length, insP->line);
						globals[gi].initLen = globals[gi].length;
					}
					/* Use an intermediate pointer so QCC can translate this file
					   (2026-09-07): nested indexing through a pointer field is outside
					   the supported subset. The intermediate pointer is the idiom used
					   throughout this file. */
					initP = globals[gi].init;
					if (strcmp(insP->op, "GINITF") == 0) initP[idx] = (int)(uint32_t)strtoul(insP->args[2], 0, 10);
					else initP[idx] = number(insP->args[2], insP->line);
					if (globals[gi].elemSize == 1) initP[idx] &= 255;
					else if (globals[gi].elemSize == 2) initP[idx] &= 65535;
					globals[gi].hasGinit = 1;
					found = 1;
			}
			if (!found) fatal("GINIT for unknown array");
			continue;
		}
		if (strcmp(insP->op, "GINITAT") == 0) {
			/* Field value of a global struct at a BYTE offset. The block is a char
			   array, an int field occupies FOUR bytes in it -- and only the
			   backend knows in which order they lie. The 68k is BIG-ENDIAN: the
			   most significant byte first. That is exactly why there is an opcode
			   of its own and not four GINIT from the frontend. */
			int foundA = 0;
			if (insP->argc != 4) fatal("invalid GINITAT");
			gi = findGlobal(insP->args[0]);
			if (gi >= 0 && globals[gi].isArray) {
					int* initA;
					int fsz = tagSize(insP->args[2]);
					int val = number(insP->args[3], insP->line);
					int b;
					idx = number(insP->args[1], insP->line);
					if (idx < 0 || idx + fsz > globals[gi].length) fatal("GINITAT offset outside the object");
					if (globals[gi].init == NULL) {
						globals[gi].init = initAlloc(globals[gi].length, insP->line);
						globals[gi].initLen = globals[gi].length;
					}
					initA = globals[gi].init;
					for (b = 0; b < fsz; b++)
						initA[idx + b] = (int)(((unsigned int)val >> (8 * (fsz - 1 - b))) & 0xffu);
					globals[gi].hasGinit = 1;
					foundA = 1;
			}
			if (!foundA) fatal("GINITAT for unknown object");
			continue;
		}
		if (strcmp(insP->op, "GINITD") == 0) {
			/* Initial value of a global double: two 32-bit halves, hi first
			   (like PUSHD). init[] holds ONE int per element, so a double needs
			   TWO places -- that is why length*2 is allocated here and 2*idx
			   used for indexing. */
			int foundD = 0;
			if (insP->argc != 4) fatal("invalid GINITD");
			gi = findGlobal(insP->args[0]);
			if (gi >= 0 && globals[gi].isArray) {
					int* initD;
					idx = number(insP->args[1], insP->line);
					if (idx < 0 || idx >= globals[gi].length) fatal("GINITD index outside the array");
					if (globals[gi].init == NULL) {
						globals[gi].init = initAlloc(globals[gi].length * 2, insP->line);
						globals[gi].initLen = globals[gi].length * 2;
					}
					initD = globals[gi].init;
					initD[2 * idx] = numberU(insP->args[2], insP->line);
					initD[2 * idx + 1] = numberU(insP->args[3], insP->line);
					globals[gi].hasGinit = 1;
					foundD = 1;
			}
			if (!foundD) fatal("GINITD for unknown array");
			continue;
		}
		if (strcmp(insP->op, "GINITQ") == 0) {
			/* long long (2026-09-23): the same two-halves storage as GINITD two
			   lines above, only integer instead of IEEE-754 -- the output side
			   (see below, ".dc.l" emission) treats both identically anyway,
			   because only raw 32-bit words are written there. */
			int foundQ = 0;
			if (insP->argc != 4) fatal("invalid GINITQ");
			gi = findGlobal(insP->args[0]);
			if (gi >= 0 && globals[gi].isArray) {
					int* initQ;
					idx = number(insP->args[1], insP->line);
					if (idx < 0 || idx >= globals[gi].length) fatal("GINITQ index outside the array");
					if (globals[gi].init == NULL) {
						globals[gi].init = initAlloc(globals[gi].length * 2, insP->line);
						globals[gi].initLen = globals[gi].length * 2;
					}
					initQ = globals[gi].init;
					initQ[2 * idx] = numberU(insP->args[2], insP->line);
					initQ[2 * idx + 1] = numberU(insP->args[3], insP->line);
					globals[gi].hasGinit = 1;
					foundQ = 1;
			}
			if (!foundQ) fatal("GINITQ for unknown array");
			continue;
		}
		if (strcmp(insP->op, "GLOBAL") != 0 && strcmp(insP->op, "GARRAY") != 0) continue;
		if (strcmp(insP->op, "GARRAY") == 0) {
			/* Fourth argument (2026-07-25, multi-file translation): optional
			   isstatic flag, not interpreted here (see collectFunctions/GLOBALDECL/
			   FUNCDECL). */
			if ((insP->argc != 3 && insP->argc != 4) || !isNumWord(insP->args[1])) fatal("invalid GARRAY");
			if (findGlobal(insP->args[0]) >= 0) fatal("duplicate global variable");
			len = number(insP->args[2], insP->line);
			if (len <= 0) fatal("GARRAY length must be positive");
			/* No MAX_ARRAY_LEN limit here; see the GINIT comment above. A large
			   array never assigned by GINIT needs no init[] storage and is filled
			   compactly below. */
			globals = (Global*)growTable((char*)globals, &globalCap, globalCount + 1, (int)sizeof(Global), "global");
			gi = globalCount++;
			memset(&globals[gi], 0, sizeof(Global));
			strncpy(globals[gi].name, insP->args[0], NAME_LEN - 1);
			indexGlobal(gi);
			globals[gi].elemSize = tagSize(insP->args[1]);
			globals[gi].isArray = 1;
			globals[gi].length = len;
			globals[gi].isStatic = insP->argc >= 4 && number(insP->args[3], insP->line) != 0;
			continue;
		}
		if (insP->argc != 1 && insP->argc != 2 && insP->argc != 3 && insP->argc != 4) {
			sprintf(msg, "IR line %d: invalid GLOBAL", insP->line);
			fatal(msg);
		}
		if (findGlobal(insP->args[0]) >= 0) {
			sprintf(msg, "IR line %d: duplicate global variable %s", insP->line, insP->args[0]);
			fatal(msg);
		}
		/* argc>=3 rather than ==3 (2026-07-25): the fourth argument is the optional
		   isstatic flag for multi-file translation; the type tag remains at index 2. */
		if (insP->argc >= 3 && !isNumWord(insP->args[2])) {
			sprintf(msg, "IR line %d: unknown global type", insP->line);
			fatal(msg);
		}
		globals = (Global*)growTable((char*)globals, &globalCap, globalCount + 1, (int)sizeof(Global), "global");
		gi = globalCount++;
		memset(&globals[gi], 0, sizeof(Global));
		strncpy(globals[gi].name, insP->args[0], NAME_LEN - 1);
		indexGlobal(gi);
		globals[gi].initialValue = insP->argc >= 2 ? number(insP->args[1], insP->line) : 0;
		globals[gi].elemSize = insP->argc >= 3 ? tagSize(insP->args[2]) : 4;
		globals[gi].isArray = 0;
		globals[gi].length = 1;
		globals[gi].isStatic = insP->argc >= 4 && number(insP->args[3], insP->line) != 0;
	}
	for (i = 0; i < irCount; i++) {
		Instr* insP = irAt(i);
		if (strcmp(insP->op, "GLOBALDECL") != 0) continue;
		/* The optional third word carries file-static visibility when an IR
		   file was artificially split into several -part inputs. */
		if (insP->argc != 2 && insP->argc != 3) fatal("invalid GLOBALDECL");
		if (findGlobal(insP->args[0]) >= 0) {
			sprintf(msg, "IR line %d: duplicate global variable %s", insP->line, insP->args[0]);
			fatal(msg);
		}
		globals = (Global*)growTable((char*)globals, &globalCap, globalCount + 1, (int)sizeof(Global), "global");
		gi = globalCount++;
		memset(&globals[gi], 0, sizeof(Global));
		strncpy(globals[gi].name, insP->args[0], NAME_LEN - 1);
		indexGlobal(gi);
		globals[gi].elemSize = tagSize(insP->args[1]);
		globals[gi].isStatic = insP->argc == 3 && number(insP->args[2], insP->line) != 0;
		globals[gi].declOnly = 1;
	}
}

/* Phase 4 (2026-11-10): register ABI entry for "modul driver". The
   system calls the driver routines with a1 (path descriptor or device
   descriptor), a2 (static storage), d0 and d2 (RBF: sector count, LSN). The
   C function receives them in this order as parameters 1..4; undeclared ones
   are not passed. Return: 0 -> carry cleared, otherwise carry set and the
   error code in d1.w. d2-d7/a2-a4 are preserved (the function saves a5/a6 or
   does not touch them). The entry is a generated stub before the
   function. */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitDriverEntry
 * Description: Emit the register ABI entry stub for a "modul driver" function: move a1, a2, d0,
 *              d2 into the C parameters, call the function and convert its return value into the
 *              carry/d1.w error convention.
 * Parameter:   FILE* out                             output file
 *              const Function* fn                    driver function
 *              const char* asmName                   assembler name of the function
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitDriverEntry(FILE* out, const Function* fn, const char* asmName) {
	static const char* const src[4] = { "a1", "a2", "d0", "d2" };
	char stub[NAME_LEN + 40];
	int k;
	if (fn->nargs > 4) fatal("modul driver: at most four parameters (a1, a2, d0, d2)");
	mangledName(stub, "tc_drv_", fn->name, fn->isStatic);
	fprintf(out, "%s:\tmovem.l\td2-d7/a2-a4,-(a7)\n", stub);
	/* register convention: parameters 3 and 4 on the stack (pushed right to left, before d0 is
	   overwritten), parameter 1 in d0 and parameter 2 in d1 */
	for (k = fn->nargs - 1; k >= REGABI_WINDOW_ARGS; k--) fprintf(out, "\tmove.l\t%s,-(a7)\n", src[k]);
	if (fn->nargs >= 2) fprintf(out, "\tmove.l\t%s,d1\n", src[1]);
	if (fn->nargs >= 1) fprintf(out, "\tmove.l\t%s,d0\n", src[0]);
	fprintf(out, "\tbsr\t%s\n", asmName);
	if (fn->nargs > REGABI_WINDOW_ARGS) fprintf(out, "\tlea\t%d(a7),a7\n", (fn->nargs - REGABI_WINDOW_ARGS) * 4);
	fputs("\tmove.w\td0,d1\n\tmovem.l\t(a7)+,d2-d7/a2-a4\n\ttst.l\td0\n", out);
	fprintf(out, "\tbne.s\t%s_err\n\tandi\t#$fe,ccr\n\trts\n", stub);
	fprintf(out, "%s_err:\n\tori\t#1,ccr\n\trts\n\n", stub);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPrologByConvention
 * Description: Emit the function prolog according to the calling convention of the modul prefix
 *              (phase 5, 2026-09-24).
 * Parameter:   FILE* out                             output file
 *              const char* asmName                   assembler name
 *              const char* convention                calling convention, empty for the default
 *              int frameBytes                        frame size in bytes
 *              const char* framePtrReg               frame pointer register
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPrologByConvention(FILE* out, const char* asmName, const char* convention,
                                   int frameBytes, const char* framePtrReg) {
	if (convention[0] == '\0' || strcmp(convention, "driver") == 0) {
		fprintf(out, "%s:\tlink\t%s,#%d\n", asmName, framePtrReg, -frameBytes);
	} else if (strcmp(convention, "interrupt") == 0) {
		fprintf(out, "%s:\tmovem.l\td0-d7/a0-a6,-(a7)\n", asmName);
		fprintf(out, "\tlink\t%s,#%d\n", framePtrReg, -frameBytes);
	} else if (strcmp(convention, "trap") == 0) {
		fprintf(out, "%s:\tmovem.l\td0-d7/a0-a6,-(a7)\n", asmName);
		fprintf(out, "\tlink\t%s,#%d\n", framePtrReg, -frameBytes);
	} else if (strcmp(convention, "naked") == 0) {
		fprintf(out, "%s:\n", asmName);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    collectFunctions
 * Description: Collect function signatures (FUNC ... ENDFUNC, FUNCDECL) and check IR structure.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void collectFunctions(void) {
	int i, open = 0;
	Function current;
	char msg[300];
	funcCount = 0;
	memset(&current, 0, sizeof(current));
	for (i = 0; i < irCount; i++) {
		Instr* insP = irAt(i);
		if (strcmp(insP->op, "Q9SRC") == 0) continue;
		if (strcmp(insP->op, "GLOBAL") == 0 || strcmp(insP->op, "GARRAY") == 0 || strcmp(insP->op, "GINIT") == 0 || strcmp(insP->op, "GINITD") == 0 || strcmp(insP->op, "GINITF") == 0 || strcmp(insP->op, "GINITQ") == 0 || strcmp(insP->op, "GINITAT") == 0 || strcmp(insP->op, "GINITADDR") == 0 || strcmp(insP->op, "GINITADDRAT") == 0) {
			/* Allowed before the first function (true globals), inside an open
			   function (static locals), and between functions since 2026-08-10.
			   C permits declarations and functions to be mixed freely; collectGlobals
			   already collects these directives independently of position. */
			if (insP->argc != 1 && insP->argc != 2 && insP->argc != 3 && insP->argc != 4) {
				sprintf(msg, "IR line %d: invalid GLOBAL", insP->line);
				fatal(msg);
			}
		} else if (strcmp(insP->op, "FUNCDECL") == 0 || strcmp(insP->op, "GLOBALDECL") == 0) {
			/* Multi-file translation (2026-07-25): "exists but is not defined here"
			   is allowed outside every FUNC span, like GLOBAL/GARRAY. FUNCDECL is
			   registered in a separate pass because it opens no FUNC/ENDFUNC span. */
		} else if (strcmp(insP->op, "DISPATCHTAB") == 0) {
			/* Phase 4: slots in a fixed order. Already read in readIR(). */
			if (dispatchCount < 1 || dispatchCount > DISPATCH_SLOTS) { sprintf(msg, "IR line %d: invalid DISPATCHTAB", insP->line); fatal(msg); }
		} else if (strcmp(insP->op, "MODHEADER") == 0) {
			int ai;
			for (ai = 0; ai < insP->argc; ai++) {
				const char* a = insP->args[ai];
				if (strncmp(a, "name=", 5) == 0) strncpy(modName, a + 5, NAME_LEN - 1);
				else if (strncmp(a, "type=", 5) == 0) {
					modIsDriver = (strcmp(a + 5, "DRIVER") == 0 || strcmp(a + 5, "driver") == 0);
					modIsManager = (strcmp(a + 5, "MANAGER") == 0 || strcmp(a + 5, "manager") == 0);
				}
				else if (strncmp(a, "attr=", 5) == 0) {
					/* the native assembler writes hex with "$", the IR with "0x" */
					if (strncmp(a + 5, "0x", 2) == 0) { modAttr[0] = '$'; strncpy(modAttr + 1, a + 7, sizeof(modAttr) - 2); }
					else strncpy(modAttr, a + 5, sizeof(modAttr) - 1);
				}
				else if (strncmp(a, "edition=", 8) == 0) modEdition = (int)strtol(a + 8, NULL, 0);
				else if (strncmp(a, "stack=", 6) == 0) modStack = strtol(a + 6, NULL, 0);
			}
		} else if (strcmp(insP->op, "ENTRY") == 0) {
			/* QCC-DEFMODUL (phase 2, 2026-09-22): only accepted as valid, so that
			   the frontend can already use #DEFMODUL without crashing this
			   backend ("opcode outside a function"). The fields
			   (name=/type=/attr=/edition=/stack=, entry name) are NOT evaluated
			   here YET -- it is unclear whether the existing nativeMode psect line
			   further down (fixed values "%s,0,0,%d,0,0") carries real module
			   header fields at all or is only a placeholder that the startup
			   module overwrites/completes at link time -- deliberately not
			   changed speculatively before that is clarified (phase 3). Real
			   processing follows separately. */
		} else if (strcmp(insP->op, "Q9SRC") == 0) {
			/* Source markers are metadata and may also precede the first function. */
		} else if (strcmp(insP->op, "FUNC") == 0) {
			/* Third argument is isStatic; fourth is the attribute word. Legacy
			   textual calling-convention values are still accepted for old IR. */
			int fargc = insP->argc;
			if (open || insP->argc < 2 || insP->argc > 5) { sprintf(msg, "IR line %d: invalid FUNC", insP->line); fatal(msg); }
			memset(&current, 0, sizeof(current));
			/* the type signature (ILP32 by value) is the last word and always contains ':' */
			if (fargc >= 3 && strchr(insP->args[fargc - 1], ':')) {
				if (strlen(insP->args[fargc - 1]) >= MAX_SIG_LEN) { sprintf(msg, "IR line %d: FUNC signature too long", insP->line); fatal(msg); }
				strcpy(current.sig, insP->args[fargc - 1]);
				fargc--;
			}
			strncpy(current.name, insP->args[0], NAME_LEN - 1);
			current.nargs = number(insP->args[1], insP->line);
			current.first = i + 1;
			current.last = -1;
			current.isStatic = fargc >= 3 && number(insP->args[2], insP->line) != 0;
			if (fargc >= 4) {
				const char* attr = insP->args[3];
				int attrs = 0, conv = 0;
				if (strcmp(attr, "interrupt") == 0) conv = FUNC_ATTR_CONV_INTERRUPT;
				else if (strcmp(attr, "trap") == 0) conv = FUNC_ATTR_CONV_TRAP;
				else if (strcmp(attr, "naked") == 0) conv = FUNC_ATTR_CONV_NAKED;
				else if (strcmp(attr, "driver") != 0) {
					attrs = number(attr, insP->line);
					if (attrs < 0 || attrs > 15) fatal("invalid FUNC attributes");
					conv = attrs & FUNC_ATTR_CONV_MASK;
					current.isVariadic = (attrs & FUNC_ATTR_VARIADIC) != 0;
				}
				if (conv == FUNC_ATTR_CONV_INTERRUPT) strcpy(current.convention, "interrupt");
				else if (conv == FUNC_ATTR_CONV_TRAP) strcpy(current.convention, "trap");
				else if (conv == FUNC_ATTR_CONV_NAKED) strcpy(current.convention, "naked");
				else if (attrs & FUNC_ATTR_DRIVER) strcpy(current.convention, "driver");
			}
			open = 1;
		} else if (strcmp(insP->op, "ENDFUNC") == 0) {
			if (!open) { sprintf(msg, "IR line %d: ENDFUNC without FUNC", insP->line); fatal(msg); }
			current.last = i;
			funcs = (Function*)growTable((char*)funcs, &funcCap, funcCount + 1, (int)sizeof(Function), "function");
			/* memcpy, not a structure assignment: QCC unrolls the copy of a structure byte by
			   byte, and with the signature fields (about 400 bytes) this function no longer fit
			   into the reach of a 68k word branch when QCC translates the back end itself */
			memcpy(&funcs[funcCount++], &current, sizeof(current));
			open = 0;
		} else if (!open) {
			sprintf(msg, "IR line %d: opcode outside a function", insP->line);
			fatal(msg);
		}
	}
	if (open) fatal("IR: missing ENDFUNC");
	/* -part (2026-07-25, multi-file translation): a file WITHOUT main/functions
	   is valid if it contains global declarations; a completely empty file
	   remains an error. Without -part, the complete-program assumption is
	   unchanged. */
	if (funcCount == 0 && (!partMode || globalCount == 0)) fatal("IR: no function");
	for (i = 0; i < irCount; i++) {
		Instr* insP = irAt(i);
		int existing;
		if (strcmp(insP->op, "FUNCDECL") != 0) continue;
		/* As with GLOBALDECL, a third optional word retains file-static
		   mangling across artificial IR parts.  Existing two-word IR remains
		   fully compatible. */
		if (insP->argc != 2 && insP->argc != 3) fatal("invalid FUNCDECL");
		existing = findFunction(insP->args[0]);
		if (existing >= 0) {
			/* A forward declaration in the SAME file whose real body was already
			   found elsewhere in the IR is normal for mutually recursive functions
			   (A calls B before B is defined), not a duplicate. It remains an error
			   only when the existing registration is itself declOnly (two FUNCDECL
			   entries for the same name without any real body). */
			if (!funcs[existing].declOnly) continue;
			fprintf(stderr, "qcc_backend: duplicate function %s\n", insP->args[0]); fatal("duplicate function");
		}
		funcs = (Function*)growTable((char*)funcs, &funcCap, funcCount + 1, (int)sizeof(Function), "function");
		memset(&current, 0, sizeof(current));
		strncpy(current.name, insP->args[0], NAME_LEN - 1);
		current.nargs = number(insP->args[1], insP->line);
		current.first = -1;
		current.last = -1;
		current.isStatic = insP->argc == 3 && number(insP->args[2], insP->line) != 0;
		current.declOnly = 1;
		memcpy(&funcs[funcCount++], &current, sizeof(current));
	}

}

/* 2026-07-26 (see registerExtern() above): collect, before emission, all raw
   external names called in this file through CALLEXT/CALLEXTP
   (strlen/fopen/printf/...). This must happen BEFORE any code emission so the
   table indices and wrapper emission observe the same order. */
/*-------------------------------------------------------------------------------------------------
 * Function:    collectExterns
 * Description: Register all external functions called in this file through
 *              CALLEXT/CALLEXTP/CALLEXTD, before any code emission.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void collectExterns(void) {
	int i;
	for (i = 0; i < irCount; i++) {
		Instr* insP = irAt(i);
		if ((strcmp(insP->op, "CALLEXT") == 0 || strcmp(insP->op, "CALLEXTP") == 0 || strcmp(insP->op, "CALLEXTD") == 0) && (insP->argc == 3 || insP->argc == 4)) {
			registerExtern(insP->args[0]);
		}
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arrayOffset
 * Description: Compute the frame offset of a local array (LARRAY) behind the scalar slots of a
 *              function.
 * Parameter:   const Function* fn                    function
 *              int wanted                            slot number of the array
 *              int* elemSize                         receives the element size
 *              int line                              IR line for the error message
 * Return:      int                                   offset in bytes below the frame pointer
 *-------------------------------------------------------------------------------------------------*/
static int arrayOffset(const Function* fn, int wanted, int* elemSize, int line) {
	/* the slots of the register parameters (regArgs) lie above the locals */
	int offset = (fn->regArgs + fn->locals) * 4;
	int k;
	char msg[200];
	for (k = fn->first; k < fn->last; k++) {
		if (strcmp(irAt(k)->op, "LARRAY") == 0) {
			Instr* x = irAt(k);
			int slotN, len, align;
			if (x->argc != 3) fatal("invalid LARRAY");
			slotN = number(x->args[0], x->line);
			len = number(x->args[2], x->line);
			align = tagSize(x->args[1]) == 1 ? 1 : 2;
			offset = (offset + align - 1) & ~(align - 1);
			offset += len * tagSize(x->args[1]);
			if (slotN == wanted) {
				*elemSize = tagSize(x->args[1]);
				return offset;
			}
		}
	}
	sprintf(msg, "IR line %d: unknown local array", line);
	fatal(msg);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sigArgSize
 * Description: Size of an argument class of a type signature in ILP32: 8 for long long and
 *              double (a float is a double here), 4 for everything else.
 * Parameter:   char c                                class letter
 * Return:      int                                   4 or 8
 *-------------------------------------------------------------------------------------------------*/
static int sigArgSize(char c) {
	return (c == 'd' || c == 'f' || c == 'q') ? 8 : 4;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    layoutWideParams
 * Description: Place the parameters of a function with a type signature (ILP32 by value) by the
 *              byte window of the ABI: in call order each argument goes completely into d0:d1 if
 *              it still fits, otherwise completely onto the stack, and the window stays closed
 *              from then on (the same rule as CALLEXT). Register parameters and every 8-byte
 *              parameter get a slot in the frame; the slot of an 8-byte one holds its address.
 * Parameter:   Function* fn                          function (regAbi, not variadic)
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void layoutWideParams(Function* fn) {
	const char* cls = strchr(fn->sig, ':');
	int regBytes = 0, regsOpen = 1, stackOff = 8, slots = 0, ai;
	char msg[200];
	if (!cls) return;
	cls++;
	if ((int)strlen(cls) != fn->nargs || fn->nargs > 32) {
		sprintf(msg, "function %s: signature %s does not match %d parameters", fn->name, fn->sig, fn->nargs);
		fatal(msg);
	}
	fn->retWide = sigArgSize(fn->sig[0]) == 8 && fn->sig[0] != ':';
	for (ai = 0; ai < fn->nargs; ai++) {
		int size = sigArgSize(cls[ai]);
		if (regsOpen && regBytes + size <= 8) {
			fn->paramKind[ai] = (signed char)(size == 8 ? 3 : (regBytes == 0 ? 1 : 2));
			regBytes += size;
		} else {
			regsOpen = 0;
			fn->paramKind[ai] = 0;
			fn->paramStack[ai] = stackOff;
			stackOff += size;
		}
		if (fn->paramKind[ai] != 0 || size == 8) fn->paramOff[ai] = -4 * (++slots);
		else fn->paramOff[ai] = fn->paramStack[ai];
	}
	fn->regArgs = slots;
	fn->wideLayout = 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    paramOffset
 * Description: Return the frame-pointer offset of a parameter slot. Register convention: the
 *              parameters that came in d0/d1 live in frame slots at -4, -8; the stack parameters
 *              ascend from 8, the first one at the lowest address, as the reference system
 *              passes them. Interrupt, trap and naked functions (regAbi 0) take every parameter
 *              from the stack: descending from 8 (ascending for a variadic function).
 * Parameter:   const Function* fn                    function
 *              int slotN                             parameter number, 0 .. nargs-1
 * Return:      int                                   offset relative to the frame pointer
 *-------------------------------------------------------------------------------------------------*/
static int paramOffset(const Function* fn, int slotN) {
	if (fn->wideLayout) return fn->paramOff[slotN];
	if (fn->regAbi && slotN < fn->regArgs) return -4 * (slotN + 1);
	/* ascending for every function, a variadic one included */
	if (fn->regAbi) return 8 + 4 * (slotN - fn->regArgs);
	if (fn->isVariadic) return 8 + 4 * slotN;
	return 8 + 4 * (fn->nargs - 1 - slotN);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vaArgBase
 * Description: Return the frame-pointer offset that VAARG adds to 4 * slot index. The named
 *              parameters that came in d0/d1 have no stack slot; the first stack slot (8)
 *              belongs to slot index regArgs, so the base moves down by 4 * regArgs.
 *              The first "..." argument (slot index nargs) then lies right behind the last named
 *              stack parameter, or at 8 when every named parameter came in a register.
 * Parameter:   const Function* fn                    variadic function
 * Return:      int                                   offset relative to the frame pointer
 *-------------------------------------------------------------------------------------------------*/
static int vaArgBase(const Function* fn) {
	return 8 - 4 * fn->regArgs;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    slotAddress
 * Description: Format the frame-pointer-relative address of a parameter or local slot; ascending
 *              order for variadic functions.
 * Parameter:   char* out                             receives the address operand
 *              int slotN                             slot number
 *              const Function* fn                    function
 *              int line                              IR line for the error message
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void slotAddress(char* out, int slotN, const Function* fn, int line) {
	char msg[200];
	if (slotN < fn->nargs) {
		/* Variadic function (2026-09-23): ASCENDING instead of descending --
		   see the head comment at Function.isVariadic. Slot 0 (the first named
		   parameter) thus ALWAYS lies at 8(a6), regardless of the (variable)
		   total number of arguments at a concrete call site; VAARG relies on
		   exactly that (slot index * 4 + 8). */
		sprintf(out, "%d(%s)", paramOffset(fn, slotN), framePtr());
		return;
	}
	if (slotN >= fn->nargs + fn->locals) {
		sprintf(msg, "IR line %d: slot outside the frame", line);
		fatal(msg);
	}
	sprintf(out, "%d(%s)", -4 * (fn->regArgs + slotN - fn->nargs + 1), framePtr());
}

/* ---------------------------------------------------------------------
 * FLOATING POINT (2026-09-16). The operand stack IS the a7 stack; a double
 * occupies 8 bytes there. The FPU registers fp0/fp1 are only used WITHIN
 * an opcode and carry no state beyond it -- that is why no fmovem for
 * register saving is needed here, unlike compilers that keep values in fp0
 * across statement boundaries.
 *
 * Computation uses .x (80 bits internally), loading and storing .d
 * (64 bits).
 * ------------------------------------------------------------------ */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitFpuLoadTwo
 * Description: Load the two topmost doubles of the operand stack into fp0 (left) and fp1 (right).
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFpuLoadTwo(FILE* out) {
	/* The RIGHT operand lies on top: b to fp1, a to fp0. */
	fputs("\tfmove.d\t(a7)+,fp1\n\tfmove.d\t(a7)+,fp0\n", out);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitFCompare
 * Description: Emit a floating-point comparison of the two topmost doubles with result 0 or 1 on
 *              the stack.
 * Parameter:   FILE* out                             output file
 *              const char* branch                    FPU branch mnemonic for the true case
 *              int* serial                           label counter
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFCompare(FILE* out, const char* branch, int* serial) {
	int id = (*serial)++;
	emitFpuLoadTwo(out);
	fputs("\tfcmp.x\tfp1,fp0\n", out);
	/* The same pattern as in emitCompare: the "moveq #0" comes AFTER the
	   conditional branch. With the FPU a moveq destroys only the CPU flags
	   and not the FPU status word, but the form deliberately stays the same
	   -- a second notation would be the next place where somebody copies the
	   wrong thing. */
	fprintf(out, "\t%s\ttc_fcmp_yes_%d__%s\n\tmoveq\t#0,d0\n\tbra\ttc_fcmp_done_%d__%s\n",
	        branch, id, psectName, id, psectName);
	fprintf(out, "tc_fcmp_yes_%d__%s:\tmoveq\t#1,d0\ntc_fcmp_done_%d__%s:\tmove.l\td0,-(a7)\n",
	        id, psectName, id, psectName);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitFpuArith
 * Description: Emit a floating-point arithmetic operation on the two topmost doubles.
 * Parameter:   FILE* out                             output file
 *              const char* insn                      FPU instruction (fadd.x, fsub.x, ...)
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFpuArith(FILE* out, const char* insn) {
	emitFpuLoadTwo(out);
	fprintf(out, "\t%s.x\tfp1,fp0\n\tfmove.d\tfp0,-(a7)\n", insn);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitD2QSplit
 * Description: Convert the non-negative double in fp0 into a 64-bit integer, truncated: d1 gets the
 *              high half, d0 the low half. Every truncation and integer conversion works on a
 *              piece below 2^16, because fintrz and fmove.l of the emulated FPU (Musashi, also in
 *              Q9-Flux) saturate at the 32-bit range. Register copies go through the stack for the
 *              same reason. Clobbers fp1, fp2, fp3 and d2.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitD2QSplit(FILE* out) {
	/* fp2 = 2^16: sign 0, exponent 1039 (0x40F), mantissa 0 */
	fputs("\tmove.l\t#$00000000,-(a7)\n\tmove.l\t#$40F00000,-(a7)\n\tfmove.d\t(a7)+,fp2\n", out);
	/* fp1 = v / 2^32 (exact: division by a power of two) */
	fputs("\tfmove.d\tfp0,-(a7)\n\tfmove.d\t(a7)+,fp1\n\tfdiv.x\tfp2,fp1\n\tfdiv.x\tfp2,fp1\n", out);
	/* high half: hh = trunc(fp1 / 2^16), hl = trunc(fp1 - hh * 2^16); d1 = hh << 16 | hl */
	fputs("\tfmove.d\tfp1,-(a7)\n\tfmove.d\t(a7)+,fp3\n\tfdiv.x\tfp2,fp3\n\tfintrz.x\tfp3,fp3\n\tfmove.l\tfp3,d1\n", out);
	fputs("\tfmul.x\tfp2,fp3\n\tfsub.x\tfp3,fp1\n\tfintrz.x\tfp1,fp1\n\tfmove.l\tfp1,d2\n", out);
	fputs("\tswap\td1\n\tclr.w\td1\n\tor.l\td2,d1\n", out);
	/* low part: fp0 -= (hh * 2^16 + hl) * 2^32, then the same split into d0 */
	fputs("\tfadd.x\tfp1,fp3\n\tfmul.x\tfp2,fp3\n\tfmul.x\tfp2,fp3\n\tfsub.x\tfp3,fp0\n", out);
	fputs("\tfmove.d\tfp0,-(a7)\n\tfmove.d\t(a7)+,fp3\n\tfdiv.x\tfp2,fp3\n\tfintrz.x\tfp3,fp3\n\tfmove.l\tfp3,d0\n", out);
	fputs("\tfmul.x\tfp2,fp3\n\tfsub.x\tfp3,fp0\n\tfintrz.x\tfp0,fp0\n\tfmove.l\tfp0,d2\n", out);
	fputs("\tswap\td0\n\tclr.w\td0\n\tor.l\td2,d0\n", out);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitCompare
 * Description: Emit an integer comparison of the two topmost values with result 0 or 1 on the
 *              stack.
 * Parameter:   FILE* out                             output file
 *              const char* branch                    branch mnemonic for the true case
 *              int* serial                           label counter
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitCompare(FILE* out, const char* branch, int* serial) {
	/* tc_cmp_yes_<id>/tc_cmp_done_<id> are purely internal branch labels, NOT
	   QCC symbols -- without the psectName suffix they collide in a
	   multi-file link as soon as TWO separately compiled files both use at
	   least one comparison operator (the assembler and linker know no
	   visibility concept, see the mangledName() comment -- id alone is unique
	   only PER FILE, the serial counter starts at 0 again in every file).
	   Found live with the first real two-file link of ebnf.tc against
	   codegen.tc (2026-07-26, writeWorkfile chunk).
	   FUNDAMENTAL FINDING (2026-07-26, found live on Q9 -- ALL comparisons
	   were affected, reproduced live down to a tiny stand-alone program):
	   "moveq #0,d0" BETWEEN "cmp.l" and the conditional branch (earlier code
	   here) DESTROYS the flags set by cmp.l BEFORE the branch reads them --
	   MOVEQ itself sets N/Z (clears V/C) based on the moved value, and
	   "moveq #0,d0" ALWAYS moves a 0, i.e. ALWAYS sets Z=1. Result: "beq"
	   (end test on Z=1) ALWAYS jumped (every "==" comparison was ALWAYS true),
	   "bne" NEVER jumped (every "!=" comparison was ALWAYS false) --
	   REGARDLESS of the actual values. Never noticed before, because QCCVM AND
	   tools/qcc68sim.py (our test simulator) model comparisons as pure value
	   transport, NOT via real CPU flags -- the bug was invisible to BOTH; only
	   the real 68030 hardware in the Q9 showed it. FIX: "moveq #0,d0" moved
	   AFTER the branch (into the else branch, which is reached ONLY if the
	   branch was NOT taken) -- the flags of cmp.l stay untouched until the
	   branch itself. */
	int id = (*serial)++;
	/* Branch relaxation belongs to the assembler (-m3 -b). Keeping the
	   source form short lets the assembler choose a correct long
	   encoding/trampoline, while hand-emitting .l branches bypassed that
	   relocation machinery. */
	const char* longBranch = "";
	fprintf(out, "\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\tcmp.l\td1,d0\n");
	/* The false-path skip is always local to this compare and therefore fits
	   the 68000 short branch.  Keeping this BRA short also avoids the Q9
	   assembler/emulator long-BRA corner case; only the conditional branch
	   to the compare arm needs the long form in large functions. */
	fprintf(out, "\t%s%s\ttc_cmp_yes_%d__%s\n\tmoveq\t#0,d0\n\tbra\ttc_cmp_done_%d__%s\n", branch, longBranch, id, psectName, id, psectName);
	fprintf(out, "tc_cmp_yes_%d__%s:\tmoveq\t#1,d0\ntc_cmp_done_%d__%s:\tmove.l\td0,-(a7)\n", id, psectName, id, psectName);
}

// The 68000 provides MULS/DIVS only for 16-bit operands. These fixed PIC-safe
// templates therefore implement the defined QCC int32 arithmetic. They
// preserve d2-d5 for ABI compatibility and return only d0.
/*-------------------------------------------------------------------------------------------------
 * Function:    emitM68kCore
 * Description: Emit the shared 68k core routines: 32-bit and 64-bit multiplication and division
 *              helpers without any OS dependency.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitM68kCore(FILE* out) {
	fprintf(out, "%s 68k core: int32 MUL/DIV, no OS or Q9 dependency\n", fullCommentPrefix());
	fputs("tc_mul_i32:\n", out);
	fputs("\tmove.l\td2,-(a7)\n\tmove.l\td3,-(a7)\n\tmove.l\td4,-(a7)\n", out);
	fputs("\tmoveq\t#0,d2\n\tmoveq\t#0,d4\n\ttst.l\td0\n\tbpl\ttc_mul_a_pos\n", out);
	fputs("\tneg.l\td0\n\taddq.l\t#1,d4\n", out);
	fputs("tc_mul_a_pos:\ttst.l\td1\n\tbpl\ttc_mul_b_pos\n\tneg.l\td1\n\teori.l\t#1,d4\n", out);
	fputs("tc_mul_b_pos:\tmoveq\t#31,d3\n", out);
	fputs("tc_mul_loop:\tlsr.l\t#1,d1\n\tbcc\ttc_mul_skip\n\tadd.l\td0,d2\n", out);
	fputs("tc_mul_skip:\tadd.l\td0,d0\n\tdbra\td3,tc_mul_loop\n", out);
	fputs("\ttst.l\td4\n\tbeq\ttc_mul_done\n\tneg.l\td2\n", out);
	fputs("tc_mul_done:\tmove.l\td2,d0\n\tmove.l\t(a7)+,d4\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d2\n\trts\n\n", out);

	fputs("tc_div_i32:\n", out);
	fputs("\tmove.l\td2,-(a7)\n\tmove.l\td3,-(a7)\n\tmove.l\td4,-(a7)\n\tmove.l\td5,-(a7)\n", out);
	fputs("\tmoveq\t#0,d5\n\ttst.l\td1\n\tbne\ttc_div_nonzero\n\tmoveq\t#0,d0\n\tbra\ttc_div_done\n", out);
	fputs("tc_div_nonzero:\ttst.l\td0\n\tbpl\ttc_div_a_pos\n\tneg.l\td0\n\taddq.l\t#1,d5\n", out);
	fputs("tc_div_a_pos:\ttst.l\td1\n\tbpl\ttc_div_b_pos\n\tneg.l\td1\n\teori.l\t#1,d5\n", out);
	fputs("tc_div_b_pos:\tmoveq\t#0,d2\n\tmoveq\t#0,d3\n\tmoveq\t#31,d4\n", out);
	fputs("tc_div_loop:\tlsl.l\t#1,d0\n\troxl.l\t#1,d3\n\tlsl.l\t#1,d2\n", out);
	fputs("\tcmp.l\td1,d3\n\tbcs\ttc_div_skip\n\tsub.l\td1,d3\n\taddq.l\t#1,d2\n", out);
	fputs("tc_div_skip:\tdbra\td4,tc_div_loop\n\ttst.l\td5\n\tbeq\ttc_div_result\n\tneg.l\td2\n", out);
	fputs("tc_div_result:\tmove.l\td2,d0\n", out);
	fputs("tc_div_done:\tmove.l\t(a7)+,d5\n\tmove.l\t(a7)+,d4\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d2\n\trts\n\n", out);

	fputs("tc_udiv_u32:\n", out);
	fputs("\tmove.l\td2,-(a7)\n\tmove.l\td3,-(a7)\n\tmove.l\td4,-(a7)\n", out);
	fputs("\ttst.l\td1\n\tbne\ttc_udiv_nonzero\n\tmoveq\t#0,d0\n\tbra\ttc_udiv_done\n", out);
	fputs("tc_udiv_nonzero:\tmoveq\t#0,d2\n\tmoveq\t#0,d3\n\tmoveq\t#31,d4\n", out);
	fputs("tc_udiv_loop:\tlsl.l\t#1,d0\n\troxl.l\t#1,d3\n\tlsl.l\t#1,d2\n", out);
	fputs("\tcmp.l\td1,d3\n\tbcs\ttc_udiv_skip\n\tsub.l\td1,d3\n\taddq.l\t#1,d2\n", out);
	fputs("tc_udiv_skip:\tdbra\td4,tc_udiv_loop\n\tmove.l\td2,d0\n", out);
	fputs("tc_udiv_done:\tmove.l\t(a7)+,d4\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d2\n\trts\n\n", out);

	/* Remainder = dividend - quotient*divisor. IMPORTANT (2026-07-24, found
	   through tools/qcc68sim.py while debugging the new -native-putint digit
	   decomposition): before "bsr tc_mul_i32", d0 must contain the DIVISOR (d3),
	   not the dividend (d2) again; otherwise the code computes quotient*dividend
	   instead of quotient*divisor. This bug remained hidden since the introduction
	   of tc_mod_i32/tc_umod_u32 because no 68k backend test (only QCCVM tests)
	   executed the "%" operator through the real 68k path. */
	fputs("tc_mod_i32:\n", out);
	fputs("\tmove.l\td2,-(a7)\n\tmove.l\td3,-(a7)\n\tmove.l\td0,d2\n\tmove.l\td1,d3\n\tbsr\ttc_div_i32\n\tmove.l\td0,d1\n\tmove.l\td3,d0\n\tbsr\ttc_mul_i32\n\tsub.l\td0,d2\n\tmove.l\td2,d0\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d2\n\trts\n\n", out);
	fputs("tc_umod_u32:\n", out);
	fputs("\tmove.l\td2,-(a7)\n\tmove.l\td3,-(a7)\n\tmove.l\td0,d2\n\tmove.l\td1,d3\n\tbsr\ttc_udiv_u32\n\tmove.l\td0,d1\n\tmove.l\td3,d0\n\tbsr\ttc_mul_i32\n\tsub.l\td0,d2\n\tmove.l\td2,d0\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d2\n\trts\n\n", out);

	/* long long (2026-09-23): 64-bit integer helpers of their own, analogous
	   to the 32-bit routines above, but with a calling convention of their
	   OWN -- these three routines have NO caller other than QMUL/QDIV/QMOD
	   further down, so NOTHING must be preserved for foreign code (unlike
	   tc_mul_i32 & co, which honor "preserve d2-d5" because older opcodes such
	   as IPADDN rely on it). Calling convention: ONE d0=lo/d1=hi per 64-bit
	   operand (A first in d0:d1, B after it in d2:d3), result in d0:d1.
	   Register a0 serves as the loop counter (movea.l/subq.l/cmpa.l -- CMPA
	   is the only compare form that works on an address register without a
	   detour; SUBQ on An sets NO flags according to the 68000 PRM).
	   According to the head comment above ("a0=scalar scratch") a0 is free,
	   as are a1/a2 -- a3/a4 (table bases) and a5/a6 (frame pointer depending on
	   nativeMode) are deliberately NOT touched here. */
	fprintf(out, "%s 68k core: int64 MUL/DIV for long long (2026-09-23)\n", fullCommentPrefix());
	fputs("tc_mul_i64:\n", out);
	/* ORIGINALLY designed with MULU.L Dn,Dh:Dl (68020+, full 32x32->64-bit
	   product) -- FOUND LIVE (2026-09-23, runtests.sh M4a): the test suite
	   assembles with "vasm ... -m68000" (plain 68000), and MULU.L in the
	   Dh:Dl form broke EVERY program there, not just long long code, because
	   this routine is emitted unconditionally. Replaced by shift-and-add (the
	   same basic idea as tc_mul_i32, only over 64 instead of 32 bits, NO 68020
	   instruction any more) -- only the lower 64 bits of the product count (C
	   does not define integer overflow otherwise anyway), and with two's
	   complement multiplication they are the same REGARDLESS of the sign of
	   the operands as with unsigned multiplication of the raw bit patterns --
	   that is why HERE, unlike with division, NO sign correction is needed.
	   B(d3:d2) is shifted right bit by bit and tested, A(d1:d0) grows left in
	   parallel; if the tested bit is set, the current A is added into
	   Q(d5:d4). */
	fputs("\tmoveq\t#0,d4\n\tmoveq\t#0,d5\n\tmovea.l\t#64,a0\n", out);
	fputs("tc_mul64_loop:\n\tbtst\t#0,d2\n\tbeq.s\ttc_mul64_skip\n", out);
	fputs("\tadd.l\td0,d4\n\taddx.l\td1,d5\n", out);
	fputs("tc_mul64_skip:\n\tlsr.l\t#1,d3\n\troxr.l\t#1,d2\n\tlsl.l\t#1,d0\n\troxl.l\t#1,d1\n", out);
	fputs("\tsubq.l\t#1,a0\n\tcmpa.l\t#0,a0\n\tbne.s\ttc_mul64_loop\n", out);
	fputs("\tmove.l\td4,d0\n\tmove.l\td5,d1\n\trts\n\n", out);

	fputs("tc_div_i64:\n", out);
	/* Sign handling as in tc_div_i32 (form the magnitudes, negate the result
	   at the end if necessary) -- d6 carries the sign flag ONLY until the loop
	   starts (saved on the stack there, then reused as the quotient LO
	   accumulator: no register conflict, because the two roles never
	   overlap). Long division over 64 iterations: A(d1:d0) is shifted bit by
	   bit into R(d5:d4) (four-stage lsl/roxl chain, the same technique as
	   tc_div_i32's two-stage one, only over four instead of two registers),
	   per bit a trial subtraction of B(d3:d2) with sub/subx and a rollback on
	   borrow (bcs) instead of a real two-word compare -- on the 68000 SUBX/ADDX
	   only know Dn,Dn or -(Ay),-(Ax), no memory operand, so B must stay in
	   registers. */
	fputs("\tmove.l\td3,d5\n\tor.l\td2,d5\n\tbne.s\ttc_div64_nz\n\tmoveq\t#0,d0\n\tmoveq\t#0,d1\n\trts\n", out);
	fputs("tc_div64_nz:\n\tmoveq\t#0,d6\n", out);
	fputs("\ttst.l\td1\n\tbpl.s\ttc_div64_apos\n\tneg.l\td0\n\tnegx.l\td1\n\taddq.l\t#1,d6\n", out);
	fputs("tc_div64_apos:\n\ttst.l\td3\n\tbpl.s\ttc_div64_bpos\n\tneg.l\td2\n\tnegx.l\td3\n\teor.l\t#1,d6\n", out);
	fputs("tc_div64_bpos:\n\tmove.l\td6,-(a7)\n", out);
	fputs("\tmoveq\t#0,d4\n\tmoveq\t#0,d5\n\tmoveq\t#0,d6\n\tmoveq\t#0,d7\n\tmovea.l\t#64,a0\n", out);
	fputs("tc_div64_loop:\n", out);
	fputs("\tlsl.l\t#1,d0\n\troxl.l\t#1,d1\n\troxl.l\t#1,d4\n\troxl.l\t#1,d5\n", out);
	fputs("\tlsl.l\t#1,d6\n\troxl.l\t#1,d7\n", out);
	fputs("\tsub.l\td2,d4\n\tsubx.l\td3,d5\n\tbcs.s\ttc_div64_restore\n\taddq.l\t#1,d6\n\tbra.s\ttc_div64_next\n", out);
	fputs("tc_div64_restore:\n\tadd.l\td2,d4\n\taddx.l\td3,d5\n", out);
	fputs("tc_div64_next:\n\tsubq.l\t#1,a0\n\tcmpa.l\t#0,a0\n\tbne.s\ttc_div64_loop\n", out);
	fputs("\tmove.l\t(a7)+,d0\n\ttst.l\td0\n\tbeq.s\ttc_div64_ret\n\tneg.l\td6\n\tnegx.l\td7\n", out);
	fputs("tc_div64_ret:\n\tmove.l\td6,d0\n\tmove.l\td7,d1\n\trts\n\n", out);

	fputs("tc_udiv_u64:\n", out);
	/* unsigned long long (2026-12-07): long division over 64 bits like tc_div_i64, without the
	   sign handling. A dividend bit shifted out of the remainder R(d5:d4) means R >= 2^64 > B,
	   so B is subtracted unconditionally then: tc_div_i64 never needs this, because its
	   magnitudes stay below 2^63. Quotient in d1:d0 (from Q d7:d6), remainder in d5:d4;
	   division by zero gives 0 and remainder 0, as tc_div_i64. */
	fputs("\tmove.l\td3,d5\n\tor.l\td2,d5\n\tbne.s\ttc_udiv64_nz\n\tmoveq\t#0,d0\n\tmoveq\t#0,d1\n\tmoveq\t#0,d4\n\trts\n", out);
	fputs("tc_udiv64_nz:\n\tmoveq\t#0,d4\n\tmoveq\t#0,d5\n\tmoveq\t#0,d6\n\tmoveq\t#0,d7\n\tmovea.l\t#64,a0\n", out);
	fputs("tc_udiv64_loop:\n\tlsl.l\t#1,d6\n\troxl.l\t#1,d7\n", out);
	fputs("\tlsl.l\t#1,d0\n\troxl.l\t#1,d1\n\troxl.l\t#1,d4\n\troxl.l\t#1,d5\n\tbcs.s\ttc_udiv64_force\n", out);
	fputs("\tsub.l\td2,d4\n\tsubx.l\td3,d5\n\tbcs.s\ttc_udiv64_restore\n\taddq.l\t#1,d6\n\tbra.s\ttc_udiv64_next\n", out);
	fputs("tc_udiv64_force:\n\tsub.l\td2,d4\n\tsubx.l\td3,d5\n\taddq.l\t#1,d6\n\tbra.s\ttc_udiv64_next\n", out);
	fputs("tc_udiv64_restore:\n\tadd.l\td2,d4\n\taddx.l\td3,d5\n", out);
	fputs("tc_udiv64_next:\n\tsubq.l\t#1,a0\n\tcmpa.l\t#0,a0\n\tbne.s\ttc_udiv64_loop\n", out);
	fputs("\tmove.l\td6,d0\n\tmove.l\td7,d1\n\trts\n\n", out);

	fputs("tc_umod_u64:\n", out);
	/* Remainder of the unsigned division: tc_udiv_u64 leaves it in d5:d4. */
	fputs("\tbsr\ttc_udiv_u64\n\tmove.l\td4,d0\n\tmove.l\td5,d1\n\trts\n\n", out);

	fputs("tc_mod_i64:\n", out);
	/* Remainder = A - (A/B)*B, the same derivation as tc_mod_i32 -- A and B
	   survive both bsr (tc_div_i64/tc_mul_i64 preserve nothing) only because
	   they lie on the stack instead of in registers. */
	fputs("\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n\tmove.l\td2,-(a7)\n\tmove.l\td3,-(a7)\n", out);
	fputs("\tbsr\ttc_div_i64\n", out);
	fputs("\tmove.l\td0,d4\n\tmove.l\td1,d5\n", out);
	fputs("\tmove.l\t4(a7),d2\n\tmove.l\t0(a7),d3\n", out);
	fputs("\tmove.l\td4,d0\n\tmove.l\td5,d1\n\tbsr\ttc_mul_i64\n", out);
	fputs("\tmove.l\t12(a7),d2\n\tmove.l\t8(a7),d3\n", out);
	fputs("\tsub.l\td0,d2\n\tsubx.l\td1,d3\n", out);
	fputs("\tmove.l\td2,d0\n\tmove.l\td3,d1\n\tlea\t16(a7),a7\n\trts\n\n", out);
}

/* Data-access and pointer opcodes (PUSH..PDIFF), moved out of emitIR() on
	 2026-09-09. With short as a third size (tagSize/tagSuffix/tagShift instead
	 of isByteWord), emitIR()'s own 68k code, which QCC generates during
	 self-hosting, became large enough for qr68 to reject a branch as too far for
	 its word form. This is a real toolchain limit: the native assembler syntax knows no
	 long branch form. Moving this code shortens the branch spans in emitIR()
	 again without changing semantics; it is purely a size reduction. Returns 1
	 when handled, otherwise 0 so emitIR() continues with the remaining dispatch. */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitDataOp
 * Description: Emit the data-access and pointer opcodes (PUSH ... PDIFF).
 * Parameter:   FILE* out                             output file
 *              const char* op                        IR opcode
 *              Instr* insP                           IR instruction
 *              const Function* fn                    current function
 *              int* serial                           label counter
 * Return:      int                                   1 if the opcode was handled, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int emitDataOp(FILE* out, const char* op, Instr* insP, const Function* fn, int* serial) {
	char addrBuf[64];
	char pcBuf[NAME_LEN + 48];
	char msg[300];
	if (strcmp(op, "PUSH") == 0 && insP->argc == 1) {
		fprintf(out, "\tmove.l\t#%s,-(a7)\n", insP->args[0]);
	} else if (strcmp(op, "LOADL") == 0 && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmove.l\t%s,-(a7)\n", addrBuf);
	} else if (strcmp(op, "STOREL") == 0 && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmove.l\t(a7)+,%s\n", addrBuf);
	} else if ((strcmp(op, "LOADC") == 0 || strcmp(op, "LOADCS") == 0) && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmoveq\t#0,d0\n\tmove.b\t%s,d0\n", addrBuf);
		if (strcmp(op, "LOADCS") == 0) emitLoadSignExt(out, "C");
		fputs("\tmove.l\td0,-(a7)\n", out);
	} else if ((strcmp(op, "STOREC") == 0 || strcmp(op, "STORECS") == 0) && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmove.l\t(a7)+,d0\n\tmove.b\td0,%s\n", addrBuf);
	} else if ((strcmp(op, "LOADLH") == 0 || strcmp(op, "LOADLHU") == 0) && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmoveq\t#0,d0\n\tmove.w\t%s,d0\n", addrBuf);
		if (strcmp(op, "LOADLH") == 0) emitLoadSignExt(out, "h");
		fputs("\tmove.l\td0,-(a7)\n", out);
	} else if ((strcmp(op, "STORELH") == 0 || strcmp(op, "STORELHU") == 0) && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmove.l\t(a7)+,d0\n\tmove.w\td0,%s\n", addrBuf);
	} else if (strcmp(op, "LOADP") == 0 && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmove.l\t%s,-(a7)\n", addrBuf);
	} else if (strcmp(op, "STOREP") == 0 && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tmove.l\t(a7)+,%s\n", addrBuf);
	} else if (strcmp(op, "ADDRL") == 0 && insP->argc == 1) {
		slotAddress(addrBuf, number(insP->args[0], insP->line), fn, insP->line);
		fprintf(out, "\tlea\t%s,a0\n\tmove.l\ta0,-(a7)\n", addrBuf);
	} else if (strcmp(op, "ADDRG") == 0 && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]);
		if (gidx < 0) fatal("unknown global variable");
		emitLeaGlobal(out, gidx, "a0");
		fputs("\tmove.l\ta0,-(a7)\n", out);
	} else if (strcmp(op, "VAREVERSE") == 0 && insP->argc == 1) {
		/* Own variadic function definitions (2026-09-23). Reverses the topmost n
		   already pushed 4-byte slots completely -- n is a literal constant from
		   the IR (the argument count of THIS call), so a sequence of floor(n/2)
		   swaps unrolled at compile time suffices, without a runtime loop. See
		   the head comment at tc_call/VAREVERSE in qcc.lextab for why this is
		   needed (the layout that slotAddress() expects for a variadic
		   function). */
		int n = number(insP->args[0], insP->line);
		int vi;
		for (vi = 0; vi < n / 2; vi++) {
			int vj = n - 1 - vi;
			fprintf(out, "\tmove.l\t%d(a7),d0\n\tmove.l\t%d(a7),d1\n\tmove.l\td0,%d(a7)\n\tmove.l\td1,%d(a7)\n",
				vi * 4, vj * 4, vj * 4, vi * 4);
		}
	} else if (strcmp(op, "VASTART") == 0 && insP->argc == 2) {
		/* va_start(ap, last): ap is kept internally as a SLOT INDEX (not as a
		   byte address) -- the same slot index that VAARG below translates into
		   a real address via slotAddress(). "last" is the last named parameter
		   (slot last); thanks to VAREVERSE + the slotAddress() reversal the
		   first variadic value ALWAYS lies at slot last+1. Both values
		   (apSlot, lastSlot) are literal constants from the IR. The register
		   convention keeps the slot index as well; only the base address in VAARG
		   moves (see vaArgBase()). */
		int apSlot = number(insP->args[0], insP->line);
		int lastSlot = number(insP->args[1], insP->line);
		slotAddress(addrBuf, apSlot, fn, insP->line);
		fprintf(out, "\tmove.l\t#%d,%s\n", lastSlot + 1, addrBuf);
	} else if (strcmp(op, "VAARG") == 0 && insP->argc == 2) {
		/* va_arg(ap, type): d0 = current slot index from ap, a0 = its REAL
		   address (8+4*index(a6) -- exactly the formula slotAddress() uses for
		   a variadic function for slots < nargs, but here with a RUNTIME
		   register instead of a literal, because the slot index itself grows at
		   runtime). 'd' (double) needs a SECOND indirection: the slot holds only
		   the ADDRESS boxed by the caller (the same convention as for a real
		   double parameter, see tc_funcbodybegin/tc_arg) -- all other tags lie
		   directly in the slot as a 4-byte value. After that ap advances by 1
		   (one slot, NOT 4 bytes). */
		int apSlot = number(insP->args[0], insP->line);
		const char* argTag = insP->args[1];
		char tag = argTag[0];
		slotAddress(addrBuf, apSlot, fn, insP->line);
		fprintf(out, "\tmove.l\t%s,d0\n\tlea\t%d(%s),a0\n\tlsl.l\t#2,d0\n\tadda.l\td0,a0\n",
			addrBuf, vaArgBase(fn), framePtr());
		if (tag == 'd') {
			fprintf(out, "\tmove.l\t(a0),a0\n\tfmove.d\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n");
		} else {
			fprintf(out, "\tmove.l\t(a0),-(a7)\n");
		}
		fprintf(out, "\tmove.l\t%s,d0\n\taddq.l\t#1,d0\n\tmove.l\td0,%s\n", addrBuf, addrBuf);
	} else if (strcmp(op, "LARRAY") == 0 && insP->argc == 3) {
		/* frame layout only, no code */
	} else if (strcmp(op, "PUSHADDR") == 0 && insP->argc == 2) {
		int ignored;
		if (strcmp(insP->args[0], "L") == 0) {
			int slotN = number(insP->args[1], insP->line);
			/* A struct containing exactly one longword (the bootstrap case
			   TCType: four char fields) is passed as an ordinary 32-bit parameter.
			   Its field accesses still use PUSHADDR L <param>, for which the
			   parameter address itself is correct. Therefore, not every L address
			   denotes an LARRAY. Larger struct-by-value parameters still need a
			   dedicated ABI. */
			if (slotN < fn->nargs) {
				slotAddress(addrBuf, slotN, fn, insP->line);
				fprintf(out, "\tlea\t%s,a0\n", addrBuf);
			} else {
				int off = arrayOffset(fn, slotN, &ignored, insP->line);
				fprintf(out, "\tlea\t-%d(%s),a0\n", off, framePtr());
			}
		} else if (strcmp(insP->args[0], "P") == 0) {
			slotAddress(addrBuf, number(insP->args[1], insP->line), fn, insP->line);
			fprintf(out, "\tmove.l\t%s,a0\n", addrBuf);
		} else if (findGlobal(insP->args[1]) >= 0 && strcmp(insP->args[0], "G") == 0) {
			emitLeaGlobal(out, findGlobal(insP->args[1]), "a0");
		} else {
			fatal("unknown array");
		}
		fputs("\tmove.l\ta0,-(a7)\n", out);
	} else if ((strcmp(op, "LOADIDX") == 0 || strcmp(op, "STOREIDX") == 0 || strcmp(op, "STOREIDXKEEP") == 0) && insP->argc == 3) {
		/* 2026-09-09: isChar (bool) became elemSize (1/2/4), with short
		   added as the third size. */
		int elemSize = tagSize(insP->args[2]);
		int keepValue = strcmp(op, "STOREIDXKEEP") == 0;
		/* 'd' (2026-09-16): an array of double was NOT provided for here --
		   "double a[3]; a[1]=2.5;" aborted with "unknown array type" on BOTH
		   targets. Only the VM oracle knew the case. The scaling was already
		   right (tagShift knows 8 -> 3); the type admission and the FPU
		   instructions for eight bytes were missing. */
		int isD = strcmp(insP->args[2], "d") == 0;
		/* 'q' (long long, 2026-09-23): the same necessity as 'd' two lines
		   above -- WITHOUT a path of its own an array of long long would either
		   fall into "unknown array type" (type admission missing) or, worse, be
		   moved via fmove.d: that is a REAL IEEE format conversion (double <->
		   80-bit extended), not a pure byte move -- not reliably bit-identical
		   for an arbitrary 64-bit integer bit pattern (not a valid/normalized
		   double). Hence a purely integer path of its OWN with move.l pairs
		   instead of fmove.d. d2/d3 (instead of d0/d1) hold HI/LO across the
		   address computation, which itself touches only a0/d1. */
		int isQ = strcmp(insP->args[2], "q") == 0;
		/* 'f' float (2026-12-05): four bytes in memory (fmove.s), a double on the stack */
		int isF = strcmp(insP->args[2], "f") == 0;
		/* 'C' signed char and 'H' unsigned short (KNOWN_BUGS 15) are admitted like 'c'/'h'. */
		if (strcmp(insP->args[2], "i") != 0 && strcmp(insP->args[2], "p") != 0 && !isF &&
		    strcmp(insP->args[2], "h") != 0 && strcmp(insP->args[2], "c") != 0 &&
		    strcmp(insP->args[2], "H") != 0 && strcmp(insP->args[2], "C") != 0 &&
		    strcmp(insP->args[2], "b") != 0 && !isD && !isQ) fatal("unknown array type");
		if (strcmp(op, "STOREIDX") == 0 || keepValue) {
			if (isD || isF) fputs("\tfmove.d\t(a7)+,fp0\n", out);
			else if (isQ) fputs("\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d3\n", out);
			else fputs("\tmove.l\t(a7)+,d0\n", out);
		}
		fputs("\tmove.l\t(a7)+,d1\n", out);
		if (elemSize > 1) fprintf(out, "\tlsl.l\t#%d,d1\n", tagShift(insP->args[2]));
		if (strcmp(insP->args[0], "L") == 0) {
			int off = arrayOffset(fn, number(insP->args[1], insP->line), &elemSize, insP->line);
			fprintf(out, "\tlea\t-%d(%s),a0\n", off, framePtr());
		} else if (strcmp(insP->args[0], "P") == 0) {
			slotAddress(addrBuf, number(insP->args[1], insP->line), fn, insP->line);
			fprintf(out, "\tmove.l\t%s,a0\n", addrBuf);
		} else if (findGlobal(insP->args[1]) >= 0 && strcmp(insP->args[0], "G") == 0) {
			emitLeaGlobal(out, findGlobal(insP->args[1]), "a0");
		} else {
			fatal("unknown array");
		}
		fputs("\tadd.l\td1,a0\n", out);
		if (strcmp(op, "LOADIDX") == 0) {
			if (isD) fputs("\tfmove.d\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			else if (isF) fputs("\tfmove.s\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			else if (isQ) fputs("\tmove.l\t(a0),d0\n\tmove.l\t4(a0),d1\n\tmove.l\td1,-(a7)\n\tmove.l\td0,-(a7)\n", out);
			else {
				if (elemSize == 4) fputs("\tmove.l\t(a0),d0\n", out);
				else { fprintf(out, "\tmoveq\t#0,d0\n\tmove.%c\t(a0),d0\n", tagSuffix(elemSize)); emitLoadSignExt(out, insP->args[2]); }
				fputs("\tmove.l\td0,-(a7)\n", out);
			}
		} else if (isD) {
			fputs("\tfmove.d\tfp0,(a0)\n", out);
			if (keepValue) fputs("\tfmove.d\tfp0,-(a7)\n", out);
		} else if (isF) {
			fputs("\tfmove.s\tfp0,(a0)\n", out);
			if (keepValue) fputs("\tfmove.s\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
		} else if (isQ) {
			fputs("\tmove.l\td2,(a0)\n\tmove.l\td3,4(a0)\n", out);
			if (keepValue) fputs("\tmove.l\td3,-(a7)\n\tmove.l\td2,-(a7)\n", out);
		} else {
			if (elemSize == 1 && keepValue) fputs("\tand.l\t#$ff,d0\n", out);
			else if (elemSize == 2 && keepValue) fputs("\tand.l\t#$ffff,d0\n", out);
			/* The kept value is the stored element: signed tags extend again. */
			if (elemSize < 4 && keepValue) emitLoadSignExt(out, insP->args[2]);
			fprintf(out, "\tmove.%c\td0,(a0)\n", tagSuffix(elemSize));
			if (keepValue) fputs("\tmove.l\td0,-(a7)\n", out);
		}
	} else if (strcmp(op, "LOADG") == 0 && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]); char gAsmName[NAME_LEN + 40];
		if (gidx < 0) { sprintf(msg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(msg); }
		mangledName(gAsmName, "tc_g_", insP->args[0], globals[gidx].isStatic);
		/* small: direct PC-relative value load (short form); large: first obtain
		   the address from the indirection table, then dereference it (see the
		   emitLeaGlobal() comment). */
		if (largeDataMode || globalInDataArea(gidx)) { emitLeaGlobal(out, gidx, "a0"); fputs("\tmove.l\t(a0),-(a7)\n", out); }
		else fprintf(out, "\tmove.l\t%s,-(a7)\n", pcOperand(pcBuf, gAsmName, !globals[gidx].declOnly));
	} else if (strcmp(op, "STOREG") == 0 && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]); char gAsmName[NAME_LEN + 40];
		if (gidx < 0) { sprintf(msg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(msg); }
		mangledName(gAsmName, "tc_g_", insP->args[0], globals[gidx].isStatic);
		fputs("\tmove.l\t(a7)+,d0\n", out);
		emitLeaGlobal(out, gidx, "a0");
		fputs("\tmove.l\td0,(a0)\n", out);
	} else if ((strcmp(op, "LOADGC") == 0 || strcmp(op, "LOADGCS") == 0) && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]); char gAsmName[NAME_LEN + 40];
		if (gidx < 0) { sprintf(msg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(msg); }
		mangledName(gAsmName, "tc_g_", insP->args[0], globals[gidx].isStatic);
		if (largeDataMode || globalInDataArea(gidx)) { emitLeaGlobal(out, gidx, "a0"); fputs("\tmoveq\t#0,d0\n\tmove.b\t(a0),d0\n", out); }
		else fprintf(out, "\tmoveq\t#0,d0\n\tmove.b\t%s,d0\n", pcOperand(pcBuf, gAsmName, !globals[gidx].declOnly));
		if (strcmp(op, "LOADGCS") == 0) emitLoadSignExt(out, "C");
		fputs("\tmove.l\td0,-(a7)\n", out);
	} else if ((strcmp(op, "STOREGC") == 0 || strcmp(op, "STOREGCS") == 0) && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]); char gAsmName[NAME_LEN + 40];
		if (gidx < 0) { sprintf(msg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(msg); }
		mangledName(gAsmName, "tc_g_", insP->args[0], globals[gidx].isStatic);
		fputs("\tmove.l\t(a7)+,d0\n", out);
		emitLeaGlobal(out, gidx, "a0");
		fputs("\tmove.b\td0,(a0)\n", out);
	} else if ((strcmp(op, "LOADGH") == 0 || strcmp(op, "LOADGHU") == 0) && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]); char gAsmName[NAME_LEN + 40];
		if (gidx < 0) { sprintf(msg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(msg); }
		mangledName(gAsmName, "tc_g_", insP->args[0], globals[gidx].isStatic);
		if (largeDataMode || globalInDataArea(gidx)) { emitLeaGlobal(out, gidx, "a0"); fputs("\tmoveq\t#0,d0\n\tmove.w\t(a0),d0\n", out); }
		else fprintf(out, "\tmoveq\t#0,d0\n\tmove.w\t%s,d0\n", pcOperand(pcBuf, gAsmName, !globals[gidx].declOnly));
		if (strcmp(op, "LOADGH") == 0) emitLoadSignExt(out, "h");
		fputs("\tmove.l\td0,-(a7)\n", out);
	} else if ((strcmp(op, "STOREGH") == 0 || strcmp(op, "STOREGHU") == 0) && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]); char gAsmName[NAME_LEN + 40];
		if (gidx < 0) { sprintf(msg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(msg); }
		mangledName(gAsmName, "tc_g_", insP->args[0], globals[gidx].isStatic);
		fputs("\tmove.l\t(a7)+,d0\n", out);
		emitLeaGlobal(out, gidx, "a0");
		fputs("\tmove.w\td0,(a0)\n", out);
	} else if ((strcmp(op, "LOADGP") == 0 || strcmp(op, "STOREGP") == 0) && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]); char gAsmName[NAME_LEN + 40];
		if (gidx < 0) fatal("unknown global variable");
		mangledName(gAsmName, "tc_g_", insP->args[0], globals[gidx].isStatic);
		if (strcmp(op, "LOADGP") == 0) {
			if (largeDataMode || globalInDataArea(gidx)) { emitLeaGlobal(out, gidx, "a0"); fputs("\tmove.l\t(a0),-(a7)\n", out); }
			else fprintf(out, "\tmove.l\t%s,-(a7)\n", pcOperand(pcBuf, gAsmName, !globals[gidx].declOnly));
		} else {
			fputs("\tmove.l\t(a7)+,d0\n", out);
			emitLeaGlobal(out, gidx, "a0");
			fputs("\tmove.l\td0,(a0)\n", out);
		}
	} else if (strcmp(op, "PTRINDEX") == 0 && insP->argc == 1) {
		fputs("\tmove.l\t(a7)+,a0\n\tmove.l\t(a7)+,d0\n", out);
		if (tagSize(insP->args[0]) > 1) fprintf(out, "\tlsl.l\t#%d,d0\n", tagShift(insP->args[0]));
		fputs("\tadda.l\td0,a0\n\tmove.l\ta0,-(a7)\n", out);
	} else if ((strcmp(op, "LOADIND") == 0 || strcmp(op, "STOREIND") == 0 || strcmp(op, "STOREINDKEEP") == 0) && insP->argc == 1) {
		/* 2026-09-09: byte flag (bool) -> elemSize (1/2/4). */
		int elemSize = tagSize(insP->args[0]);
		int keepValue = strcmp(op, "STOREINDKEEP") == 0;
		if (strcmp(insP->args[0], "f") == 0) {
			/* float through a pointer (2026-12-05): four bytes, a double on the stack */
			if (strcmp(op, "LOADIND") == 0) fputs("\tmove.l\t(a7)+,a0\n\tfmove.s\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			else {
				fputs("\tfmove.d\t(a7)+,fp0\n\tmove.l\t(a7)+,a0\n\tfmove.s\tfp0,(a0)\n", out);
				if (keepValue) fputs("\tfmove.s\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			}
		} else if (strcmp(op, "LOADIND") == 0) {
			fputs("\tmove.l\t(a7)+,a0\n", out);
			if (elemSize == 8 && strcmp(insP->args[0], "q") == 0) {
				/* long long THROUGH A POINTER (2026-09-23): the same necessity as in
				   the double branch directly below, but via move.l pairs instead
				   of fmove.d -- an arbitrary 64-bit integer is not a valid IEEE
				   double bit pattern that the FPU may alter when merely passing
				   it through (without any arithmetic: rounding/quieting of an
				   sNaN-like pattern). A pure byte move is the safe choice
				   here. */
				fputs("\tmove.l\t(a0),d0\n\tmove.l\t4(a0),d1\n\tmove.l\td1,-(a7)\n\tmove.l\td0,-(a7)\n", out);
			} else if (elemSize == 8) {
				/* DOUBLE THROUGH A POINTER (2026-09-16). Eight bytes go through the
				   FPU as with LOADD/LOADGD. Previously 'd' fell into the generic
				   branch below and loaded FOUR bytes, while the following
				   "fmove.d (a7)+" read eight -- half a value and a skewed stack,
				   without any message. Invisible in the VM oracle, because Python
				   knows the type; it only showed on real hardware (two double
				   parameters, then PMMU). */
				fputs("\tfmove.d\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			} else {
				if (elemSize == 4) fputs("\tmove.l\t(a0),d0\n", out);
				else { fprintf(out, "\tmoveq\t#0,d0\n\tmove.%c\t(a0),d0\n", tagSuffix(elemSize)); emitLoadSignExt(out, insP->args[0]); }
				fputs("\tmove.l\td0,-(a7)\n", out);
			}
		} else if (elemSize == 8 && strcmp(insP->args[0], "q") == 0) {
			/* The value lies ON TOP (two long words, HI then LO towards the
			   stack bottom), the address below it -- see the comment in the
			   LOADIND branch above, the same reason for move.l instead of
			   fmove.d. */
			fputs("\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,a0\n\tmove.l\td0,(a0)\n\tmove.l\td1,4(a0)\n", out);
			if (keepValue) fputs("\tmove.l\td1,-(a7)\n\tmove.l\td0,-(a7)\n", out);
		} else if (elemSize == 8) {
			/* The value lies ON TOP (eight bytes), the address below it. */
			fputs("\tfmove.d\t(a7)+,fp0\n\tmove.l\t(a7)+,a0\n\tfmove.d\tfp0,(a0)\n", out);
			if (keepValue) fputs("\tfmove.d\tfp0,-(a7)\n", out);
		} else {
			fprintf(out, "\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,a0\n\tmove.%c\td0,(a0)\n", tagSuffix(elemSize));
			if (elemSize == 1 && keepValue) fputs("\tand.l\t#$ff,d0\n", out);
			else if (elemSize == 2 && keepValue) fputs("\tand.l\t#$ffff,d0\n", out);
			if (elemSize < 4 && keepValue) emitLoadSignExt(out, insP->args[0]);
			if (keepValue) fputs("\tmove.l\td0,-(a7)\n", out);
		}
	} else if ((strcmp(op, "PADD") == 0 || strcmp(op, "PSUB") == 0) && insP->argc == 1) {
		fputs("\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,a0\n", out);
		if (tagSize(insP->args[0]) > 1) fprintf(out, "\tlsl.l\t#%d,d0\n", tagShift(insP->args[0]));
		if (strcmp(op, "PSUB") == 0) fputs("\tneg.l\td0\n", out);
		fputs("\tadda.l\td0,a0\n\tmove.l\ta0,-(a7)\n", out);
	} else if (strcmp(op, "IPADD") == 0 && insP->argc == 1) {
		fputs("\tmove.l\t(a7)+,a0\n\tmove.l\t(a7)+,d0\n", out);
		if (tagSize(insP->args[0]) > 1) fprintf(out, "\tlsl.l\t#%d,d0\n", tagShift(insP->args[0]));
		fputs("\tadda.l\td0,a0\n\tmove.l\ta0,-(a7)\n", out);
	} else if (strcmp(op, "IPADDN") == 0 && insP->argc == 1) {
		/* Like IPADD, but scale by a RUNTIME byte size (for example structByteSize)
		   instead of a fixed type-tag size. No lsl.l is possible because the size
		   is arbitrary rather than limited to 1/2/4; use tc_mul_i32 instead (see
		   emitM68kCore). a0 (the pointer) remains untouched across bsr because
		   tc_mul_i32 uses only d0-d4. */
		fprintf(out, "\tmove.l\t(a7)+,a0\n\tmove.l\t(a7)+,d0\n\tmove.l\t#%s,d1\n", insP->args[0]);
		emitCall(out, "tc_mul_i32", helperTableOffset("tc_mul_i32"), serial, psectName, helpersLocal());
		fputs("\tadda.l\td0,a0\n\tmove.l\ta0,-(a7)\n", out);
	} else if (strcmp(op, "BFLOAD") == 0 && insP->argc == 3) {
		/* Read a bit field -- native 68020 instructions, matching the layout of
		   the target ABI for "unsigned int a:3;" & co (see the
		   tcStructFieldBitWidth comment in the frontend). args[0]=bit offset
		   from the MSB, args[1]=width, args[2]="1"=signed (bfexts) /
		   "0"=unsigned (bfextu). The address lies on top of the stack. */
		fputs("\tmove.l\t(a7)+,a0\n", out);
		fprintf(out, "\tbfext%s\t(a0){%s:%s},d0\n", strcmp(insP->args[2], "1") == 0 ? "s" : "u", insP->args[0], insP->args[1]);
		fputs("\tmove.l\td0,-(a7)\n", out);
	} else if ((strcmp(op, "BFSTORE") == 0 || strcmp(op, "BFSTOREKEEP") == 0) && insP->argc == 3) {
		/* Write a bit field. The value lies on top, the address below it (as
		   with STOREIND). bfins takes the value to insert from a data register
		   -- it ignores the upper bits of d0 outside the width by itself. For
		   the KEEP variant the value is read back from memory afterwards via
		   bfext[u|s], so that the value remaining on the stack corresponds
		   exactly to what a following read of the field would yield (masked or
		   sign-extended), instead of the raw, unmasked input value. */
		int keep = strcmp(op, "BFSTOREKEEP") == 0;
		fputs("\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,a0\n", out);
		fprintf(out, "\tbfins\td0,(a0){%s:%s}\n", insP->args[0], insP->args[1]);
		if (keep) {
			fprintf(out, "\tbfext%s\t(a0){%s:%s},d0\n", strcmp(insP->args[2], "1") == 0 ? "s" : "u", insP->args[0], insP->args[1]);
			fputs("\tmove.l\td0,-(a7)\n", out);
		}
	} else if (strcmp(op, "PDIFF") == 0 && insP->argc == 1) {
		fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\tsub.l\td1,d0\n", out);
		if (tagSize(insP->args[0]) > 1) fprintf(out, "\tasr.l\t#%d,d0\n", tagShift(insP->args[0]));
		fputs("\tmove.l\td0,-(a7)\n", out);
	} else return 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitFloatOp
 * Description: Emit the float storage opcodes (tag f, 2026-12-05): LOADF/STOREF (frame),
 *              LOADGF/STOREGF (global) and FROUND. A float has four bytes in memory (fmove.s) and
 *              is a double on the operand stack. A function of its own, so that emitIR stays
 *              within the reach of word branches when QCC translates this file for the 68k.
 * Parameter:   FILE* out                             output file
 *              const char* op                        opcode
 *              Instr* insP                           instruction
 *              const Function* fn                    current function
 * Return:      int                                   1 if the opcode was handled
 *-------------------------------------------------------------------------------------------------*/
static int emitFloatOp(FILE* out, const char* op, Instr* insP, const Function* fn) {
	if ((strcmp(op, "LOADF") == 0 || strcmp(op, "STOREF") == 0) && insP->argc == 1) {
		int ignored;
		int off = arrayOffset(fn, number(insP->args[0], insP->line), &ignored, insP->line);
		if (strcmp(op, "LOADF") == 0) fprintf(out, "\tlea\t-%d(%s),a0\n\tfmove.s\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", off, framePtr());
		else fprintf(out, "\tfmove.d\t(a7)+,fp0\n\tlea\t-%d(%s),a0\n\tfmove.s\tfp0,(a0)\n", off, framePtr());
		return 1;
	}
	if ((strcmp(op, "LOADGF") == 0 || strcmp(op, "STOREGF") == 0) && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]);
		char gmsg[200];
		if (gidx < 0) { sprintf(gmsg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(gmsg); }
		emitLeaGlobal(out, gidx, "a0");
		if (strcmp(op, "LOADGF") == 0) fputs("\tfmove.s\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
		else fputs("\tfmove.d\t(a7)+,fp0\n\tfmove.s\tfp0,(a0)\n", out);
		return 1;
	}
	if (strcmp(op, "FROUND") == 0) {
		/* (float)x: round to single precision through a 4-byte scratch below the stack */
		fputs("\tfmove.d\t(a7),fp0\n\tfmove.s\tfp0,-(a7)\n\tfmove.s\t(a7)+,fp0\n\tfmove.d\tfp0,(a7)\n", out);
		return 1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    functionUsesFpu
 * Description: Check whether the body of the loaded function emits FPU instructions (fp0/fp1):
 *              the floating-point opcodes and every access with the type tag "d" or "f". Used by
 *              the register entry, whose callee keeps fp0/fp1 for the caller as the reference
 *              does. A function without floats/doubles therefore stays free of FPU instructions.
 * Parameter:   const Function* fn                    function with first/last set
 * Return:      int                                   1 if an FPU register is used
 *-------------------------------------------------------------------------------------------------*/
static int functionUsesFpu(const Function* fn) {
	int k;
	int ai;
	for (k = fn->first; k < fn->last; k++) {
		Instr* x = irAt(k);
		const char* op = x->op;
		if (strcmp(op, "DSWAP") == 0 || strcmp(op, "DADD") == 0 || strcmp(op, "DSUB") == 0 ||
		    strcmp(op, "DMUL") == 0 || strcmp(op, "DDIV") == 0 || strcmp(op, "DNEG") == 0 ||
		    strncmp(op, "DCMP", 4) == 0 || strcmp(op, "LOADD") == 0 || strcmp(op, "STORED") == 0 ||
		    strcmp(op, "LOADGD") == 0 || strcmp(op, "STOREGD") == 0 || strcmp(op, "LOADF") == 0 ||
		    strcmp(op, "STOREF") == 0 || strcmp(op, "LOADGF") == 0 || strcmp(op, "STOREGF") == 0 ||
		    strcmp(op, "FROUND") == 0 || strcmp(op, "I2D") == 0 || strcmp(op, "I2DUNDER") == 0 ||
		    strcmp(op, "D2I") == 0 || strcmp(op, "D2Q") == 0 || strcmp(op, "Q2D") == 0 ||
		    strcmp(op, "D2UQ") == 0 || strcmp(op, "UQ2D") == 0) return 1;
		for (ai = 0; ai < x->argc && ai < MAX_ARGS; ai++)
			if (strcmp(x->args[ai], "d") == 0 || strcmp(x->args[ai], "f") == 0) return 1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitRegAbiEntry
 * Description: Register entry after "link": save the registers the caller may rely on (every one
 *              except d0, docs/ABI_68K.md section 2), fp0/fp1 too when the body uses the FPU,
 *              then copy the register parameters d0/d1 into their frame slots.
 * Parameter:   FILE* out                             output file
 *              const Function* fn                    function
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitRegAbiEntry(FILE* out, const Function* fn) {
	fprintf(out, "\tmovem.l\t%s,-(a7)\n", REGABI_SAVE_REGS);
	if (fn->usesFpu) fputs("\tfmovem.x\tfp0/fp1,-(a7)\n", out);
	if (fn->wideLayout) {
		int pi;
		for (pi = 0; pi < fn->nargs; pi++) {
			int off = fn->paramOff[pi];
			if (fn->paramKind[pi] == 1) fprintf(out, "\tmove.l\td0,%d(%s)\n", off, framePtr());
			else if (fn->paramKind[pi] == 2) fprintf(out, "\tmove.l\td1,%d(%s)\n", off, framePtr());
			else if (fn->paramKind[pi] == 3)
				fprintf(out, "\tmove.l\td0,%d(%s)\n\tmove.l\td1,%d(%s)\n\tlea\t%d(%s),a0\n\tmove.l\ta0,%d(%s)\n",
					fn->boxOff, framePtr(), fn->boxOff + 4, framePtr(), fn->boxOff, framePtr(), off, framePtr());
			else if (off != fn->paramStack[pi])
				fprintf(out, "\tlea\t%d(%s),a0\n\tmove.l\ta0,%d(%s)\n", fn->paramStack[pi], framePtr(), off, framePtr());
		}
		return;
	}
	if (fn->regArgs >= 1) fprintf(out, "\tmove.l\td0,%d(%s)\n", paramOffset(fn, 0), framePtr());
	if (fn->regArgs >= 2) fprintf(out, "\tmove.l\td1,%d(%s)\n", paramOffset(fn, 1), framePtr());
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitRegAbiReturn
 * Description: Register return: result to d0, restore the saved registers frame-relative (the
 *              operand stack need not be balanced at a return inside a switch), unlk, rts.
 * Parameter:   FILE* out                             output file
 *              const Function* fn                    function
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitRegAbiReturn(FILE* out, const Function* fn) {
	int saveBase = fn->frameBytes + REGABI_SAVE_BYTES;
	/* an 8-byte result (long long, double) returns in d0 (high) and d1 (low); the IR stack
	   holds the high long on top */
	if (fn->retWide) fputs("\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,d1\n", out);
	else fputs("\tmove.l\t(a7)+,d0\n", out);
	/* The own assembler loads fmovem only from (an)+; a0 is restored by the movem below. */
	if (fn->usesFpu)
		fprintf(out, "\tlea\t%d(%s),a0\n\tfmovem.x\t(a0)+,fp0/fp1\n", -(saveBase + REGABI_FPSAVE_BYTES), framePtr());
	/* d1 carries the low half of an 8-byte result and is not restored then (d1 is saved first,
	   at the lowest address, so the others start 4 bytes higher) */
	if (fn->retWide) fprintf(out, "\tmovem.l\t%d(%s),d2-d7/a0-a4\n", -saveBase + 4, framePtr());
	else fprintf(out, "\tmovem.l\t%d(%s),%s\n", -saveBase, framePtr(), REGABI_SAVE_REGS);
	fprintf(out, "\tunlk\t%s\n\trts\n", framePtr());
}

/* Placement of the arguments of one call by the byte window of the ABI (docs/ABI_68K.md section
   3): kind 0 stack (tmpOff in tc_extcall_tmp), 1 d0, 2 d1, 3 d0:d1 (8 bytes). Used by CALLEXT and,
   since 2026-12-08, by CALL/CALLIND with a type signature (long long/double by value). */
typedef struct {
	int nargs;
	int size[32];
	int kind[32];
	int tmpOff[32];
	int stackBytes;
} CallWindow;

/*-------------------------------------------------------------------------------------------------
 * Function:    planCallWindow
 * Description: Place the arguments of a call: in call order each named argument goes completely
 *              into d0:d1 if it still fits, otherwise completely onto the stack; from the first
 *              one on the stack the window stays closed, and every argument from fixedCount on
 *              ("..." part) goes onto the stack.
 * Parameter:   CallWindow* w                         receives the placement
 *              int nargs                             number of arguments (at most 32)
 *              int fixedCount                        number of named parameters
 *              const int* sizes                      size of every argument, 4 or 8
 *              int line                              IR line for the error message
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void planCallWindow(CallWindow* w, int nargs, int fixedCount, const int* sizes, int line) {
	int regBytes = 0, regsOpen = 1, ai;
	char msg[200];
	w->nargs = nargs;
	w->stackBytes = 0;
	for (ai = 0; ai < nargs; ai++) {
		w->size[ai] = sizes[ai];
		if (ai >= fixedCount) regsOpen = 0; /* "..." argument: always on the stack */
		if (regsOpen && regBytes + sizes[ai] <= 8) {
			w->kind[ai] = (sizes[ai] == 8) ? 3 : (regBytes == 0 ? 1 : 2);
			regBytes += sizes[ai];
		} else {
			regsOpen = 0; /* sticky: from here on EVERYTHING goes onto the stack */
			w->kind[ai] = 0;
			w->tmpOff[ai] = w->stackBytes;
			w->stackBytes += sizes[ai];
		}
	}
	if (w->stackBytes > EXTCALL_TMP_BYTES) { sprintf(msg, "IR line %d: too many stack argument bytes for a call (max %d)", line, EXTCALL_TMP_BYTES); fatal(msg); }
}

/* Reentrant argument placement (2026-12-17): the stack arguments are put into the order of the
   ABI on the machine stack itself, not through the shared static buffer tc_extcall_tmp. A
   process preempted between taking the arguments into that buffer and pushing them back got
   the arguments of another process (the 68k kernel is preemptive inside service calls).

   The IR stack holds argument 1 deepest and the last one on top; an 8-byte argument has its
   high long on top. The stack arguments are a suffix of the argument list (the window closes
   for good at the first one), so they lie together on top, in reverse order. They must end up
   with the first stack argument on top and the rest ascending behind it, an 8-byte argument
   keeping its high long at the lower address.
   - Only 4-byte stack arguments: they are reversed in place, pair by pair through d0/d1.
   - With an 8-byte stack argument: a second area of the same size is opened below the stack
     pointer and the arguments are copied into it in the new order.
   Then the register arguments (deeper on the stack) are loaded into d0/d1 by their offsets, and
   the function pointer of an indirect call (below all arguments) into a2. Nothing is popped
   before the call; the caller removes every byte after it (the returned count). */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitCallWindowArgs
 * Description: Bring the arguments of a call from the IR stack into the ABI placement without a
 *              static buffer: stack arguments reordered on the machine stack, register arguments
 *              loaded into d0/d1, optionally the function pointer below them into a2.
 * Parameter:   FILE* out                             output file
 *              const CallWindow* w                   placement
 *              int fnPtr                             1 = a function pointer lies below the
 *                                                    arguments (indirect call), load it into a2
 * Return:      int                                   bytes the caller removes after the call
 *-------------------------------------------------------------------------------------------------*/
static int emitCallWindowArgs(FILE* out, const CallWindow* w, int fnPtr) {
	int ai;
	int total = w->stackBytes;              /* bytes of the stack arguments on the IR stack */
	int stackN = 0;
	int wide = 0;
	int shift = 0;                          /* bytes opened below the IR stack */
	int oldOff[32];
	int idx[32];
	int off;
	for (ai = 0; ai < w->nargs; ai++) {
		if (w->kind[ai] != 0) continue;
		/* old place: the stack arguments behind ai lie above it */
		oldOff[ai] = total - w->tmpOff[ai] - w->size[ai];
		idx[stackN++] = ai;
		if (w->size[ai] == 8) wide = 1;
	}
	if (stackN > 1 && !wide) {
		int vi;
		for (vi = 0; vi < stackN / 2; vi++) {
			int a = idx[vi], b = idx[stackN - 1 - vi];
			fprintf(out, "\tmove.l\t%d(a7),d0\n\tmove.l\t%d(a7),d1\n\tmove.l\td0,%d(a7)\n\tmove.l\td1,%d(a7)\n",
				oldOff[a], oldOff[b], oldOff[b], oldOff[a]);
		}
	} else if (stackN > 1) {
		fprintf(out, "\tlea\t-%d(a7),a7\n", total);
		shift = total;
		for (ai = 0; ai < w->nargs; ai++) {
			if (w->kind[ai] != 0) continue;
			fprintf(out, "\tmove.l\t%d(a7),%d(a7)\n", oldOff[ai] + shift, w->tmpOff[ai]);
			if (w->size[ai] == 8) fprintf(out, "\tmove.l\t%d(a7),%d(a7)\n", oldOff[ai] + shift + 4, w->tmpOff[ai] + 4);
		}
	}
	/* register arguments: below the stack arguments, the last one highest */
	off = shift + total;
	for (ai = w->nargs - 1; ai >= 0; ai--) {
		if (w->kind[ai] == 0) continue;
		if (w->kind[ai] == 3) {
			fprintf(out, "\tmove.l\t%d(a7),d0\n\tmove.l\t%d(a7),d1\n", off, off + 4);
			off += 8;
		} else {
			fprintf(out, "\tmove.l\t%d(a7),%s\n", off, w->kind[ai] == 2 ? "d1" : "d0");
			off += 4;
		}
	}
	if (fnPtr) {
		/* the function pointer lies right below the deepest argument */
		fprintf(out, "\tmove.l\t%d(a7),a2\n", off);
		off += 4;
	}
	return off;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    planSigWindow
 * Description: Placement of a CALL/CALLIND with a type signature (ILP32 by value): the sizes
 *              come from the argument classes of the signature.
 * Parameter:   CallWindow* w                         receives the placement
 *              int nargs                             number of arguments
 *              const char* sig                       type signature "R:A1A2..."
 *              int line                              IR line for the error message
 * Return:      int                                   1 if the result is 8 bytes (d0:d1)
 *-------------------------------------------------------------------------------------------------*/
static int planSigWindow(CallWindow* w, int nargs, const char* sig, int line) {
	int sizes[32];
	const char* cls = strchr(sig, ':');
	int ai;
	char msg[200];
	if (!cls || (int)strlen(cls + 1) != nargs || nargs > 32) {
		sprintf(msg, "IR line %d: signature %s does not match %d arguments", line, sig, nargs);
		fatal(msg);
	}
	for (ai = 0; ai < nargs; ai++) sizes[ai] = sigArgSize(cls[1 + ai]);
	planCallWindow(w, nargs, nargs, sizes, line);
	return sig[0] != ':' && sigArgSize(sig[0]) == 8;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitRegAbiArgs
 * Description: Register call site: turn the nargs IR slots on a7 (argument 1 deepest, the last
 *              one on top) into the register convention. The stack arguments 3..n are reversed
 *              in place, so argument 3 lies on top (at 4(a7) inside the callee) and the rest
 *              ascend behind it; then argument 2 goes to d1 and argument 1 to d0. The slots of
 *              the register arguments stay above the stack arguments as dead space and are
 *              removed with the others after the call.
 * Parameter:   FILE* out                             output file
 *              int nargs                             number of argument slots
 * Return:      int                                   slots the caller removes after the call
 *-------------------------------------------------------------------------------------------------*/
static int emitRegAbiArgs(FILE* out, int nargs) {
	int regArgs;
	int stackArgs;
	int vi;
	regArgs = nargs < REGABI_WINDOW_ARGS ? nargs : REGABI_WINDOW_ARGS;
	stackArgs = nargs - regArgs;
	for (vi = 0; vi < stackArgs / 2; vi++) {
		int vj = stackArgs - 1 - vi;
		fprintf(out, "\tmove.l\t%d(a7),d0\n\tmove.l\t%d(a7),d1\n\tmove.l\td0,%d(a7)\n\tmove.l\td1,%d(a7)\n",
			vi * 4, vj * 4, vj * 4, vi * 4);
	}
	if (regArgs >= 2) fprintf(out, "\tmove.l\t%d(a7),d1\n", (nargs - 2) * 4);
	if (regArgs >= 1) fprintf(out, "\tmove.l\t%d(a7),d0\n", (nargs - 1) * 4);
	return nargs;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitRegAbiVarArgs
 * Description: Register call of a variadic function (docs/ABI_68K.md section 6). VAREVERSE
 *              has already turned the nargs slots around: argument 1 lies on top, the others
 *              ascend behind it. Only the named parameters use the d0:d1 window, at most two of
 *              them; they are popped into d0 and d1, so the remaining named stack parameters and
 *              every "..." argument ascend from the top of the stack in call order. A "..."
 *              argument never goes to a register, even when d1 is still free (one named
 *              parameter). d1 is not loaded then; the callee keeps it like any other register.
 * Parameter:   FILE* out                             output file
 *              int nargs                             number of argument slots of this call
 *              int fixedCount                        number of named parameters of the callee
 * Return:      int                                   slots the caller removes after the call
 *-------------------------------------------------------------------------------------------------*/
static int emitRegAbiVarArgs(FILE* out, int nargs, int fixedCount) {
	int regArgs = fixedCount < REGABI_WINDOW_ARGS ? fixedCount : REGABI_WINDOW_ARGS;
	if (regArgs > nargs) regArgs = nargs;
	if (regArgs >= 1) fputs("\tmove.l\t(a7)+,d0\n", out);
	if (regArgs >= 2) fputs("\tmove.l\t(a7)+,d1\n", out);
	return nargs - regArgs;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    callIsVariadic
 * Description: Decide whether a direct call goes to a variadic QCC function: its definition says
 *              so, or the frontend put VAREVERSE right before the call (it does that for every
 *              variadic callee, also for one declared only in this file).
 * Parameter:   int k                                 index of the CALL instruction
 *              const Function* caller                calling function (IR range)
 *              int callee                            index into funcs[]
 * Return:      int                                   1 for a variadic callee
 *-------------------------------------------------------------------------------------------------*/
static int callIsVariadic(int k, const Function* caller, int callee) {
	int p = k - 1;
	if (funcs[callee].isVariadic) return 1;
	while (p >= caller->first && strcmp(irAt(p)->op, "Q9SRC") == 0) p--;
	return p >= caller->first && strcmp(irAt(p)->op, "VAREVERSE") == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitSourceMarker
 * Description: Emit a source location marker (@Q9SRC) as a comment line.
 * Parameter:   FILE* out                             output file
 *              const Instr* insP                     SRCLOC instruction
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitSourceMarker(FILE* out, const Instr* insP) {
	if (insP->argc == 2)
		fprintf(out, "%s@Q9SRC %s %s\n", fullCommentPrefix(), insP->args[0], insP->args[1]);
}

/* 64-bit opcodes (PUSHQ..Q2D), moved out of emitIR() on 2026-12-06 for the same reason as
	 emitDataOp(): with the register convention every call site grows by a few instructions, and the self-translated
	 qir68k again exceeded the 32 KB reach of the word branch that closes the dispatch loop of
	 emitIR() (qr68: "branch too far for the word form"). Purely a move, the emitted code is the
	 same. */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitQuadOp
 * Description: Emit the long long opcodes (PUSHQ ... Q2D).
 * Parameter:   FILE* out                             output file
 *              const char* op                        IR opcode
 *              Instr* insP                           IR instruction
 *              const Function* fn                    current function
 *              int* serial                           label counter
 * Return:      int                                   1 if the opcode was handled, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int emitQuadOp(FILE* out, const char* op, Instr* insP, const Function* fn, int* serial) {
	/* --- long long (2026-09-23) ---
	   Stack convention as for double: after the push HI lies ON TOP, LO
	   below it (big-endian, the same order as PUSHD -- move.l lo first,
	   then move.l hi). DDUP/DDROP/DSWAP are reused UNCHANGED (pure byte
	   moves, no IEEE format change -- that is why they are not mentioned
	   anywhere here). NO fmove.d anywhere: an arbitrary 64-bit integer is
	   not a valid double bit pattern that the FPU may alter when merely
	   passing it through (without arithmetic). */
	if (strcmp(op, "PUSHQ") == 0 && insP->argc == 2) {
		uint32_t hi = (uint32_t)strtoul(insP->args[0], 0, 10);
		uint32_t lo = (uint32_t)strtoul(insP->args[1], 0, 10);
		fprintf(out, "\tmove.l\t#$%08X,-(a7)\n\tmove.l\t#$%08X,-(a7)\n", (unsigned int)lo, (unsigned int)hi);
	} else if (strcmp(op, "LOADQ") == 0 && insP->argc == 1) {
		int ignored;
		int off = arrayOffset(fn, number(insP->args[0], insP->line), &ignored, insP->line);
		fprintf(out, "\tmove.l\t-%d(%s),d0\n\tmove.l\t-%d(%s),d1\n\tmove.l\td1,-(a7)\n\tmove.l\td0,-(a7)\n",
		        off, framePtr(), off - 4, framePtr());
	} else if (strcmp(op, "STOREQ") == 0 && insP->argc == 1) {
		int ignored;
		int off = arrayOffset(fn, number(insP->args[0], insP->line), &ignored, insP->line);
		fprintf(out, "\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,d1\n\tmove.l\td0,-%d(%s)\n\tmove.l\td1,-%d(%s)\n",
		        off, framePtr(), off - 4, framePtr());
	} else if (strcmp(op, "LOADGQ") == 0 && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]);
		char gmsg[200];
		if (gidx < 0) { sprintf(gmsg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(gmsg); }
		emitLeaGlobal(out, gidx, "a0");
		fputs("\tmove.l\t(a0),d0\n\tmove.l\t4(a0),d1\n\tmove.l\td1,-(a7)\n\tmove.l\td0,-(a7)\n", out);
	} else if (strcmp(op, "STOREGQ") == 0 && insP->argc == 1) {
		int gidx = findGlobal(insP->args[0]);
		char gmsg[200];
		if (gidx < 0) { sprintf(gmsg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(gmsg); }
		emitLeaGlobal(out, gidx, "a0");
		fputs("\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,d1\n\tmove.l\td0,(a0)\n\tmove.l\td1,4(a0)\n", out);
	} else if (strcmp(op, "QADD") == 0) {
		fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d0\n"
		      "\tadd.l\td2,d0\n\taddx.l\td1,d3\n\tmove.l\td0,-(a7)\n\tmove.l\td3,-(a7)\n", out);
	} else if (strcmp(op, "QSUB") == 0) {
		fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d0\n"
		      "\tsub.l\td2,d0\n\tsubx.l\td1,d3\n\tmove.l\td0,-(a7)\n\tmove.l\td3,-(a7)\n", out);
	} else if (strcmp(op, "QNEG") == 0) {
		fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\tneg.l\td0\n\tnegx.l\td1\n\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", out);
	} else if (strcmp(op, "QNOT") == 0) {
		fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\tnot.l\td0\n\tnot.l\td1\n\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", out);
	} else if (strcmp(op, "QAND") == 0 || strcmp(op, "QOR") == 0 || strcmp(op, "QXOR") == 0) {
		const char* mnem = strcmp(op, "QAND") == 0 ? "and" : strcmp(op, "QOR") == 0 ? "or" : "eor";
		fprintf(out, "\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d0\n"
		             "\t%s.l\td2,d0\n\t%s.l\td1,d3\n\tmove.l\td0,-(a7)\n\tmove.l\td3,-(a7)\n", mnem, mnem);
	} else if (strcmp(op, "QMUL") == 0 || strcmp(op, "QDIV") == 0 || strcmp(op, "QMOD") == 0 ||
	           strcmp(op, "QUDIV") == 0 || strcmp(op, "QUMOD") == 0) {
		const char* fn2 = strcmp(op, "QMUL") == 0 ? "mul_i64" : strcmp(op, "QDIV") == 0 ? "div_i64" :
		                  strcmp(op, "QMOD") == 0 ? "mod_i64" : strcmp(op, "QUDIV") == 0 ? "udiv_u64" : "umod_u64";
		char helperAsmName[24];
		sprintf(helperAsmName, "tc_%s", fn2);
		/* Calling convention of the own 64-bit helpers (see emitM68kCore):
		   d0=A_lo,d1=A_hi,d2=B_lo,d3=B_hi, result in d0:d1. When emitting,
		   B lies on top (pushed last), so it is popped first.
		   DELIBERATELY a PLAIN "bsr", NOT emitCall()/the -largedata table
		   (2026-09-23, found live): something in the table indirection led
		   to a WRONG jump target with "-largedata" (it landed in the middle
		   of tc_mul_i64 instead of at its start) -- the cause is not
		   conclusively clarified (presumably an interplay with
		   qcc68sim.py's label address assignment, see the comment there on
		   global_addresses), but the risk is too high for an unverified
		   guess. tc_mul_i64/tc_div_i64/tc_mod_i64 ALWAYS stand close to the
		   program start as part of emitM68kCore; a plain bsr therefore stays
		   in reach in -largedata programs too, unless the CALL SITE itself
		   lies far behind the 32 KB limit -- then the assembler reports it
		   clearly as "value out of range" instead of computing silently
		   wrong. */
		fputs("\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n", out);
		fprintf(out, "\t%s\t%s\n", callInsn(helpersLocal()), helperAsmName);
		fputs("\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", out);
	} else if (strcmp(op, "QSHL") == 0 || strcmp(op, "QSHR") == 0 || strcmp(op, "QUSHR") == 0) {
		int id = (*serial)++;
		/* QUSHR (unsigned long long) shifts zeros into the high half (lsr), QSHR the sign. */
		const char* body = strcmp(op, "QSHL") == 0
			? "\tlsl.l\t#1,d0\n\troxl.l\t#1,d1\n"
			: strcmp(op, "QUSHR") == 0 ? "\tlsr.l\t#1,d1\n\troxr.l\t#1,d0\n"
			: "\tasr.l\t#1,d1\n\troxr.l\t#1,d0\n";
		/* Variable shift count: the 68k has no native 64-bit shift, so it is
		   done bit by bit in a loop -- the same basic idea as the division
		   loop above, only single-stage (no trial subtraction). The counter
		   stays a PLAIN int (no I2Q on the right side, see tcShiftEnd in the
		   frontend). */
		fputs("\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n", out);
		fprintf(out, "tc_qshift_loop_%d__%s:\n\ttst.l\td2\n\tbeq.s\ttc_qshift_done_%d__%s\n", id, psectName, id, psectName);
		fputs(body, out);
		fprintf(out, "\tsubq.l\t#1,d2\n\tbra.s\ttc_qshift_loop_%d__%s\n", id, psectName);
		fprintf(out, "tc_qshift_done_%d__%s:\n\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", id, psectName);
	} else if (strcmp(op, "QCMPEQ") == 0 || strcmp(op, "QCMPNE") == 0 || strcmp(op, "QCMPLT") == 0 ||
	           strcmp(op, "QCMPLE") == 0 || strcmp(op, "QCMPGT") == 0 || strcmp(op, "QCMPGE") == 0 ||
	           strcmp(op, "QCMPULT") == 0 || strcmp(op, "QCMPULE") == 0 || strcmp(op, "QCMPUGT") == 0 ||
	           strcmp(op, "QCMPUGE") == 0) {
		/* 64-bit comparison: compare HI first, decide by LO only if equal --
		   the classic two-word compare (not via a subtraction, which could
		   itself overflow for extreme values and falsify the sign of the
		   result). d1/d0 = B_hi/B_lo (on top, pushed last), d3/d2 =
		   A_hi/A_lo. cmp.l is SIGNED for the HI half (long long is signed,
		   see the tc_longlong head comment), but UNSIGNED for the LO half
		   (the lower 32 bits carry no sign of their own) -- hence blt/bgt
		   for HI, but bcs/bhi (unsigned) for LO. */
		int id = (*serial)++;
		/* unsigned long long (QCMPU..): the HI half compares unsigned as well. The U forms
		   map onto the signed names for the result table below. */
		int uns = strncmp(op, "QCMPU", 5) == 0;
		const char* hiLt = uns ? "bcs" : "blt"; const char* hiGt = uns ? "bhi" : "bgt";
		const char* loLt = "bcs"; const char* loGt = "bhi";
		if (uns) op = strcmp(op, "QCMPULT") == 0 ? "QCMPLT" : strcmp(op, "QCMPULE") == 0 ? "QCMPLE" :
		              strcmp(op, "QCMPUGT") == 0 ? "QCMPGT" : "QCMPGE";
		fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d2\n", out);
		fputs("\tcmp.l\td1,d3\n", out);
		fprintf(out, "\t%s\ttc_qcmp_lt_%d__%s\n\t%s\ttc_qcmp_gt_%d__%s\n", hiLt, id, psectName, hiGt, id, psectName);
		fputs("\tcmp.l\td0,d2\n", out);
		fprintf(out, "\t%s\ttc_qcmp_lt_%d__%s\n\t%s\ttc_qcmp_gt_%d__%s\n", loLt, id, psectName, loGt, id, psectName);
		fprintf(out, "\tbra\ttc_qcmp_eq_%d__%s\n", id, psectName);
		fprintf(out, "tc_qcmp_lt_%d__%s:\tmoveq\t#%d,d0\n\tbra\ttc_qcmp_done_%d__%s\n",
		        id, psectName, strcmp(op, "QCMPLT") == 0 || strcmp(op, "QCMPLE") == 0 || strcmp(op, "QCMPNE") == 0 ? 1 : 0, id, psectName);
		fprintf(out, "tc_qcmp_gt_%d__%s:\tmoveq\t#%d,d0\n\tbra\ttc_qcmp_done_%d__%s\n",
		        id, psectName, strcmp(op, "QCMPGT") == 0 || strcmp(op, "QCMPGE") == 0 || strcmp(op, "QCMPNE") == 0 ? 1 : 0, id, psectName);
		fprintf(out, "tc_qcmp_eq_%d__%s:\tmoveq\t#%d,d0\n",
		        id, psectName, strcmp(op, "QCMPEQ") == 0 || strcmp(op, "QCMPLE") == 0 || strcmp(op, "QCMPGE") == 0 ? 1 : 0);
		fprintf(out, "tc_qcmp_done_%d__%s:\tmove.l\td0,-(a7)\n", id, psectName);
	} else if (strcmp(op, "I2Q") == 0) {
		/* Sign-correct extension 32->64: ext.l does not exist for long word
		   -> long word (only byte/word->long) -- the standard form is
		   "sign in d1 by comparison with 0".
		   Serialized label (2026-09-23, found afterwards in the first real
		   hardware run): like QCMP/emitCompare this code is emitted inline
		   at EVERY call site, not once globally -- a fixed label collided at
		   the second I2Q in THE SAME function with "symbol defined twice".
		   Every program with more than one int->long long assignment/cast
		   per function hit this; the VM oracle knows no assembler labels,
		   and the plain vasm syntax run in runtests.sh never tested a
		   program with two such conversions in one function. */
		{
			int id = (*serial)++;
			fprintf(out, "\tmove.l\t(a7)+,d0\n\tmoveq\t#0,d1\n\ttst.l\td0\n\tbpl.s\ttc_i2q_pos_%d__%s\n\tmoveq\t#-1,d1\n"
			        "tc_i2q_pos_%d__%s:\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", id, psectName, id, psectName);
		}
	} else if (strcmp(op, "I2QUNDER") == 0) {
		/* The integer lies BELOW the long long (eight on top, twelve bytes in
		   total) -- take both down, convert, put back in the same order, as
		   with I2DUNDER. Serialized label for the same reason as for I2Q. */
		{
			int id = (*serial)++;
			fprintf(out, "\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d0\n\tmoveq\t#0,d1\n\ttst.l\td0\n\tbpl.s\ttc_i2qu_pos_%d__%s\n\tmoveq\t#-1,d1\n"
			        "tc_i2qu_pos_%d__%s:\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n\tmove.l\td3,-(a7)\n\tmove.l\td2,-(a7)\n", id, psectName, id, psectName);
		}
	} else if (strcmp(op, "U2Q") == 0) {
		/* Zero extension 32->64 of an unsigned int: the high half is 0. */
		fputs("\tmove.l\t(a7)+,d0\n\tmove.l\td0,-(a7)\n\tclr.l\t-(a7)\n", out);
	} else if (strcmp(op, "U2QUNDER") == 0) {
		/* The unsigned int lies below the long long, as for I2QUNDER. */
		fputs("\tmove.l\t(a7)+,d2\n\tmove.l\t(a7)+,d3\n\tmove.l\t(a7)+,d0\n\tmove.l\td0,-(a7)\n\tclr.l\t-(a7)\n"
		      "\tmove.l\td3,-(a7)\n\tmove.l\td2,-(a7)\n", out);
	} else if (strcmp(op, "UQ2D") == 0) {
		/* unsigned long long -> double: as Q2D, but the HI half is unsigned too (+2^32 when it
		   reads negative as int32). */
		int id = (*serial)++;
		fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n", out);
		fputs("\tmove.l\t#$00000000,-(a7)\n\tmove.l\t#$41F00000,-(a7)\n\tfmove.d\t(a7)+,fp2\n", out);
		fprintf(out, "\tfmove.l\td1,fp0\n\ttst.l\td1\n\tbpl.s\ttc_uq2d_hipos_%d__%s\n\tfadd.x\tfp2,fp0\n", id, psectName);
		fprintf(out, "tc_uq2d_hipos_%d__%s:\tfmul.x\tfp2,fp0\n", id, psectName);
		fprintf(out, "\tfmove.l\td0,fp1\n\ttst.l\td0\n\tbpl.s\ttc_uq2d_lopos_%d__%s\n\tfadd.x\tfp2,fp1\n", id, psectName);
		fprintf(out, "tc_uq2d_lopos_%d__%s:\tfadd.x\tfp1,fp0\n\tfmove.d\tfp0,-(a7)\n", id, psectName);
	} else if (strcmp(op, "D2UQ") == 0) {
		/* double -> unsigned long long over the full range (emitD2QSplit); a negative value
		   is undefined in C. */
		fputs("\tfmove.d\t(a7)+,fp0\n", out);
		emitD2QSplit(out);
		fputs("\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", out);
	} else if (strcmp(op, "Q2I") == 0) {
		/* Lower 32 bits -- like D2I "without rounding", lossless within these
		   32 bits anyway. No branch, so no label -- not affected by the
		   serialization gap above. */
		fputs("\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,d1\n\tmove.l\td1,-(a7)\n", out);
	} else if (strcmp(op, "D2Q") == 0) {
		/* double -> long long, truncated towards zero, over the full range (2026-12-08; before,
		   the result was limited to 32 bits): convert the magnitude with emitD2QSplit and
		   negate the 64-bit result for a negative value. d3 keeps the sign. */
		{
			int id = (*serial)++;
			fputs("\tfmove.d\t(a7)+,fp0\n\tmoveq\t#0,d3\n\tftst.x\tfp0\n", out);
			fprintf(out, "\tfbge\ttc_d2q_pos_%d__%s\n\tfneg.x\tfp0,fp0\n\tmoveq\t#1,d3\n", id, psectName);
			fprintf(out, "tc_d2q_pos_%d__%s:\n", id, psectName);
			emitD2QSplit(out);
			fprintf(out, "\ttst.l\td3\n\tbeq.s\ttc_d2q_done_%d__%s\n\tneg.l\td0\n\tnegx.l\td1\n", id, psectName);
			fprintf(out, "tc_d2q_done_%d__%s:\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", id, psectName);
		}
	} else if (strcmp(op, "Q2D") == 0) {
		/* long long -> double: a 64-bit integer has no direct FPU load
		   instruction -- via two fmove.l and a scaling (hi * 2^32 + lo).
		   fp1 = hi, scaled up via fmul, then lo added; lo must be treated as
		   UNSIGNED for this (its upper 32 bits carry no sign of their own),
		   hence the unsigned correction with 2^32 if d0 appears negative (as
		   int32). Serialized label for the same reason as I2Q. */
		{
			/* "fmove.d #4294967296.0,fpN" is NOT valid immediate syntax for
			   qr68k (found in the first real assembler run: "rest of the
			   expression cannot be evaluated: .0") -- floating-point
			   constants never reach the assembler as text literals in this
			   chain, but as IEEE-754 bit patterns via two move.l immediates on
			   the stack and loaded from there via fmove.d, exactly as PUSHD
			   does for the double type itself. 2^32 as a double: sign 0,
			   exponent 1055 (0x41F), mantissa 0. */
			int id = (*serial)++;
			fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n", out);
			fputs("\tfmove.l\td1,fp0\n\tmove.l\t#$00000000,-(a7)\n\tmove.l\t#$41F00000,-(a7)\n\tfmove.d\t(a7)+,fp2\n\tfmul.x\tfp2,fp0\n", out);
			fprintf(out, "\tfmove.l\td0,fp1\n\ttst.l\td0\n\tbpl.s\ttc_q2d_lopos_%d__%s\n\tfadd.x\tfp2,fp1\n", id, psectName);
			fprintf(out, "tc_q2d_lopos_%d__%s:\tfadd.x\tfp1,fp0\n\tfmove.d\tfp0,-(a7)\n", id, psectName);
		}
	} else {
		return 0;
	}
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitInitAddrValue
 * Description: Emit the "dc.l" of an address initializer (GINITADDR, GINITADDRAT): the assembler
 *              name of the target global or function, plus the byte offset. The loader relocates
 *              it through the initialized-reference table of the module.
 * Parameter:   FILE* out                             output file
 *              int ai                                index into the initAddr tables
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitInitAddrValue(FILE* out, int ai) {
	/* The IR carries the RAW name of the target ("__str0", "v", "add"); in the assembler it
	   is called like every global or function, with prefix and possibly module suffix --
	   otherwise the pointer points to a symbol that does not exist. */
	char tAsmName[NAME_LEN + 40];
	int tgt = findGlobal(initAddrSym[ai]);
	if (tgt >= 0) mangledName(tAsmName, "tc_g_", globals[tgt].name, globals[tgt].isStatic);
	else {
		int fi = findFunction(initAddrSym[ai]);
		if (fi < 0) fatal("GINITADDR refers to an unknown global variable or function");
		mangledName(tAsmName, FUNC_PREFIX, initAddrSym[ai], funcs[fi].isStatic);
	}
	if (initAddrAdd[ai] != 0) fprintf(out, "\tdc.l\t%s+%d\n", tAsmName, initAddrAdd[ai]);
	else fprintf(out, "\tdc.l\t%s\n", tAsmName);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitSigCall68k
 * Description: Direct CALL/CALLP with a type signature (ILP32 by value, 2026-12-08, KNOWN_BUGS
 *              32): long long/double arguments in d0:d1 or on the stack by the byte window, an
 *              8-byte result in d0:d1 pushed back onto the IR stack. A function of its own so that
 *              the big emission function stays within the reach of a 68k word branch.
 * Parameter:   FILE* out                             output file
 *              const Instr* insP                     CALL <name> <nargs> <signature>
 *              int* serial                           label counter of the call sites
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitSigCall68k(FILE* out, const Instr* insP, int* serial) {
	int nargsC = number(insP->args[1], insP->line);
	int callee = findFunction(insP->args[0]);
	char asmName[NAME_LEN + 40];
	char msg[200];
	CallWindow win;
	int retWide;
	int dropBytes;
	if (callee < 0) { sprintf(msg, "IR line %d: unknown function %s", insP->line, insP->args[0]); fatal(msg); }
	if (!funcs[callee].regAbi || funcs[callee].isVariadic) { sprintf(msg, "IR line %d: signature call of %s needs the register convention", insP->line, insP->args[0]); fatal(msg); }
	mangledName(asmName, FUNC_PREFIX, insP->args[0], funcs[callee].isStatic);
	retWide = planSigWindow(&win, nargsC, insP->args[2], insP->line);
	dropBytes = emitCallWindowArgs(out, &win, 0);
	emitCall(out, asmName, 8 * 4 + externCount * 4 + callee * 4, serial, psectName,
	         !funcs[callee].declOnly);
	if (dropBytes) fprintf(out, "\tlea\t%d(a7),a7\n", dropBytes);
	if (retWide) fputs("\tmove.l\td1,-(a7)\n\tmove.l\td0,-(a7)\n", out);
	else fputs("\tmove.l\td0,-(a7)\n", out);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitSigCallInd68k
 * Description: Indirect call with a type signature (ILP32 by value): the arguments come off the
 *              IR stack first, then the function pointer below them, then the stack arguments go
 *              back on; an 8-byte result in d0:d1 is pushed back onto the IR stack.
 * Parameter:   FILE* out                             output file
 *              const Instr* insP                     CALLIND <nargs> <signature>
 *              int* serial                           label counter of the call sites
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitSigCallInd68k(FILE* out, const Instr* insP, int* serial) {
	int nargsI = number(insP->args[0], insP->line);
	CallWindow win;
	int retWide = planSigWindow(&win, nargsI, insP->args[1], insP->line);
	int dropBytes = emitCallWindowArgs(out, &win, 1);
	fputs("\tjsr\t(a2)\n", out);
	if (largeDataMode) {
		int id = (*serial)++;
		char anchor[NAME_LEN + 40];
		fprintf(out, "tc_callret_%d__%s:\n", id, psectName);
		sprintf(anchor, "tc_callret_%d__%s", id, psectName);
		emitTableBases(out, anchor, psectName);
	}
	if (dropBytes) fprintf(out, "\tlea\t%d(a7),a7\n", dropBytes);
	if (retWide) fputs("\tmove.l\td1,-(a7)\n\tmove.l\td0,-(a7)\n", out);
	else fputs("\tmove.l\td0,-(a7)\n", out);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitIR
 * Description: Translate the whole IR into 68k assembly: module header, tables, runtime core,
 *              functions and data sections.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitIR(FILE* out) {
	int serial = 0;
	int fi, k;
	char msg[300];
	int* order;
	int oi;
	int gi;

	/* -part (2026-07-25): main may reside in another file of a multi-file
	   program; the real linker reports an error if none of the linked
	   files provides it. */
	if ((modIsDriver || modIsManager) && !nativeMode) fatal("IR: type=DRIVER/MANAGER is supported only with -native");
	if ((modIsDriver || modIsManager) && dispatchCount == 0) fatal("IR: type=DRIVER/MANAGER without DISPATCHTAB");
	if (!partMode && !modIsDriver && !modIsManager && findFunction("main") < 0) fatal("IR: function main is missing");

	fprintf(out, "%s QCC 68k backend -- PIC single module, generated from stack IR\n", fullCommentPrefix());
	fprintf(out, "%s a7: operand stack, %s: current frame, d0/d1: scratch/return value\n\n", fullCommentPrefix(), framePtr());
	if (nativeMode) {
		if (modIsDriver || modIsManager) {
			/* Type/language: Drivr (14) or FlMgr (13) <<8 + Objct (1); attr/rev from
			   attr=; for drivers/managers the "stack" value is the size of the
			   static storage. ql68 sets the module memory size (_mdata) from the
			   reserved data area (vsect, ds), NOT from psect parameter 5 -- that
			   would otherwise have had no effect and the file manager would have
			   created no driver storage. The entry is the jump table that follows
			   the header directly. */
			int typeCode = modIsDriver ? 14 : 13;
			const char* nm = modName[0] ? modName : psectName;
			fprintf(out, "\tnam\t%s\n", nm);
			fprintf(out, "\tpsect\t%s,(%d<<8)!1,%s,%d,0,tc_dispatch\n\n", nm, typeCode, modAttr, modEdition);
			if (modStack > 0)
				fprintf(out, "\tvsect\ntc_static_storage:\tds.b\t%d\n\tends\n\n", (int)modStack);
			fputs("tc_dispatch:\n", out);
			{
				int di;
				int numSlots = modIsDriver ? (dispatchCount < 7 ? 7 : dispatchCount) : dispatchCount;
				for (di = 0; di < numSlots; di++) {
					const char* sym = di < dispatchCount ? dispatchSym[di] : "0";
					if (strcmp(sym, "0") == 0) {
						fputs("\tdc.w\t0\n", out);
					} else {
						int fi = findFunction(sym);
						char an[NAME_LEN + 40];
						if (fi < 0) { char m[200]; sprintf(m, "IR: DISPATCHTAB function %s not defined", sym); fatal(m); }
						/* driver functions are entered through their register ABI entry
						   (tc_drv_<name>), all others directly. */
						mangledName(an, strcmp(funcs[fi].convention, "driver") == 0 ? "tc_drv_" : FUNC_PREFIX, sym, funcs[fi].isStatic);
						fprintf(out, "\tdc.w\t%s\n", an);
					}
				}
			}
			fputs("\n", out);
		} else {
		fprintf(out, "\tnam\t%s\n", psectName);
		fprintf(out, "\tpsect\t%s,0,0,%d,0,0\n", psectName, trampolineMode ? 0 : 1);
		}
		if (trampolineMode)
			/* The assembler requires an explicit register operand for -j. The
			   register value is used only during assembly; the linker (-a)
			   creates the actual relocatable jump table. */
			fputs("\tspanreg\td7\n", out);
		fputs("\n", out);
		if (trampolineMode) {
			/* The linker (-a) places its jump table in the initialized data area.
			   An explicit vsect anchor ensures that cstart establishes a data base
			   in A6 for that area. */
			fputs("\tvsect\n\tds.b\t1\n\tends\n\n", out);
		}
		fprintf(out, "%s No private tc_start bootstrap here: cstart.r (the native\n", fullCommentPrefix());
		fprintf(out, "%s C runtime) calls \"main\" directly and handles termination itself;\n", fullCommentPrefix());
		fprintf(out, "%s this leaves a6 untouched as its static data pointer (see the\n", fullCommentPrefix());
		fprintf(out, "%s framePtr() comment above in the source).\n\n", fullCommentPrefix());
	} else {
		int mainIdx = findFunction("main");
		fputs("tc_start:\n", out);
		if (largeDataMode) fprintf(out, "\tlea\ttc_functab__%s(pc),a4\n", psectName);
			if (largeDataMode) fprintf(out, "\tlea\ttc_gadata__%s(pc),a3\n", psectName);
		if (mainIdx >= 0) {
			char mainAsmName[NAME_LEN + 40];
			mangledName(mainAsmName, FUNC_PREFIX, "main", funcs[mainIdx].isStatic);
				emitCall(out, mainAsmName, 8 * 4 + externCount * 4 + mainIdx * 4, &serial, psectName,
				         !funcs[mainIdx].declOnly);
		} else {
			fprintf(out, "\t%s\t%smain\n", callInsn(0), FUNC_PREFIX); /* main is in another file; see -part above */
		}
		fputs("\tbra\ttc_exit\n\n", out);
	}
	if (largeDataMode) {
		/* Function indirection table (see the emitCall() comment): it MUST follow
		   tc_start/main directly, BEFORE potentially huge function bodies, so the
		   single "lea tc_functab(pc),a4" remains reachable regardless of program
		   size. The order MUST exactly match funcIndex*4 for QCC functions and
		   helperTableOffset() for runtime helpers. */
		/* IMPORTANT (2026-07-26, found live on Q9 -- an actual PMMU crash at the
		   first function call in main()): "dc.l <label>" is NOT an automatically
		   relocated absolute address on the target. Position-independent code
		   must avoid absolute addressing modes; the only loader relocation
		   mechanism (the module's initialized-reference table, applied when the
		   process is created) applies only to compiler-generated initialized
		   pointer variables in vsects, not to arbitrary "dc.l label" in a
		   psect. The linker resolves such a "dc.l label" only as a
		   psect-internal offset (valid for an assumed load address of 0), NOT as
		   a real runtime address. Therefore, table entries are now link-time
		   CONSTANT differences from the table base ("label-tab"). The linker
		   computes these entirely within the psect, so no runtime relocation is
		   needed because both labels have a fixed relationship in the same
		   psect. emitCall() adds the table base (a4), already loaded correctly
		   with "lea (pc)", to this offset BEFORE jumping. */
		fprintf(out, "%s Function indirection table (-largedata): link-time offsets relative to the table base (see emitCall())\n", fullCommentPrefix());
		emitAlign(out);
		fprintf(out, "tc_functab__%s:\n", psectName);
		fprintf(out, "\tdc.l\ttc_mul_i32-tc_functab__%s\n\tdc.l\ttc_div_i32-tc_functab__%s\n\tdc.l\ttc_udiv_u32-tc_functab__%s\n",
			psectName, psectName, psectName);
		fprintf(out, "\tdc.l\ttc_mod_i32-tc_functab__%s\n\tdc.l\ttc_umod_u32-tc_functab__%s\n", psectName, psectName);
		fprintf(out, "\tdc.l\ttc_putint-tc_functab__%s\n\tdc.l\ttc_putuint-tc_functab__%s\n\tdc.l\ttc_putchar-tc_functab__%s\n",
			psectName, psectName, psectName);
		/* long long (2026-09-23): NO table entry for tc_mul_i64/
		   tc_div_i64/tc_mod_i64 -- see the comment at helperTableOffset(). */
		/* 2026-07-26 (see the registerExtern() comment): external CALLEXT/CALLEXTP
		   targets do NOT get a direct table entry for the raw external name. That
		   name would be outside this psect, so "label-tab" would no longer be a
		   link-time constant within THIS psect. The actual reason for this table
		   is to refresh a3/a4 AFTER an external call (see emitCallExtWrapper()),
		   so entries point to the WRAPPER stub directly below instead. */
		for (fi = 0; fi < externCount; fi++) {
			fprintf(out, "\tdc.l\ttc_extwrap_%s__%s-tc_functab__%s\n", externNames[fi], psectName, psectName);
		}
		for (fi = 0; fi < funcCount; fi++) {
			char asmName[NAME_LEN + 40];
			mangledName(asmName, FUNC_PREFIX, funcs[fi].name, funcs[fi].isStatic);
			fprintf(out, "\tdc.l\t%s-tc_functab__%s\n", asmName, psectName);
		}
		/* Data indirection table (see the emitLeaGlobal() comment): like
		   tc_functab it stands directly after tc_start/main (BEFORE the
		   potentially huge function body texts), so that the one-time
		   "lea tc_gadata(pc),a3" always stays reachable, no matter how large the
		   rest of the program grows. The order MUST match gidx*4 exactly (see
		   findGlobal()) -- declOnly externals get an entry TOO ("dc.l tc_g_X" is
		   a perfectly normal external symbol reference for them, resolved by the
		   linker like any other). ALWAYS emitted (not only when
		   globalCount > 0): the ADDITIONAL entry at the end (offset
		   globalCount*4, see extcallTmpTableOffset()) for tc_extcall_tmp is
		   needed REGARDLESS of real globals as soon as any external call with
		   stack arguments occurs -- the same scaling problem as with real
		   globals (a PC-relative "lea tc_extcall_tmp(pc),a0" directly at the call
		   site would break as soon as the distance to the late scratch buffer
		   exceeds 32 KB). */
		/* IMPORTANT (2026-07-26, see the tc_functab comment above): here too,
		   link-time offsets relative to the table base instead of raw
		   "dc.l label" -- exactly the same position-independence requirement of
		   the target affects global accesses just as much as function calls.
		   emitLeaGlobal() adds the table base (a3) to this offset. */
		fprintf(out, "%s data indirection table (-largedata): link-time offsets relative to the table base (see emitLeaGlobal())\n", fullCommentPrefix());
		emitAlign(out);
		fprintf(out, "tc_gadata__%s:\n", psectName);
		for (gi = 0; gi < globalCount; gi++) {
			char gAsmName[NAME_LEN + 40];
			mangledName(gAsmName, "tc_g_", globals[gi].name, globals[gi].isStatic);
			/* A global in the remote vsect is not reachable through THIS table:
			   its symbol value is an offset in the data area, while this table holds
			   psect offsets; subtracting them would mix two different bases. The
			   slot remains occupied so gidx*4 and the final tc_extcall_tmp entry
			   (globalCount*4) remain correct. */
			if (globalInDataArea(gi)) fprintf(out, "\tdc.l\t0\n");
			else fprintf(out, "\tdc.l\t%s-tc_gadata__%s\n", gAsmName, psectName);
		}
		fprintf(out, "\tdc.l\ttc_extcall_tmp-tc_gadata__%s\n", psectName);
		/* 2026-07-26 (see the registerExtern() comment above): one wrapper stub per
		   external function, placed DIRECTLY here (close to tc_functab/tc_gadata,
		   i.e. always safely reachable PC-relative). "jsr (a2)" (from the call
		   site, via the a4 table mechanism) has already pushed ONE return address
		   onto a7 -- it is first taken off a7 (into the wrapper's own return-address
		   stack, see the 2026-12-03 note below), SO
		   THAT "bsr rawname" sees exactly the same stack position for its OWN
		   return address AND for any stack arguments the call site has already
		   pushed BEFORE the jsr (without this intermediate step the external
		   function would see its own stack arguments shifted by four bytes -- by
		   the additional jsr return address of the wrapper). After returning from
		   rawname (d0 carries the return value and stays untouched) a3/a4 are
		   refreshed (see the emitCall()/emitLeaGlobal() comment), then the
		   original return address is pushed back onto a7 and rts -- it returns
		   exactly to the call site as if "bsr rawname" had been called directly,
		   only with refreshed a3/a4. */
		/* 2026-12-03 (KNOWN_BUGS 14, found with the qsort test of the 68k library): the
		   return address no longer waits in d7 while the external function runs. When the
		   library calls back into the program (qsort -> comparison function) and the
		   callback calls the library again, the inner wrapper overwrote d7, and the outer
		   wrapper later returned into the callback instead of to its own call site -- the
		   program ended without a message. The return address now goes onto a small stack
		   of its own (tc_extret_stk, byte index in tc_extret_sp), which nested wrappers,
		   also those of a signal handler, use in LIFO order. The wrapper touches only
		   a1/a2: a2 held the jump target of the call site, a1 carries no argument (both are
		   free in the target C ABI); d0/d1 and the stack arguments reach the function
		   unchanged, and d7 stays untouched. A full stack ends the program with
		   QErr$StkOvf instead of overwriting memory. */
		for (fi = 0; fi < externCount; fi++) {
			fprintf(out, "tc_extwrap_%s__%s:\n", externNames[fi], psectName);
			fprintf(out, "\tlea\ttc_extret_sp__%s(pc),a2\n", psectName);
			fprintf(out, "\tcmpi.l\t#%d,(a2)\n\tbcc\ttc_extret_full__%s\n", EXTRET_SLOTS * 4, psectName);
			fprintf(out, "\tlea\ttc_extret_stk__%s(pc),a1\n\tadda.l\t(a2),a1\n\taddq.l\t#4,(a2)\n\tmove.l\t(a7)+,(a1)\n", psectName);
			fprintf(out, "\t%s\t%s\n", nativeMode ? callInsn(0) : "jsr", externNames[fi]);
			fprintf(out, "\tlea\ttc_functab__%s(pc),a4\n\tlea\ttc_gadata__%s(pc),a3\n", psectName, psectName);
			fprintf(out, "\tlea\ttc_extret_sp__%s(pc),a2\n\tsubq.l\t#4,(a2)\n", psectName);
			fprintf(out, "\tlea\ttc_extret_stk__%s(pc),a1\n\tadda.l\t(a2),a1\n\tmove.l\t(a1),-(a7)\n\trts\n", psectName);
		}
		if (externCount > 0) {
			int si;
			/* Full return-address stack: end the program; in native mode through exit() of
			   the C library (tc_exit exists only for the simulator). */
			fprintf(out, "tc_extret_full__%s:\n\tmove.l\t#%d,d0\n", psectName, EXTRET_FULL_STATUS);
			if (nativeMode) fprintf(out, "\t%s\texit\n", callInsn(0));
			else fputs("\tbra\ttc_exit\n", out);
			emitAlign(out);
			fprintf(out, "tc_extret_sp__%s:\tdc.l\t0\n", psectName);
			if (nativeMode) {
				/* the native assembler has no "ds.l" (see tc_extcall_tmp) */
				fprintf(out, "tc_extret_stk__%s:", psectName);
				for (si = 0; si < EXTRET_SLOTS; si += 8) fputs("\tdc.l\t0,0,0,0,0,0,0,0\n", out);
			} else {
				fprintf(out, "tc_extret_stk__%s:\tds.l\t%d\n", psectName, EXTRET_SLOTS);
			}
		}
	}

	/* 2026-07-26, found live on Q9: emitM68kCore()/tc_putint/tc_putuint/
	   tc_putchar/tc_io_write MUST (like tc_functab/tc_gadata/the extern wrapper
	   stubs above) lie CLOSE TOGETHER AND CLOSE TO THE TABLES -- previously
	   this whole block stood AFTER the complete function body loop further
	   down, which for a large program (e.g. ebnf.tc alone, >17000 lines of
	   generated assembly) caused "value out of range" for the
	   "lea tc_functab/tc_gadata(pc)" INSIDE tc_io_write (a real assembly
	   error, reproduced live) -- tc_io_write then itself lay far outside the
	   32 KB PC-relative reach to the tables. That is why it is NOW emitted
	   here (BEFORE the function body loop) instead of after it -- unchanged in
	   content, only moved within the generated assembly text (none of the
	   INTERNAL "bsr" distances inside this block change, only its absolute
	   position in the whole text). Multi-file translation (2026-07-25): the
	   shared 68k core/I/O anchor (see the partMode/runtimeMode comment above)
	   is emitted under -part in EXACTLY ONE file only (-runtime) -- otherwise
	   the linker reports "duplicate symbol" for EVERY one of these symbols,
	   since every file would bring its own copy. Without -part it is always
	   emitted unchanged (full program). */
	if (!partMode || runtimeMode) {
	emitM68kCore(out);
	/* Drivers/managers (phase 4): no console I/O anchor -- it calls _os_write
	   from the C library, which does not exist in system context. */
	if (nativeMode && !modIsDriver && !modIsManager) {
		/* Real output through the C library function _os_write
		   (signature: error_code _os_write(path_id, const void*,
		   u_int32 *count) -- count is an IN/OUT pointer, path 1 = stdout,
		   analogous to Unix file descriptors). DELIBERATELY not via
		   printf/library formatting: QCC has no string literals yet, and the
		   direct integer->ASCII conversion here (analogous to
		   runtime/arm64_darwin/start.s) keeps the linked program small -- no
		   printf format string parser is pulled in at all. The digit
		   decomposition uses the ALREADY EXISTING tc_udiv_u32/tc_umod_u32
		   routines from emitM68kCore (no new opcode). d2/d3/d4 survive the bsr
		   into these routines unchanged, since both save/restore d2-d4
		   themselves (see their definition above) -- that is why NO push/pop of
		   our own is needed here. */
		fprintf(out, "tc_putint:\n\tlink\t%s,#0\n", framePtr());
		fputs("\tmove.l\td0,d2\n\tmoveq\t#0,d3\n\ttst.l\td2\n\tbge\ttc_pi_nonneg\n", out);
		fputs("\tneg.l\td2\n\tmoveq\t#1,d3\n", out);
		fputs("tc_pi_nonneg:\tlea\ttc_io_buf+11(pc),a1\n\tmove.b\t#13,(a1)\n", out);
		fputs("tc_pi_loop:\tmove.l\td2,d0\n\tmoveq\t#10,d1\n\tbsr\ttc_udiv_u32\n\tmove.l\td0,d4\n", out);
		fputs("\tmove.l\td2,d0\n\tmoveq\t#10,d1\n\tbsr\ttc_umod_u32\n", out);
		fputs("\taddi.b\t#48,d0\n\tsubq.l\t#1,a1\n\tmove.b\td0,(a1)\n", out);
		fputs("\tmove.l\td4,d2\n\ttst.l\td2\n\tbne\ttc_pi_loop\n", out);
		fputs("\ttst.l\td3\n\tbeq\ttc_pi_go\n\tsubq.l\t#1,a1\n\tmove.b\t#45,(a1)\n", out);
		fputs("tc_pi_go:\tlea\ttc_io_buf+12(pc),a2\n\tmove.l\ta2,d1\n\tsub.l\ta1,d1\n\tbsr\ttc_io_write\n", out);
		fprintf(out, "\tunlk\t%s\n\trts\n\n", framePtr());

		fprintf(out, "tc_putuint:\n\tlink\t%s,#0\n", framePtr());
		fputs("\tmove.l\td0,d2\n\tlea\ttc_io_buf+11(pc),a1\n\tmove.b\t#13,(a1)\n", out);
		fputs("tc_pu_loop:\tmove.l\td2,d0\n\tmoveq\t#10,d1\n\tbsr\ttc_udiv_u32\n\tmove.l\td0,d4\n", out);
		fputs("\tmove.l\td2,d0\n\tmoveq\t#10,d1\n\tbsr\ttc_umod_u32\n", out);
		fputs("\taddi.b\t#48,d0\n\tsubq.l\t#1,a1\n\tmove.b\td0,(a1)\n", out);
		fputs("\tmove.l\td4,d2\n\ttst.l\td2\n\tbne\ttc_pu_loop\n", out);
		fputs("\tlea\ttc_io_buf+12(pc),a2\n\tmove.l\ta2,d1\n\tsub.l\ta1,d1\n\tbsr\ttc_io_write\n", out);
		fprintf(out, "\tunlk\t%s\n\trts\n\n", framePtr());

		fprintf(out, "tc_putchar:\n\tlink\t%s,#0\n", framePtr());
		fputs("\tlea\ttc_io_buf(pc),a1\n\tmove.b\td0,(a1)\n\tmoveq\t#1,d1\n\tbsr\ttc_io_write\n", out);
		fprintf(out, "\tunlk\t%s\n\trts\n\n", framePtr());

		/* a1=buffer, d1=length -- calls _os_write(1,a1,&tc_io_cnt).
		   2026-07-26, found live on Q9 (see the emitLeaGlobal()/CALLEXT
		   comment): "bsr _os_write" is a REAL external call like every CALLEXT,
		   so it destroys a3/a4 just as well (pure ABI temporary registers). This
		   call here, however, is HARD-WIRED (not via the generic CALLEXT IR
		   handling, see the registerExtern() comment), so it must be protected
		   SEPARATELY -- otherwise EVERY putint/putuint/putchar call corrupts
		   a3/a4 for the rest of the program (reproduced live: our own debug
		   putchar/putint calls during the bug hunt corrupted a3/a4 and
		   falsified exactly the values that were to be observed). The refresh
		   is needed ONLY in largeDataMode (without -largedata there is no a3/a4
		   table base) -- AND now that this whole block lies close to the
		   tables, the "lea (pc)" here is itself always safely reachable. */
		fputs("tc_io_write:\n\tlea\ttc_io_cnt(pc),a2\n\tmove.l\td1,(a2)\n\tmove.l\ta1,d1\n", out);
		fputs("\tmove.l\ta2,-(a7)\n\tmoveq\t#1,d0\n", out);
		fprintf(out, "\t%s\t_os_write\n", callInsn(0));
		fputs("\tlea\t4(a7),a7\n", out);
		if (largeDataMode) fprintf(out, "\tlea\ttc_functab__%s(pc),a4\n\tlea\ttc_gadata__%s(pc),a3\n", psectName, psectName);
		fputs("\trts\n\n", out);
	} else {
		// Target runtime stubs: replaceable; no absolute access, so they remain PIC-friendly.
		fputs("tc_putint:\trts\t; the target runtime later replaces this with output\n", out);
		fputs("tc_putuint:\trts\t; the target runtime later replaces this with output\n", out);
		fputs("tc_putchar:\trts\t; the target runtime later replaces this with output\n", out);
		fputs("tc_exit:\trts\t; the target runtime terminates the process\n", out);
	}
	/* Scratch field for CALLEXT/CALLEXTP (see above): up to EXTCALL_TMP_BYTES of
	   stack-passed arguments of an external call (64 bytes since step 5 of the
	   register convention: the "..." arguments of printf and its relatives are
	   always on the stack, so 32 bytes no longer covered a printf with nine
	   values). Always declared, regardless of whether the program actually uses
	   CALLEXT. vasm supports "ds.l"
	   (reserved, uninitialized storage); the native assembler syntax has no
	   "ds.l" ("bad mnemonic"), so in native mode 16x "dc.l 0" is used instead
	   (functionally equivalent: all backend opcodes read the value only AFTER
	   a STORE to it). */
	emitAlign(out);
	fputs(nativeMode ? "tc_extcall_tmp:\tdc.l\t0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0\n" : "tc_extcall_tmp:\tds.l\t32\n", out);
	/* Scratch field for CALLEXTD (2026-09-24, found live while auditing
	   qclib vsect bugs): a CALLEXTD call is a CALLEXT/CALLEXTP whose
	   external function returns "double". The real callee returns the value
	   directly in d0:d1 (byte offset model, see above) -- but QCC's OWN
	   operand stack convention for a double crossing any call boundary is a
	   BOXED 4-byte address (see tc_return()/__dblRet in the frontend for the
	   internal case: there the value is written into a global buffer and its
	   ADDRESS is returned, because eight bytes do not fit through d0). Without
	   this boxing the caller would have treated d0 as the address of an
	   eight-byte value (fmove.d (a0),fp0), although d0 carried only half the
	   mantissa -- reproduced live: floor(2.5) returned 0 instead of 2 via real
	   C code, but was confirmed correct with a hand-written assembly driver
	   (which served the convention directly). One buffer for the whole
	   program is enough (free before the next CALLEXTD call needs it) -- the
	   same approach as __dblRet/__llRet in the frontend. */
	fputs(nativeMode ? "tc_extretd_tmp:\tdc.l\t0,0\n" : "tc_extretd_tmp:\tds.l\t2\n", out);
	if (nativeMode && !modIsDriver && !modIsManager) {
		/* tc_io_buf: digit buffer for tc_putint/tc_putuint (maximum
		   "-2147483648\r" = 12 bytes, filled backwards) and single-byte buffer
		   for tc_putchar (uses only the first byte). tc_io_cnt is the IN/OUT count
		   cell for the real _os_write call (see tc_io_write above). */
		fputs("tc_io_buf:\tdc.l\t0,0,0\n", out);
		fputs("tc_io_cnt:\tdc.l\t0\n", out);
	}
	} /* !partMode || runtimeMode */

	/* nativeMode + largeDataMode: main is the only entry point (no private
	   tc_start of its own) and must execute "lea tc_functab(pc),a4" there --
	   this lea is itself PC-relative and therefore valid only if main lies
	   DIRECTLY after the table. But main can be registered at any position in
	   funcs[] -- if main is not first in the source, huge function body texts
	   can end up BETWEEN the table and main (exactly that broke in the
	   150-function scaling test for this extension: main stood at the end,
	   >32 KB away, "value out of range" with the real assembler). That is why
	   main is emitted here -- ONLY for native+largedata -- as the very first
	   function regardless of its position in funcs[]. The function
	   indirection table itself stays in registration order (its entries are
	   absolute addresses resolved by the linker and do not depend on the
	   emission order). */
	order = (int*)malloc((funcCount + 1) * (int)sizeof(int));
	if (!order) fatal("out of memory for the function order");
	if (nativeMode && largeDataMode) {
		int mainIdx = findFunction("main");
		oi = 0;
		if (mainIdx >= 0) order[oi++] = mainIdx;
		for (fi = 0; fi < funcCount; fi++) if (fi != mainIdx) order[oi++] = fi;
	} else {
		for (fi = 0; fi < funcCount; fi++) order[fi] = fi;
	}
	for (oi = 0; oi < funcCount; oi++) {
		Function* fn;
		char asmName[NAME_LEN + 40];
		fi = order[oi];
		fn = &funcs[fi];
		if (fn->declOnly) continue; /* defined in ANOTHER file; no body here */
		resetIR();
		readIR(NULL, fi);
		for (k = 0; k < irCount && strcmp(irAt(k)->op, "FUNC") != 0; k++) {}
		if (k == irCount) fatal("IR: function missing at saved position");
		fn->first = k + 1;
		fn->last = irCount - 1;
		if (strcmp(irAt(fn->last)->op, "ENDFUNC") != 0) fatal("IR: missing ENDFUNC");
		{
			int sm = fn->first - 2;
			while (sm >= 0 && strcmp(irAt(sm)->op, "Q9SRC") == 0) sm--;
			for (sm++; sm < fn->first - 1; sm++)
				if (strcmp(irAt(sm)->op, "Q9SRC") == 0) emitSourceMarker(out, irAt(sm));
		}
		/* main is entered like every other function (argc in d0, argv in d1), so the C runtime
		   calls it directly; no adapter in front of it. */
		mangledName(asmName, FUNC_PREFIX, fn->name, fn->isStatic);
		if ((modIsDriver || modIsManager) && strcmp(fn->convention, "driver") == 0) emitDriverEntry(out, fn, asmName);
		emitPrologByConvention(out, asmName, fn->convention, fn->frameBytes, framePtr());
		if (fn->regAbi) {
			/* before the table bases: the saved a3/a4 are the caller's */
			fn->usesFpu = functionUsesFpu(fn);
			emitRegAbiEntry(out, fn);
		}
		if (largeDataMode && nativeMode && strcmp(fn->name, "main") == 0) {
			/* cstart enters main directly; establish the one shared table basis
			   before any QCC-internal call is made. */
			fprintf(out, "\tlea\ttc_functab__%s(pc),a4\n\tlea\ttc_gadata__%s(pc),a3\n", psectName, psectName);
		}
		if (largeDataMode) {
			/* Every function must establish its own table bases on entry. The caller
			   may come from another psect, and a3/a4 are ABI scratch registers. The
			   function's own label remains PC-relative and reachable; the two link-time
			   differences have no 16-bit PC-relative limit. */
			emitTableBases(out, asmName, psectName);
		}
		/* IMPORTANT (2026-07-26, found live on Q9 -- the fourth and deepest
		   -largedata bug in this session): a3/a4 were previously initialized ONLY
		   at program start (main:) and refreshed after each CALLEXT/CALLEXTP (see
		   the emitCall()/emitLeaGlobal() comments). That is NOT sufficient when a
		   function is called through FUNCDECL from ANOTHER file: each file has its
		   OWN tc_functab/tc_gadata. Reproduction: file A calls a function defined in
		   file B, so a4 still points to file A's table, and THAT function calls a
		   third function internally
		   (for example runtime helper tc_putint) through emitCall(). That internal
		   call then INCORRECTLY continues using file A's table because a4 was never
		   switched to file B's OWN table --
		   the table offset itself is correct, but it points into the WRONG table
		   and therefore calls a completely different function at the same index.
		   In the minimal reproduction, putint(99) silently called tc_div_i32.
		   Larger ebnf.tc+codegen.tc builds instead crashed with a PMMU error when
		   a wrong table entry was interpreted as an address. FIX: every function,
		   not only main, refreshes a3/a4 to its OWN table immediately after link,
		   regardless of the caller's file. This costs two instructions per
		   function but guarantees correctness. A direct lea of the distant table
		   would reintroduce the 68000 32 KB limit, so emitTableBases() first loads
		   the function's own nearby PC-relative address and then adds the link-time
		   32-bit difference to each table base. */
		/* a3/a4 are initialized at program entry and are not changed by internal
		   QCC functions. External calls use wrappers that restore these ABI scratch
		   registers. */
		/* BIG-ENDIAN FIX FOR char PARAMETERS (2026-08-10, found in the
		   self-hosted EBNF generator). The caller puts EVERY argument down as a
		   full 32-bit long word ("move.l #value,-(a7)", see PUSH/emitCall) --
		   the byte value of a char parameter thus lies in the LEAST significant
		   byte of the slot, i.e. at slot+3 on the big-endian 68k. LOADC/STOREC/
		   ADDRL, however, address the slot BASE (for LOCAL slots this is correct
		   and consistent in itself, because there STOREC and LOADC use the same
		   address) and therefore read the MOST significant byte -- constantly 0
		   for every ASCII value.
		   SYMPTOM: the generator translated by QCC produced the bounds
		   0x00/0x00 instead of 0x30/0x39 etc. for EVERY character range of the
		   grammar ("0"~"9", "A"~"F", "a"~"z", "A"~"Z") -- astPushRNG(char lo,
		   char hi) got both bounds as 0. Otherwise the output was bit-identical
		   to the reference build.
		   WHY UNDETECTED SO FAR: ARM64 is little-endian (there the low-order
		   byte happens to lie at the slot base, so the code was accidentally
		   right) and QCCVM keeps typed slots instead of raw stack long words --
		   neither reference path could show the bug in principle. Only real 68k
		   big-endian is affected.
		   FIX: once in the prologue,
		   copy the low byte to the slot base. All existing byte-access paths
		   (LOADC, STOREC, and ADDRL+LOADIND/STOREIND) then remain unchanged, just
		   as for local char slots. Only parameters actually used byte-wise in the
		   body (LOADC/STOREC on their slot) are adjusted; int and pointer parameters
		   remain untouched. A known limitation is that a char parameter whose address
		   is taken with ADDRL but never accessed through LOADC/STOREC cannot be
		   recognized: the IR carries no parameter types, and ADDRL alone does not
		   prove char (narrowing an int parameter would be wrong). The real generator
		   does not currently produce this case. */
		{
			int pslot;
			int pk;
			for (pslot = 0; pslot < fn->nargs; pslot++) {
				int usedAsChar = 0, usedAsShort = 0;
				int off;
				for (pk = fn->first; pk < fn->last; pk++) {
					Instr* px = irAt(pk);
					/* The opcode-name comparison MUST precede number() (short-circuit
					   evaluation); otherwise number() would process every one-argument
					   instruction, including "LABEL L0" and "JMP L2", whose argument is
					   not numeric. This broke the two-opcode-pair change (2026-09-09):
					   number() ran first and the next self-hosting run failed with
					   "IR line N: number expected: L0" (SourceQCC/ebnf.tc, tcCopyBounded). */
					if (px->argc == 1) {
						if ((strcmp(px->op, "LOADC") == 0 || strcmp(px->op, "STOREC") == 0 ||
						     strcmp(px->op, "LOADCS") == 0 || strcmp(px->op, "STORECS") == 0) &&
						    number(px->args[0], px->line) == pslot) usedAsChar = 1;
						else if ((strcmp(px->op, "LOADLH") == 0 || strcmp(px->op, "STORELH") == 0 ||
						          strcmp(px->op, "LOADLHU") == 0 || strcmp(px->op, "STORELHU") == 0) &&
						         number(px->args[0], px->line) == pslot) usedAsShort = 1;
					}
				}
				/* see slotAddress()/Function.isVariadic for the reason of the
				   reversed direction in a variadic function. */
				off = paramOffset(fn, pslot);
				if (usedAsChar) fprintf(out, "\tmove.b\t%d(%s),%d(%s)\n", off + 3, framePtr(), off, framePtr());
				else if (usedAsShort) fprintf(out, "\tmove.w\t%d(%s),%d(%s)\n", off + 2, framePtr(), off, framePtr());
			}
		}
		for (k = fn->first; k < fn->last; k++) {
			Instr* insP = irAt(k);
			const char* op = insP->op;

			if (strcmp(op, "Q9SRC") == 0) {
				emitSourceMarker(out, insP);
			} else if (emitDataOp(out, op, insP, fn, &serial)) {
				/* See emitDataOp(): PUSH..PDIFF were moved out because of branch
				   distance (2026-09-09). */
			} else if (strcmp(op, "ADD") == 0) {
				fputs("\tmove.l\t(a7)+,d1\n\tadd.l\t(a7)+,d1\n\tmove.l\td1,-(a7)\n", out);
			} else if (strcmp(op, "SUB") == 0) {
				fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\tsub.l\td1,d0\n\tmove.l\td0,-(a7)\n", out);
			} else if (strcmp(op, "NEG") == 0) {
				fputs("\tneg.l\t(a7)\n", out);
			} else if (strcmp(op, "NOT") == 0) {
				fputs("\tmove.l\t(a7)+,d0\n\ttst.l\td0\n\tseq\td0\n\tandi.l\t#1,d0\n\tmove.l\td0,-(a7)\n", out);
			} else if (strcmp(op, "NOTBIT") == 0) {
				fputs("\tnot.l\t(a7)\n", out);
			} else if (strcmp(op, "BAND") == 0) {
				fputs("\tmove.l\t(a7)+,d1\n\tand.l\t(a7)+,d1\n\tmove.l\td1,-(a7)\n", out);
			} else if (strcmp(op, "BXOR") == 0) {
				fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\teor.l\td1,d0\n\tmove.l\td0,-(a7)\n", out);
			} else if (strcmp(op, "BOR") == 0) {
				fputs("\tmove.l\t(a7)+,d1\n\tor.l\t(a7)+,d1\n\tmove.l\td1,-(a7)\n", out);
			} else if (strcmp(op, "SHL") == 0 || strcmp(op, "SHR") == 0 || strcmp(op, "USHR") == 0) {
				const char* mnem = strcmp(op, "SHL") == 0 ? "lsl" : strcmp(op, "SHR") == 0 ? "asr" : "lsr";
				fprintf(out, "\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n\t%s.l\td1,d0\n\tmove.l\td0,-(a7)\n", mnem);
			} else if (strcmp(op, "NARROWC") == 0) {
				fputs("\tmove.l\t(a7),d0\n\tandi.l\t#255,d0\n\tmove.l\td0,(a7)\n", out);
			} else if (strcmp(op, "NARROWCS") == 0) {
				fputs("\tmove.l\t(a7),d0\n\text.w\td0\n\text.l\td0\n\tmove.l\td0,(a7)\n", out);
			} else if (strcmp(op, "NARROWH") == 0) {
				/* short is signed (KNOWN_BUGS 15); NARROWHU is unsigned short */
				fputs("\tmove.l\t(a7),d0\n\text.l\td0\n\tmove.l\td0,(a7)\n", out);
			} else if (strcmp(op, "NARROWHU") == 0) {
				fputs("\tmove.l\t(a7),d0\n\tandi.l\t#65535,d0\n\tmove.l\td0,(a7)\n", out);
			} else if (strcmp(op, "DSWAP") == 0) {
				/* Swaps the topmost double (EIGHT bytes) with the 4-byte value below
				   it -- an address or an index. Needed for "s.d++", "a[i]++" and
				   "(*p)++": there the OLD value must stay below the address as the
				   result. SWAP cannot do that; it swaps two long words and would
				   tear the double apart. */
				fputs("\tfmove.d\t(a7)+,fp0\n\tmove.l\t(a7)+,d1\n\tfmove.d\tfp0,-(a7)\n\tmove.l\td1,-(a7)\n", out);
			} else if (strcmp(op, "SWAP") == 0) {
				/* Swap the top two stack elements. Needed wherever a result must remain
				   UNDER an address: "(*p)++", "a[i]++", and chained assignment all
				   failed because the stack could not previously be reordered (only DUP
				   existed). */
				fputs("\tmove.l\t(a7)+,d0\n\tmove.l\t(a7)+,d1\n\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", out);
			} else if (strcmp(op, "DUP") == 0 || strcmp(op, "DUPP") == 0) {
				fputs("\tmove.l\t(a7),-(a7)\n", out);
			} else if (strcmp(op, "MUL") == 0 || strcmp(op, "DIV") == 0 || strcmp(op, "UDIV") == 0 || strcmp(op, "MOD") == 0 || strcmp(op, "UMOD") == 0) {
				const char* fn2 = strcmp(op, "MUL") == 0 ? "mul_i32" : strcmp(op, "DIV") == 0 ? "div_i32" : strcmp(op, "UDIV") == 0 ? "udiv_u32" : strcmp(op, "MOD") == 0 ? "mod_i32" : "umod_u32";
				char helperAsmName[24];
				sprintf(helperAsmName, "tc_%s", fn2);
				fputs("\tmove.l\t(a7)+,d1\n\tmove.l\t(a7)+,d0\n", out);
				emitCall(out, helperAsmName, helperTableOffset(helperAsmName), &serial, psectName, helpersLocal());
				fputs("\tmove.l\td0,-(a7)\n", out);
			/* --- Gleitkomma (2026-09-16) --- */
			} else if (strcmp(op, "PUSHD") == 0 && insP->argc == 2) {
				/* Two 32-bit halves, hi first in memory: so push lo first. As hex,
				   because a half can be larger than 2^31 and the assembler reads
				   decimal only up to there. */
				uint32_t hi = (uint32_t)strtoul(insP->args[0], 0, 10);
				uint32_t lo = (uint32_t)strtoul(insP->args[1], 0, 10);
				fprintf(out, "\tmove.l\t#$%08X,-(a7)\n\tmove.l\t#$%08X,-(a7)\n", (unsigned int)lo, (unsigned int)hi);
			} else if (strcmp(op, "LOADD") == 0 && insP->argc == 1) {
				int ignored;
				int off = arrayOffset(fn, number(insP->args[0], insP->line), &ignored, insP->line);
				fprintf(out, "\tlea\t-%d(%s),a0\n\tfmove.d\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", off, framePtr());
			} else if (strcmp(op, "STORED") == 0 && insP->argc == 1) {
				int ignored;
				int off = arrayOffset(fn, number(insP->args[0], insP->line), &ignored, insP->line);
				fprintf(out, "\tfmove.d\t(a7)+,fp0\n\tlea\t-%d(%s),a0\n\tfmove.d\tfp0,(a0)\n", off, framePtr());
			} else if (emitFloatOp(out, op, insP, fn)) {
				/* float storage, see emitFloatOp */
			} else if (strcmp(op, "LOADGD") == 0 && insP->argc == 1) {
				int gidx = findGlobal(insP->args[0]);
				char gmsg[200];
				if (gidx < 0) { sprintf(gmsg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(gmsg); }
				/* Always via the address, never PC-relative: the PC-relative form of
				   the FPU instructions is unmeasured (see tests/fpu.a). */
				emitLeaGlobal(out, gidx, "a0");
				fputs("\tfmove.d\t(a0),fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			} else if (strcmp(op, "STOREGD") == 0 && insP->argc == 1) {
				int gidx = findGlobal(insP->args[0]);
				char gmsg[200];
				if (gidx < 0) { sprintf(gmsg, "IR line %d: unknown global variable %s", insP->line, insP->args[0]); fatal(gmsg); }
				emitLeaGlobal(out, gidx, "a0");
				fputs("\tfmove.d\t(a7)+,fp0\n\tfmove.d\tfp0,(a0)\n", out);
			} else if (strcmp(op, "DADD") == 0) { emitFpuArith(out, "fadd");
			} else if (strcmp(op, "DSUB") == 0) { emitFpuArith(out, "fsub");
			} else if (strcmp(op, "DMUL") == 0) { emitFpuArith(out, "fmul");
			} else if (strcmp(op, "DDIV") == 0) { emitFpuArith(out, "fdiv");
			} else if (strcmp(op, "DNEG") == 0) {
				fputs("\tfmove.d\t(a7)+,fp0\n\tfneg.x\tfp0,fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			} else if (strcmp(op, "I2D") == 0) {
				fputs("\tmove.l\t(a7)+,d0\n\tfmove.l\td0,fp0\n\tfmove.d\tfp0,-(a7)\n", out);
			} else if (strcmp(op, "I2DUNDER") == 0) {
				/* The integer lies BELOW the double: take both down,
				   convert, put back in the same order. */
				fputs("\tfmove.d\t(a7)+,fp0\n\tmove.l\t(a7)+,d0\n"
				      "\tfmove.l\td0,fp1\n\tfmove.d\tfp1,-(a7)\n\tfmove.d\tfp0,-(a7)\n", out);
			} else if (strcmp(op, "D2I") == 0) {
				/* fintrz truncates towards zero -- exactly the C rule. */
				fputs("\tfmove.d\t(a7)+,fp0\n\tfintrz.x\tfp0,fp0\n\tfmove.l\tfp0,d0\n\tmove.l\td0,-(a7)\n", out);
			} else if (strcmp(op, "DDUP") == 0) {
				fputs("\tmove.l\t4(a7),d0\n\tmove.l\t(a7),d1\n\tmove.l\td0,-(a7)\n\tmove.l\td1,-(a7)\n", out);
			} else if (strcmp(op, "DDROP") == 0) {
				fputs("\tlea\t8(a7),a7\n", out);
			} else if (strcmp(op, "DCMPLT") == 0) { emitFCompare(out, "fblt", &serial);
			} else if (strcmp(op, "DCMPGT") == 0) { emitFCompare(out, "fbgt", &serial);
			} else if (strcmp(op, "DCMPLE") == 0) { emitFCompare(out, "fble", &serial);
			} else if (strcmp(op, "DCMPGE") == 0) { emitFCompare(out, "fbge", &serial);
			} else if (strcmp(op, "DCMPEQ") == 0) { emitFCompare(out, "fbeq", &serial);
			} else if (strcmp(op, "DCMPNE") == 0) { emitFCompare(out, "fbne", &serial);
			} else if (emitQuadOp(out, op, insP, fn, &serial)) {
				/* handled: long long opcodes */
			} else if (strcmp(op, "CMPLT") == 0) { emitCompare(out, "blt", &serial);
			} else if (strcmp(op, "CMPGT") == 0) { emitCompare(out, "bgt", &serial);
			} else if (strcmp(op, "CMPLE") == 0) { emitCompare(out, "ble", &serial);
			} else if (strcmp(op, "CMPGE") == 0) { emitCompare(out, "bge", &serial);
			} else if (strcmp(op, "CMPEQ") == 0) { emitCompare(out, "beq", &serial);
			} else if (strcmp(op, "CMPNE") == 0) { emitCompare(out, "bne", &serial);
			} else if (strcmp(op, "CMPULT") == 0) { emitCompare(out, "bcs", &serial);
			} else if (strcmp(op, "CMPUGT") == 0) { emitCompare(out, "bhi", &serial);
			} else if (strcmp(op, "CMPULE") == 0) { emitCompare(out, "bls", &serial);
			} else if (strcmp(op, "CMPUGE") == 0) { emitCompare(out, "bcc", &serial);
			} else if (strcmp(op, "PCMPEQ") == 0) { emitCompare(out, "beq", &serial);
			} else if (strcmp(op, "PCMPNE") == 0) { emitCompare(out, "bne", &serial);
			} else if (strcmp(op, "PCMPLT") == 0) { emitCompare(out, "bcs", &serial);
			} else if (strcmp(op, "PCMPGT") == 0) { emitCompare(out, "bhi", &serial);
			} else if (strcmp(op, "PCMPLE") == 0) { emitCompare(out, "bls", &serial);
			} else if (strcmp(op, "PCMPGE") == 0) { emitCompare(out, "bcc", &serial);
			} else if (strcmp(op, "LABEL") == 0 && insP->argc == 1) {
				/* The psect suffix is needed for the same reason as in emitCompare:
				   LABEL names (tc_L0, tc_L1, ...) come from the QCC frontend's local
				   numbering, which restarts at 0 in EVERY file. Without the suffix,
				   labels collide during multi-file linking when two files contain
				   control flow (if/while/for/...; practically always). */
				fprintf(out, "tc_%s__%s:\n", insP->args[0], psectName);
			} else if (strcmp(op, "JMP") == 0 && insP->argc == 1) {
				fprintf(out, "\tbra\ttc_%s__%s\n", insP->args[0], psectName);
			} else if (strcmp(op, "JZ") == 0 && insP->argc == 1) {
				fprintf(out, "\tmove.l\t(a7)+,d0\n\ttst.l\td0\n\tbeq\ttc_%s__%s\n", insP->args[0], psectName);
			} else if (strcmp(op, "JNZ") == 0 && insP->argc == 1) {
				fprintf(out, "\tmove.l\t(a7)+,d0\n\ttst.l\td0\n\tbne\ttc_%s__%s\n", insP->args[0], psectName);
			} else if ((strcmp(op, "CALL") == 0 || strcmp(op, "CALLP") == 0) && insP->argc == 3 && strchr(insP->args[2], ':')) {
				emitSigCall68k(out, insP, &serial);
			} else if ((strcmp(op, "CALL") == 0 || strcmp(op, "CALLP") == 0) && insP->argc == 2) {
				int nargsC = number(insP->args[1], insP->line);
				int callee = findFunction(insP->args[0]);
				char asmName[NAME_LEN + 40];
				if (callee < 0) { sprintf(msg, "IR line %d: unknown function %s", insP->line, insP->args[0]); fatal(msg); }
				mangledName(asmName, FUNC_PREFIX, insP->args[0], funcs[callee].isStatic);
				int dropSlots = nargsC;
				/* an interrupt, trap or naked function keeps its own entry, so its arguments
				   stay in the old stack order; a variadic callee gets its named parameters in
				   the window and every "..." argument on the stack (nargs of a FUNCDECL is the
				   number of named parameters as well) */
				if (funcs[callee].regAbi) {
					if (callIsVariadic(k, fn, callee)) dropSlots = emitRegAbiVarArgs(out, nargsC, funcs[callee].nargs);
					else dropSlots = emitRegAbiArgs(out, nargsC);
				}
				emitCall(out, asmName, 8 * 4 + externCount * 4 + callee * 4, &serial, psectName,
				         !funcs[callee].declOnly);
				if (dropSlots) fprintf(out, "\tlea\t%d(a7),a7\n", dropSlots * 4);
				fputs("\tmove.l\td0,-(a7)\n", out);
			} else if (strcmp(op, "PUSHFN") == 0 && insP->argc == 1) {
				/* Push the address of a QCC function as a value (function pointer).
				   In -largedata mode it is NOT available as a symbol but as a
				   link-time offset in the function indirection table: the real
				   runtime address is a4 + *(a4 + index*4) -- exactly the same
				   computation that emitCall() does for the direct call (see
				   there). */
				int fnIdx = findFunction(insP->args[0]);
				char asmName[NAME_LEN + 40];
				if (fnIdx < 0) { sprintf(msg, "IR line %d: unknown function %s", insP->line, insP->args[0]); fatal(msg); }
				mangledName(asmName, FUNC_PREFIX, insP->args[0], funcs[fnIdx].isStatic);
				if (largeDataMode) {
					/* "add.l a4,d0", NOT "adda.l": ADDA requires an ADDRESS register as
					   the destination (that is why emitCall() computes in a2). Here
					   the destination is a data register, so the normal ADD --
					   "ADD.L An,Dn" is allowed. The assembler correctly rejects
					   "adda.l a4,d0" ("incomplete line: code not generated"). */
					if (trampolineMode) {
						/* Function pointers remain on the table path; assembler -j applies to
						   direct calls, not to an arbitrary data value. */
						fprintf(out, "\tmove.l\t%d(a4),d0\n\tadd.l\ta4,d0\n\tmove.l\td0,-(a7)\n", (8 + externCount + fnIdx) * 4);
					} else {
						fprintf(out, "\tmove.l\t%d(a4),d0\n\tadd.l\ta4,d0\n\tmove.l\td0,-(a7)\n", (8 + externCount + fnIdx) * 4);
					}
				} else {
					char pcFn[NAME_LEN + 48];
					fprintf(out, "\tlea\t%s,a0\n\tmove.l\ta0,-(a7)\n", pcOperand(pcFn, asmName, !funcs[fnIdx].declOnly));
				}
			} else if (strcmp(op, "PUSHFNEXT") == 0 && insP->argc == 1) {
				/* 2026-09-27: address of an EXTERNAL (C library ABI) function as a
				 * value -- e.g. "os9exec(os9forkc, ...)" in Q9-QCC/src/qcc.c,
				 * where os9forkc is never called directly, only passed as a
				 * pointer. NO PC-relative lea as with PUSHFN (the function lies in
				 * ANOTHER file/library unknown here -- a computable offset exists
				 * only at link time). Instead an absolute 32-bit address is loaded;
				 * qr68k treats the still unknown name as an external reference
				 * with relocation, exactly as with "bsr <name>"/"jsr <name>" to an
				 * external call. NO extwrap stub: it would refresh a3/a4 after the
				 * return, but os9forkc never "returns" in the normal sense in a
				 * newly forked process -- the raw system address is the only right
				 * one here. */
				/* 2026-12-02: PC-relative, as for PUSHFN. The code area of a module is not
				   relocated, so "movea.l #name,a0" left the link-time offset (for example
				   $df8) in a0, and a call through the pointer faulted. ql68k resolves
				   "lea name(pc)" to targets that are too far through its jump table (-a). */
				char pcExt[NAME_LEN + 48];
				fprintf(out, "\tlea\t%s,a0\n\tmove.l\ta0,-(a7)\n", pcOperand(pcExt, insP->args[0], 0));
			} else if ((strcmp(op, "CALLIND") == 0 || strcmp(op, "CALLINDP") == 0) && insP->argc == 2 && strchr(insP->args[1], ':')) {
				emitSigCallInd68k(out, insP, &serial);
			} else if ((strcmp(op, "CALLIND") == 0 || strcmp(op, "CALLINDP") == 0) && insP->argc == 1) {
				/* Indirect call through a function pointer. At entry, the stack layout
				   (from the BOTTOM up) is: first the pointer, above it arg1..argN.
				   This order follows inevitably from parsing: for
				   "expression(args)" the callee expression is evaluated BEFORE the
				   arguments and therefore puts its value down first (unlike the
				   direct CALL, where the name produces no code at all). The pointer
				   is consequently NOT popped but read at depth nargs*4; at the end
				   the arguments AND the pointer are cleared together. a3/a4 must be
				   refreshed after the jsr (same reason as in emitCall(): the callee
				   has set its OWN table pointers). */
				int nargsI = number(insP->args[0], insP->line);
				/* The callee takes the register convention, a QCC function and a library function
				   (strcmp passed to qsort, xdr_int passed to xdr_array) alike; the pointer below the
				   arguments is not touched by the reordering. The frontend rejects variadic function
				   pointers ("variadic function pointers are not supported"), so no call here is
				   variadic. */
				(void)emitRegAbiArgs(out, nargsI);
				fprintf(out, "\tmove.l\t%d(a7),a2\n\tjsr\t(a2)\n", nargsI * 4);
				if (largeDataMode) {
					int id = serial++;
					char anchor[NAME_LEN + 40];
					fprintf(out, "tc_callret_%d__%s:\n", id, psectName);
					sprintf(anchor, "tc_callret_%d__%s", id, psectName);
					emitTableBases(out, anchor, psectName);
				}
				fprintf(out, "\tlea\t%d(a7),a7\n", (nargsI + 1) * 4);
				fputs("\tmove.l\td0,-(a7)\n", out);
			} else if ((strcmp(op, "CALLEXT") == 0 || strcmp(op, "CALLEXTP") == 0 || strcmp(op, "CALLEXTD") == 0) && (insP->argc == 3 || insP->argc == 4)) {
				/* Call an external function not defined in this IR, such as a function
				   of the target C library (strcmp, printf, malloc, ...), with the 68k C
				   ABI of that library. Unlike CALL, the arguments may be doubles of 8
				   bytes, so the window is computed per argument width below. QCC's IR
				   presents arguments in source order on a7, so stack arguments are first
				   copied to tc_extcall_tmp while d0/d1 are extracted, then pushed back in
				   the required order. The raw external symbol is called; final linking
				   against the C library is performed by the linker.

				   BYTE OFFSET MODEL (2026-09-17, see docs/FLOAT_PLAN_de.md): d0:d1
				   are ONE 8-byte window. Every argument gets a byte offset in this
				   window in call order; if it fits COMPLETELY (offset+size <= 8), it
				   goes into registers, otherwise COMPLETELY onto the stack -- never
				   split. AS SOON AS ONE ARGUMENT SPILLS, THE WINDOW STAYS CLOSED FOR
				   EVERY FURTHER ONE, even if a register half would arithmetically
				   still be free afterwards (e.g. "probe6(int i, double d, int j)": d
				   spills at offset 4 (4+8>8), and j STILL lands on the stack instead
				   of in d1, although 4+4<=8 would hold). A single double (8 bytes) at
				   position 1 occupies d0:d1 COMPLETELY by itself -- a following int
				   then has NO room any more, contrary to the old assumption "the first
				   two arguments go to d0/d1". The fourth IR field (frontend,
				   tcCallArgWidth) carries one width character '4'/'8' per argument for
				   this; with nargsC==0 the field disappears through strtok() (no
				   token between two spaces) -- insP->args[3] is then the empty string
				   preset by the IR read loop anyway, which is consistent with
				   nargsC==0. */
				int nargsC = number(insP->args[1], insP->line);
				int fixedCount = number(insP->args[2], insP->line);
				const char* widths = insP->args[3];
				/* placement (kind 0 = stack, 1 = d0 only, 2 = d1 only, 3 = d0:d1), see planCallWindow */
				CallWindow win;
				int argSize[16], ai;
				int dropBytes;
				/* The window covers only the first fixedCount arguments, the named parameters
				   of the callee; every "..." argument goes on the stack even when d1 is still
				   free, as in the reference convention (docs/ABI_68K.md section 5 and section
				   11 point 1). printf(fmt, x): fmt in d0, x on the stack, the same layout
				   as a direct call of a variadic QCC function (emitRegAbiVarArgs()). For a
				   function that is not variadic fixedCount equals nargsC, and nothing changes. */
				if (fixedCount < 0 || fixedCount > nargsC) { sprintf(msg, "IR line %d: CALLEXT fixed argument count %d outside 0..%d", insP->line, fixedCount, nargsC); fatal(msg); }
				if (nargsC > 16) { sprintf(msg, "IR line %d: too many arguments for an external call (max 16)", insP->line); fatal(msg); }
				if ((int)strlen(widths) != nargsC) { sprintf(msg, "IR line %d: CALLEXT width list \"%s\" does not match the argument count %d", insP->line, widths, nargsC); fatal(msg); }
				for (ai = 0; ai < nargsC; ai++) argSize[ai] = (widths[ai] == '8') ? 8 : 4;
				planCallWindow(&win, nargsC, fixedCount, argSize, insP->line);
				dropBytes = emitCallWindowArgs(out, &win, 0);
				/* IMPORTANT (2026-07-24, found live on the real Q9): "jsr <name>" to an
				   external symbol is resolved PIC-safe (PC-relative) by the
				   assembler/linker ONLY if it is written as "bsr" -- a raw "jsr"
				   instead assembles to an ABSOLUTE address (the assembler has no
				   automatic PC-relative encoding for external/undefined symbols with
				   "jsr"), which immediately causes a PMMU fault for a module NOT
				   loaded at address 0 (reproduced: a test call against the real C
				   library crashed the Q9 emulator; the code showed "JSR $xxxx.L"
				   instead of a PC-relative encoding). "bsr", on the other hand, is
				   inherently PC-relative; if the distance is too large, the linker
				   automatically inserts a PIC-capable jump table indirection
				   (-a). ONLY relevant in -native mode -- in the default/vasm/simulator
				   mode "jsr" stays (recognized by tools/qcc68sim.py as a mock call
				   marker, no real position independence needed, no regression
				   risked).
				   SECOND FINDING (2026-07-26, live on Q9, register use of the target
				   C ABI): a3/a4 (our -largedata table bases) are pure ABI temporary
				   registers -- EVERY external library function may destroy them. A
				   direct "bsr/jsr <name>" HERE would therefore corrupt a3/a4
				   unnoticed. Therefore (ONLY largeDataMode): do not call directly,
				   but call a small wrapper stub (tc_extwrap_<name>, see the table
				   emission further up) via the same a4 table indirection mechanism
				   as internal QCC functions (emitCall()) -- it makes the real call
				   AND refreshes a3/a4 afterwards, physically placed close to the
				   tables (always safely reachable PC-relative, unlike the call site
				   here, which can be arbitrarily far away). The wrapper is
				   transparent: it sees/passes on the same d0/d1/stack values as a
				   direct call; the caller here does NOT change (pushing the stack
				   arguments before, cleanup + d0 evaluation afterwards exactly as
				   before). Without largeDataMode the direct "bsr/jsr <name>" stays
				   unchanged (no tables, no corruption risk in practice, since this
				   mode has so far only been used for simulator mocks). */
				if (largeDataMode) {
					if (trampolineMode) {
						fprintf(out, "\tbsr\ttc_extwrap_%s__%s\n", insP->args[0], psectName);
					}
					else fprintf(out, "\tmove.l\t%d(a4),a2\n\tadda.l\ta4,a2\n\tjsr\t(a2)\n", externTableOffset(insP->args[0]));
				} else {
					fprintf(out, "\t%s\t%s\n", nativeMode ? callInsn(0) : "jsr", insP->args[0]);
				}
				if (dropBytes) fprintf(out, "\tlea\t%d(a7),a7\n", dropBytes);
				if (strcmp(op, "CALLEXTD") == 0) {
					/* Box d0:d1 (the real return value, per the C library ABI) into
					   tc_extretd_tmp and push its ADDRESS instead -- matches what a
					   "double" value on the operand stack means everywhere else (see
					   the tc_extretd_tmp declaration comment). a0 is free scratch here,
					   like everywhere else in this backend. */
					char pcRet[NAME_LEN + 48];
					fprintf(out, "\tlea\t%s,a0\n", pcOperand(pcRet, "tc_extretd_tmp", helpersLocal()));
					fputs("\tmove.l\td0,(a0)\n\tmove.l\td1,4(a0)\n\tmove.l\ta0,-(a7)\n", out);
				} else {
					fputs("\tmove.l\td0,-(a7)\n", out);
				}
			} else if (strcmp(op, "RET") == 0 || strcmp(op, "RETP") == 0) {
				if (fn->regAbi) {
					/* default and driver convention */
					emitRegAbiReturn(out, fn);
				} else if (strcmp(fn->convention, "interrupt") == 0) {
					fprintf(out, "\tmove.l\t(a7)+,d0\n\tunlk\t%s\n\tmovem.l\t(a7)+,d0-d7/a0-a6\n\trte\n", framePtr());
				} else if (strcmp(fn->convention, "trap") == 0) {
					fprintf(out, "\tmove.l\t(a7)+,d0\n\tunlk\t%s\n\tmovem.l\t(a7)+,d0-d7/a0-a6\n\trte\n", framePtr());
				} else if (strcmp(fn->convention, "naked") == 0) {
					/* Naked function: developer provides return via #ASM */
					/* No implicit epilog */
				}
			} else if (strcmp(op, "DROP") == 0) {
				fputs("\taddq.l\t#4,a7\n", out);
			} else if (strcmp(op, "PRINT") == 0) {
				fputs("\tmove.l\t(a7)+,d0\n", out);
				emitCall(out, "tc_putint", helperTableOffset("tc_putint"), &serial, psectName, helpersLocal());
			} else if (strcmp(op, "PRINTU") == 0) {
				fputs("\tmove.l\t(a7)+,d0\n", out);
				emitCall(out, "tc_putuint", helperTableOffset("tc_putuint"), &serial, psectName, helpersLocal());
			} else if (strcmp(op, "PRINTC") == 0) {
				fputs("\tmove.l\t(a7)+,d0\n", out);
				emitCall(out, "tc_putchar", helperTableOffset("tc_putchar"), &serial, psectName, helpersLocal());
			} else if (strcmp(op, "GLOBAL") == 0 || strcmp(op, "GARRAY") == 0 || strcmp(op, "GINIT") == 0 || strcmp(op, "GINITD") == 0 || strcmp(op, "GINITF") == 0 || strcmp(op, "GINITQ") == 0 || strcmp(op, "GINITAT") == 0 || strcmp(op, "GINITADDR") == 0 || strcmp(op, "GINITADDRAT") == 0) {
				/* Static local variable: already processed by collectGlobals() (its address
				   and initial value are emitted in the DATA/BSS section); this point in the
				   function body is a pure no-op with no runtime action.
				   GINITADDR (2026-11-30): a static local pointer array with a list of string
				   literals ("static const char* const src[4] = { "a1", ... };") brings its
				   initialized addresses into the function body. collectGlobals() and
				   collectFunctions() already accepted them there; only this list lacked
				   the opcode (the ARM64 backend has it). */
			} else {
				sprintf(msg, "IR line %d: unknown or incomplete opcode %s", insP->line, op);
				fatal(msg);
			}
		}
		fputs("\n", out);
	}

	{
		int hasData = 0, hasBss = 0, gi;
		int hasIData = 0;   /* globals with GINITADDR -- initialized vsect */
		/* An array without GINIT is fully zero-initialized by C semantics. It
		   therefore belongs in a vsect instead of expanding into millions of
		   explicit "dc.b 0" bytes in the assembler input. This is especially
		   important for the QCC bootstrap (several MB of action log). Arrays WITH
		   GINIT remain in the DATA section so their values are preserved. */
		for (gi = 0; gi < globalCount; gi++) {
			if (globals[gi].declOnly) continue; /* defined in ANOTHER file; no allocation here */
			/* A NON-remote vsect is limited to 64 KB (the linker rejects larger
			   ones), so the initialized globals stay in the psect; only the
			   completely zeroed ones go into a vsect remote, which does not have
			   this limit. Without -remotedata globalRemote() is always 0 -- the
			   output then stays byte for byte the old one. */
			if (globals[gi].hasInitAddr) hasIData = 1;
			else if (globalRemote(gi)) hasBss = 1;
			else hasData = 1;
		}
		/* The -largedata data indirection table (tc_gadata) is NO LONGER emitted
		   here (see the emitLeaGlobal() comment) -- it now sits BEFORE all
		   function body texts, directly after tc_functab, so that it always
		   stays reachable via the one-time "lea tc_gadata(pc),a3", no matter how
		   large the rest of the program (incl. this DATA/BSS block) grows. */
		if (hasData) {
			fprintf(out, "\n%s DATA equivalent of the flat single module: statically initialized int32 globals\n", fullCommentPrefix());
			emitAlign(out);
			for (gi = 0; gi < globalCount; gi++) {
				Global* g = &globals[gi];
				if (g->declOnly) continue;
				if (!globalInDataArea(gi)) {
					int e; char gAsmName[NAME_LEN + 40];
					mangledName(gAsmName, "tc_g_", g->name, g->isStatic);
					if (g->elemSize != 1) emitAlign(out);
					if (!g->isArray) {
						fprintf(out, "%s:\tdc.%c\t%d\n", gAsmName, tagSuffix(g->elemSize), g->initialValue);
					} else if (!g->hasGinit && g->elemSize == 8) {
						/* A double occupies EIGHT bytes; tagSuffix() knows only
						   b/w/l and would have written only four per element.
						   Without -remotedata an uninitialized double global goes
						   through exactly this branch. */
						int e;
						fprintf(out, "%s:\n", gAsmName);
						for (e = 0; e < g->length; e++) fputs("\tdc.l\t0\n\tdc.l\t0\n", out);
					} else if (!g->hasGinit) {
						/* perLine affects only readability of the generated assembly, not
						   correctness; a middle value was added for short (elemSize 2) on
						   2026-09-09. */
						int e, perLine = g->elemSize == 1 ? 40 : g->elemSize == 2 ? 30 : 20;
						fprintf(out, "%s:\n", gAsmName);
						for (e = 0; e < g->length; ) {
							int n = g->length - e < perLine ? g->length - e : perLine, k;
							fprintf(out, "\tdc.%c\t0", tagSuffix(g->elemSize));
							for (k = 1; k < n; k++) fprintf(out, ",0");
							fprintf(out, "\n");
							e += n;
						}
					} else if (g->elemSize == 8) {
						/* double with an initial value: two dc.l per element, hi
						   first -- the 68k is big-endian, so the bit pattern stands
						   exactly as fmove.d reads it. Hex, because the halves go
						   up to $FFFFFFFF unsigned. */
						int e;
						fprintf(out, "%s:\n", gAsmName);
						for (e = 0; e < g->length; e++) {
							int* gd = g->init;
							uint32_t dhi = 2 * e < g->initLen ? (uint32_t)(unsigned int)gd[2 * e] : 0U;
							uint32_t dlo = 2 * e + 1 < g->initLen ? (uint32_t)(unsigned int)gd[2 * e + 1] : 0U;
							fprintf(out, "\tdc.l\t$%08X\n\tdc.l\t$%08X\n", (unsigned int)dhi, (unsigned int)dlo);
						}
					} else {
						fprintf(out, "%s:\n", gAsmName);
						/* 2026-08-11 correctness fix: the loop used to run to g->length,
						   although init[] held only MAX_ARRAY_LEN elements. An array longer
						   than MAX_ARRAY_LEN with at least one GINIT therefore read past init[],
						   exposing following fields and the next global's name as numbers.
						   Reproduced with length 5000 and one GINIT: values such as 1751343470
						   ("nach", the neighbor's name) appeared from index 4096 onward.
						   Indices at or above initLen are logically zero and are emitted as 0. */
						for (e = 0; e < g->length; e++) {
							/* Use an intermediate pointer as above: indexing through a scalar
							   pointer field is outside QCC's supported subset. */
							int* gi2 = g->init;
							int v = e < g->initLen ? gi2[e] : 0;
							fprintf(out, "\tdc.%c\t%d\n", tagSuffix(g->elemSize), v);
						}
					}
				}
			}
		}
		if (hasIData) {
			/* INITIALIZED VSECT: here stand globals whose initial value is the
			   ADDRESS of another global (char *tab[] = {"a","b"}). A
			   "dc.l <label>" in the psect would NOT be a relocated address on the
			   target; only for initialized pointers in a vsect does the linker
			   enter an initialized-reference list, which the loader adjusts to the
			   actual load address when the process is created. Verified: qr68 and
			   ql68 produce this list. The ACCESS is the same as for the vsect
			   remote (a6-relative, see emitLeaGlobal) -- that is why
			   globalInDataArea() decides about it, not globalRemote(). */
			fprintf(out, "\n%s VSECT: initialized pointers -- relocated by the loader at load time\n", fullCommentPrefix());
			if (nativeMode) fputs("\tvsect\n", out);
			else fputs("\tsection .data\n", out);
			for (gi = 0; gi < globalCount; gi++) {
				Global* g = &globals[gi];
				char gAsmName2[NAME_LEN + 40];
				int slot;
				int ai;
				if (g->declOnly) continue;
				if (!g->hasInitAddr) continue;
				emitAlign(out);
				mangledName(gAsmName2, "tc_g_", g->name, g->isStatic);
				fprintf(out, "%s:\n", gAsmName2);
				if (g->isArray && g->elemSize == 1) {
					/* Byte block of a structure (GINITAT bytes) with pointer fields
					   (GINITADDRAT): bytes as dc.b, each pointer field as dc.l at its offset.
					   Pointer fields lie on even offsets, so no alignment is inserted. */
					int b = 0;
					while (b < g->length) {
						int hit = -1;
						for (ai = 0; ai < initAddrCount; ai++) {
							if (initAddrGidx[ai] == gi && initAddrAt[ai] && initAddrIdx[ai] == b) { hit = ai; break; }
						}
						if (hit >= 0) {
							emitInitAddrValue(out, hit);
							b += 4;
						} else {
							fprintf(out, "\tdc.b\t%d\n", (g->init && b < g->initLen) ? (g->init[b] & 255) : 0);
							b++;
						}
					}
					continue;
				}
				for (slot = 0; slot < (g->isArray ? g->length : 1); slot++) {
					int hit = -1;
					for (ai = 0; ai < initAddrCount; ai++) {
						if (initAddrGidx[ai] == gi && !initAddrAt[ai] && initAddrIdx[ai] == slot) { hit = ai; break; }
					}
					if (hit >= 0) emitInitAddrValue(out, hit);
					else if (g->init && slot < g->initLen) fprintf(out, "\tdc.l\t%d\n", g->init[slot]);
					else fputs("\tdc.l\t0\n", out);
				}
			}
			if (nativeMode) fputs("\tends\n", out);
		}
		if (hasBss) {
			fprintf(out, "\n%s VSECT REMOTE: zero-initialized globals -- the system allocates and clears the area (measured); the module carries no zero bytes for it\n", fullCommentPrefix());
			if (nativeMode) fputs("\tvsect\tremote\n", out);
			else fputs("\tsection .bss\n", out);
			for (gi = 0; gi < globalCount; gi++) {
				Global* g = &globals[gi];
				if (g->declOnly) continue;
				if (globalRemote(gi)) {
					char gAsmName[NAME_LEN + 40];
					mangledName(gAsmName, "tc_g_", g->name, g->isStatic);
					/* ds.b does not align the next item; a following ds.l needs a
					   longword boundary or the 68000 reads an odd longword. Alignment in
					   the vsect was verified with the native assembler. */
					if (g->elemSize != 1) emitAlign(out);
					/* A double field is reserved as twice as many long words:
					   there is no "ds.d" (2026-09-16). */
					if (g->elemSize == 8)
						fprintf(out, "%s:\tds.l\t%d\n", gAsmName, 2 * (g->isArray ? g->length : 1));
					else
					fprintf(out, "%s:\tds.%c\t%d\n", gAsmName, tagSuffix(g->elemSize),
					        g->isArray ? g->length : 1);
				}
			}
			if (nativeMode) fputs("\tends\n", out);
		}
	}
	if (nativeMode) fputs("\tends\n", out);
	free((char*)order);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Command line entry: qir68k <input.ir> <output.s68> [options]; see the usage text
 *              for the options.
 * Parameter:   int argc                              argument count
 *              char* argv[]                          arguments
 * Return:      int                                   0 on success, 2 on a usage error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char* argv[]) {
	FILE* out;
	char msg[300];
	char tmpPath[300];
	int i;
	if (argc < 3) {
		fprintf(stderr, "usage: %s <input.ir> <output.s68> [-native] [-part] [-runtime] [-largedata] [-trampolines] [-unit=name] [-cpu=<cpu>]\n", argv[0]);
		fprintf(stderr, "  -native:     native assembler format (nam/psect/ends, \"*\" instead of \";\"\n");
		fprintf(stderr, "              for full comment lines) instead of the vasm-compatible format.\n");
		fprintf(stderr, "  -part:      this file is ONE PART of a multi-file program (no main of\n");
		fprintf(stderr, "              its own needed) -- for a real multi-file link with the\n");
		fprintf(stderr, "              linker against other -native/-part modules.\n");
		fprintf(stderr, "  -runtime:   only with -part: this file additionally carries the shared\n");
		fprintf(stderr, "              68k core/I/O anchor (tc_mul_i32 etc.) -- EXACTLY ONE file in\n");
		fprintf(stderr, "              a multi-file program must set this, otherwise 'duplicate symbol'.\n");
		fprintf(stderr, "  -largedata: \"large memory model\" -- addresses global variables through\n");
		fprintf(stderr, "              an indirection table instead of directly PC-relative. Needed as\n");
		fprintf(stderr, "              soon as the assembler reports \"value out of range\" with -native\n");
		fprintf(stderr, "              (real 68000 limit: PC-relative addressing reaches only +-32 KB)\n");
		fprintf(stderr, "              -- the default (without this option) is faster/more compact but\n");
		fprintf(stderr, "              suffices only for smaller programs with little global state.\n");
		fprintf(stderr, "  -remotedata: zeroed globals into a vsect remote instead of dc.l 0 in the\n");
		fprintf(stderr, "              psect. The system clears the data area itself, which makes the\n");
		fprintf(stderr, "              module considerably smaller; access is a6-relative with 32 bits\n");
		fprintf(stderr, "              and thus knows neither the 32 KB nor the 64 KB limit. Only with -native.\n");
		fprintf(stderr, "  -peephole:  post-pass over the assembler output, removes superfluous\n");
		fprintf(stderr, "              memory detours (push immediately followed by its own pop).\n");
		fprintf(stderr, "              Works independently of -native/-largedata/-remotedata.\n");
		fprintf(stderr, "  -trampolines: optional relocatable far-call path; only with -largedata.\n");
		fprintf(stderr, "  -unit=name: shared static name space for artificially split parts.\n");
		fprintf(stderr, "                Use together with assembler -j and linker -a; creates a\n");
		fprintf(stderr, "                relocatable jump table and a small data anchor.\n");
		fprintf(stderr, "  -cpu=<cpu>: target CPU 68000 (default), 68010, 68020, 68030, 68040, 68060\n");
		fprintf(stderr, "              or cpu32. From the 68020 on (and cpu32) calls to functions of\n");
		fprintf(stderr, "              other files become bsr.l (any distance); assemble with qr68k -m<n>.\n");
		fprintf(stderr, "  Every function is entered with the register convention of the library\n");
		fprintf(stderr, "  (d0/d1, rest on the stack, callee keeps d1-d7/a0-a4), see docs/ABI_68K.md.\n");
		return 2;
	}
	for (i = 3; i < argc; i++) {
		if (strcmp(argv[i], "-native") == 0) nativeMode = 1;
		else if (strcmp(argv[i], "-part") == 0) partMode = 1;
		else if (strcmp(argv[i], "-runtime") == 0) runtimeMode = 1;
		else if (strcmp(argv[i], "-largedata") == 0) largeDataMode = 1;
		else if (strcmp(argv[i], "-remotedata") == 0) remoteDataMode = 1;
		else if (strcmp(argv[i], "-peephole") == 0) peepholeMode = 1;
		else if (strcmp(argv[i], "-trampolines") == 0) trampolineMode = 1;
		else if (strncmp(argv[i], "-cpu=", 5) == 0) {
			const char* c = argv[i] + 5;
			if (strcmp(c, "68000") == 0) cpuLevel = 0;
			else if (strcmp(c, "68010") == 0) cpuLevel = 1;
			else if (strcmp(c, "68020") == 0 || strcmp(c, "cpu32") == 0 || strcmp(c, "CPU32") == 0) cpuLevel = 2;
			else if (strcmp(c, "68030") == 0) cpuLevel = 3;
			else if (strcmp(c, "68040") == 0) cpuLevel = 4;
			else if (strcmp(c, "68060") == 0) cpuLevel = 6;
			else { fprintf(stderr, "unknown CPU: %s (68000, 68010, 68020, 68030, 68040, 68060, cpu32)\n", c); return 2; }
		}
		else if (strncmp(argv[i], "-unit=", 6) == 0 && argv[i][6] != '\0') {
			strncpy(staticUnit, argv[i] + 6, NAME_LEN - 1);
			staticUnit[NAME_LEN - 1] = '\0';
		}
		else { fprintf(stderr, "unknown option: %s\n", argv[i]); return 2; }
	}
	readIR(argv[1], -1);
	collectGlobals();
	collectFunctions();
	/* Only the default and the driver convention take the register entry; interrupt, trap and
	   naked functions keep their own entry, and both fields stay 0 for them. A variadic function
	   takes its named parameters (nargs) in the window like any other. */
	for (i = 0; i < funcCount; i++) {
		if (isRegisterName(funcs[i].name)) {
			sprintf(msg, "function name %s is a register name of the 68k", funcs[i].name);
			fatal(msg);
		}
		if (funcs[i].convention[0] != '\0' && strcmp(funcs[i].convention, "driver") != 0) continue;
		funcs[i].regAbi = 1;
		funcs[i].regArgs = funcs[i].nargs < REGABI_WINDOW_ARGS ? funcs[i].nargs : REGABI_WINDOW_ARGS;
		if (funcs[i].sig[0] != '\0' && !funcs[i].isVariadic) layoutWideParams(&funcs[i]);
	}
	for (i = 0; i < functionOffsetCount; i++) {
		int highest = functionHighest[i];
		funcs[i].locals = highest >= funcs[i].nargs ? highest - funcs[i].nargs + 1 : 0;
		funcs[i].frameBytes = ((funcs[i].regArgs + funcs[i].locals) * 4 + functionArrayBytes[i] + 3) & ~3;
		/* the 8-byte box for a long long/double parameter that came in d0:d1, at the bottom */
		if (funcs[i].wideLayout && funcs[i].nargs > 0) {
			int pk;
			for (pk = 0; pk < funcs[i].nargs; pk++) if (funcs[i].paramKind[pk] == 3) break;
			if (pk < funcs[i].nargs) {
				funcs[i].frameBytes += 8;
				funcs[i].boxOff = -funcs[i].frameBytes;
			}
		}
	}
	collectExterns();
	resetIR();
	if (remoteDataMode) {
		int gi;
		/* a6 is free only in -native mode. In vasm format a6 IS the frame pointer
		   (see framePtr()), so adda.l a6,reg would address the stack frame. */
		if (!nativeMode) fatal("-remotedata needs -native: only there is a6 the data area pointer and not the frame pointer");
		/* Cross-file globals: this file CANNOT know whether the DEFINING file put
		   the symbol in the psect or remote vsect. The access path differs (PC-
		   relative/table-based versus a6-relative), so report the ambiguity rather
		   than silently generating an incorrect address. */
		for (gi = 0; gi < globalCount; gi++) {
			if (globals[gi].declOnly) {
				sprintf(msg, "-remotedata and cross-file global %s: the access path depends on the defining file", globals[gi].name);
				fatal(msg);
			}
		}
	}
	if (!largeDataMode) {
		/* Heuristic warning (2026-07-25, see -largedata/emitLeaGlobal()): we CANNOT
		   know whether the assembler will actually exceed the PC-relative range because the
		   assembler knows the complete code/data distance only later. A rough
		   threshold based on global data size nevertheless provides an early warning
		   before the assembler reports the cryptic "value out of range". 16000 bytes
		   is deliberately conservative, well below the theoretical 32 KB, because
		   code and other symbols share the same address space. */
		int32_t totalGlobalBytes = 0; int gi;
		for (gi = 0; gi < globalCount; gi++) {
			Global* g = &globals[gi];
			if (g->declOnly) continue;
			if (globalInDataArea(gi)) continue; /* in the data area, not the psect; no PC-relative distance */
			totalGlobalBytes += (int32_t)g->elemSize * (g->isArray ? g->length : 1);
		}
		if (totalGlobalBytes > 16000) {
			fprintf(stderr, "qcc_backend: warning: global data of %d bytes is rather large for the\n", (int)totalGlobalBytes);
			fprintf(stderr, "  default memory model (PC-relative addressing, the real 68000 limit is\n");
			fprintf(stderr, "  +-32 KB from EVERY referencing instruction). If the assembler later fails\n");
			fprintf(stderr, "  with \"value out of range\": recompile with -largedata.\n");
		}
	}
	if (nativeMode) {
		/* Derive the psect name from the output filename (without path/extension),
		   matching the default in codegen.cpp (genParser68kTo: <basename>_p). */
		const char* base = strrchr(argv[2], '/');
		const char* dot;
		int n, i;
		base = base ? base + 1 : argv[2];
		dot = strrchr(base, '.');
		n = dot ? (int)(dot - base) : (int)strlen(base);
		if (n > (int)sizeof(psectName) - 3) n = (int)sizeof(psectName) - 3;
		for (i = 0; i < n; i++) psectName[i] = base[i];
		psectName[n] = '\0';
		strcat(psectName, "_p");
	}
	/* -peephole writes to a temporary file FIRST: peepholeRun() may create the
	   REAL output file only once. On the Q9, mode "w" uses I$Create (qf_open in
	   qclib), which creates a new file and fails if it already exists, unlike
	   host fopen(...,"w"). Without the temporary file, peepholeRun() would try
	   to create argv[2] a second time; on 68030 this produced "cannot rewrite
	   output file". */
	if (peepholeMode) {
		sprintf(tmpPath, "%s.tmp", argv[2]);
		out = fopen(tmpPath, "w");
		if (!out) { sprintf(msg, "cannot write temporary file: %s", tmpPath); fatal(msg); }
	} else {
		out = fopen(argv[2], "w");
		if (!out) { sprintf(msg, "cannot write output: %s", argv[2]); fatal(msg); }
	}
	emitIR(out);
	resetIR();
	fclose(irFile);
	if (ferror(out)) fatal("write error in the assembler output");
	fclose(out);
	if (peepholeMode) peepholeRun(tmpPath, argv[2]);
	return 0;
}
