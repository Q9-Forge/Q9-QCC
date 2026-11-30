/*-------------------------------------------------------------------------------------------------
 * File:        qcc_arm64_backend_c.cpp
 *
 * Description: ARM64/Darwin backend of the Q9 C compiler: translates Q9 stack IR into ARM64
 *              assembly for clang/ld (start.s provides _start and the I/O helpers). Written
 *              without STL, exceptions or std::string -- fixed global tables and linear search --
 *              so that QCC can translate it itself.
 * Owner:       afoe / cla
 * Version:     0.50
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-07-21| 0.10| Initial version                                                          | afoe
 * 26-07-25| 0.20| Multi-file translation: FUNCDECL/GLOBALDECL, -part                       | afoe
 * 26-09-16| 0.30| double, short, k+nP pointer sizes, SWAP fix                              | afoe
 * 26-09-23| 0.40| long long                                                                | afoe
 * 26-11-29| 0.50| File and function headers, all comments and messages in English          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OP_LEN          24
#define ARG_LEN         64
#define NAME_LEN        64
#define LINE_LEN        512
#define MAX_ARGS        6
#define MAX_IR_LINES    8192
#define MAX_FUNCS       256
#define MAX_GLOBALS     256
#define MAX_ARRAY_LEN   4096

typedef struct {
	char op[OP_LEN];
	char args[MAX_ARGS][ARG_LEN];
	int argc;
	int line;
} Instr;

typedef struct {
	char name[NAME_LEN];
	int nargs, first, last, locals, frameBytes;
	/* Multi-file translation (2026-07-25): declOnly is registered by FUNCDECL
	   without a body in this file (defined in another QCC file). isStatic
	   controls .globl emission. Unlike the 68k target, Mach-O/ld supports
	   local symbols: a label without .globl is invisible to other object files.
	   Therefore omitting .globl is sufficient; no name mangling is needed. */
	int declOnly, isStatic;
} Function;

typedef struct {
	char name[NAME_LEN];
	int initialValue;
	int isChar;
	int isShort;
	int isPointer;
	/* 2026-09-16: a double occupies eight bytes. Without this field it fell
	   into the 4-byte default case of the size formula below -- the storage
	   was half as large as the value, and a "str x0" wrote beyond the
	   global. On 68k the problem does not exist, there tagSize('d') returns 8
	   by itself. */
	int isDouble;
	/* long long (2026-09-23): the same necessity as isDouble two lines
	   above -- without a field of its own 'q' would fall back to the 4-byte
	   default size. */
	int isLongLong;
	int isArray;
	int length;
	int init[MAX_ARRAY_LEN];
	int hasGinit; /* 2026-07-25: at least one GINIT seen for this array (see emitIR) */
	int declOnly, isStatic; /* see Function */
} Global;

/* GINITADDR: the ADDRESS of another global as an initial value, from a string
   literal inside an initializer list (char *tab[] = {"a","b"}). On Darwin a
   ".quad _sym" in __DATA is relocated by the linker, so unlike on the 68k
   target no special section is needed here -- the value simply becomes a
   symbol. */
#define MAX_INITADDR    4096
static int initAddrGidx[MAX_INITADDR];
static int initAddrIdx[MAX_INITADDR];
static char* initAddrSym[MAX_INITADDR];
static int initAddrCount;

static Instr ir[MAX_IR_LINES];
static int irCount = 0;

static Function funcs[MAX_FUNCS];
static int funcCount = 0;

static Global globals[MAX_GLOBALS];
static int globalCount = 0;

/* -part (2026-07-25, multi-file translation): this file is one part of a
   multi-file program, so the main/funcCount requirement is relaxed; see
   collectFunctions()/emit(). Unlike the 68k backend, there is no -runtime
   equivalent here: putint/putchar/exit are provided externally by
   runtime/arm64_darwin/start.s and are never emitted per file. */
static int partMode = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print an error message prefixed with the tool name and terminate with exit status
 *              1.
 * Parameter:   const char* msg                       message text
 * Return:      void                                  does not return
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char* msg) {
	fprintf(stderr, "qcc_arm64_backend: %s\n", msg);
	exit(1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    findFunction
 * Description: Look up a function of the IR by name.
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
 * Description: Look up a global variable of the IR by name.
 * Parameter:   const char* name                      variable name
 * Return:      int                                   index into globals[], -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int findGlobal(const char* name) {
	int i;
	for (i = 0; i < globalCount; i++) if (strcmp(globals[i].name, name) == 0) return i;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isNumWord
 * Description: Check whether an IR type word denotes a scalar value type (i, u, c, b, h, p, d,
 *              q).
 * Parameter:   const char* w                         IR type word
 * Return:      int                                   1 for a scalar type word
 *-------------------------------------------------------------------------------------------------*/
static int isNumWord(const char* w) {
	return strcmp(w, "i") == 0 || strcmp(w, "u") == 0 || strcmp(w, "c") == 0 || strcmp(w, "b") == 0 ||
	       strcmp(w, "h") == 0 || strcmp(w, "p") == 0 || strcmp(w, "d") == 0 || strcmp(w, "q") == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isByteWord
 * Description: Check whether an IR type word denotes a one-byte type (char or bool).
 * Parameter:   const char* w                         IR type word
 * Return:      int                                   1 for c or b
 *-------------------------------------------------------------------------------------------------*/
static int isByteWord(const char* w) {
	return strcmp(w, "c") == 0 || strcmp(w, "b") == 0;
}

/* short (2026-09-10; see qcc_backend_c.cpp for the 68k counterpart): a real
   16-bit type, always zero-extended like char. ARM64 ldrh/strh already zero-
   extend into w0, just as ldrb does for char. */
static int isShortWord(const char* w) { return strcmp(w, "h") == 0; }

/*-------------------------------------------------------------------------------------------------
 * Function:    elemBytes
 * Description: Return the size of a type tag in bytes for array and pointer addressing. Unlike
 *              the 68k backend, a pointer is 8 bytes on ARM64, not 4.
 * Parameter:   const char* w                         IR type word
 * Return:      int                                   element size in bytes
 *-------------------------------------------------------------------------------------------------*/
static int elemBytes(const char* w) {
	if (strcmp(w, "c") == 0 || strcmp(w, "b") == 0) return 1;
	if (strcmp(w, "h") == 0) return 2;
	/* 'd' = double, 8 bytes (2026-09-16). On ARM64 a double fits into a
	   slot (16 bytes wide); it still lives as a block -- the IR is to be the
	   same on both targets. */
	if (strcmp(w, "d") == 0) return 8;
	if (strcmp(w, "q") == 0) return 8;
	if (strcmp(w, "p") == 0) return 8;
	return 4;
}
/*-------------------------------------------------------------------------------------------------
 * Function:    globalElemSize
 * Description: Return the element size of a global in bytes. Byte size and alignment of a global
 *              live in ONE place instead of two copies in the two zerofill branches; exactly this
 *              duplication had overlooked double (2026-09-16), so the buffer for a double
 *              argument was created with four bytes and the 8-byte store ran beyond it.
 * Parameter:   const Global* g                       global variable
 * Return:      int                                   element size in bytes
 *-------------------------------------------------------------------------------------------------*/
static int globalElemSize(const Global* g) {
	if (g->isChar) return 1;
	if (g->isShort) return 2;
	if (g->isPointer) return 8;
	if (g->isDouble) return 8;
	if (g->isLongLong) return 8;
	return 4;
}
/*-------------------------------------------------------------------------------------------------
 * Function:    globalAlignP2
 * Description: Return the alignment of a global as a power of two for .p2align/.zerofill.
 * Parameter:   const Global* g                       global variable
 * Return:      int                                   log2 of the alignment
 *-------------------------------------------------------------------------------------------------*/
static int globalAlignP2(const Global* g) {
	if (g->isChar) return 0;
	if (g->isShort) return 1;
	if (g->isPointer) return 3;
	if (g->isDouble) return 3;
	if (g->isLongLong) return 3;
	return 2;
}
/*-------------------------------------------------------------------------------------------------
 * Function:    elemSuffix
 * Description: Return the ldr/str size suffix for an IR type word: "b" (byte), "h" (halfword) or
 *              "" (word/doubleword, selected by the w/x register).
 * Parameter:   const char* w                         IR type word
 * Return:      const char*                           size suffix
 *-------------------------------------------------------------------------------------------------*/
static const char* elemSuffix(const char* w) {
	if (isByteWord(w)) return "b";
	if (isShortWord(w)) return "h";
	return "";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    number
 * Description: Convert an IR operand to an int; aborts with the IR line number if the operand is
 *              not a complete decimal number.
 * Parameter:   const char* text                      operand text
 *              int line                              IR line for the error message
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int number(const char* text, int line) {
	char* end;
	long v;
	char msg[160];
	if (text[0] == '\0') { sprintf(msg, "IR line %d: number expected", line); fatal(msg); }
	v = strtol(text, &end, 10);
	if (*end != '\0') { sprintf(msg, "IR line %d: number expected", line); fatal(msg); }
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
#define QIR_PTR_SIZE 8

/*-------------------------------------------------------------------------------------------------
 * Function:    resolvePtrExpr
 * Description: Resolve a size or offset of the form "k+nP" to k + n * QIR_PTR_SIZE; every other
 *              word is returned unchanged. Deliberately parsed by hand instead of with sscanf:
 *              this source must stay within the subset that QCC itself can read.
 * Parameter:   const char* tok                       IR operand
 *              char* buf                             buffer for the resolved number (at least 32 bytes)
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

/*-------------------------------------------------------------------------------------------------
 * Function:    readIR
 * Description: Read an IR file into ir[]: one instruction per line, operands split at white
 *              space, "k+nP" operands resolved at reading time. Comment lines (';', '#') and the
 *              parser status lines OK/FAIL are skipped.
 * Parameter:   const char* path                      IR file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void readIR(const char* path) {
	char ptrBuf[32];
	FILE* fp;
	char raw[LINE_LEN];
	int line = 0;
	char* tok;
	Instr* insP;
	char msg[300];

	fp = fopen(path, "r");
	if (!fp) { sprintf(msg, "cannot read IR: %s", path); fatal(msg); }
	while (fgets(raw, sizeof(raw), fp)) {
		line++;
		tok = strtok(raw, " \t\r\n");
		if (!tok || tok[0] == ';' || tok[0] == '#') continue;
		if (strcmp(tok, "OK") == 0 || strcmp(tok, "FAIL") == 0) continue;
		if (irCount >= MAX_IR_LINES) fatal("IR: too many lines");
		insP = &ir[irCount++];
		strncpy(insP->op, tok, OP_LEN - 1); insP->op[OP_LEN - 1] = '\0';
		insP->line = line;
		insP->argc = 0;
		while ((tok = strtok(NULL, " \t\r\n")) != NULL) {
			if (insP->argc < MAX_ARGS) {
				strncpy(insP->args[insP->argc], resolvePtrExpr(tok, ptrBuf), ARG_LEN - 1);
				insP->args[insP->argc][ARG_LEN - 1] = '\0';
			}
			insP->argc++;
		}
	}
	fclose(fp);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    collectGlobals
 * Description: Collect all global variables and their initializers (GLOBAL, GARRAY, GLOBALDECL,
 *              GINIT, GINITD, GINITQ, GINITAT, GINITADDR) from the IR into globals[].
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void collectGlobals(void) {
	/* GLOBAL/GARRAY/GINIT may also occur inside a function: a "static" local
	   variable is registered as a normal GLOBAL at its declaration site. It may
	   therefore occur inside a FUNC...ENDFUNC span. collectFunctions() still
	   requires such a line to be inside an open function or before the first
	   function, never between two functions. */
	int i, gi, idx, len;
	char msg[300];
	globalCount = 0;
	for (i = 0; i < irCount; i++) {
		Instr* x = &ir[i];
		if (strcmp(x->op, "GINITADDR") == 0) {
			int found = 0;
			if (x->argc != 3) fatal("invalid GINITADDR");
			for (gi = 0; gi < globalCount; gi++) {
				if (strcmp(globals[gi].name, x->args[0]) == 0) {
					idx = number(x->args[1], x->line);
					if (idx < 0 || (globals[gi].isArray && idx >= globals[gi].length))
						fatal("GINITADDR index outside the array");
					if (initAddrCount >= MAX_INITADDR) fatal("too many GINITADDR");
					initAddrGidx[initAddrCount] = gi;
					initAddrIdx[initAddrCount] = idx;
					initAddrSym[initAddrCount] = x->args[2];
					initAddrCount++;
					globals[gi].hasGinit = 1;
					found = 1;
					break;
				}
			}
			if (!found) fatal("GINITADDR for unknown global variable");
			continue;
		}
		if (strcmp(x->op, "GINITAT") == 0) {
			/* As in the 68k backend, but LITTLE-ENDIAN: the least significant
			   byte first. That the same IR line is stored differently here is the
			   whole reason for the opcode of its own. */
			int foundA = 0, giA, idxA;
			if (x->argc != 4) fatal("invalid GINITAT");
			for (giA = 0; giA < globalCount; giA++) {
				if (strcmp(globals[giA].name, x->args[0]) == 0 && globals[giA].isArray) {
					int fsz = strcmp(x->args[2], "c") == 0 || strcmp(x->args[2], "b") == 0 ? 1 :
					          strcmp(x->args[2], "h") == 0 ? 2 :
					          strcmp(x->args[2], "p") == 0 || strcmp(x->args[2], "d") == 0 ? 8 : 4;
					int val = number(x->args[3], x->line);
					int b;
					idxA = number(x->args[1], x->line);
					if (idxA < 0 || idxA + fsz > globals[giA].length) fatal("GINITAT offset outside the object");
					if (idxA + fsz > MAX_ARRAY_LEN) fatal("GINITAT-Offset ueberschreitet MAX_ARRAY_LEN");
					for (b = 0; b < fsz; b++)
						globals[giA].init[idxA + b] = (int)(((unsigned int)val >> (8 * b)) & 0xffu);
					globals[giA].hasGinit = 1;
					foundA = 1;
					break;
				}
			}
			if (!foundA) fatal("GINITAT for unknown object");
			continue;
		}
		if (strcmp(x->op, "GINITD") == 0) {
			/* Initial value of a global double: two 32-bit halves, hi first
			   (like PUSHD). init[] holds ONE int per element, so a double needs
			   two places -- indexing via 2*idx. They are combined only on output,
			   because only there is it fixed that ARM64 is little-endian and one
			   .quad suffices. */
			int foundD = 0, giD, idxD;
			if (x->argc != 4) fatal("invalid GINITD");
			for (giD = 0; giD < globalCount; giD++) {
				if (strcmp(globals[giD].name, x->args[0]) == 0 && globals[giD].isArray) {
					idxD = number(x->args[1], x->line);
					if (idxD < 0 || idxD >= globals[giD].length) fatal("GINITD index outside the array");
					if (idxD >= MAX_ARRAY_LEN / 2) fatal("GINITD-Index ueberschreitet MAX_ARRAY_LEN");
					globals[giD].init[2 * idxD] = (int)(unsigned int)strtoul(x->args[2], 0, 10);
					globals[giD].init[2 * idxD + 1] = (int)(unsigned int)strtoul(x->args[3], 0, 10);
					globals[giD].hasGinit = 1;
					foundD = 1;
					break;
				}
			}
			if (!foundD) fatal("GINITD for unknown array");
			continue;
		}
		if (strcmp(x->op, "GINITQ") == 0) {
			/* long long (2026-09-23): the same two-halves storage as GINITD two
			   lines above, only integer instead of IEEE-754. */
			int foundQ = 0, giQ, idxQ;
			if (x->argc != 4) fatal("invalid GINITQ");
			for (giQ = 0; giQ < globalCount; giQ++) {
				if (strcmp(globals[giQ].name, x->args[0]) == 0 && globals[giQ].isArray) {
					idxQ = number(x->args[1], x->line);
					if (idxQ < 0 || idxQ >= globals[giQ].length) fatal("GINITQ index outside the array");
					if (idxQ >= MAX_ARRAY_LEN / 2) fatal("GINITQ-Index ueberschreitet MAX_ARRAY_LEN");
					globals[giQ].init[2 * idxQ] = (int)(unsigned int)strtoul(x->args[2], 0, 10);
					globals[giQ].init[2 * idxQ + 1] = (int)(unsigned int)strtoul(x->args[3], 0, 10);
					globals[giQ].hasGinit = 1;
					foundQ = 1;
					break;
				}
			}
			if (!foundQ) fatal("GINITQ for unknown array");
			continue;
		}
		if (strcmp(x->op, "GINIT") == 0) {
			int found = 0;
			if (x->argc != 3) fatal("invalid GINIT");
			for (gi = 0; gi < globalCount; gi++) {
				if (strcmp(globals[gi].name, x->args[0]) == 0 && globals[gi].isArray) {
					idx = number(x->args[1], x->line);
					if (idx < 0 || idx >= globals[gi].length) fatal("GINIT index outside the array");
					/* As in the 68k backend, MAX_ARRAY_LEN limits only indices actually
					   initialized by GINIT, not the declared GARRAY length. */
					if (idx >= MAX_ARRAY_LEN) fatal("GINIT-Index ueberschreitet MAX_ARRAY_LEN");
					globals[gi].init[idx] = number(x->args[2], x->line);
					if (globals[gi].isChar) globals[gi].init[idx] &= 255;
					else if (globals[gi].isShort) globals[gi].init[idx] &= 65535;
					globals[gi].hasGinit = 1;
					found = 1;
					break;
				}
			}
			if (!found) fatal("GINIT for unknown array");
			continue;
		}
		if (strcmp(x->op, "GLOBAL") != 0 && strcmp(x->op, "GARRAY") != 0) continue;
		// The original checks duplicates before distinguishing GARRAY from GLOBAL
		// and reports both uniformly as "invalid GLOBAL". This intentionally differs
		// from the 68k backend, which formats the message separately per branch.
		if (findGlobal(x->args[0]) >= 0) {
			sprintf(msg, "IR line %d: invalid GLOBAL", x->line);
			fatal(msg);
		}
		if (strcmp(x->op, "GARRAY") == 0) {
			/* Fourth argument (2026-07-25, multi-file translation): optional
			   isstatic flag, not evaluated here yet. */
			if ((x->argc != 3 && x->argc != 4) || !isNumWord(x->args[1])) fatal("invalid GARRAY");
			len = number(x->args[2], x->line);
			if (len <= 0) fatal("GARRAY length must be positive");
			/* No MAX_ARRAY_LEN limit here; see the GINIT comment above. */
			if (globalCount >= MAX_GLOBALS) fatal("too many global variables");
			gi = globalCount++;
			memset(&globals[gi], 0, sizeof(Global));
			strncpy(globals[gi].name, x->args[0], NAME_LEN - 1);
			globals[gi].isChar = isByteWord(x->args[1]);
			globals[gi].isShort = isShortWord(x->args[1]);
			globals[gi].isPointer = strcmp(x->args[1], "p") == 0;
		globals[gi].isDouble = strcmp(x->args[1], "d") == 0;
		globals[gi].isLongLong = strcmp(x->args[1], "q") == 0;
			globals[gi].isDouble = strcmp(x->args[1], "d") == 0;
			globals[gi].isLongLong = strcmp(x->args[1], "q") == 0;
			globals[gi].isArray = 1;
			globals[gi].length = len;
			globals[gi].isStatic = x->argc >= 4 && number(x->args[3], x->line) != 0;
			continue;
		}
		if (x->argc != 1 && x->argc != 2 && x->argc != 3 && x->argc != 4) fatal("invalid GLOBAL");
		/* argc>=3 rather than ==3 (2026-07-25): the fourth argument is the
		   optional isstatic flag; the type tag remains at position 2. */
		if (x->argc >= 3 && !isNumWord(x->args[2])) fatal("unknown global type");
		if (globalCount >= MAX_GLOBALS) fatal("too many global variables");
		gi = globalCount++;
		memset(&globals[gi], 0, sizeof(Global));
		strncpy(globals[gi].name, x->args[0], NAME_LEN - 1);
		globals[gi].initialValue = x->argc >= 2 ? number(x->args[1], x->line) : 0;
		globals[gi].isChar = x->argc >= 3 && isByteWord(x->args[2]);
		globals[gi].isShort = x->argc >= 3 && isShortWord(x->args[2]);
		globals[gi].isPointer = x->argc >= 3 && strcmp(x->args[2], "p") == 0;
		globals[gi].isDouble = x->argc >= 3 && strcmp(x->args[2], "d") == 0;
		globals[gi].isLongLong = x->argc >= 3 && strcmp(x->args[2], "q") == 0;
		globals[gi].isArray = 0;
		globals[gi].length = 1;
		globals[gi].isStatic = x->argc >= 4 && number(x->args[3], x->line) != 0;
	}
	for (i = 0; i < irCount; i++) {
		Instr* x = &ir[i];
		char msg[300];
		if (strcmp(x->op, "GLOBALDECL") != 0) continue;
		if (x->argc != 2) fatal("invalid GLOBALDECL");
		if (findGlobal(x->args[0]) >= 0) {
			sprintf(msg, "IR line %d: invalid GLOBAL", x->line);
			fatal(msg);
		}
		if (globalCount >= MAX_GLOBALS) fatal("too many global variables");
		gi = globalCount++;
		memset(&globals[gi], 0, sizeof(Global));
		strncpy(globals[gi].name, x->args[0], NAME_LEN - 1);
		globals[gi].isChar = isByteWord(x->args[1]);
		globals[gi].isShort = isShortWord(x->args[1]);
		globals[gi].isPointer = strcmp(x->args[1], "p") == 0;
		globals[gi].isDouble = strcmp(x->args[1], "d") == 0;
		globals[gi].isLongLong = strcmp(x->args[1], "q") == 0;
		globals[gi].declOnly = 1;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    collectFunctions
 * Description: Collect the functions of the IR (FUNC ... ENDFUNC and FUNCDECL) into funcs[] and
 *              compute their frame layout; checks that opcodes occur only inside a function.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void collectFunctions(void) {
	int i, open = 0, seen = 0;
	Function current;
	funcCount = 0;
	memset(&current, 0, sizeof(current));
	for (i = 0; i < irCount; i++) {
		Instr* x = &ir[i];
		if (strcmp(x->op, "GLOBAL") == 0 || strcmp(x->op, "GARRAY") == 0 || strcmp(x->op, "GINIT") == 0 || strcmp(x->op, "GINITD") == 0 || strcmp(x->op, "GINITQ") == 0 || strcmp(x->op, "GINITAT") == 0 || strcmp(x->op, "GINITADDR") == 0) {
			/* Allowed before the first function or inside an open function (static
			   local variable), but not between two functions. */
			if (!open && seen) fatal("invalid GLOBAL");
		} else if (strcmp(x->op, "FUNCDECL") == 0 || strcmp(x->op, "GLOBALDECL") == 0) {
			/* Multi-file translation (2026-07-25): "exists but is not defined here".
			   Allowed outside every FUNC span, like GLOBAL/GARRAY. FUNCDECL is
			   registered in a separate pass below because it does not open or close
			   a FUNC/ENDFUNC span. */
		} else if (strcmp(x->op, "FUNC") == 0) {
			/* Fourth argument is the common FUNC attribute word. ARM64 currently
			   supports only the default calling convention; reject ABI modes that
			   this backend cannot implement instead of silently emitting wrong code. */
			if (open || (x->argc != 2 && x->argc != 3 && x->argc != 4)) fatal("invalid FUNC");
			memset(&current, 0, sizeof(current));
			strncpy(current.name, x->args[0], NAME_LEN - 1);
			current.nargs = number(x->args[1], x->line);
			current.first = i + 1;
			current.last = -1;
			current.isStatic = x->argc >= 3 && number(x->args[2], x->line) != 0;
			if (x->argc == 4) {
				int attrs = number(x->args[3], x->line);
				if (attrs < 0 || attrs > 7) fatal("invalid FUNC attributes");
				if ((attrs & 6) != 0) fatal("calling convention attributes are not supported on ARM64");
			}
			open = 1; seen = 1;
		} else if (strcmp(x->op, "ENDFUNC") == 0) {
			if (!open) fatal("ENDFUNC without FUNC");
			current.last = i;
			if (funcCount >= MAX_FUNCS) fatal("too many functions");
			funcs[funcCount++] = current;
			open = 0;
		} else if (!open) {
			fatal("opcode outside a function");
		}
	}
	if (open) fatal("unvollstaendige IR");
	/* -part (2026-07-25): a file without main/functions is valid if it contains
	   at least one global declaration; a completely empty file remains an error.
	   Without -part, the original error behavior is preserved. */
	if (funcCount == 0 && (!partMode || globalCount == 0)) fatal("unvollstaendige IR");
	for (i = 0; i < irCount; i++) {
		Instr* x = &ir[i];
		if (strcmp(x->op, "FUNCDECL") != 0) continue;
		if (x->argc != 2) fatal("invalid FUNCDECL");
		if (findFunction(x->args[0]) >= 0) fatal("duplicate function");
		if (funcCount >= MAX_FUNCS) fatal("too many functions");
		memset(&current, 0, sizeof(current));
		strncpy(current.name, x->args[0], NAME_LEN - 1);
		current.nargs = number(x->args[1], x->line);
		current.first = -1;
		current.last = -1;
		current.declOnly = 1;
		funcs[funcCount++] = current;
	}

	for (i = 0; i < funcCount; i++) {
		Function* f = &funcs[i];
		int top = f->nargs - 1;
		int k, bytes;
		for (k = f->first; k < f->last; k++) {
			Instr* x = &ir[k];
			/* LOADLH/STORELH (2026-09-10, short) must be counted here. Otherwise a
			   slot accessed only through them remains below "top" and the frame is
			   too small, as in the 68k backend. */
			if ((strcmp(x->op, "LOADL") == 0 || strcmp(x->op, "STOREL") == 0 || strcmp(x->op, "LOADC") == 0 ||
				strcmp(x->op, "STOREC") == 0 || strcmp(x->op, "LOADLH") == 0 || strcmp(x->op, "STORELH") == 0 ||
				strcmp(x->op, "LOADP") == 0 || strcmp(x->op, "STOREP") == 0 ||
				strcmp(x->op, "ADDRL") == 0 || strcmp(x->op, "LARRAY") == 0) && x->argc > 0) {
				int v = number(x->args[0], x->line);
				if (v > top) top = v;
			}
		}
		f->locals = top >= f->nargs ? top - f->nargs + 1 : 0;
		bytes = f->locals * 16;
		for (k = f->first; k < f->last; k++) {
			if (strcmp(ir[k].op, "LARRAY") == 0) {
				Instr* x = &ir[k];
				int len, align;
				if (x->argc != 3 || !(strcmp(x->args[1], "i") == 0 || isByteWord(x->args[1]) || isShortWord(x->args[1]) || strcmp(x->args[1], "p") == 0 || strcmp(x->args[1], "d") == 0 || strcmp(x->args[1], "q") == 0)) fatal("invalid LARRAY");
				len = number(x->args[2], x->line);
				if (len <= 0) fatal("LARRAY length must be positive");
				align = elemBytes(x->args[1]);
				bytes = (bytes + align - 1) & ~(align - 1);
				bytes += len * align;
			}
		}
		f->frameBytes = (bytes + 15) & ~15;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arrayOffset
 * Description: Compute the frame offset of a local array (LARRAY) behind the scalar slots of a
 *              function.
 * Parameter:   const Function* f                     function
 *              int wanted                            slot number of the array
 *              int* isChar                           receives 1 if the elements are one byte wide
 *              int line                              IR line for the error message
 * Return:      int                                   offset in bytes below the frame pointer
 *-------------------------------------------------------------------------------------------------*/
static int arrayOffset(const Function* f, int wanted, int* isChar, int line) {
	int offset = f->locals * 16;
	int k;
	char msg[200];
	for (k = f->first; k < f->last; k++) {
		if (strcmp(ir[k].op, "LARRAY") == 0) {
			Instr* x = &ir[k];
			int slotN, len, align;
			if (x->argc != 3) fatal("invalid LARRAY");
			slotN = number(x->args[0], x->line);
			len = number(x->args[2], x->line);
			align = elemBytes(x->args[1]);
			offset = (offset + align - 1) & ~(align - 1);
			offset += len * align;
			if (slotN == wanted) { *isChar = isByteWord(x->args[1]); return offset; }
		}
	}
	sprintf(msg, "IR line %d: unknown local array", line);
	fatal(msg);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    slotStr
 * Description: Format the frame-pointer offset of a parameter or local slot as an immediate ("#n"
 *              or "#-n"); every slot is 16 bytes wide.
 * Parameter:   char* out_                            receives the offset text
 *              int n                                 slot number
 *              const Function* f                     function
 *              int line                              IR line for the error message
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void slotStr(char* out_, int n, const Function* f, int line) {
	char msg[200];
	if (n < 0 || n >= f->nargs + f->locals) {
		sprintf(msg, "IR line %d: slot outside the frame", line);
		fatal(msg);
	}
	if (n < f->nargs) sprintf(out_, "#%d", 16 + 16 * (f->nargs - 1 - n));
	else sprintf(out_, "#-%d", 16 * (n - f->nargs + 1));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fitsSingleMov
 * Description: Check whether "mov w0,#v" can be encoded as one instruction (movz/movn alias):
 *              only if one 16-bit half of v or ~v is zero. Found during short validation -- most
 *              values satisfy neither form, and clang rejects "mov w0,#99999".
 * Parameter:   unsigned int v                        value
 * Return:      int                                   1 if a single mov suffices
 *-------------------------------------------------------------------------------------------------*/
static int fitsSingleMov(unsigned int v) {
	return (v & 0xffffu) == 0 || (v >> 16) == 0 || (~v & 0xffffu) == 0 || (~v >> 16) == 0;
}

static void push(FILE* o, const char* reg) { fprintf(o, "\tstr\t%s,[sp,#-16]!\n", reg); }
static void pop(FILE* o, const char* reg) { fprintf(o, "\tldr\t%s,[sp]\n\tadd\tsp,sp,#16\n", reg); }

/*-------------------------------------------------------------------------------------------------
 * Function:    scaleSuffix
 * Description: Return the shift suffix for add/sub pointer arithmetic: char/bool no shift, short
 *              #1 (*2), pointer/double/long long #3 (*8), otherwise #2 (*4). The result always
 *              ends with a newline.
 * Parameter:   const char* typeWord                  IR type word
 * Return:      const char*                           shift suffix including "\n"
 *-------------------------------------------------------------------------------------------------*/
static const char* scaleSuffix(const char* typeWord) {
	if (isByteWord(typeWord)) return "\n";
	if (isShortWord(typeWord)) return " #1\n";
	if (strcmp(typeWord, "p") == 0) return " #3\n";
	/* 'd' (2026-09-16): a double is eight bytes, so the same scaling as
	   a pointer. Without this branch the index computed with four. */
	if (strcmp(typeWord, "d") == 0) return " #3\n";
	/* 'q' (long long, 2026-09-23): the same scaling as 'd' two lines
	   above -- eight bytes. */
	if (strcmp(typeWord, "q") == 0) return " #3\n";
	return " #2\n";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emit
 * Description: Write the ARM64/Darwin assembly for the collected functions and globals: program
 *              code, then the __DATA and zerofill sections for the globals.
 * Parameter:   FILE* o                               output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emit(FILE* o) {
	int fi, k;
	char msg[300];
	char slotBuf[32];

	/* -part (2026-07-25): main may be in another file. The real linker (ld)
	   reports an error if none of the linked files provides it. */
	if (!partMode && findFunction("main") < 0) fatal("IR: function main is missing");
	fputs("; QCC ARM64/Darwin -- PIC program module\n\t.text\n\t.p2align\t2\n", o);

	for (fi = 0; fi < funcCount; fi++) {
		Function* f = &funcs[fi];
		if (f->declOnly) continue; /* Defined in another file; no body here. */
		if (!f->isStatic) fprintf(o, "\t.globl\t_tc_%s\n", f->name);
		fprintf(o, "_tc_%s:\n\tstp\tx29,x30,[sp,#-16]!\n\tmov\tx29,sp\n", f->name);
		if (f->frameBytes) fprintf(o, "\tsub\tsp,sp,#%d\n", f->frameBytes);
		for (k = f->first; k < f->last; k++) {
			Instr* x = &ir[k];
			const char* op = x->op;

			if (strcmp(op, "PUSH") == 0 && x->argc == 1) {
				unsigned int uv = (unsigned int) strtol(x->args[0], NULL, 10);
				if (fitsSingleMov(uv)) fprintf(o, "\tmov\tw0,#%s\n", x->args[0]);
				else fprintf(o, "\tmovz\tw0,#%u\n\tmovk\tw0,#%u,lsl #16\n", uv & 0xffffu, uv >> 16);
				push(o, "w0");
			} else if (strcmp(op, "LOADL") == 0 && x->argc == 1) {
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tldr\tw0,[x29,%s]\n", slotBuf); push(o, "w0");
			} else if (strcmp(op, "STOREL") == 0 && x->argc == 1) {
				pop(o, "w0");
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tstr\tw0,[x29,%s]\n", slotBuf);
			} else if (strcmp(op, "LOADC") == 0 && x->argc == 1) {
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tldrb\tw0,[x29,%s]\n", slotBuf); push(o, "w0");
			} else if (strcmp(op, "STOREC") == 0 && x->argc == 1) {
				pop(o, "w0");
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tstrb\tw0,[x29,%s]\n", slotBuf);
			} else if (strcmp(op, "LOADLH") == 0 && x->argc == 1) {
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tldrh\tw0,[x29,%s]\n", slotBuf); push(o, "w0");
			} else if (strcmp(op, "STORELH") == 0 && x->argc == 1) {
				pop(o, "w0");
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tstrh\tw0,[x29,%s]\n", slotBuf);
			} else if (strcmp(op, "LOADP") == 0 && x->argc == 1) {
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tldr\tx0,[x29,%s]\n", slotBuf); push(o, "x0");
			} else if (strcmp(op, "STOREP") == 0 && x->argc == 1) {
				pop(o, "x0");
				slotStr(slotBuf, number(x->args[0], x->line), f, x->line);
				fprintf(o, "\tstr\tx0,[x29,%s]\n", slotBuf);
			} else if (strcmp(op, "ADDRL") == 0 && x->argc == 1) {
				int n = number(x->args[0], x->line);
				if (n < f->nargs) fprintf(o, "\tadd\tx0,x29,#%d\n", 16 + 16 * (f->nargs - 1 - n));
				else fprintf(o, "\tsub\tx0,x29,#%d\n", 16 * (n - f->nargs + 1));
				push(o, "x0");
			} else if (strcmp(op, "ADDRG") == 0 && x->argc == 1) {
				if (findGlobal(x->args[0]) < 0) fatal("unknown global variable");
				fprintf(o, "\tadrp\tx0,_tc_g_%s@PAGE\n\tadd\tx0,x0,_tc_g_%s@PAGEOFF\n", x->args[0], x->args[0]);
				push(o, "x0");
			} else if (strcmp(op, "LARRAY") == 0 && x->argc == 3) {
				/* Frame layout only; no code is emitted. */
			} else if (strcmp(op, "PUSHADDR") == 0 && x->argc == 2) {
				int ignored;
				if (strcmp(x->args[0], "L") == 0) {
					int slotN = number(x->args[1], x->line);
					if (slotN < f->nargs) {
						slotStr(slotBuf, slotN, f, x->line);
						fprintf(o, "\tadd\tx0,x29,%s\n", slotBuf);
					} else {
						int off = arrayOffset(f, slotN, &ignored, x->line);
						fprintf(o, "\tsub\tx0,x29,#%d\n", off);
					}
				} else if (strcmp(x->args[0], "P") == 0) {
					slotStr(slotBuf, number(x->args[1], x->line), f, x->line);
					fprintf(o, "\tldr\tx0,[x29,%s]\n", slotBuf);
				} else if (strcmp(x->args[0], "G") == 0 && findGlobal(x->args[1]) >= 0) {
					fprintf(o, "\tadrp\tx0,_tc_g_%s@PAGE\n\tadd\tx0,x0,_tc_g_%s@PAGEOFF\n", x->args[1], x->args[1]);
				} else {
					fatal("unknown array");
				}
				fputs("\tstr\tx0,[sp,#-16]!\n", o);
			} else if ((strcmp(op, "LOADIDX") == 0 || strcmp(op, "STOREIDX") == 0 || strcmp(op, "STOREIDXKEEP") == 0) && x->argc == 3) {
				/* 2026-09-10: use isByteWord/isShortWord on the original tag,
				   with short as a third element size. */
				/* 'd' (2026-09-16): an array of double was not provided for
				   here -- "double a[3]; a[1]=2.5;" aborted with "unknown array
				   type" on BOTH targets; only the VM oracle knew the case. On
				   ARM64 a double is a 64-bit bit pattern, exactly as wide as a
				   pointer -- x0 instead of w0, elemSuffix "" and scaling #3. */
				/* 'q' (long long, 2026-09-23): the same treatment as 'd'/'p'
				   two lines above -- on ARM64 a long long too is simply a 64-bit
				   bit pattern in x0, NO fmov/FPU detour needed (unlike the 68k,
				   where this path needed special care, see the comment there). */
				int isWide = strcmp(x->args[2], "p") == 0 || strcmp(x->args[2], "d") == 0 || strcmp(x->args[2], "q") == 0;
				int keepValue = strcmp(op, "STOREIDXKEEP") == 0;
				if (strcmp(x->args[2], "i") != 0 && !isByteWord(x->args[2]) && !isShortWord(x->args[2]) && !isWide)
					fatal("unknown array type");
				if (strcmp(op, "STOREIDX") == 0 || keepValue) { if (isWide) pop(o, "x0"); else pop(o, "w0"); }
				pop(o, "w1");
				if (strcmp(x->args[0], "L") == 0) {
					int ignored;
					int off = arrayOffset(f, number(x->args[1], x->line), &ignored, x->line);
					fprintf(o, "\tsub\tx9,x29,#%d\n", off);
				} else if (strcmp(x->args[0], "P") == 0) {
					slotStr(slotBuf, number(x->args[1], x->line), f, x->line);
					fprintf(o, "\tldr\tx9,[x29,%s]\n", slotBuf);
				} else if (strcmp(x->args[0], "G") == 0 && findGlobal(x->args[1]) >= 0) {
					fprintf(o, "\tadrp\tx9,_tc_g_%s@PAGE\n\tadd\tx9,x9,_tc_g_%s@PAGEOFF\n", x->args[1], x->args[1]);
				} else {
					fatal("unknown array");
				}
				fprintf(o, "\tadd\tx9,x9,w1,sxtw%s", scaleSuffix(x->args[2]));
				if (strcmp(op, "LOADIDX") == 0) {
					fprintf(o, "\tldr%s\t%s,[x9]\n", elemSuffix(x->args[2]), isWide ? "x0" : "w0");
					if (isWide) push(o, "x0"); else push(o, "w0");
				} else {
					fprintf(o, "\tstr%s\t%s,[x9]\n", elemSuffix(x->args[2]), isWide ? "x0" : "w0");
					if (isByteWord(x->args[2]) && keepValue) fputs("\tuxtb\tw0,w0\n", o);
					else if (isShortWord(x->args[2]) && keepValue) fputs("\tuxth\tw0,w0\n", o);
					if (keepValue) { if (isWide) push(o, "x0"); else push(o, "w0"); }
				}
			} else if ((strcmp(op, "LOADG") == 0 || strcmp(op, "STOREG") == 0) && x->argc == 1) {
				if (findGlobal(x->args[0]) < 0) fatal("unknown global variable");
				fprintf(o, "\tadrp\tx9,_tc_g_%s@PAGE\n", x->args[0]);
				if (strcmp(op, "LOADG") == 0) { fprintf(o, "\tldr\tw0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); push(o, "w0"); }
				else { pop(o, "w0"); fprintf(o, "\tstr\tw0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); }
			} else if ((strcmp(op, "LOADGC") == 0 || strcmp(op, "STOREGC") == 0) && x->argc == 1) {
				if (findGlobal(x->args[0]) < 0) fatal("unknown global variable");
				fprintf(o, "\tadrp\tx9,_tc_g_%s@PAGE\n", x->args[0]);
				if (strcmp(op, "LOADGC") == 0) { fprintf(o, "\tldrb\tw0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); push(o, "w0"); }
				else { pop(o, "w0"); fprintf(o, "\tstrb\tw0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); }
			} else if ((strcmp(op, "LOADGH") == 0 || strcmp(op, "STOREGH") == 0) && x->argc == 1) {
				if (findGlobal(x->args[0]) < 0) fatal("unknown global variable");
				fprintf(o, "\tadrp\tx9,_tc_g_%s@PAGE\n", x->args[0]);
				if (strcmp(op, "LOADGH") == 0) { fprintf(o, "\tldrh\tw0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); push(o, "w0"); }
				else { pop(o, "w0"); fprintf(o, "\tstrh\tw0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); }
			} else if ((strcmp(op, "LOADGP") == 0 || strcmp(op, "STOREGP") == 0) && x->argc == 1) {
				if (findGlobal(x->args[0]) < 0) fatal("unknown global variable");
				fprintf(o, "\tadrp\tx9,_tc_g_%s@PAGE\n", x->args[0]);
				if (strcmp(op, "LOADGP") == 0) { fprintf(o, "\tldr\tx0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); push(o, "x0"); }
				else { pop(o, "x0"); fprintf(o, "\tstr\tx0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); }
			} else if (strcmp(op, "PTRINDEX") == 0 && x->argc == 1) {
				pop(o, "x0"); pop(o, "w1");
				fprintf(o, "\tadd\tx0,x0,w1,sxtw%s", scaleSuffix(x->args[0]));
				push(o, "x0");
			} else if ((strcmp(op, "LOADIND") == 0 || strcmp(op, "STOREIND") == 0 || strcmp(op, "STOREINDKEEP") == 0) && x->argc == 1) {
				/* 'd' is as wide as a pointer here: on ARM64 a double is simply a
				   64-bit bit pattern (see LOADD/STORED), so x0 instead of w0 and
				   elemSuffix "" -- ldr/str thus load eight bytes. Without this
				   extension LOADIND d loaded only four. */
				/* 'q' (2026-09-23): the same width as 'd'/'p', see the LOADIDX
				   comment above -- plain x0, no FPU detour. */
				int ptr = strcmp(x->args[0], "p") == 0 || strcmp(x->args[0], "d") == 0 || strcmp(x->args[0], "q") == 0;
				int keepValue = strcmp(op, "STOREINDKEEP") == 0;
				if (strcmp(op, "LOADIND") == 0) {
					pop(o, "x9");
					fprintf(o, "\tldr%s\t%s,[x9]\n", elemSuffix(x->args[0]), ptr ? "x0" : "w0");
					if (ptr) push(o, "x0"); else push(o, "w0");
				} else {
					if (ptr) pop(o, "x0"); else pop(o, "w0");
					pop(o, "x9");
					fprintf(o, "\tstr%s\t%s,[x9]\n", elemSuffix(x->args[0]), ptr ? "x0" : "w0");
					if (isByteWord(x->args[0]) && keepValue) fputs("\tuxtb\tw0,w0\n", o);
					else if (isShortWord(x->args[0]) && keepValue) fputs("\tuxth\tw0,w0\n", o);
					if (keepValue) { if (ptr) push(o, "x0"); else push(o, "w0"); }
				}
			} else if ((strcmp(op, "PADD") == 0 || strcmp(op, "PSUB") == 0) && x->argc == 1) {
				pop(o, "w1"); pop(o, "x0");
				fprintf(o, "\t%s\tx0,x0,w1,sxtw%s", strcmp(op, "PADD") == 0 ? "add" : "sub", scaleSuffix(x->args[0]));
				push(o, "x0");
			} else if (strcmp(op, "IPADD") == 0 && x->argc == 1) {
				pop(o, "x0"); pop(o, "w1");
				fprintf(o, "\tadd\tx0,x0,w1,sxtw%s", scaleSuffix(x->args[0]));
				push(o, "x0");
			} else if (strcmp(op, "IPADDN") == 0 && x->argc == 1) {
				/* Like IPADD, but scale by a runtime byte size such as structByteSize
				   instead of a fixed type-tag size. Use multiplication because
				   scaleSuffix supports only fixed 1/4/8 shifts. */
				pop(o, "x0"); pop(o, "w1");
				fprintf(o, "\tmov\tw2,#%s\n\tmul\tw1,w1,w2\n\tadd\tx0,x0,w1,sxtw\n", x->args[0]);
				push(o, "x0");
			} else if (strcmp(op, "PDIFF") == 0 && x->argc == 1) {
				pop(o, "x1"); pop(o, "x0");
				fputs("\tsub\tx0,x0,x1\n", o);
				if (!isByteWord(x->args[0])) {
					int shift = strcmp(x->args[0], "p") == 0 ? 3 : isShortWord(x->args[0]) ? 1 : 2;
					fprintf(o, "\tasr\tx0,x0,#%d\n", shift);
				}
				push(o, "w0");
			} else if (strcmp(op, "ADD") == 0 || strcmp(op, "SUB") == 0 || strcmp(op, "MUL") == 0 || strcmp(op, "DIV") == 0 || strcmp(op, "UDIV") == 0) {
				pop(o, "w1"); pop(o, "w0");
				fprintf(o, "\t%s\tw0,w0,w1\n", strcmp(op, "ADD") == 0 ? "add" : strcmp(op, "SUB") == 0 ? "sub" : strcmp(op, "MUL") == 0 ? "mul" : strcmp(op, "DIV") == 0 ? "sdiv" : "udiv");
				push(o, "w0");
			} else if (strcmp(op, "MOD") == 0 || strcmp(op, "UMOD") == 0) {
				pop(o, "w1"); pop(o, "w0");
				fprintf(o, "\t%s\tw2,w0,w1\n\tmsub\tw0,w2,w1,w0\n", strcmp(op, "MOD") == 0 ? "sdiv" : "udiv");
				push(o, "w0");
			} else if (strcmp(op, "NEG") == 0) {
				pop(o, "w0"); fputs("\tneg\tw0,w0\n", o); push(o, "w0");
			} else if (strcmp(op, "NOT") == 0) {
				pop(o, "w0"); fputs("\tcmp\tw0,#0\n\tcset\tw0,eq\n", o); push(o, "w0");
			} else if (strcmp(op, "NOTBIT") == 0) {
				pop(o, "w0"); fputs("\tmvn\tw0,w0\n", o); push(o, "w0");
			} else if (strcmp(op, "BAND") == 0 || strcmp(op, "BXOR") == 0 || strcmp(op, "BOR") == 0) {
				pop(o, "w0"); fputs("\tmov\tw1,w0\n", o); pop(o, "w0");
				fprintf(o, "\t%s\tw0,w0,w1\n", strcmp(op, "BAND") == 0 ? "and" : strcmp(op, "BXOR") == 0 ? "eor" : "orr");
				push(o, "w0");
			} else if (strcmp(op, "SHL") == 0 || strcmp(op, "SHR") == 0 || strcmp(op, "USHR") == 0) {
				pop(o, "w0"); fputs("\tmov\tw1,w0\n", o); pop(o, "w0");
				fprintf(o, "\t%s\tw0,w0,w1\n", strcmp(op, "SHL") == 0 ? "lslv" : strcmp(op, "SHR") == 0 ? "asrv" : "lsrv");
				push(o, "w0");
			} else if (strcmp(op, "NARROWC") == 0) {
				pop(o, "w0"); fputs("\tand\tw0,w0,#255\n", o); push(o, "w0");
			} else if (strcmp(op, "NARROWH") == 0) {
				pop(o, "w0"); fputs("\tand\tw0,w0,#65535\n", o); push(o, "w0");
			} else if (strcmp(op, "DUP") == 0) {
				fputs("\tldr\tw0,[sp]\n", o); push(o, "w0");
			} else if (strcmp(op, "DUPP") == 0) {
				fputs("\tldr\tx0,[sp]\n", o); push(o, "x0");
			/* --- Floating point (2026-09-16) ---
			   On ARM64 a double is simply a 64-bit bit pattern: it travels in
			   x0 over the stack and goes into a d register only for computing.
			   Unlike on the 68k no emulation is needed for this -- the
			   instructions are there. */
			} else if (strcmp(op, "PUSHD") == 0 && x->argc == 2) {
				unsigned long hi = strtoul(x->args[0], NULL, 10);
				unsigned long lo = strtoul(x->args[1], NULL, 10);
				fprintf(o, "\tmovz\tx0,#%lu\n", lo & 0xffffUL);
				fprintf(o, "\tmovk\tx0,#%lu,lsl #16\n", (lo >> 16) & 0xffffUL);
				fprintf(o, "\tmovk\tx0,#%lu,lsl #32\n", hi & 0xffffUL);
				fprintf(o, "\tmovk\tx0,#%lu,lsl #48\n", (hi >> 16) & 0xffffUL);
				push(o, "x0");
			} else if (strcmp(op, "LOADD") == 0 && x->argc == 1) {
				int ignored;
				int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
				fprintf(o, "\tsub\tx1,x29,#%d\n\tldr\tx0,[x1]\n", off);
				push(o, "x0");
			} else if (strcmp(op, "STORED") == 0 && x->argc == 1) {
				int ignored;
				int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
				pop(o, "x0");
				fprintf(o, "\tsub\tx1,x29,#%d\n\tstr\tx0,[x1]\n", off);
			} else if ((strcmp(op, "LOADGD") == 0 || strcmp(op, "STOREGD") == 0) && x->argc == 1) {
				if (findGlobal(x->args[0]) < 0) fatal("unknown global variable");
				fprintf(o, "\tadrp\tx9,_tc_g_%s@PAGE\n", x->args[0]);
				if (strcmp(op, "LOADGD") == 0) {
					fprintf(o, "\tldr\tx0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); push(o, "x0");
				} else {
					pop(o, "x0"); fprintf(o, "\tstr\tx0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]);
				}
			} else if (strcmp(op, "DADD") == 0 || strcmp(op, "DSUB") == 0 ||
			           strcmp(op, "DMUL") == 0 || strcmp(op, "DDIV") == 0) {
				const char* insn = strcmp(op, "DADD") == 0 ? "fadd" : strcmp(op, "DSUB") == 0 ? "fsub" :
				                   strcmp(op, "DMUL") == 0 ? "fmul" : "fdiv";
				pop(o, "x1"); pop(o, "x0");
				fprintf(o, "\tfmov\td0,x0\n\tfmov\td1,x1\n\t%s\td0,d0,d1\n\tfmov\tx0,d0\n", insn);
				push(o, "x0");
			} else if (strcmp(op, "DNEG") == 0) {
				pop(o, "x0");
				fputs("\tfmov\td0,x0\n\tfneg\td0,d0\n\tfmov\tx0,d0\n", o);
				push(o, "x0");
			} else if (strcmp(op, "I2D") == 0) {
				pop(o, "w0");
				fputs("\tscvtf\td0,w0\n\tfmov\tx0,d0\n", o);
				push(o, "x0");
			} else if (strcmp(op, "I2DUNDER") == 0) {
				/* The integer lies BELOW the double (see the 68k backend).
				   A stack slot is 16 bytes wide here. */
				fputs("\tldr\tw0,[sp,#16]\n\tscvtf\td0,w0\n\tfmov\tx0,d0\n\tstr\tx0,[sp,#16]\n", o);
			} else if (strcmp(op, "D2I") == 0) {
				/* fcvtzs truncates towards zero -- the same C rule as fintrz on
				   the 68k. */
				pop(o, "x0");
				fputs("\tfmov\td0,x0\n\tfcvtzs\tw0,d0\n", o);
				push(o, "w0");
			} else if (strcmp(op, "DDUP") == 0) {
				fputs("\tldr\tx0,[sp]\n", o); push(o, "x0");
			} else if (strcmp(op, "DDROP") == 0) {
				fputs("\tadd\tsp,sp,#16\n", o);
			} else if (strncmp(op, "DCMP", 4) == 0) {
				const char* cc = strcmp(op, "DCMPLT") == 0 ? "mi" : strcmp(op, "DCMPGT") == 0 ? "gt" :
				                 strcmp(op, "DCMPLE") == 0 ? "ls" : strcmp(op, "DCMPGE") == 0 ? "ge" :
				                 strcmp(op, "DCMPEQ") == 0 ? "eq" : strcmp(op, "DCMPNE") == 0 ? "ne" : NULL;
				if (!cc) fatal("unknown floating-point comparison");
				pop(o, "x1"); pop(o, "x0");
				fprintf(o, "\tfmov\td0,x0\n\tfmov\td1,x1\n\tfcmp\td0,d1\n\tcset\tw0,%s\n", cc);
				push(o, "w0");
			} else if (strcmp(op, "DSWAP") == 0) {
				/* Like SWAP: on this target a double also occupies exactly ONE
				   stack element (64-bit bit pattern in a 16-byte slot), so the swap
				   is the same. On the 68k the double lies on the stack as eight
				   bytes and needs a form of its own -- that is why the opcode
				   exists at all. */
				fputs("\tldr\tx0,[sp]\n\tldr\tx1,[sp,#16]\n\tstr\tx1,[sp]\n\tstr\tx0,[sp,#16]\n", o);
			/* --- long long (2026-09-23) ---
			   MUCH simpler on ARM64 than on the 68k: a stack slot is 16 bytes
			   wide everywhere anyway, so like double a long long fits into
			   EXACTLY ONE slot, as a raw 64-bit pattern in x0 -- WITHOUT any
			   fmov/FPU detour, because there is no format question at all here
			   (unlike double, which moves to d0/d1 only briefly for COMPUTING).
			   Arithmetic is NATIVE: the processor already knows
			   add/sub/mul/sdiv on x registers, no software routine as on the
			   68k needed. DDUP/DDROP/DSWAP are reused unchanged. */
			} else if (strcmp(op, "PUSHQ") == 0 && x->argc == 2) {
				unsigned long hi = strtoul(x->args[0], NULL, 10);
				unsigned long lo = strtoul(x->args[1], NULL, 10);
				fprintf(o, "\tmovz\tx0,#%lu\n", lo & 0xffffUL);
				fprintf(o, "\tmovk\tx0,#%lu,lsl #16\n", (lo >> 16) & 0xffffUL);
				fprintf(o, "\tmovk\tx0,#%lu,lsl #32\n", hi & 0xffffUL);
				fprintf(o, "\tmovk\tx0,#%lu,lsl #48\n", (hi >> 16) & 0xffffUL);
				push(o, "x0");
			} else if (strcmp(op, "LOADQ") == 0 && x->argc == 1) {
				int ignored;
				int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
				fprintf(o, "\tsub\tx1,x29,#%d\n\tldr\tx0,[x1]\n", off);
				push(o, "x0");
			} else if (strcmp(op, "STOREQ") == 0 && x->argc == 1) {
				int ignored;
				int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
				pop(o, "x0");
				fprintf(o, "\tsub\tx1,x29,#%d\n\tstr\tx0,[x1]\n", off);
			} else if ((strcmp(op, "LOADGQ") == 0 || strcmp(op, "STOREGQ") == 0) && x->argc == 1) {
				if (findGlobal(x->args[0]) < 0) fatal("unknown global variable");
				fprintf(o, "\tadrp\tx9,_tc_g_%s@PAGE\n", x->args[0]);
				if (strcmp(op, "LOADGQ") == 0) {
					fprintf(o, "\tldr\tx0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]); push(o, "x0");
				} else {
					pop(o, "x0"); fprintf(o, "\tstr\tx0,[x9,_tc_g_%s@PAGEOFF]\n", x->args[0]);
				}
			} else if (strcmp(op, "QADD") == 0 || strcmp(op, "QSUB") == 0 || strcmp(op, "QMUL") == 0 || strcmp(op, "QDIV") == 0) {
				pop(o, "x1"); pop(o, "x0");
				fprintf(o, "\t%s\tx0,x0,x1\n", strcmp(op, "QADD") == 0 ? "add" : strcmp(op, "QSUB") == 0 ? "sub" :
				        strcmp(op, "QMUL") == 0 ? "mul" : "sdiv");
				push(o, "x0");
			} else if (strcmp(op, "QMOD") == 0) {
				pop(o, "x1"); pop(o, "x0");
				fputs("\tsdiv\tx2,x0,x1\n\tmsub\tx0,x2,x1,x0\n", o);
				push(o, "x0");
			} else if (strcmp(op, "QNEG") == 0) {
				pop(o, "x0"); fputs("\tneg\tx0,x0\n", o); push(o, "x0");
			} else if (strcmp(op, "QNOT") == 0) {
				pop(o, "x0"); fputs("\tmvn\tx0,x0\n", o); push(o, "x0");
			} else if (strcmp(op, "QAND") == 0 || strcmp(op, "QXOR") == 0 || strcmp(op, "QOR") == 0) {
				pop(o, "x0"); fputs("\tmov\tx1,x0\n", o); pop(o, "x0");
				fprintf(o, "\t%s\tx0,x0,x1\n", strcmp(op, "QAND") == 0 ? "and" : strcmp(op, "QXOR") == 0 ? "eor" : "orr");
				push(o, "x0");
			} else if (strcmp(op, "QSHL") == 0 || strcmp(op, "QSHR") == 0) {
				/* The shift count stays a plain int (w), see tcShiftEnd in the
				   frontend -- only the lowest 6 bits of x1 count for lslv/asrv on
				   64 bits, so it does not matter that the upper 32 bits of x1 stay
				   undefined when popping as w1. */
				pop(o, "w1"); pop(o, "x0");
				fprintf(o, "\t%s\tx0,x0,x1\n", strcmp(op, "QSHL") == 0 ? "lslv" : "asrv");
				push(o, "x0");
			} else if (strncmp(op, "QCMP", 4) == 0) {
				const char* cc = strcmp(op, "QCMPLT") == 0 ? "lt" : strcmp(op, "QCMPGT") == 0 ? "gt" :
				                 strcmp(op, "QCMPLE") == 0 ? "le" : strcmp(op, "QCMPGE") == 0 ? "ge" :
				                 strcmp(op, "QCMPEQ") == 0 ? "eq" : strcmp(op, "QCMPNE") == 0 ? "ne" : NULL;
				if (!cc) fatal("unknown long long comparison");
				pop(o, "x1"); pop(o, "x0");
				fprintf(o, "\tcmp\tx0,x1\n\tcset\tw0,%s\n", cc);
				push(o, "w0");
			} else if (strcmp(op, "I2Q") == 0) {
				pop(o, "w0");
				fputs("\tsxtw\tx0,w0\n", o);
				push(o, "x0");
			} else if (strcmp(op, "I2QUNDER") == 0) {
				/* The integer lies BELOW the long long (see I2DUNDER) -- a stack
				   slot is always 16 bytes wide here, so "below" simply means
				   offset +16, regardless of the logical type. */
				fputs("\tldr\tw0,[sp,#16]\n\tsxtw\tx0,w0\n\tstr\tx0,[sp,#16]\n", o);
			} else if (strcmp(op, "Q2I") == 0) {
				pop(o, "x0");
				push(o, "w0");
			} else if (strcmp(op, "D2Q") == 0) {
				/* fcvtzs converts double->int64 directly, truncating towards
				   zero -- the same C rule as fintrz/fcvtzs for D2I, here without
				   a detour on 64 bits instead of 32. */
				pop(o, "x0");
				fputs("\tfmov\td0,x0\n\tfcvtzs\tx0,d0\n", o);
				push(o, "x0");
			} else if (strcmp(op, "Q2D") == 0) {
				pop(o, "x0");
				fputs("\tscvtf\td0,x0\n\tfmov\tx0,d0\n", o);
				push(o, "x0");
			} else if (strcmp(op, "SWAP") == 0) {
				/* Swap the top two stack values.
				   CORRECTED 2026-09-16: #8 stood here, but a stack element is
				   SIXTEEN bytes wide on this target (see push/pop:
				   "str x,[sp,#-16]!"). The swap thus reached into the middle of
				   the TOPMOST element instead of the second -- "s.n++" and
				   "a[0]++" (the only places that emit SWAP) ended in a segfault
				   natively, while the VM oracle was green. The bug affected EVERY
				   type, not just double. */
				fputs("\tldr\tx0,[sp]\n\tldr\tx1,[sp,#16]\n\tstr\tx1,[sp]\n\tstr\tx0,[sp,#16]\n", o);
			} else if (strncmp(op, "CMP", 3) == 0) {
				const char* cc = strcmp(op, "CMPLT") == 0 ? "lt" : strcmp(op, "CMPGT") == 0 ? "gt" : strcmp(op, "CMPLE") == 0 ? "le" :
					strcmp(op, "CMPGE") == 0 ? "ge" : strcmp(op, "CMPULT") == 0 ? "lo" : strcmp(op, "CMPUGT") == 0 ? "hi" :
					strcmp(op, "CMPULE") == 0 ? "ls" : strcmp(op, "CMPUGE") == 0 ? "hs" : strcmp(op, "CMPEQ") == 0 ? "eq" :
					strcmp(op, "CMPNE") == 0 ? "ne" : NULL;
				if (!cc) fatal("unknown comparison");
				pop(o, "w1"); pop(o, "w0");
				fprintf(o, "\tcmp\tw0,w1\n\tcset\tw0,%s\n", cc); push(o, "w0");
			} else if (strncmp(op, "PCMP", 4) == 0) {
				const char* cc = strcmp(op, "PCMPLT") == 0 ? "lo" : strcmp(op, "PCMPGT") == 0 ? "hi" : strcmp(op, "PCMPLE") == 0 ? "ls" :
					strcmp(op, "PCMPGE") == 0 ? "hs" : strcmp(op, "PCMPEQ") == 0 ? "eq" : strcmp(op, "PCMPNE") == 0 ? "ne" : NULL;
				if (!cc) fatal("unknown pointer comparison");
				pop(o, "x1"); pop(o, "x0");
				fprintf(o, "\tcmp\tx0,x1\n\tcset\tw0,%s\n", cc); push(o, "w0");
			} else if (strcmp(op, "LABEL") == 0 && x->argc == 1) {
				fprintf(o, "_tc_%s:\n", x->args[0]);
			} else if (strcmp(op, "JMP") == 0 && x->argc == 1) {
				fprintf(o, "\tb\t_tc_%s\n", x->args[0]);
			} else if ((strcmp(op, "JZ") == 0 || strcmp(op, "JNZ") == 0) && x->argc == 1) {
				pop(o, "w0");
				fprintf(o, "\tcb%s\tw0,_tc_%s\n", strcmp(op, "JZ") == 0 ? "z" : "nz", x->args[0]);
			} else if ((strcmp(op, "CALL") == 0 || strcmp(op, "CALLP") == 0) && x->argc == 2) {
				int n = number(x->args[1], x->line);
				if (findFunction(x->args[0]) < 0) fatal("unknown function");
				fprintf(o, "\tbl\t_tc_%s\n", x->args[0]);
				if (n) fprintf(o, "\tadd\tsp,sp,#%d\n", n * 16);
				if (strcmp(op, "CALLP") == 0) push(o, "x0"); else push(o, "w0");
			} else if (strcmp(op, "RET") == 0 || strcmp(op, "RETP") == 0) {
				if (strcmp(op, "RETP") == 0) pop(o, "x0"); else pop(o, "w0");
				fputs("\tmov\tsp,x29\n\tldp\tx29,x30,[sp],#16\n\tret\n", o);
			} else if (strcmp(op, "DROP") == 0) {
				fputs("\tadd\tsp,sp,#16\n", o);
			} else if (strcmp(op, "PRINT") == 0) {
				pop(o, "w0"); fputs("\tbl\t_tc_putint\n", o);
			} else if (strcmp(op, "PRINTU") == 0) {
				pop(o, "w0"); fputs("\tbl\t_tc_putuint\n", o);
			} else if (strcmp(op, "PRINTC") == 0) {
				pop(o, "w0"); fputs("\tbl\t_tc_putchar\n", o);
			} else if (strcmp(op, "GLOBAL") == 0 || strcmp(op, "GARRAY") == 0 || strcmp(op, "GINIT") == 0 || strcmp(op, "GINITD") == 0 || strcmp(op, "GINITQ") == 0 || strcmp(op, "GINITAT") == 0 || strcmp(op, "GINITADDR") == 0) {
				/* Static locals were handled by collectGlobals(); this occurrence in
				   the function body is a no-op. */
			} else {
				sprintf(msg, "IR line %d: unknown opcode %s", x->line, op);
				fatal(msg);
			}
		}
		fputs("\n", o);
	}

	{
		int gi, hasData = 0;
		for (gi = 0; gi < globalCount; gi++) {
			Global* g = &globals[gi];
			if (g->declOnly) continue; /* Defined in another file; no allocation here. */
			// Scalars and (since 2026-07-25) arrays without any GINIT use zerofill.
			// Real BSS needs only the total byte size, allowing arbitrarily large
			// zero-initialized arrays without one .byte/.long line per element.
			if (!g->isArray && g->initialValue == 0) {
				if (!g->isStatic) fprintf(o, "\t.globl\t_tc_g_%s\n", g->name);
				fprintf(o, "\t.zerofill\t__DATA,__bss,_tc_g_%s,%d,%d\n", g->name,
					globalElemSize(g) * g->length, globalAlignP2(g));
			} else if (g->isArray && !g->hasGinit) {
				if (!g->isStatic) fprintf(o, "\t.globl\t_tc_g_%s\n", g->name);
				fprintf(o, "\t.zerofill\t__DATA,__bss,_tc_g_%s,%d,%d\n", g->name,
					globalElemSize(g) * g->length, globalAlignP2(g));
			}
			hasData |= (g->isArray && g->hasGinit) || (!g->isArray && g->initialValue != 0);
		}
		if (hasData) {
			fputs("\t.section\t__DATA,__data\n\t.p2align\t2\n", o);
			for (gi = 0; gi < globalCount; gi++) {
				Global* g = &globals[gi];
				if (g->declOnly) continue;
				if ((g->isArray && g->hasGinit) || (!g->isArray && g->initialValue != 0)) {
					int e;
					if (g->isShort) fputs("\t.p2align\t1\n", o);
					else if (!g->isChar) fputs("\t.p2align\t2\n", o);
					if (g->isPointer || g->isDouble || g->isLongLong) fputs("\t.p2align\t3\n", o);
					if (!g->isStatic) fprintf(o, "\t.globl\t_tc_g_%s\n", g->name);
					fprintf(o, "_tc_g_%s:\n", g->name);
					if (!g->isArray) {
						fprintf(o, "\t.%s\t%d\n", g->isChar ? "byte" : g->isShort ? "short" : g->isPointer ? "quad" : "long", g->initialValue);
					} else {
						if (g->isDouble || g->isLongLong) {
							/* A double/long long is a 64-bit bit pattern here;
							   .quad stores it little-endian, exactly as ldr reads
							   it. The value is formed from the two halves (hi
							   first in init[]) only at this point -- the order in
							   memory is the target's business. For long long
							   deliberately the same line as for double: both are
							   just a raw 64-bit pattern here, .quad knows no type
							   interpretation. */
							for (e = 0; e < g->length; e++) {
								unsigned long long dhi = (unsigned long long)(unsigned int)g->init[2 * e];
								unsigned long long dlo = (unsigned long long)(unsigned int)g->init[2 * e + 1];
								fprintf(o, "\t.quad\t0x%016llx\n", (dhi << 32) | dlo);
							}
						} else
						for (e = 0; e < g->length; e++) {
							int ai;
							const char* sym = 0;
							for (ai = 0; ai < initAddrCount; ai++) {
								if (initAddrGidx[ai] == gi && initAddrIdx[ai] == e) { sym = initAddrSym[ai]; break; }
							}
							/* The address of another global -- the linker resolves
							   it, without the initialized-reference machinery
							   the 68k module format needs for it. */
							if (sym) fprintf(o, "\t.quad\t_tc_g_%s\n", sym);
							else fprintf(o, "\t.%s\t%d\n", g->isChar ? "byte" : g->isShort ? "short" : g->isPointer ? "quad" : "long", g->init[e]);
						}
					}
				}
			}
		}
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Command line entry: qirarm64 <input.ir> <output.s> [-part].
 * Parameter:   int argc                              argument count
 *              char* argv[]                          arguments
 * Return:      int                                   0 on success, 2 on a usage error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char* argv[]) {
	FILE* out;
	int i;
	if (argc < 3) {
		fprintf(stderr, "usage: %s <input.ir> <output.s> [-part]\n", argv[0]);
		fprintf(stderr, "  -part: this file is ONE PART of a multi-file program (no\n");
		fprintf(stderr, "         main of its own needed) -- for a real multi-file link\n");
		fprintf(stderr, "         with clang/ld against other -part modules.\n");
		return 2;
	}
	for (i = 3; i < argc; i++) {
		if (strcmp(argv[i], "-part") == 0) partMode = 1;
		else { fprintf(stderr, "unknown option: %s\n", argv[i]); return 2; }
	}
	readIR(argv[1]);
	collectGlobals();
	collectFunctions();
	out = fopen(argv[2], "w");
	if (!out) fatal("cannot write output");
	emit(out);
	fclose(out);
	return 0;
}
