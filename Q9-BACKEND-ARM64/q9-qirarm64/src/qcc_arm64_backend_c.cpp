/*-------------------------------------------------------------------------------------------------
 * File:        qcc_arm64_backend_c.cpp
 *
 * Description: qirarm64: ARM64 backend of the Q9 C compiler. Translates Q9 stack IR into ARM64
 *              assembly for either macOS/Darwin (-target=darwin, default, clang/ld + start.s) or
 *              Q9-OS ARM64 (-target=q9, x28-relative private process data per Q9 ARM64 ABI).
 *              Supports explicit CPU selection (-mcpu=cortex-a72 for Raspberry Pi 400, or
 *              apple-m1..apple-m6 / apple-silicon).
 *
 *              Memory architecture: two-pass streaming over the IR file with two chunked arenas:
 *              - permArena: globals, sparse initializers, function signatures, module metadata.
 *              - fnArena:   instructions and operand strings of ONE function at a time, reset on
 *                           every ENDFUNC.
 *              This eliminates the multi-megabyte static IR/init tables and keeps peak RAM under
 *              1 MB even for self-hosting inputs (>130,000 IR lines).
 *
 *              Written in plain C without STL, exceptions or std::string so that QCC itself can
 *              translate it.
 * Owner:       afoe / cla
 * Version:     0.74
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
 * 26-12-03| 0.60| Arena + 2-pass streaming, -mcpu/-target flags, full IR opcode parity     | agy
 *         |     | (bitfields, varargs, PUSHFN/CALLIND, CALLEXT, Q9SRC, MODHEADER), large   |
 *         |     | stack-frame offset safety                                                |
 * 26-12-03| 0.61| Compilable by QCC itself: CPU profiles as parallel arrays, no offsetof,  | ada
 *         |     | flat argsBuf, no unsigned long long, memcpy for struct assignment,       |
 *         |     | typedef after struct, casts for free/realloc (KNOWN_BUGS 16-23, 26)      |
 * 26-12-03| 0.62| push() stores a W register as its X register: no stale upper half when a | ada
 *         |     | slot is popped as 64 bits, e.g. a NULL compare (KNOWN_BUGS 25)           |
 * 26-12-05| 0.63| Q2P/P2Q (LP64 casts between long and pointers) as no-ops                 | cla
 * 26-12-05| 0.64| LP64 type signature on FUNC and calls: doubles in d0..d7, integers and   | cla
 *         |     | pointers in x0..x7, the rest on the stack; double results in d0          |
 * 26-12-05| 0.65| Structures by value after AAPCS64 (x/d registers, stack, x8 result       | cla
 *         |     | buffer); arrays of 8 bytes or more 8-byte aligned (MMU off: unaligned    |
 *         |     | 64-bit accesses fault)                                                   |
 * 26-12-05| 0.66| Scalar pointers initialized with an address go to .data (were null in    | cla
 *         |     | .bss); GINITADDR with byte offset and function targets                   |
 * 26-12-05| 0.67| Variadic functions after AAPCS64: q0..q7/x0..x7 save areas, va_list      | cla
 *         |     | block, VAARG from GR/VR area or stack                                    |
 * 26-12-05| 0.68| Fixed-width types instead of long (CODING_RULES 4; missed in Q9-QCC #59, | cla
 *         |     | which scanned only .c/.h)                                                |
 * 26-12-05| 0.69| Signed and unsigned char/short (KNOWN_BUGS 15): tags C (signed char) and | cla
 *         |     | H (unsigned short), h and C load sign-extended;                          |
 *         |     | LOADCS/LOADLHU/LOADGCS/LOADGHU, NARROWCS/NARROWHU                        |
 * 26-12-05| 0.70| float as a 4-byte type: tag f (ldr/str s, fcvt), LOADF/STOREF,           | cla
 *         |     | LOADGF/STOREGF, GINITF, FROUND; signature class f in s registers         |
 * 26-12-05| 0.71| Translatable by QCC again: tags C/H in isNumWord, no chained             | cla
 *         |     | assignments; global unsigned short no longer rejected                    |
 * 26-12-06| 0.72| Named structure parameters of variadic functions copied into the frame;  | cla
 *         |     | one va_list block per va_list variable                                   |
 * 26-12-08| 0.73| unsigned long long: QUDIV, QUMOD, QUSHR, QCMPU*, U2Q(UNDER), UQ2D, D2UQ     | ada
 * 26-12-08| 0.74| GINITADDRAT: pointer fields in the byte block of a global structure      | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define OP_LEN             24
#define LINE_LEN           512
#define MAX_ARGS           8
#define ARG_BUF_LEN        32  /* one k+nP expansion in argsBuf */
#define DISPATCH_SLOTS     8
#define ARENA_CHUNK_BYTES  32768
#define HASH_BUCKETS       1024

#define FUNC_ATTR_VARIADIC       1
#define FUNC_ATTR_CONV_MASK      6
#define FUNC_ATTR_CONV_INTERRUPT 2
#define FUNC_ATTR_CONV_TRAP      4
#define FUNC_ATTR_CONV_NAKED     6
#define FUNC_ATTR_DRIVER         8

/* POINTER SIZE OF THIS BACKEND: 8 bytes on AArch64.
   Sizes and offsets with a pointer part arrive from the frontend as "k+nP". */
#define QIR_PTR_SIZE 8

/* ================================================================ CPU & Target Profiles */

#define TARGET_DARWIN 0
#define TARGET_Q9     1

#define CPU_FEAT_LSE  1
#define CPU_FEAT_FP16 2
#define CPU_FEAT_PAC  4
#define CPU_FEAT_SME  8

/* CPU profiles as parallel arrays, one profile per index. QCC cannot yet compile an
   initialized array of structures (KNOWN_BUGS 16); keep the three arrays in step.
   Features (not used by the code generator yet): ARMv8.5-A and ARMv8.6-A profiles have
   CPU_FEAT_LSE | CPU_FEAT_FP16 | CPU_FEAT_PAC, ARMv9.2-A ones also CPU_FEAT_SME. A feature
   table needs plain numbers until QCC evaluates "|" in array initializers (KNOWN_BUGS 17). */
static const char* cpuNames[] = {
	"cortex-a72", "apple-silicon", "apple-m1", "apple-m2", "apple-m3", "apple-m4", "apple-m5",
	"apple-m6"
};
static const char* cpuArchs[] = {
	"armv8-a", "armv8.5-a", "armv8.5-a", "armv8.6-a", "armv8.6-a", "armv9.2-a", "armv9.2-a",
	"armv9.2-a"
};
static const char* cpuDescs[] = {
	"Raspberry Pi 400 / Cortex-A72 (ARMv8.0-A)",
	"Apple Silicon common baseline (M1-M6, ARMv8.5-A)",
	"Apple Silicon M1 (ARMv8.5-A)",
	"Apple Silicon M2 (ARMv8.6-A)",
	"Apple Silicon M3 (ARMv8.6-A)",
	"Apple Silicon M4 (ARMv9.2-A)",
	"Apple Silicon M5 (ARMv9.2-A)",
	"Apple Silicon M6 (ARMv9.2-A)"
};
#define CPU_PROFILE_COUNT ((int)(sizeof(cpuNames) / sizeof(cpuNames[0])))

static int targetMode = TARGET_DARWIN;
static int cpuProfileIdx = -1; /* resolved after CLI parsing */
static int partMode = 0;
static int showStats = 0;

/* ================================================================ Chunked Arena Allocator */

/* Struct first, typedef after: QCC cannot yet resolve a self-reference inside
   "typedef struct X { struct X *next; } X;" (KNOWN_BUGS 9). */
struct ArenaChunk {
	struct ArenaChunk* next;
	size_t cap;
	size_t used;
	unsigned char data[1];
};
typedef struct ArenaChunk ArenaChunk;
/* Bytes before the chunk data. sizeof covers offsetof(ArenaChunk, data) plus at most the
   tail padding; QCC has no offsetof yet (KNOWN_BUGS 18). */
#define ARENA_CHUNK_HEAD sizeof(ArenaChunk)

typedef struct {
	ArenaChunk* head;
	ArenaChunk* cur;
	size_t chunkSize;
	size_t allocBytes; /* total bytes obtained from malloc */
	size_t liveBytes;  /* currently used bytes */
	size_t peakBytes;  /* high-water mark of liveBytes */
} Arena;

static Arena permArena;
static Arena fnArena;

/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print an error message prefixed with the tool name and terminate with exit status
 *              1.
 * Parameter:   const char* msg                       message text
 * Return:      void                                  does not return
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char* msg) {
	fprintf(stderr, "qirarm64: %s\n", msg);
	exit(1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arenaInit
 * Description: Initialize a chunked arena with the given default chunk size.
 * Parameter:   Arena* a                              arena to initialize
 *              size_t chunkSize                      default payload size per chunk
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void arenaInit(Arena* a, size_t chunkSize) {
	a->head = NULL;
	a->cur = NULL;
	a->chunkSize = chunkSize;
	a->allocBytes = 0;
	a->liveBytes = 0;
	a->peakBytes = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arenaAlloc
 * Description: Allocate aligned bytes from a chunked arena. Reuses existing chunks after
 *              arenaReset() without calling malloc() again.
 * Parameter:   Arena* a                              arena
 *              size_t n                              number of bytes
 * Return:      void*                                 pointer to allocated memory
 *-------------------------------------------------------------------------------------------------*/
static void* arenaAlloc(Arena* a, size_t n) {
	size_t aligned = (n + 7u) & ~(size_t)7u;
	ArenaChunk* c = a->cur;
	if (aligned == 0) aligned = 8;

	/* Try current chunk or already-allocated subsequent chunks (after reset). */
	while (c != NULL && c->used + aligned > c->cap) {
		if (c->next != NULL) {
			c = c->next;
			c->used = 0;
			a->cur = c;
		} else {
			c = NULL;
		}
	}

	if (c == NULL) {
		size_t cap = a->chunkSize;
		ArenaChunk* fresh;
		if (aligned > cap) cap = aligned;
		fresh = (ArenaChunk*)malloc(ARENA_CHUNK_HEAD + cap);
		if (!fresh) fatal("out of memory in arenaAlloc");
		fresh->next = NULL;
		fresh->cap = cap;
		fresh->used = 0;
		a->allocBytes += ARENA_CHUNK_HEAD + cap;
		if (a->cur != NULL) {
			a->cur->next = fresh;
		} else {
			a->head = fresh;
		}
		a->cur = fresh;
		c = fresh;
	}

	{
		void* p = c->data + c->used;
		c->used += aligned;
		a->liveBytes += aligned;
		if (a->liveBytes > a->peakBytes) a->peakBytes = a->liveBytes;
		return p;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arenaStrdup
 * Description: Copy a NUL-terminated string into an arena.
 * Parameter:   Arena* a                              arena
 *              const char* s                         source string
 * Return:      char*                                 copy inside arena
 *-------------------------------------------------------------------------------------------------*/
static char* arenaStrdup(Arena* a, const char* s) {
	size_t len = strlen(s) + 1;
	char* p = (char*)arenaAlloc(a, len);
	memcpy(p, s, len);
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arenaReset
 * Description: Reset an arena to empty in O(1) while retaining its backing chunks for reuse.
 * Parameter:   Arena* a                              arena
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void arenaReset(Arena* a) {
	if (a->head != NULL) {
		a->cur = a->head;
		a->cur->used = 0;
	}
	a->liveBytes = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arenaFree
 * Description: Release all backing chunks of an arena.
 * Parameter:   Arena* a                              arena
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void arenaFree(Arena* a) {
	ArenaChunk* c = a->head;
	while (c != NULL) {
		ArenaChunk* next = c->next;
		free((char *)c);
		c = next;
	}
	a->head = NULL;
	a->cur = NULL;
	a->liveBytes = 0;
}

/* ================================================================ Data Structures */

typedef struct {
	char op[OP_LEN];
	const char* args[MAX_ARGS];
	int argc;
	int line;
} Instr;

typedef struct {
	const char* name;
	int nargs;
	int locals;
	int frameBytes;
	int declOnly;
	int isStatic;
	int isVariadic;
	int conv;     /* 0=std, 2=interrupt, 4=trap, 6=naked */
	int isDriver;
	int hashNext;
	/* LP64 type signature "R:A1A2..." (R return, Ai arguments: i int, q 64-bit int, p pointer,
	   d double), or NULL. With a signature double arguments and results use d0..d7. */
	const char* sig;
	int structArea; /* frame offset where the structure copies and result buffers start */
	int vaBlock;    /* frame offset (below x29) of the AAPCS64 va_list block, 0 if none */
} Function;

/* Variadic functions after AAPCS64: the prologue saves q0..q7 (VR area) and x0..x7 (GR area)
   right below the caller's stack arguments; va_list points to a 32-byte block
   { __stack, __gr_top, __vr_top, __gr_offs, __vr_offs } as clang uses it. */
#define VA_VR_BYTES     128
#define VA_GR_BYTES     64
#define VA_SAVE_BYTES   (VA_VR_BYTES + VA_GR_BYTES)
#define VA_VR_AREA      16                              /* x29 + 16: q0 */
#define VA_GR_AREA      (VA_VR_AREA + VA_VR_BYTES)     /* x29 + 144: x0 */
#define VA_STACK_AREA   (VA_GR_AREA + VA_GR_BYTES)     /* x29 + 208: caller stack */
#define VA_BLOCK_BYTES  32
#define VA_OFF_STACK    0
#define VA_OFF_GR_TOP   8
#define VA_OFF_VR_TOP   16
#define VA_OFF_GR_OFFS  24
#define VA_OFF_VR_OFFS  28
#define VA_GR_STEP      8
#define VA_VR_STEP      16

#define INIT_SCALAR 1 /* GINIT: element index + int value */
#define INIT_QUAD   2 /* GINITD/GINITQ: element index + hi/lo */
#define INIT_AT     3 /* GINITAT: byte offset + field size + value */
#define INIT_ADDR   4 /* GINITADDR: element index + target global symbol */
#define INIT_ADDRAT 5 /* GINITADDRAT: byte offset in a byte block + target symbol */

struct GInitNode {                   /* typedef after the struct (KNOWN_BUGS 9) */
	struct GInitNode* next;
	int kind;
	int idx;
	int val;
	unsigned int hi;
	unsigned int lo;
	int fsz;
	const char* sym;
};
typedef struct GInitNode GInitNode;

typedef struct {
	const char* name;
	int initialValue;
	int isChar;
	int isShort;
	int isPointer;
	int isDouble;
	int isLongLong;
	int isArray;
	int length;
	int hasGinit;
	int declOnly;
	int isStatic;
	int q9DataOff; /* byte offset from x28 in Q9-OS ABI mode */
	GInitNode* initHead;
	GInitNode* initTail;
	int hashNext;
} Global;

/* Dynamic tables (grow on demand; no hard static caps). */
static Function* funcs = NULL;
static int funcCount = 0;
static int funcCap = 0;
static int funcHash[HASH_BUCKETS];

static Global* globals = NULL;
static int globalCount = 0;
static int globalCap = 0;
static int globalHash[HASH_BUCKETS];

/* Single-function instruction buffer (reused per function in pass 2). */
static Instr* fnIr = NULL;
static int fnIrCount = 0;
static int fnIrCap = 0;
static int maxFnIrCount = 0;
static int32_t totalIrLines = 0;

/* Module header / dispatch metadata (MODHEADER, ENTRY, DISPATCHTAB). */
static int hasModHeader = 0;
static const char* modName = NULL;
static const char* modType = NULL;
static const char* modAttr = NULL;
static int modEdition = 0;
static int32_t modStack = 0;
static const char* modEntry = NULL;
static const char* dispatchTab[DISPATCH_SLOTS];
static int dispatchCount = 0;

/* ================================================================ Hash & Table Helpers */

static unsigned int hashStr(const char* s) {
	unsigned int h = 5381u;
	while (*s) {
		h = ((h << 5) + h) ^ (unsigned char)(*s++);
	}
	return h & (HASH_BUCKETS - 1);
}

static void initTables(void) {
	int i;
	for (i = 0; i < HASH_BUCKETS; i++) {
		funcHash[i] = -1;
		globalHash[i] = -1;
	}
}

static int findFunction(const char* name) {
	int idx = funcHash[hashStr(name)];
	while (idx >= 0) {
		if (strcmp(funcs[idx].name, name) == 0) return idx;
		idx = funcs[idx].hashNext;
	}
	return -1;
}

static int addFunction(const Function* src) {
	unsigned int b;
	int idx;
	if (funcCount >= funcCap) {
		int newCap = funcCap == 0 ? 64 : funcCap * 2;
		Function* p = (Function*)realloc((char *)funcs, (size_t)newCap * sizeof(Function));
		if (!p) fatal("out of memory growing funcs[]");
		funcs = p;
		funcCap = newCap;
	}
	idx = funcCount++;
	/* memcpy, not "funcs[idx] = *src": QCC compiles a struct assignment through a
	   pointer or index as a single int store (KNOWN_BUGS 22). */
	memcpy(&funcs[idx], src, sizeof(Function));
	b = hashStr(funcs[idx].name);
	funcs[idx].hashNext = funcHash[b];
	funcHash[b] = idx;
	return idx;
}

static int findGlobal(const char* name) {
	int idx = globalHash[hashStr(name)];
	while (idx >= 0) {
		if (strcmp(globals[idx].name, name) == 0) return idx;
		idx = globals[idx].hashNext;
	}
	return -1;
}

static int addGlobal(const char* name) {
	unsigned int b;
	int idx;
	if (globalCount >= globalCap) {
		int newCap = globalCap == 0 ? 64 : globalCap * 2;
		Global* p = (Global*)realloc((char *)globals, (size_t)newCap * sizeof(Global));
		if (!p) fatal("out of memory growing globals[]");
		globals = p;
		globalCap = newCap;
	}
	idx = globalCount++;
	memset(&globals[idx], 0, sizeof(Global));
	globals[idx].name = arenaStrdup(&permArena, name);
	b = hashStr(globals[idx].name);
	globals[idx].hashNext = globalHash[b];
	globalHash[b] = idx;
	return idx;
}

static void appendGlobalInit(Global* g, GInitNode* node) {
	node->next = NULL;
	if (g->initTail != NULL) {
		g->initTail->next = node;
	} else {
		g->initHead = node;
	}
	g->initTail = node;
	g->hasGinit = 1;
}

static Instr* pushFnInstr(void) {
	if (fnIrCount >= fnIrCap) {
		int newCap = fnIrCap == 0 ? 256 : fnIrCap * 2;
		Instr* p = (Instr*)realloc((char *)fnIr, (size_t)newCap * sizeof(Instr));
		if (!p) fatal("out of memory growing fnIr[]");
		fnIr = p;
		fnIrCap = newCap;
	}
	return &fnIr[fnIrCount++];
}

/* ================================================================ Type & Parsing Helpers */

static int isNumWord(const char* w) {
	return strcmp(w, "i") == 0 || strcmp(w, "u") == 0 || strcmp(w, "c") == 0 || strcmp(w, "b") == 0 ||
	       strcmp(w, "h") == 0 || strcmp(w, "p") == 0 || strcmp(w, "d") == 0 || strcmp(w, "q") == 0 ||
	       strcmp(w, "f") == 0 || strcmp(w, "C") == 0 || strcmp(w, "H") == 0;
}

/* float (tag f): stored with 4 bytes in IEEE single format; on the IR stack every floating
   value is a double (x register bit pattern). FLOAT_TO_X converts s16 to that form. */
#define FLOAT_FROM_X "\tfmov\td16,x0\n\tfcvt\ts16,d16\n"
#define FLOAT_TO_X   "\tfcvt\td16,s16\n\tfmov\tx0,d16\n"

/* Type tags of 1- and 2-byte values (KNOWN_BUGS 15): c char/unsigned char, C signed char,
   h short, H unsigned short, b bool. C and h are loaded sign-extended. */
static int isByteWord(const char* w) {
	return strcmp(w, "c") == 0 || strcmp(w, "C") == 0 || strcmp(w, "b") == 0;
}

static int isShortWord(const char* w) {
	return strcmp(w, "h") == 0 || strcmp(w, "H") == 0;
}

static int isSignedNarrow(const char* w) {
	return strcmp(w, "C") == 0 || strcmp(w, "h") == 0;
}

static int elemBytes(const char* w) {
	if (isByteWord(w)) return 1;
	if (isShortWord(w)) return 2;
	if (strcmp(w, "d") == 0) return 8;
	if (strcmp(w, "q") == 0) return 8;
	if (strcmp(w, "p") == 0) return 8;
	return 4;
}

static int globalElemSize(const Global* g) {
	if (g->isChar) return 1;
	if (g->isShort) return 2;
	if (g->isPointer) return 8;
	if (g->isDouble) return 8;
	if (g->isLongLong) return 8;
	return 4;
}

/* Arrays of at least this many bytes are aligned to it: they may hold a structure that is copied
   with 64-bit loads, and with the MMU off an unaligned 64-bit access faults. */
#define ARRAY_MIN_ALIGN 8

/*-------------------------------------------------------------------------------------------------
 * Function:    globalHasInit
 * Description: True if a global goes to .data: an array with initializers, a scalar with a
 *              non-zero value, or a scalar pointer initialized with an address (GINITADDR,
 *              e.g. static const char *s = "xyz") -- the latter used to land in .bss as null.
 * Parameter:   const Global* g                       global
 * Return:      int                                   1 if initialized
 *-------------------------------------------------------------------------------------------------*/
static int globalHasInit(const Global* g) {
	if (g->isArray) return g->hasGinit;
	return g->initialValue != 0 || g->hasGinit;
}

static int globalAlignP2(const Global* g) {
	int p2;
	if (g->isChar) p2 = 0;
	else if (g->isShort) p2 = 1;
	else if (g->isPointer || g->isDouble || g->isLongLong) p2 = 3;
	else p2 = 2;
	if (g->isArray && p2 < 3 && globalElemSize(g) * g->length >= ARRAY_MIN_ALIGN) p2 = 3;
	return p2;
}

static const char* elemSuffix(const char* w) {
	if (isByteWord(w)) return "b";
	if (isShortWord(w)) return "h";
	return "";
}

/* Suffix of a load: sign-extending for signed char and short. */
static const char* loadSuffix(const char* w) {
	if (isByteWord(w)) return isSignedNarrow(w) ? "sb" : "b";
	if (isShortWord(w)) return isSignedNarrow(w) ? "sh" : "h";
	return "";
}

/* Extension after a store that keeps the value (STOREIND/STOREIDX ...KEEP). */
static const char* keepExtend(const char* w) {
	if (isByteWord(w)) return isSignedNarrow(w) ? "sxtb" : "uxtb";
	if (isShortWord(w)) return isSignedNarrow(w) ? "sxth" : "uxth";
	return NULL;
}

static int number(const char* text, int line) {
	char* end;
	int32_t v;
	char msg[160];
	if (text == NULL || text[0] == '\0') { sprintf(msg, "IR line %d: number expected", line); fatal(msg); }
	v = (int32_t)strtol(text, &end, 10);
	if (*end != '\0') { sprintf(msg, "IR line %d: number expected", line); fatal(msg); }
	return (int)v;
}

static const char* resolvePtrExpr(const char* tok, char* buf) {
	int i = 0, k = 0, n = 0, digits = 0;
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
 * Function:    parseIRLine
 * Description: Parse one raw IR line into opcode and argument tokens (with k+nP resolution).
 *              Returns 0 for comments, blank lines or OK/FAIL status lines; 1 otherwise.
 * Parameter:   char* raw                             mutable line buffer
 *              int line                              1-based line number
 *              char* opOut                           receives opcode (size OP_LEN)
 *              const char** argsOut                  receives pointers to tokens (in raw or buf)
 *              char* argsBuf                         scratch buffer for k+nP expansions,
 *                                                    MAX_ARGS rows of ARG_BUF_LEN bytes (flat:
 *                                                    QCC has no 2-D array parameters, KNOWN_BUGS 19)
 *              int* argcOut                          receives argument count
 * Return:      int                                   1 if an instruction was parsed, 0 if skipped
 *-------------------------------------------------------------------------------------------------*/
static int parseIRLine(char* raw, int line, char* opOut, const char** argsOut,
                       char* argsBuf, int* argcOut) {
	char* tok;
	int argc = 0;
	(void)line;
	/* Special case: Q9SRC marker may be written as "; @Q9SRC file line" or "Q9SRC file line". */
	{
		char* p = raw;
		while (*p == ' ' || *p == '\t') p++;
		if (*p == '\0' || *p == '\r' || *p == '\n') return 0;
		if (*p == ';' || *p == '#') {
			char* q = p + 1;
			while (*q == ' ' || *q == '\t') q++;
			if (strncmp(q, "@Q9SRC", 6) == 0 && (q[6] == ' ' || q[6] == '\t')) {
				strcpy(opOut, "Q9SRC");
				tok = strtok(q + 6, " \t\r\n");
				while (tok != NULL && argc < MAX_ARGS) {
					argsOut[argc++] = tok;
					tok = strtok(NULL, " \t\r\n");
				}
				*argcOut = argc;
				return 1;
			}
			return 0;
		}
	}

	tok = strtok(raw, " \t\r\n");
	if (!tok) return 0;
	if (strcmp(tok, "OK") == 0 || strcmp(tok, "FAIL") == 0 || strcmp(tok, "SEMERR") == 0) return 0;
	strncpy(opOut, tok, OP_LEN - 1);
	opOut[OP_LEN - 1] = '\0';

	while ((tok = strtok(NULL, " \t\r\n")) != NULL) {
		if (argc < MAX_ARGS) {
			argsOut[argc] = resolvePtrExpr(tok, argsBuf + argc * ARG_BUF_LEN);
		}
		argc++;
	}
	*argcOut = argc;
	return 1;
}

/* ================================================================ Pass 1: Metadata & Globals */

/*-------------------------------------------------------------------------------------------------
 * Function:    pass1Collect
 * Description: First streaming pass over the IR file. Collects all globals, sparse initializers,
 *              function signatures, and module metadata into permArena without retaining any
 *              function body instructions.
 * Parameter:   const char* path                      IR file path
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void pass1Collect(const char* path) {
	FILE* fp;
	char raw[LINE_LEN];
	char op[OP_LEN];
	const char* args[MAX_ARGS];
	char argsBuf[MAX_ARGS * ARG_BUF_LEN];
	int argc;
	int line = 0;
	int open = 0;
	int seenFunc = 0;
	char msg[300];

	fp = fopen(path, "r");
	if (!fp) { sprintf(msg, "cannot read IR: %s", path); fatal(msg); }

	while (fgets(raw, sizeof(raw), fp)) {
		line++;
		if (!parseIRLine(raw, line, op, args, argsBuf, &argc)) continue;
		totalIrLines++;

		if (strcmp(op, "Q9SRC") == 0) {
			continue;
		} else if (strcmp(op, "GLOBAL") == 0) {
			int gi;
			if (argc < 1 || argc > 4) fatal("invalid GLOBAL");
			if (argc >= 3 && !isNumWord(args[2])) fatal("unknown global type");
			if (findGlobal(args[0]) >= 0) { sprintf(msg, "IR line %d: invalid GLOBAL", line); fatal(msg); }
			gi = addGlobal(args[0]);
			globals[gi].initialValue = argc >= 2 ? number(args[1], line) : 0;
			globals[gi].isChar = argc >= 3 && isByteWord(args[2]);
			globals[gi].isShort = argc >= 3 && isShortWord(args[2]);
			globals[gi].isPointer = argc >= 3 && strcmp(args[2], "p") == 0;
			globals[gi].isDouble = argc >= 3 && strcmp(args[2], "d") == 0;
			globals[gi].isLongLong = argc >= 3 && strcmp(args[2], "q") == 0;
			globals[gi].isArray = 0;
			globals[gi].length = 1;
			globals[gi].isStatic = argc >= 4 && number(args[3], line) != 0;
		} else if (strcmp(op, "GARRAY") == 0) {
			int gi, len;
			if ((argc != 3 && argc != 4) || !isNumWord(args[1])) fatal("invalid GARRAY");
			len = number(args[2], line);
			if (len <= 0) fatal("GARRAY length must be positive");
			if (findGlobal(args[0]) >= 0) { sprintf(msg, "IR line %d: invalid GLOBAL", line); fatal(msg); }
			gi = addGlobal(args[0]);
			globals[gi].isChar = isByteWord(args[1]);
			globals[gi].isShort = isShortWord(args[1]);
			globals[gi].isPointer = strcmp(args[1], "p") == 0;
			globals[gi].isDouble = strcmp(args[1], "d") == 0;
			globals[gi].isLongLong = strcmp(args[1], "q") == 0;
			globals[gi].isArray = 1;
			globals[gi].length = len;
			globals[gi].isStatic = argc >= 4 && number(args[3], line) != 0;
		} else if (strcmp(op, "GLOBALDECL") == 0) {
			int gi;
			if (argc != 2 && argc != 3) fatal("invalid GLOBALDECL");
			if (findGlobal(args[0]) >= 0) { sprintf(msg, "IR line %d: invalid GLOBAL", line); fatal(msg); }
			gi = addGlobal(args[0]);
			globals[gi].isChar = isByteWord(args[1]);
			globals[gi].isShort = isShortWord(args[1]);
			globals[gi].isPointer = strcmp(args[1], "p") == 0;
			globals[gi].isDouble = strcmp(args[1], "d") == 0;
			globals[gi].isLongLong = strcmp(args[1], "q") == 0;
			globals[gi].declOnly = 1;
			globals[gi].isStatic = argc >= 3 && number(args[2], line) != 0;
		} else if (strcmp(op, "GINIT") == 0) {
			int gi, idx;
			GInitNode* node;
			if (argc != 3) fatal("invalid GINIT");
			gi = findGlobal(args[0]);
			if (gi < 0 || !globals[gi].isArray) fatal("GINIT for unknown array");
			idx = number(args[1], line);
			if (idx < 0 || idx >= globals[gi].length) fatal("GINIT index outside the array");
			node = (GInitNode*)arenaAlloc(&permArena, sizeof(GInitNode));
			memset(node, 0, sizeof(GInitNode));
			node->kind = INIT_SCALAR;
			node->idx = idx;
			node->val = number(args[2], line);
			if (globals[gi].isChar) node->val &= 255;
			else if (globals[gi].isShort) node->val &= 65535;
			appendGlobalInit(&globals[gi], node);
		} else if (strcmp(op, "GINITF") == 0) {
			/* float initial value: one 32-bit IEEE single bit pattern */
			int gi, idx;
			GInitNode* node;
			if (argc != 3) fatal("invalid GINITF");
			gi = findGlobal(args[0]);
			if (gi < 0 || !globals[gi].isArray) fatal("GINITF for unknown array");
			idx = number(args[1], line);
			if (idx < 0 || idx >= globals[gi].length) fatal("GINITF index outside the array");
			node = (GInitNode*)arenaAlloc(&permArena, sizeof(GInitNode));
			memset(node, 0, sizeof(GInitNode));
			node->kind = INIT_SCALAR;
			node->idx = idx;
			node->val = (int32_t)(uint32_t)strtoul(args[2], NULL, 10);
			appendGlobalInit(&globals[gi], node);
		} else if (strcmp(op, "GINITD") == 0 || strcmp(op, "GINITQ") == 0) {
			int gi, idx;
			GInitNode* node;
			if (argc != 4) fatal("invalid GINITD/GINITQ");
			gi = findGlobal(args[0]);
			if (gi < 0 || !globals[gi].isArray) fatal("GINITD/GINITQ for unknown array");
			idx = number(args[1], line);
			if (idx < 0 || idx >= globals[gi].length) fatal("GINITD/GINITQ index outside the array");
			node = (GInitNode*)arenaAlloc(&permArena, sizeof(GInitNode));
			memset(node, 0, sizeof(GInitNode));
			node->kind = INIT_QUAD;
			node->idx = idx;
			node->hi = (unsigned int)strtoul(args[2], NULL, 10);
			node->lo = (unsigned int)strtoul(args[3], NULL, 10);
			appendGlobalInit(&globals[gi], node);
		} else if (strcmp(op, "GINITAT") == 0) {
			int gi, idxA, fsz;
			GInitNode* node;
			if (argc != 4) fatal("invalid GINITAT");
			gi = findGlobal(args[0]);
			if (gi < 0 || !globals[gi].isArray) fatal("GINITAT for unknown object");
			fsz = elemBytes(args[2]);
			idxA = number(args[1], line);
			if (idxA < 0 || idxA + fsz > globals[gi].length) fatal("GINITAT offset outside the object");
			node = (GInitNode*)arenaAlloc(&permArena, sizeof(GInitNode));
			memset(node, 0, sizeof(GInitNode));
			node->kind = INIT_AT;
			node->idx = idxA;
			node->fsz = fsz;
			node->val = number(args[3], line);
			appendGlobalInit(&globals[gi], node);
		} else if (strcmp(op, "GINITADDR") == 0 || strcmp(op, "GINITADDRAT") == 0) {
			/* GINITADDRAT (2026-12-08): a pointer field in the byte block of a structure,
			   idx is its byte offset; the eight bytes become one relocated .quad. */
			int gi, idx;
			int at = strcmp(op, "GINITADDRAT") == 0;
			GInitNode* node;
			if (argc != 3 && argc != 4) fatal("invalid GINITADDR");
			gi = findGlobal(args[0]);
			if (gi < 0) fatal("GINITADDR for unknown global variable");
			idx = number(args[1], line);
			if (at && (!globals[gi].isChar || idx < 0 || idx + 8 > globals[gi].length))
				fatal("GINITADDRAT offset outside the object");
			if (!at && (idx < 0 || (globals[gi].isArray && idx >= globals[gi].length)))
				fatal("GINITADDR index outside the array");
			node = (GInitNode*)arenaAlloc(&permArena, sizeof(GInitNode));
			memset(node, 0, sizeof(GInitNode));
			node->kind = at ? INIT_ADDRAT : INIT_ADDR;
			node->idx = idx;
			node->sym = arenaStrdup(&permArena, args[2]);
			node->val = argc == 4 ? number(args[3], line) : 0; /* byte offset into the target */
			appendGlobalInit(&globals[gi], node);
		} else if (strcmp(op, "MODHEADER") == 0) {
			int ai;
			hasModHeader = 1;
			for (ai = 0; ai < argc && ai < MAX_ARGS; ai++) {
				const char* a = args[ai];
				if (strncmp(a, "name=", 5) == 0) modName = arenaStrdup(&permArena, a + 5);
				else if (strncmp(a, "type=", 5) == 0) modType = arenaStrdup(&permArena, a + 5);
				else if (strncmp(a, "attr=", 5) == 0) modAttr = arenaStrdup(&permArena, a + 5);
				else if (strncmp(a, "edition=", 8) == 0) modEdition = (int)strtol(a + 8, NULL, 0);
				else if (strncmp(a, "stack=", 6) == 0) modStack = (int32_t)strtol(a + 6, NULL, 0);
			}
		} else if (strcmp(op, "ENTRY") == 0) {
			if (argc >= 1) modEntry = arenaStrdup(&permArena, args[0]);
		} else if (strcmp(op, "DISPATCHTAB") == 0) {
			int ai;
			dispatchCount = 0;
			for (ai = 0; ai < argc && ai < DISPATCH_SLOTS; ai++) {
				const char* eq = strchr(args[ai], '=');
				const char* sym = eq ? (eq + 1) : args[ai];
				dispatchTab[dispatchCount++] = arenaStrdup(&permArena, sym);
			}
			if (dispatchCount < 1) fatal("invalid DISPATCHTAB");
		} else if (strcmp(op, "FUNCDECL") == 0) {
			int existing;
			if (argc != 2 && argc != 3) fatal("invalid FUNCDECL");
			existing = findFunction(args[0]);
			if (existing < 0) {
				Function fn;
				memset(&fn, 0, sizeof(fn));
				fn.name = arenaStrdup(&permArena, args[0]);
				fn.nargs = number(args[1], line);
				fn.declOnly = 1;
				fn.isStatic = argc >= 3 && number(args[2], line) != 0;
				addFunction(&fn);
			}
		} else if (strcmp(op, "FUNC") == 0) {
			Function fn;
			int existing;
			if (open || argc < 2 || argc > 5) fatal("invalid FUNC");
			existing = findFunction(args[0]);
			if (existing >= 0 && !funcs[existing].declOnly) fatal("duplicate function");
			memset(&fn, 0, sizeof(fn));
			fn.name = existing >= 0 ? funcs[existing].name : arenaStrdup(&permArena, args[0]);
			fn.nargs = number(args[1], line);
			fn.isStatic = argc >= 3 && number(args[2], line) != 0;
			if (argc >= 4 && strchr(args[argc - 1], ':') != NULL) {
				fn.sig = arenaStrdup(&permArena, args[argc - 1]);
				argc--;
			}
			if (argc == 4) {
				const char* a = args[3];
				if (strcmp(a, "interrupt") == 0) fn.conv = FUNC_ATTR_CONV_INTERRUPT;
				else if (strcmp(a, "trap") == 0) fn.conv = FUNC_ATTR_CONV_TRAP;
				else if (strcmp(a, "naked") == 0) fn.conv = FUNC_ATTR_CONV_NAKED;
				else if (strcmp(a, "driver") == 0) fn.isDriver = 1;
				else {
					int attrs = number(a, line);
					if (attrs < 0 || attrs > 15) fatal("invalid FUNC attributes");
					fn.isVariadic = (attrs & FUNC_ATTR_VARIADIC) != 0;
					fn.conv = attrs & FUNC_ATTR_CONV_MASK;
					fn.isDriver = (attrs & FUNC_ATTR_DRIVER) != 0;
				}
			}
			if (existing >= 0) {
				int savedNext = funcs[existing].hashNext;
				memcpy(&funcs[existing], &fn, sizeof(Function));   /* KNOWN_BUGS 22 */
				funcs[existing].hashNext = savedNext;
			} else {
				addFunction(&fn);
			}
			open = 1;
			seenFunc = 1;
		} else if (strcmp(op, "ENDFUNC") == 0) {
			if (!open) fatal("ENDFUNC without FUNC");
			open = 0;
		} else if (!open) {
			sprintf(msg, "IR line %d: opcode %s outside a function", line, op);
			fatal(msg);
		}
	}
	fclose(fp);
	(void)seenFunc;
	if (open) fatal("incomplete IR (missing ENDFUNC)");
	if (funcCount == 0 && (!partMode || globalCount == 0)) fatal("incomplete IR");
}

/* ================================================================ Low-Level ARM64 Emission Helpers */

static int fitsSingleMov(unsigned int v) {
	return (v & 0xffffu) == 0 || (v >> 16) == 0 || (~v & 0xffffu) == 0 || (~v >> 16) == 0;
}

static void emitMovImm32(FILE* o, const char* wreg, unsigned int uv) {
	if (fitsSingleMov(uv)) {
		fprintf(o, "\tmov\t%s,#%u\n", wreg, uv);
	} else {
		fprintf(o, "\tmovz\t%s,#%u\n\tmovk\t%s,#%u,lsl #16\n", wreg, uv & 0xffffu, wreg, uv >> 16);
	}
}

static void emitSubSp(FILE* o, int bytes) {
	if (bytes <= 0) return;
	if (bytes <= 4095) {
		fprintf(o, "\tsub\tsp,sp,#%d\n", bytes);
	} else {
		emitMovImm32(o, "w10", (unsigned int)bytes);
		fputs("\tsub\tsp,sp,x10\n", o);
	}
}

static void emitAddSp(FILE* o, int bytes) {
	if (bytes <= 0) return;
	if (bytes <= 4095) {
		fprintf(o, "\tadd\tsp,sp,#%d\n", bytes);
	} else {
		emitMovImm32(o, "w10", (unsigned int)bytes);
		fputs("\tadd\tsp,sp,x10\n", o);
	}
}

/* Compute fp + off into xdst, safe for any signed offset (even > 4095). */
static void emitFpOffsetAddr(FILE* o, const char* xdst, int off) {
	if (off == 0) {
		fprintf(o, "\tmov\t%s,x29\n", xdst);
	} else if (off > 0 && off <= 4095) {
		fprintf(o, "\tadd\t%s,x29,#%d\n", xdst, off);
	} else if (off < 0 && -off <= 4095) {
		fprintf(o, "\tsub\t%s,x29,#%d\n", xdst, -off);
	} else if (off > 0) {
		emitMovImm32(o, "w10", (unsigned int)off);
		fprintf(o, "\tadd\t%s,x29,x10\n", xdst);
	} else {
		emitMovImm32(o, "w10", (unsigned int)(-off));
		fprintf(o, "\tsub\t%s,x29,x10\n", xdst);
	}
}

#define AAPCS_ARG_REGS 8
/* Signature classes of structures (see tcSigClass in qcc.lextab): 'A' up to 8 bytes (one x
   register), 'B' up to 16 bytes (two), 'E'..'H' HFA of 1..4 doubles (d registers); a return class
   'M<size>' is a structure returned in memory through x8. The IR holds the structure address. */
static int sigXRegs(char c) { return c == 'B' ? 2 : (c == 'A' || c == 'i' || c == 'q' || c == 'p') ? 1 : 0; }
static int sigDRegs(char c) { return (c == 'd' || c == 'f') ? 1 : (c >= 'E' && c <= 'H') ? c - 'E' + 1 : 0; }
static int sigIsStruct(char c) { return c == 'A' || c == 'B' || (c >= 'E' && c <= 'H'); }
/* Bytes of a structure class in registers or on the stack (multiple of 8). */
static int sigStructBytes(char c) { return c == 'A' ? 8 : c == 'B' ? 16 : (c >= 'E' && c <= 'H') ? 8 * (c - 'E' + 1) : 8; }
/* Frame bytes of a structure copy, rounded to the 16-byte frame granule. */
#define FRAME_ROUND16(n) (((n) + 15) & ~15)

/*-------------------------------------------------------------------------------------------------
 * Function:    variadicNamedRegs
 * Description: Count the GR and VR registers and the stack bytes used by the first n named
 *              parameters of a variadic function (classes from its signature; without one every
 *              parameter is an integer).
 * Parameter:   const Function* f                     function
 *              int n                                 number of named parameters to count
 *              int* gr, int* vr, int* stack          results
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void variadicNamedRegs(const Function* f, int n, int* gr, int* vr, int* stack) {
	const char* cls = f->sig != NULL ? strchr(f->sig, ':') + 1 : NULL;
	int i;
	*gr = 0; /* one store per line: QCC does not chain assignments through pointers */
	*vr = 0;
	*stack = 0;
	for (i = 0; i < n; i++) {
		char c = (cls != NULL && cls[i] != '\0') ? cls[i] : 'i';
		if (sigIsStruct(c)) {
			/* AAPCS64 composite: all of its registers or none; on the stack the register
			   class is closed for the following arguments (NGRN/NSRN = 8). */
			int dr = sigDRegs(c);
			int xr = sigXRegs(c);
			if (dr > 0 && *vr + dr <= AAPCS_ARG_REGS) *vr += dr;
			else if (xr > 0 && *gr + xr <= AAPCS_ARG_REGS) *gr += xr;
			else {
				if (dr > 0) *vr = AAPCS_ARG_REGS;
				else *gr = AAPCS_ARG_REGS;
				*stack += sigStructBytes(c);
			}
		}
		else if (c == 'd' || c == 'f') { if (*vr < AAPCS_ARG_REGS) (*vr)++; else *stack += 8; }
		else { if (*gr < AAPCS_ARG_REGS) (*gr)++; else *stack += 8; }
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    variadicStructSlot
 * Description: Frame offset (below x29) of the address slot of the named structure parameter n
 *              of a variadic function. The structure area holds, per structure parameter in
 *              order, a 16-byte address slot followed by the 16-byte rounded copy.
 * Parameter:   const Function* f                     variadic function with a signature
 *              int n                                 parameter number
 * Return:      int                                   positive offset below x29
 *-------------------------------------------------------------------------------------------------*/
static int variadicStructSlot(const Function* f, int n) {
	const char* cls = strchr(f->sig, ':') + 1;
	int i;
	int off = f->structArea;
	for (i = 0; i < n && cls[i] != '\0'; i++)
		if (sigIsStruct(cls[i])) off += 16 + FRAME_ROUND16(sigStructBytes(cls[i]));
	return off + 16;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    variadicParamIsStruct
 * Description: True if the named parameter n of a variadic function is a structure passed by
 *              value (signature class A, B or E..H).
 * Parameter:   const Function* f                     variadic function
 *              int n                                 parameter number
 * Return:      int                                   1 if true, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int variadicParamIsStruct(const Function* f, int n) {
	const char* cls;
	if (f->sig == NULL) return 0;
	cls = strchr(f->sig, ':') + 1;
	if (n < 0 || n >= (int)strlen(cls)) return 0;
	return sigIsStruct(cls[n]);
}

/* Frame offset of named parameter n of a variadic function (in the save areas or the stack). */
static int variadicParamOffset(const Function* f, int n) {
	const char* cls = f->sig != NULL ? strchr(f->sig, ':') + 1 : NULL;
	char c = (cls != NULL && cls[n] != '\0') ? cls[n] : 'i';
	int gr, vr, stack;
	variadicNamedRegs(f, n, &gr, &vr, &stack);
	if ((c == 'd' || c == 'f') && vr < 8) return VA_VR_AREA + VA_VR_STEP * vr;
	if (c != 'd' && c != 'f' && gr < 8) return VA_GR_AREA + VA_GR_STEP * gr;
	return VA_STACK_AREA + stack;
}

static int vaLabelSerial = 0; /* unique suffix for the local labels of VAARG */

static int paramSaveBytes(const Function* f) {
	if (f->isVariadic) return 0; /* x0..x7 saved contiguously above [x29,#16] */
	if (f->sig != NULL) return f->nargs * 16; /* every parameter copied into its own slot */
	{
		int savedRegs = f->nargs < 8 ? f->nargs : 8;
		return savedRegs * 16;
	}
}

static int slotByteOffset(int n, const Function* f, int line) {
	char msg[200];
	if (n < 0 || n >= f->nargs + f->locals) {
		sprintf(msg, "IR line %d: slot outside the frame", line);
		fatal(msg);
	}
	if (n < f->nargs) {
		/* Standard AAPCS64 (aarch64-none-elf):
		   - Variadic functions save x0..x7 contiguously right below caller stack args,
		     so every parameter n (0..infinity) lies at [x29, #16 + 8*n].
		   - Non-variadic functions save x0..x(min(nargs,8)-1) below x29 and read
		     args >= 8 from [x29, #16 + 8*(n-8)]. */
		if (f->isVariadic) {
			/* A structure parameter is reached through its address slot (see the prologue). */
			if (variadicParamIsStruct(f, n)) return -variadicStructSlot(f, n);
			return variadicParamOffset(f, n);
		}
		if (f->sig != NULL) return -16 * (n + 1);
		if (n >= 8) return 16 + 8 * (n - 8);
		return -16 * (n + 1);
	}
	return -(paramSaveBytes(f) + 16 * (n - f->nargs + 1));
}

/* Safe load/store from [x29, #off] supporting arbitrary frame sizes. */
static void emitLoadFpSlot(FILE* o, const char* opSuffix, const char* reg, int off) {
	if (off >= -256 && off <= 255) {
		fprintf(o, "\tldur%s\t%s,[x29,#%d]\n", opSuffix, reg, off);
	} else if (off >= 0 && off <= 16380) {
		fprintf(o, "\tldr%s\t%s,[x29,#%d]\n", opSuffix, reg, off);
	} else {
		emitFpOffsetAddr(o, "x11", off);
		fprintf(o, "\tldr%s\t%s,[x11]\n", opSuffix, reg);
	}
}

static void emitStoreFpSlot(FILE* o, const char* opSuffix, const char* reg, int off) {
	if (off >= -256 && off <= 255) {
		fprintf(o, "\tstur%s\t%s,[x29,#%d]\n", opSuffix, reg, off);
	} else if (off >= 0 && off <= 16380) {
		fprintf(o, "\tstr%s\t%s,[x29,#%d]\n", opSuffix, reg, off);
	} else {
		emitFpOffsetAddr(o, "x11", off);
		fprintf(o, "\tstr%s\t%s,[x11]\n", opSuffix, reg);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    push
 * Description: Push a register onto the 16-byte stack slot. A W register is stored as its X
 *              register: every write to a W register clears the upper half, so the slot holds the
 *              zero-extended value and a later 64-bit pop (pointer compare, int to pointer) does
 *              not see stale stack bytes (KNOWN_BUGS 25). A 32-bit pop reads the same low half.
 * Parameter:   FILE* o                               output
 *              const char* reg                       register name (w*, x*, s*, d*)
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void push(FILE* o, const char* reg) {
	if (reg[0] == 'w') fprintf(o, "\tstr\tx%s,[sp,#-16]!\n", reg + 1);
	else fprintf(o, "\tstr\t%s,[sp,#-16]!\n", reg);
}

static void pop(FILE* o, const char* reg) {
	fprintf(o, "\tldr\t%s,[sp]\n\tadd\tsp,sp,#16\n", reg);
}

static const char* symPrefix(void) {
	return targetMode == TARGET_DARWIN ? "_" : "";
}

static const char* funcSymPrefix(void) {
	return targetMode == TARGET_DARWIN ? "_tc_" : "";
}

static void formatGlobalSym(char* out, const Global* g) {
	if (targetMode == TARGET_DARWIN) {
		sprintf(out, "_tc_g_%s", g->name);
	} else if (g->isStatic) {
		sprintf(out, "tc_g_%s", g->name);
	} else {
		sprintf(out, "%s", g->name);
	}
}

/* Emit address of a global variable into xreg (Darwin Mach-O PAGE/PAGEOFF vs. Q9 x28-relative). */
static void emitGlobalAddr(FILE* o, const char* xreg, int gi) {
	const Global* g = &globals[gi];
	char gsym[128];
	formatGlobalSym(gsym, g);
	if (targetMode == TARGET_DARWIN) {
		fprintf(o, "\tadrp\t%s,%s@PAGE\n\tadd\t%s,%s,%s@PAGEOFF\n",
			xreg, gsym, xreg, xreg, gsym);
	} else {
		/* Q9-OS ARM64 ABI: emit ADRP + ADD :lo12: for ALL globals (local and external)
		   so the linker (qlarm64) resolves the true merged x28-relative page & offset
		   across all object files and libraries (rewriting ADRP to ADD Xd,X28,#page,LSL #12). */
		fprintf(o, "\tadrp\t%s,%s\n\tadd\t%s,%s,:lo12:%s\n",
			xreg, gsym, xreg, xreg, gsym);
	}
}

static void emitCodeSymAddr(FILE* o, const char* xreg, const char* fullSym) {
	if (targetMode == TARGET_DARWIN) {
		fprintf(o, "\tadrp\t%s,%s@PAGE\n\tadd\t%s,%s,%s@PAGEOFF\n",
			xreg, fullSym, xreg, xreg, fullSym);
	} else {
		fprintf(o, "\tadrp\t%s,%s\n\tadd\t%s,%s,:lo12:%s\n",
			xreg, fullSym, xreg, xreg, fullSym);
	}
}

static const char* scaleSuffix(const char* typeWord) {
	if (isByteWord(typeWord)) return "\n";
	if (isShortWord(typeWord)) return " #1\n";
	if (strcmp(typeWord, "p") == 0) return " #3\n";
	if (strcmp(typeWord, "d") == 0) return " #3\n";
	if (strcmp(typeWord, "q") == 0) return " #3\n";
	return " #2\n";
}

/* ================================================================ Frame & Array Layout (Per Function) */

static const char* findSig(const Instr* x);
static int sigParamAreaBytes(const Function* f);
static int sigRetNeedsBuf(const char* sig);
static int sigBufBytes(const char* sig);

/*-------------------------------------------------------------------------------------------------
 * Function:    larrayEnd
 * Description: Place a local array below the frame offset 'offset' (bytes below x29) and return
 *              the new offset, which is also the array's start (x29 - result). Arrays of at least
 *              ARRAY_MIN_ALIGN bytes start 8-byte aligned, smaller ones at their element size.
 * Parameter:   int offset                            current offset below x29
 *              int size                              array size in bytes
 *              int align                             element size
 * Return:      int                                   offset of the array start
 *-------------------------------------------------------------------------------------------------*/
static int larrayEnd(int offset, int size, int align) {
	if (size >= ARRAY_MIN_ALIGN) return (offset + size + ARRAY_MIN_ALIGN - 1) & ~(ARRAY_MIN_ALIGN - 1);
	offset = (offset + align - 1) & ~(align - 1);
	return offset + size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    vaListIndex
 * Description: Number the distinct va_list slots of the current function in the order of their
 *              first VASTART; each gets its own va_list block.
 * Parameter:   int slot                              slot to look up, -1 for none
 *              int* total                            result: number of distinct va_list slots
 * Return:      int                                   index of slot, -1 if it has no VASTART
 *-------------------------------------------------------------------------------------------------*/
static int vaListIndex(int slot, int* total) {
	int k;
	int j;
	int idx = -1;
	int n = 0;
	for (k = 0; k < fnIrCount; k++) {
		int s;
		int first = 1;
		if (strcmp(fnIr[k].op, "VASTART") != 0 || fnIr[k].argc < 1) continue;
		s = number(fnIr[k].args[0], fnIr[k].line);
		for (j = 0; j < k && first; j++)
			if (strcmp(fnIr[j].op, "VASTART") == 0 && fnIr[j].argc >= 1 &&
			    number(fnIr[j].args[0], fnIr[j].line) == s) first = 0;
		if (!first) continue;
		if (s == slot) idx = n;
		n++;
	}
	*total = n;
	return idx;
}

static void computeFunctionFrame(Function* f) {
	int top = f->nargs - 1;
	int k, bytes;
	for (k = 0; k < fnIrCount; k++) {
		Instr* x = &fnIr[k];
		if ((strcmp(x->op, "LOADL") == 0 || strcmp(x->op, "STOREL") == 0 ||
		     strcmp(x->op, "LOADC") == 0 || strcmp(x->op, "STOREC") == 0 ||
		     strcmp(x->op, "LOADCS") == 0 || strcmp(x->op, "STORECS") == 0 ||
		     strcmp(x->op, "LOADLH") == 0 || strcmp(x->op, "STORELH") == 0 ||
		     strcmp(x->op, "LOADLHU") == 0 || strcmp(x->op, "STORELHU") == 0 ||
		     strcmp(x->op, "LOADP") == 0 || strcmp(x->op, "STOREP") == 0 ||
		     strcmp(x->op, "ADDRL") == 0 || strcmp(x->op, "LARRAY") == 0 ||
		     strcmp(x->op, "VASTART") == 0 || strcmp(x->op, "VAARG") == 0) && x->argc > 0) {
			int v = number(x->args[0], x->line);
			if (v > top) top = v;
		}
	}
	f->locals = top >= f->nargs ? top - f->nargs + 1 : 0;
	bytes = paramSaveBytes(f) + f->locals * 16;
	for (k = 0; k < fnIrCount; k++) {
		if (strcmp(fnIr[k].op, "LARRAY") == 0) {
			Instr* x = &fnIr[k];
			int len, align;
			if (x->argc != 3 || !isNumWord(x->args[1])) fatal("invalid LARRAY");
			len = number(x->args[2], x->line);
			if (len <= 0) fatal("LARRAY length must be positive");
			align = elemBytes(x->args[1]);
			bytes = larrayEnd(bytes, len * align, align);
		}
	}
	bytes = (bytes + 15) & ~15;
	f->vaBlock = 0;
	if (f->isVariadic) {
		/* one block per va_list variable: two lists started independently must not share
		   their cursors */
		int vaLists = 0;
		(void)vaListIndex(-1, &vaLists);
		if (vaLists > 0) { bytes += vaLists * VA_BLOCK_BYTES; f->vaBlock = bytes; }
	}
	f->structArea = bytes;
	bytes += sigParamAreaBytes(f);
	for (k = 0; k < fnIrCount; k++) {
		const char* sg = findSig(&fnIr[k]);
		if (sg != NULL && strncmp(fnIr[k].op, "CALL", 4) == 0 && sigRetNeedsBuf(sg)) bytes += sigBufBytes(sg);
	}
	f->frameBytes = (bytes + 15) & ~15;
}

static int arrayOffset(const Function* f, int wanted, int* isChar, int line) {
	int offset = paramSaveBytes(f) + f->locals * 16;
	int k;
	char msg[200];
	for (k = 0; k < fnIrCount; k++) {
		if (strcmp(fnIr[k].op, "LARRAY") == 0) {
			Instr* x = &fnIr[k];
			int slotN, len, align;
			if (x->argc != 3) fatal("invalid LARRAY");
			slotN = number(x->args[0], x->line);
			len = number(x->args[2], x->line);
			align = elemBytes(x->args[1]);
			offset = larrayEnd(offset, len * align, align);
			if (slotN == wanted) { *isChar = isByteWord(x->args[1]); return offset; }
		}
	}
	sprintf(msg, "IR line %d: unknown local array", line);
	fatal(msg);
	return 0;
}

/* ================================================================ Function Code Emission */

#define CALL_RET_INT    0
#define CALL_RET_PTR    1
#define CALL_RET_DOUBLE 2
#define CALL_RET_FLOAT  3

/* Bytes of a frame buffer for the class (16-byte aligned). */
static int sigBufBytes(const char* sig) {
	if (sig[0] == 'M') return (atoi(sig + 1) + 15) & ~15;
	return (sigStructBytes(sig[0]) + 15) & ~15;
}
static int sigRetNeedsBuf(const char* sig) { return sig[0] == 'M' || sigIsStruct(sig[0]); }
/* Frame bytes at f->structArea for the x8 save slot (memory return) and the copies of
   structure parameters; the result buffers of calls follow behind them. */
static int sigParamAreaBytes(const Function* f) {
	const char* cls;
	int bytes = 0;
	if (f->sig == NULL) return 0;
	if (f->isVariadic) {
		/* address slot and copy of every named structure parameter (variadicStructSlot) */
		for (cls = strchr(f->sig, ':') + 1; *cls; cls++)
			if (sigIsStruct(*cls)) bytes += 16 + FRAME_ROUND16(sigStructBytes(*cls));
		return bytes;
	}
	if (f->sig[0] == 'M') bytes += 16;
	for (cls = strchr(f->sig, ':') + 1; *cls; cls++)
		if (sigIsStruct(*cls)) bytes += (sigStructBytes(*cls) + 15) & ~15;
	return bytes;
}
/* Frame offset (below x29) of the result buffer of the next call that returns a structure, in
   the same order as computeFunctionFrame reserved them; 0 for every other call. */
static int nextCallBuf(const Instr* x, int* cursor) {
	const char* sg = findSig(x);
	if (sg == NULL || !sigRetNeedsBuf(sg)) return 0;
	*cursor += sigBufBytes(sg);
	return *cursor;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    findSig
 * Description: Return the LP64 type signature of an IR instruction: the operand that contains ':'.
 * Parameter:   const Instr* x                        instruction
 * Return:      const char*                           signature, NULL if there is none
 *-------------------------------------------------------------------------------------------------*/
static const char* findSig(const Instr* x) {
	int i;
	for (i = 0; i < x->argc && i < MAX_ARGS; i++) if (strchr(x->args[i], ':') != NULL) return x->args[i];
	return NULL;
}

/* Number of AAPCS64 argument registers of each class (x0..x7, d0..d7). */

/*-------------------------------------------------------------------------------------------------
 * Function:    emitSigCall
 * Description: AAPCS64 call with a type signature: integers and pointers go to x0..x7, doubles to
 *              d0..d7, the rest in argument order to 8-byte stack slots. The IR arguments lie in
 *              16-byte slots, the last argument on top.
 * Parameter:   FILE* o                               output file
 *              const char* fullSymOrNull             callee symbol, NULL for an indirect call
 *              int n                                 number of arguments
 *              const char* sig                       signature "R:A1A2..."
 * Return:      int                                   return kind (CALL_RET_*)
 *-------------------------------------------------------------------------------------------------*/
static int emitSigCall(FILE* o, const char* fullSymOrNull, int n, const char* sig, int bufOff) {
	const char* cls = strchr(sig, ':') + 1;
	int ngrn = 0, nsrn = 0, nstack = 0, ai, j, stackPad;
	/* Pass 1: stack bytes. A structure that does not fit into the remaining registers goes to
	   the stack as a whole, and its register class counts as used up (AAPCS64 C.11, C.3). */
	for (ai = 0; ai < n; ai++) {
		int xr = sigXRegs(cls[ai]), dr = sigDRegs(cls[ai]);
		if (dr > 0 && nsrn + dr <= AAPCS_ARG_REGS) nsrn += dr;
		else if (xr > 0 && ngrn + xr <= AAPCS_ARG_REGS) ngrn += xr;
		else { if (dr > 0) nsrn = AAPCS_ARG_REGS; else ngrn = AAPCS_ARG_REGS; nstack += sigStructBytes(cls[ai]); }
	}
	stackPad = (nstack + 15) & ~15;
	if (fullSymOrNull == NULL) {
		int ptrOff = n * 16;
		if (ptrOff <= 32760) fprintf(o, "\tldr\tx12,[sp,#%d]\n", ptrOff);
		else { emitMovImm32(o, "w10", (unsigned int)ptrOff); fputs("\tldr\tx12,[sp,x10]\n", o); }
	}
	emitSubSp(o, stackPad);
	ngrn = 0;
	nsrn = 0;
	nstack = 0;
	for (ai = 0; ai < n; ai++) {
		char c = cls[ai];
		int off = stackPad + (n - 1 - ai) * 16;
		int xr = sigXRegs(c), dr = sigDRegs(c);
		if (dr > 0 && nsrn + dr <= AAPCS_ARG_REGS) {
			if (c == 'd') fprintf(o, "\tldr\td%d,[sp,#%d]\n", nsrn++, off);
			else if (c == 'f') { fprintf(o, "\tldr\td%d,[sp,#%d]\n\tfcvt\ts%d,d%d\n", nsrn, off, nsrn, nsrn); nsrn++; }
			else {
				fprintf(o, "\tldr\tx9,[sp,#%d]\n", off);
				for (j = 0; j < dr; j++) fprintf(o, "\tldr\td%d,[x9,#%d]\n", nsrn++, 8 * j);
			}
		} else if (xr > 0 && ngrn + xr <= AAPCS_ARG_REGS) {
			if (!sigIsStruct(c)) fprintf(o, "\tldr\tx%d,[sp,#%d]\n", ngrn++, off);
			else {
				fprintf(o, "\tldr\tx9,[sp,#%d]\n", off);
				for (j = 0; j < xr; j++) fprintf(o, "\tldr\tx%d,[x9,#%d]\n", ngrn++, 8 * j);
			}
		} else {
			if (dr > 0) nsrn = AAPCS_ARG_REGS; else ngrn = AAPCS_ARG_REGS;
			fprintf(o, "\tldr\tx9,[sp,#%d]\n", off);
			if (c == 'f') {
				/* float on the stack: an 8-byte slot holding the single in its low 4 bytes */
				fprintf(o, "\tfmov\td16,x9\n\tfcvt\ts16,d16\n\tstr\ts16,[sp,#%d]\n", nstack);
				nstack += 8;
			} else if (!sigIsStruct(c)) { fprintf(o, "\tstr\tx9,[sp,#%d]\n", nstack); nstack += 8; }
			else for (j = 0; j < sigStructBytes(c); j += 8) {
				fprintf(o, "\tldr\tx11,[x9,#%d]\n\tstr\tx11,[sp,#%d]\n", j, nstack);
				nstack += 8;
			}
		}
	}
	if (sig[0] == 'M') emitFpOffsetAddr(o, "x8", -bufOff);
	if (fullSymOrNull == NULL) fputs("\tblr\tx12\n", o);
	else fprintf(o, "\tbl\t%s\n", fullSymOrNull);
	emitAddSp(o, stackPad + (n + (fullSymOrNull == NULL ? 1 : 0)) * 16);
	if (sigRetNeedsBuf(sig)) {
		/* Store the returned structure into this call's frame buffer and push its address. */
		char c = sig[0];
		if (c >= 'E' && c <= 'H') {
			for (j = 0; j < sigDRegs(c); j++) {
				char reg[8]; sprintf(reg, "d%d", j);
				emitStoreFpSlot(o, "", reg, -bufOff + 8 * j);
			}
		} else if (c != 'M') {
			emitStoreFpSlot(o, "", "x0", -bufOff);
			if (c == 'B') emitStoreFpSlot(o, "", "x1", -bufOff + 8);
		}
		emitFpOffsetAddr(o, "x0", -bufOff);
		return CALL_RET_PTR;
	}
	if (sig[0] == 'f') return CALL_RET_FLOAT;
	return sig[0] == 'd' ? CALL_RET_DOUBLE : (sig[0] == 'p' || sig[0] == 'q') ? CALL_RET_PTR : CALL_RET_INT;
}

/* Unified Standard AAPCS64 call emitter (used for CALL, CALLP, CALLIND, CALLINDP, CALLEXT*). */
static void emitAapcsCall(FILE* o, const char* fullSymOrNull, int n, int retKind, const char* sig, int bufOff) {
	int isIndirect = (fullSymOrNull == NULL);
	int ai;
	int stackArgs = n > 8 ? (n - 8) : 0;
	int stackPad = ((stackArgs * 8) + 15) & ~15;
	if (sig != NULL && (int)strlen(strchr(sig, ':') + 1) == n) {
		retKind = emitSigCall(o, fullSymOrNull, n, sig, bufOff);
		if (retKind == CALL_RET_DOUBLE) { fputs("\tfmov\tx0,d0\n", o); push(o, "x0"); }
		else if (retKind == CALL_RET_FLOAT) { fputs("\tfcvt\td0,s0\n\tfmov\tx0,d0\n", o); push(o, "x0"); }
		else if (retKind == CALL_RET_PTR) push(o, "x0");
		else push(o, "w0");
		return;
	}

	if (isIndirect) {
		int ptrOff = n * 16;
		if (ptrOff <= 32760) {
			fprintf(o, "\tldr\tx12,[sp,#%d]\n", ptrOff);
		} else {
			emitMovImm32(o, "w10", (unsigned int)ptrOff);
			fputs("\tldr\tx12,[sp,x10]\n", o);
		}
	}
	/* Load arguments 0..min(n,8)-1 into x0..x7 (preserving 64-bit pointer/long long/double bits). */
	for (ai = 0; ai < n && ai < 8; ai++) {
		int argOff = (n - 1 - ai) * 16;
		fprintf(o, "\tldr\tx%d,[sp,#%d]\n", ai, argOff);
	}
	if (stackArgs > 0) {
		/* Copy arguments 8..n-1 into 8-byte AAPCS64 slots at [sp,#0..]. */
		emitSubSp(o, stackPad);
		for (ai = 8; ai < n; ai++) {
			int srcOff = stackPad + (n - 1 - ai) * 16;
			int dstOff = (ai - 8) * 8;
			fprintf(o, "\tldr\tx9,[sp,#%d]\n\tstr\tx9,[sp,#%d]\n", srcOff, dstOff);
		}
	}
	if (isIndirect) {
		fputs("\tblr\tx12\n", o);
	} else {
		fprintf(o, "\tbl\t%s\n", fullSymOrNull);
	}
	emitAddSp(o, stackPad + (n + (isIndirect ? 1 : 0)) * 16);
	if (retKind == CALL_RET_DOUBLE) {
		fputs("\tfmov\tx0,d0\n", o);
		push(o, "x0");
	} else if (retKind == CALL_RET_PTR) {
		push(o, "x0");
	} else {
		push(o, "w0");
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitVariadicStructParams
 * Description: Prologue part of a variadic function: copy every named structure parameter that
 *              arrived in registers into its frame copy and store the copy's address into the
 *              parameter's address slot; a structure on the stack is used in place. Runs before
 *              any argument register is changed; the register counting is the one of
 *              variadicNamedRegs, so va_start sees the same NGRN/NSRN.
 * Parameter:   FILE* o                               output file
 *              const Function* f                     variadic function with a signature
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitVariadicStructParams(FILE* o, const Function* f) {
	const char* cls = strchr(f->sig, ':') + 1;
	int ai;
	int j;
	for (ai = 0; ai < f->nargs && cls[ai] != '\0'; ai++) {
		char regName[8];
		char c = cls[ai];
		int gr, vr, stack, slot, copyOff;
		int xr = sigXRegs(c);
		int dr = sigDRegs(c);
		if (!sigIsStruct(c)) continue;
		variadicNamedRegs(f, ai, &gr, &vr, &stack);
		slot = variadicStructSlot(f, ai);
		copyOff = slot + FRAME_ROUND16(sigStructBytes(c));
		if (dr > 0 && vr + dr <= AAPCS_ARG_REGS) {
			for (j = 0; j < dr; j++) { sprintf(regName, "d%d", vr + j); emitStoreFpSlot(o, "", regName, -copyOff + 8 * j); }
			emitFpOffsetAddr(o, "x9", -copyOff);
		} else if (xr > 0 && gr + xr <= AAPCS_ARG_REGS) {
			for (j = 0; j < xr; j++) { sprintf(regName, "x%d", gr + j); emitStoreFpSlot(o, "", regName, -copyOff + 8 * j); }
			emitFpOffsetAddr(o, "x9", -copyOff);
		} else {
			emitFpOffsetAddr(o, "x9", VA_STACK_AREA + stack);
		}
		emitStoreFpSlot(o, "", "x9", -slot);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitFunction
 * Description: Emit ARM64 assembly for a single function currently held in fnIr[0..fnIrCount-1].
 * Parameter:   FILE* o                               output file
 *              Function* f                           function metadata
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFunction(FILE* o, Function* f) {
	int k;
	int bufCursor;
	char msg[300];
	const char* pfx = symPrefix();
	const char* fpfx = funcSymPrefix();

	computeFunctionFrame(f);
	bufCursor = f->structArea + sigParamAreaBytes(f);

	if (!f->isStatic) fprintf(o, "\t.globl\t%s%s\n", fpfx, f->name);
	fprintf(o, "%s%s:\n", fpfx, f->name);
	if (f->conv != FUNC_ATTR_CONV_NAKED) {
		if (f->isVariadic) {
			/* AAPCS64 save areas: q0..q7, then x0..x7, right below the caller's stack args. */
			fprintf(o, "\tsub\tsp,sp,#%d\n", VA_SAVE_BYTES);
			fputs("\tstp\tq0,q1,[sp,#0]\n\tstp\tq2,q3,[sp,#32]\n"
			      "\tstp\tq4,q5,[sp,#64]\n\tstp\tq6,q7,[sp,#96]\n"
			      "\tstp\tx0,x1,[sp,#128]\n\tstp\tx2,x3,[sp,#144]\n"
			      "\tstp\tx4,x5,[sp,#160]\n\tstp\tx6,x7,[sp,#176]\n", o);
		}
		fputs("\tstp\tx29,x30,[sp,#-16]!\n\tmov\tx29,sp\n", o);
		emitSubSp(o, f->frameBytes);
		if (!f->isVariadic && f->sig != NULL && (int)strlen(strchr(f->sig, ':') + 1) == f->nargs) {
			/* Signature: x0..x7 and d0..d7 by class, stack arguments in order from [x29,#16]. */
			const char* cls = strchr(f->sig, ':') + 1;
			int ai, j, ngrn = 0, nsrn = 0, nstack = 0;
			int copyOff = f->structArea + (f->sig[0] == 'M' ? 16 : 0);
			/* A structure returned in memory: keep the caller's buffer address from x8. */
			if (f->sig[0] == 'M') emitStoreFpSlot(o, "", "x8", -(f->structArea + 16));
			for (ai = 0; ai < f->nargs; ai++) {
				char regName[8];
				char c = cls[ai];
				int xr = sigXRegs(c), dr = sigDRegs(c);
				if (sigIsStruct(c)) {
					/* Structure parameter: the slot holds its address. From registers it is first
					   copied into the frame; on the stack the caller's copy is used. */
					int size = sigStructBytes(c);
					copyOff += (size + 15) & ~15;
					if (dr > 0 && nsrn + dr <= AAPCS_ARG_REGS) {
						for (j = 0; j < dr; j++) { sprintf(regName, "d%d", nsrn++); emitStoreFpSlot(o, "", regName, -copyOff + 8 * j); }
						emitFpOffsetAddr(o, "x9", -copyOff);
					} else if (xr > 0 && ngrn + xr <= AAPCS_ARG_REGS) {
						for (j = 0; j < xr; j++) { sprintf(regName, "x%d", ngrn++); emitStoreFpSlot(o, "", regName, -copyOff + 8 * j); }
						emitFpOffsetAddr(o, "x9", -copyOff);
					} else {
						if (dr > 0) nsrn = AAPCS_ARG_REGS; else ngrn = AAPCS_ARG_REGS;
						emitFpOffsetAddr(o, "x9", 16 + nstack);
						nstack += size;
					}
					emitStoreFpSlot(o, "", "x9", -16 * (ai + 1));
					continue;
				}
				if (c == 'f' && nsrn < AAPCS_ARG_REGS) {
					/* float parameter: kept as a double in its slot, like every float value */
					fprintf(o, "\tfcvt\td%d,s%d\n", nsrn, nsrn);
					sprintf(regName, "d%d", nsrn++);
				} else if (c == 'd' && nsrn < AAPCS_ARG_REGS) sprintf(regName, "d%d", nsrn++);
				else if (c != 'd' && c != 'f' && ngrn < AAPCS_ARG_REGS) sprintf(regName, "x%d", ngrn++);
				else {
					emitLoadFpSlot(o, "", "x9", 16 + nstack); nstack += 8; strcpy(regName, "x9");
					if (c == 'f') fputs("\tfmov\td16,x9\n\tfcvt\td16,s16\n\tfmov\tx9,d16\n", o);
				}
				emitStoreFpSlot(o, "", regName, -16 * (ai + 1));
			}
		} else if (f->isVariadic && f->sig != NULL) {
			emitVariadicStructParams(o, f);
		} else if (!f->isVariadic) {
			int ai;
			int savedRegs = f->nargs < 8 ? f->nargs : 8;
			for (ai = 0; ai < savedRegs; ai++) {
				char regName[8];
				sprintf(regName, "x%d", ai);
				emitStoreFpSlot(o, "", regName, -16 * (ai + 1));
			}
		}
	}

	for (k = 0; k < fnIrCount; k++) {
		Instr* x = &fnIr[k];
		const char* op = x->op;

		if (strcmp(op, "Q9SRC") == 0) {
			if (x->argc >= 2) fprintf(o, "// @Q9SRC %s %s\n", x->args[0], x->args[1]);
		} else if (strcmp(op, "PUSH") == 0 && x->argc == 1) {
			unsigned int uv = (unsigned int)strtol(x->args[0], NULL, 10);
			emitMovImm32(o, "w0", uv);
			push(o, "w0");
		} else if (strcmp(op, "LOADL") == 0 && x->argc == 1) {
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			emitLoadFpSlot(o, "", "w0", off);
			push(o, "w0");
		} else if (strcmp(op, "STOREL") == 0 && x->argc == 1) {
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			pop(o, "w0");
			emitStoreFpSlot(o, "", "w0", off);
		} else if ((strcmp(op, "LOADC") == 0 || strcmp(op, "LOADCS") == 0) && x->argc == 1) {
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			emitLoadFpSlot(o, strcmp(op, "LOADCS") == 0 ? "sb" : "b", "w0", off);
			push(o, "w0");
		} else if ((strcmp(op, "STOREC") == 0 || strcmp(op, "STORECS") == 0) && x->argc == 1) {
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			pop(o, "w0");
			emitStoreFpSlot(o, "b", "w0", off);
		} else if ((strcmp(op, "LOADLH") == 0 || strcmp(op, "LOADLHU") == 0) && x->argc == 1) {
			/* short loads sign-extended, unsigned short zero-extended (KNOWN_BUGS 15) */
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			emitLoadFpSlot(o, strcmp(op, "LOADLH") == 0 ? "sh" : "h", "w0", off);
			push(o, "w0");
		} else if ((strcmp(op, "STORELH") == 0 || strcmp(op, "STORELHU") == 0) && x->argc == 1) {
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			pop(o, "w0");
			emitStoreFpSlot(o, "h", "w0", off);
		} else if (strcmp(op, "LOADP") == 0 && x->argc == 1) {
			int pn = number(x->args[0], x->line);
			int off = slotByteOffset(pn, f, x->line);
			emitLoadFpSlot(o, "", "x0", off);
			if (f->isVariadic && f->sig != NULL && pn < f->nargs && strchr(f->sig, ':')[1 + pn] == 'f')
				fputs("\tfmov\td16,x0\n" FLOAT_TO_X, o);
			push(o, "x0");
		} else if (strcmp(op, "STOREP") == 0 && x->argc == 1) {
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			pop(o, "x0");
			emitStoreFpSlot(o, "", "x0", off);
		} else if (strcmp(op, "ADDRL") == 0 && x->argc == 1) {
			int off = slotByteOffset(number(x->args[0], x->line), f, x->line);
			emitFpOffsetAddr(o, "x0", off);
			push(o, "x0");
		} else if (strcmp(op, "ADDRG") == 0 && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x0", gi);
			push(o, "x0");
		} else if (strcmp(op, "VAREVERSE") == 0 && x->argc == 1) {
			/* Standard AAPCS64 passes variadic arguments in source order (x0..x7, then
			   ascending 8-byte stack slots). No stack reversal is needed. */
		} else if (strcmp(op, "VASTART") == 0 && x->argc == 2) {
			/* Fill the AAPCS64 va_list block and store its address into ap. */
			int apOff = slotByteOffset(number(x->args[0], x->line), f, x->line);
			int lastSlot = number(x->args[1], x->line);
			int gr, vr, stack;
			int vaLists = 0;
			int vaIdx = vaListIndex(number(x->args[0], x->line), &vaLists);
			if (f->vaBlock == 0 || vaIdx < 0) fatal("VASTART outside a variadic function");
			variadicNamedRegs(f, lastSlot + 1, &gr, &vr, &stack);
			emitFpOffsetAddr(o, "x9", -f->vaBlock + vaIdx * VA_BLOCK_BYTES);
			emitFpOffsetAddr(o, "x10", VA_STACK_AREA + stack);
			fprintf(o, "\tstr\tx10,[x9,#%d]\n", VA_OFF_STACK);
			emitFpOffsetAddr(o, "x10", VA_STACK_AREA);
			fprintf(o, "\tstr\tx10,[x9,#%d]\n", VA_OFF_GR_TOP);
			emitFpOffsetAddr(o, "x10", VA_GR_AREA);
			fprintf(o, "\tstr\tx10,[x9,#%d]\n", VA_OFF_VR_TOP);
			emitMovImm32(o, "w10", (unsigned int)(-(8 - gr) * VA_GR_STEP));
			fprintf(o, "\tstr\tw10,[x9,#%d]\n", VA_OFF_GR_OFFS);
			emitMovImm32(o, "w10", (unsigned int)(-(8 - vr) * VA_VR_STEP));
			fprintf(o, "\tstr\tw10,[x9,#%d]\n", VA_OFF_VR_OFFS);
			emitStoreFpSlot(o, "", "x9", apOff);
		} else if (strcmp(op, "VAARG") == 0 && x->argc == 2) {
			/* AAPCS64 va_arg: from the GR or VR save area while its offset is negative,
			   then from the stack. ap holds the address of the va_list block. */
			int apOff = slotByteOffset(number(x->args[0], x->line), f, x->line);
			const char* tag = x->args[1];
			int isFp = strcmp(tag, "d") == 0;
			int offsField = isFp ? VA_OFF_VR_OFFS : VA_OFF_GR_OFFS;
			int topField = isFp ? VA_OFF_VR_TOP : VA_OFF_GR_TOP;
			int step = isFp ? VA_VR_STEP : VA_GR_STEP;
			int lbl = vaLabelSerial++;
			emitLoadFpSlot(o, "", "x9", apOff);
			fprintf(o, "\tldrsw\tx10,[x9,#%d]\n\tcmp\tx10,#0\n\tb.ge\t%stc_va%d_stack\n", offsField, pfx, lbl);
			fprintf(o, "\tadd\tw11,w10,#%d\n\tstr\tw11,[x9,#%d]\n", step, offsField);
			fprintf(o, "\tldr\tx12,[x9,#%d]\n\tadd\tx12,x12,x10\n\tb\t%stc_va%d_load\n", topField, pfx, lbl);
			fprintf(o, "%stc_va%d_stack:\n\tldr\tx12,[x9,#%d]\n\tadd\tx11,x12,#8\n\tstr\tx11,[x9,#%d]\n",
				pfx, lbl, VA_OFF_STACK, VA_OFF_STACK);
			fprintf(o, "%stc_va%d_load:\n", pfx, lbl);
			if (isFp || strcmp(tag, "q") == 0 || strcmp(tag, "p") == 0) {
				fputs("\tldr\tx0,[x12]\n", o);
				push(o, "x0");
			} else if (isByteWord(tag) || isShortWord(tag)) {
				fprintf(o, "\tldr%s\tw0,[x12]\n", loadSuffix(tag));
				push(o, "w0");
			} else {
				fputs("\tldr\tw0,[x12]\n", o);
				push(o, "w0");
			}
		} else if (strcmp(op, "LARRAY") == 0 && x->argc == 3) {
			/* Frame layout only; no code is emitted. */
		} else if (strcmp(op, "PUSHADDR") == 0 && x->argc == 2) {
			int ignored;
			if (strcmp(x->args[0], "L") == 0) {
				int slotN = number(x->args[1], x->line);
				if (slotN < f->nargs) {
					int off = slotByteOffset(slotN, f, x->line);
					emitFpOffsetAddr(o, "x0", off);
				} else {
					int off = arrayOffset(f, slotN, &ignored, x->line);
					emitFpOffsetAddr(o, "x0", -off);
				}
			} else if (strcmp(x->args[0], "P") == 0) {
				int off = slotByteOffset(number(x->args[1], x->line), f, x->line);
				emitLoadFpSlot(o, "", "x0", off);
			} else if (strcmp(x->args[0], "G") == 0) {
				int gi = findGlobal(x->args[1]);
				if (gi < 0) fatal("unknown array");
				emitGlobalAddr(o, "x0", gi);
			} else {
				fatal("unknown array");
			}
			push(o, "x0");
		} else if ((strcmp(op, "LOADIDX") == 0 || strcmp(op, "STOREIDX") == 0 || strcmp(op, "STOREIDXKEEP") == 0) && x->argc == 3) {
			int isFloat = strcmp(x->args[2], "f") == 0;
			int isWide = strcmp(x->args[2], "p") == 0 || strcmp(x->args[2], "d") == 0 || strcmp(x->args[2], "q") == 0 || isFloat;
			int keepValue = strcmp(op, "STOREIDXKEEP") == 0;
			if (strcmp(x->args[2], "i") != 0 && strcmp(x->args[2], "u") != 0 &&
			    !isByteWord(x->args[2]) && !isShortWord(x->args[2]) && !isWide)
				fatal("unknown array type");
			if (strcmp(op, "STOREIDX") == 0 || keepValue) { if (isWide) pop(o, "x0"); else pop(o, "w0"); }
			pop(o, "w1");
			if (strcmp(x->args[0], "L") == 0) {
				int ignored;
				int off = arrayOffset(f, number(x->args[1], x->line), &ignored, x->line);
				emitFpOffsetAddr(o, "x9", -off);
			} else if (strcmp(x->args[0], "P") == 0) {
				int off = slotByteOffset(number(x->args[1], x->line), f, x->line);
				emitLoadFpSlot(o, "", "x9", off);
			} else if (strcmp(x->args[0], "G") == 0) {
				int gi = findGlobal(x->args[1]);
				if (gi < 0) fatal("unknown array");
				emitGlobalAddr(o, "x9", gi);
			} else {
				fatal("unknown array");
			}
			fprintf(o, "\tadd\tx9,x9,w1,sxtw%s", scaleSuffix(x->args[2]));
			if (isFloat) {
				if (strcmp(op, "LOADIDX") == 0) { fputs("\tldr\ts16,[x9]\n" FLOAT_TO_X, o); push(o, "x0"); }
				else {
					fputs(FLOAT_FROM_X "\tstr\ts16,[x9]\n", o);
					if (keepValue) { fputs(FLOAT_TO_X, o); push(o, "x0"); }
				}
			} else if (strcmp(op, "LOADIDX") == 0) {
				fprintf(o, "\tldr%s\t%s,[x9]\n", loadSuffix(x->args[2]), isWide ? "x0" : "w0");
				if (isWide) push(o, "x0"); else push(o, "w0");
			} else {
				fprintf(o, "\tstr%s\t%s,[x9]\n", elemSuffix(x->args[2]), isWide ? "x0" : "w0");
				if (keepValue && keepExtend(x->args[2]) != NULL) fprintf(o, "\t%s\tw0,w0\n", keepExtend(x->args[2]));
				if (keepValue) { if (isWide) push(o, "x0"); else push(o, "w0"); }
			}
		} else if ((strcmp(op, "LOADG") == 0 || strcmp(op, "STOREG") == 0) && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x9", gi);
			if (strcmp(op, "LOADG") == 0) { fputs("\tldr\tw0,[x9]\n", o); push(o, "w0"); }
			else { pop(o, "w0"); fputs("\tstr\tw0,[x9]\n", o); }
		} else if ((strcmp(op, "LOADGC") == 0 || strcmp(op, "STOREGC") == 0 ||
		            strcmp(op, "LOADGCS") == 0 || strcmp(op, "STOREGCS") == 0) && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x9", gi);
			if (strncmp(op, "LOAD", 4) == 0) { fprintf(o, "\tldr%s\tw0,[x9]\n", strcmp(op, "LOADGCS") == 0 ? "sb" : "b"); push(o, "w0"); }
			else { pop(o, "w0"); fputs("\tstrb\tw0,[x9]\n", o); }
		} else if ((strcmp(op, "LOADGH") == 0 || strcmp(op, "STOREGH") == 0 ||
		            strcmp(op, "LOADGHU") == 0 || strcmp(op, "STOREGHU") == 0) && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x9", gi);
			if (strncmp(op, "LOAD", 4) == 0) { fprintf(o, "\tldr%s\tw0,[x9]\n", strcmp(op, "LOADGH") == 0 ? "sh" : "h"); push(o, "w0"); }
			else { pop(o, "w0"); fputs("\tstrh\tw0,[x9]\n", o); }
		} else if ((strcmp(op, "LOADGP") == 0 || strcmp(op, "STOREGP") == 0) && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x9", gi);
			if (strcmp(op, "LOADGP") == 0) { fputs("\tldr\tx0,[x9]\n", o); push(o, "x0"); }
			else { pop(o, "x0"); fputs("\tstr\tx0,[x9]\n", o); }
		} else if (strcmp(op, "PTRINDEX") == 0 && x->argc == 1) {
			pop(o, "x0"); pop(o, "w1");
			fprintf(o, "\tadd\tx0,x0,w1,sxtw%s", scaleSuffix(x->args[0]));
			push(o, "x0");
		} else if ((strcmp(op, "LOADIND") == 0 || strcmp(op, "STOREIND") == 0 || strcmp(op, "STOREINDKEEP") == 0) && x->argc == 1) {
			int ptr = strcmp(x->args[0], "p") == 0 || strcmp(x->args[0], "d") == 0 || strcmp(x->args[0], "q") == 0;
			int keepValue = strcmp(op, "STOREINDKEEP") == 0;
			if (strcmp(x->args[0], "f") == 0) {
				if (strcmp(op, "LOADIND") == 0) { pop(o, "x9"); fputs("\tldr\ts16,[x9]\n" FLOAT_TO_X, o); push(o, "x0"); }
				else {
					pop(o, "x0"); pop(o, "x9");
					fputs(FLOAT_FROM_X "\tstr\ts16,[x9]\n", o);
					if (keepValue) { fputs(FLOAT_TO_X, o); push(o, "x0"); }
				}
			} else if (strcmp(op, "LOADIND") == 0) {
				pop(o, "x9");
				fprintf(o, "\tldr%s\t%s,[x9]\n", loadSuffix(x->args[0]), ptr ? "x0" : "w0");
				if (ptr) push(o, "x0"); else push(o, "w0");
			} else {
				if (ptr) pop(o, "x0"); else pop(o, "w0");
				pop(o, "x9");
				fprintf(o, "\tstr%s\t%s,[x9]\n", elemSuffix(x->args[0]), ptr ? "x0" : "w0");
				if (keepValue && keepExtend(x->args[0]) != NULL) fprintf(o, "\t%s\tw0,w0\n", keepExtend(x->args[0]));
				if (keepValue) { if (ptr) push(o, "x0"); else push(o, "w0"); }
			}
		} else if (strcmp(op, "BFLOAD") == 0 && x->argc == 3) {
			/* MSB-first bitfield matching qccvm.py and 68k bfextu/bfexts. */
			int bitoff = number(x->args[0], x->line);
			int width = number(x->args[1], x->line);
			int isSigned = number(x->args[2], x->line) != 0;
			int unitBytes = (bitoff + width <= 8) ? 1 : (bitoff + width <= 16) ? 2 : 4;
			int shift = unitBytes * 8 - bitoff - width;
			pop(o, "x9");
			if (unitBytes == 1) {
				fputs("\tldrb\tw0,[x9]\n", o);
			} else if (unitBytes == 2) {
				fputs("\tldrh\tw0,[x9]\n\trev16\tw0,w0\n", o);
			} else {
				fputs("\tldr\tw0,[x9]\n\trev\tw0,w0\n", o);
			}
			fprintf(o, "\t%s\tw0,w0,#%d,#%d\n", isSigned ? "sbfx" : "ubfx", shift, width);
			push(o, "w0");
		} else if ((strcmp(op, "BFSTORE") == 0 || strcmp(op, "BFSTOREKEEP") == 0) && x->argc == 3) {
			int bitoff = number(x->args[0], x->line);
			int width = number(x->args[1], x->line);
			int isSigned = number(x->args[2], x->line) != 0;
			int keep = strcmp(op, "BFSTOREKEEP") == 0;
			int unitBytes = (bitoff + width <= 8) ? 1 : (bitoff + width <= 16) ? 2 : 4;
			int shift = unitBytes * 8 - bitoff - width;
			pop(o, "w1");
			pop(o, "x9");
			if (unitBytes == 1) {
				fputs("\tldrb\tw0,[x9]\n", o);
				fprintf(o, "\tbfi\tw0,w1,#%d,#%d\n", shift, width);
				fputs("\tstrb\tw0,[x9]\n", o);
			} else if (unitBytes == 2) {
				fputs("\tldrh\tw0,[x9]\n\trev16\tw0,w0\n", o);
				fprintf(o, "\tbfi\tw0,w1,#%d,#%d\n", shift, width);
				fputs("\trev16\tw0,w0\n\tstrh\tw0,[x9]\n", o);
			} else {
				fputs("\tldr\tw0,[x9]\n\trev\tw0,w0\n", o);
				fprintf(o, "\tbfi\tw0,w1,#%d,#%d\n", shift, width);
				fputs("\trev\tw0,w0\n\tstr\tw0,[x9]\n", o);
			}
			if (keep) {
				fprintf(o, "\t%s\tw1,w1,#0,#%d\n", isSigned ? "sbfx" : "ubfx", width);
				push(o, "w1");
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
			unsigned int sz = (unsigned int)number(x->args[0], x->line);
			pop(o, "x0"); pop(o, "w1");
			emitMovImm32(o, "w2", sz);
			fputs("\tmul\tw1,w1,w2\n\tadd\tx0,x0,w1,sxtw\n", o);
			push(o, "x0");
		} else if (strcmp(op, "PDIFF") == 0 && x->argc == 1) {
			pop(o, "x1"); pop(o, "x0");
			fputs("\tsub\tx0,x0,x1\n", o);
			if (!isByteWord(x->args[0])) {
				int shift = (strcmp(x->args[0], "p") == 0 || strcmp(x->args[0], "d") == 0 || strcmp(x->args[0], "q") == 0) ? 3
				            : isShortWord(x->args[0]) ? 1 : 2;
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
		} else if (strcmp(op, "NARROWCS") == 0) {
			pop(o, "w0"); fputs("\tsxtb\tw0,w0\n", o); push(o, "w0");
		} else if (strcmp(op, "NARROWH") == 0) {
			/* short is signed (KNOWN_BUGS 15); NARROWHU is unsigned short */
			pop(o, "w0"); fputs("\tsxth\tw0,w0\n", o); push(o, "w0");
		} else if (strcmp(op, "NARROWHU") == 0) {
			pop(o, "w0"); fputs("\tand\tw0,w0,#65535\n", o); push(o, "w0");
		} else if (strcmp(op, "DUP") == 0) {
			fputs("\tldr\tw0,[sp]\n", o); push(o, "w0");
		} else if (strcmp(op, "DUPP") == 0) {
			fputs("\tldr\tx0,[sp]\n", o); push(o, "x0");
		/* --- Floating point (double) --- */
		} else if (strcmp(op, "PUSHD") == 0 && x->argc == 2) {
			uint32_t hi = (uint32_t)strtoul(x->args[0], NULL, 10);
			uint32_t lo = (uint32_t)strtoul(x->args[1], NULL, 10);
			fprintf(o, "\tmovz\tx0,#%u\n", (unsigned)(lo & 0xffffu));
			fprintf(o, "\tmovk\tx0,#%u,lsl #16\n", (unsigned)((lo >> 16) & 0xffffu));
			fprintf(o, "\tmovk\tx0,#%u,lsl #32\n", (unsigned)(hi & 0xffffu));
			fprintf(o, "\tmovk\tx0,#%u,lsl #48\n", (unsigned)((hi >> 16) & 0xffffu));
			push(o, "x0");
		} else if (strcmp(op, "LOADD") == 0 && x->argc == 1) {
			int ignored;
			int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
			emitFpOffsetAddr(o, "x1", -off);
			fputs("\tldr\tx0,[x1]\n", o);
			push(o, "x0");
		} else if (strcmp(op, "STORED") == 0 && x->argc == 1) {
			int ignored;
			int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
			pop(o, "x0");
			emitFpOffsetAddr(o, "x1", -off);
			fputs("\tstr\tx0,[x1]\n", o);
		} else if (strcmp(op, "LOADF") == 0 && x->argc == 1) {
			int ignored;
			int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
			emitFpOffsetAddr(o, "x1", -off);
			fputs("\tldr\ts16,[x1]\n" FLOAT_TO_X, o);
			push(o, "x0");
		} else if (strcmp(op, "STOREF") == 0 && x->argc == 1) {
			int ignored;
			int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
			pop(o, "x0");
			emitFpOffsetAddr(o, "x1", -off);
			fputs(FLOAT_FROM_X "\tstr\ts16,[x1]\n", o);
		} else if ((strcmp(op, "LOADGF") == 0 || strcmp(op, "STOREGF") == 0) && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x9", gi);
			if (strcmp(op, "LOADGF") == 0) { fputs("\tldr\ts16,[x9]\n" FLOAT_TO_X, o); push(o, "x0"); }
			else { pop(o, "x0"); fputs(FLOAT_FROM_X "\tstr\ts16,[x9]\n", o); }
		} else if (strcmp(op, "FROUND") == 0) {
			/* (float)x: round the double to single precision, keep it as a double */
			pop(o, "x0");
			fputs(FLOAT_FROM_X FLOAT_TO_X, o);
			push(o, "x0");
		} else if ((strcmp(op, "LOADGD") == 0 || strcmp(op, "STOREGD") == 0) && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x9", gi);
			if (strcmp(op, "LOADGD") == 0) { fputs("\tldr\tx0,[x9]\n", o); push(o, "x0"); }
			else { pop(o, "x0"); fputs("\tstr\tx0,[x9]\n", o); }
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
			fputs("\tldr\tw0,[sp,#16]\n\tscvtf\td0,w0\n\tfmov\tx0,d0\n\tstr\tx0,[sp,#16]\n", o);
		} else if (strcmp(op, "D2I") == 0) {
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
			fputs("\tldr\tx0,[sp]\n\tldr\tx1,[sp,#16]\n\tstr\tx1,[sp]\n\tstr\tx0,[sp,#16]\n", o);
		/* --- 64-bit integer (long long) --- */
		} else if (strcmp(op, "PUSHQ") == 0 && x->argc == 2) {
			uint32_t hi = (uint32_t)strtoul(x->args[0], NULL, 10);
			uint32_t lo = (uint32_t)strtoul(x->args[1], NULL, 10);
			fprintf(o, "\tmovz\tx0,#%u\n", (unsigned)(lo & 0xffffu));
			fprintf(o, "\tmovk\tx0,#%u,lsl #16\n", (unsigned)((lo >> 16) & 0xffffu));
			fprintf(o, "\tmovk\tx0,#%u,lsl #32\n", (unsigned)(hi & 0xffffu));
			fprintf(o, "\tmovk\tx0,#%u,lsl #48\n", (unsigned)((hi >> 16) & 0xffffu));
			push(o, "x0");
		} else if (strcmp(op, "LOADQ") == 0 && x->argc == 1) {
			int ignored;
			int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
			emitFpOffsetAddr(o, "x1", -off);
			fputs("\tldr\tx0,[x1]\n", o);
			push(o, "x0");
		} else if (strcmp(op, "STOREQ") == 0 && x->argc == 1) {
			int ignored;
			int off = arrayOffset(f, number(x->args[0], x->line), &ignored, x->line);
			pop(o, "x0");
			emitFpOffsetAddr(o, "x1", -off);
			fputs("\tstr\tx0,[x1]\n", o);
		} else if ((strcmp(op, "LOADGQ") == 0 || strcmp(op, "STOREGQ") == 0) && x->argc == 1) {
			int gi = findGlobal(x->args[0]);
			if (gi < 0) fatal("unknown global variable");
			emitGlobalAddr(o, "x9", gi);
			if (strcmp(op, "LOADGQ") == 0) { fputs("\tldr\tx0,[x9]\n", o); push(o, "x0"); }
			else { pop(o, "x0"); fputs("\tstr\tx0,[x9]\n", o); }
		} else if (strcmp(op, "QADD") == 0 || strcmp(op, "QSUB") == 0 || strcmp(op, "QMUL") == 0 || strcmp(op, "QDIV") == 0) {
			pop(o, "x1"); pop(o, "x0");
			fprintf(o, "\t%s\tx0,x0,x1\n", strcmp(op, "QADD") == 0 ? "add" : strcmp(op, "QSUB") == 0 ? "sub" :
			        strcmp(op, "QMUL") == 0 ? "mul" : "sdiv");
			push(o, "x0");
		} else if (strcmp(op, "QMOD") == 0) {
			pop(o, "x1"); pop(o, "x0");
			fputs("\tsdiv\tx2,x0,x1\n\tmsub\tx0,x2,x1,x0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "QUDIV") == 0 || strcmp(op, "QUMOD") == 0) {
			/* unsigned long long (also unsigned long in LP64) */
			pop(o, "x1"); pop(o, "x0");
			if (strcmp(op, "QUDIV") == 0) fputs("\tudiv\tx0,x0,x1\n", o);
			else fputs("\tudiv\tx2,x0,x1\n\tmsub\tx0,x2,x1,x0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "QNEG") == 0) {
			pop(o, "x0"); fputs("\tneg\tx0,x0\n", o); push(o, "x0");
		} else if (strcmp(op, "QNOT") == 0) {
			pop(o, "x0"); fputs("\tmvn\tx0,x0\n", o); push(o, "x0");
		} else if (strcmp(op, "QAND") == 0 || strcmp(op, "QXOR") == 0 || strcmp(op, "QOR") == 0) {
			pop(o, "x0"); fputs("\tmov\tx1,x0\n", o); pop(o, "x0");
			fprintf(o, "\t%s\tx0,x0,x1\n", strcmp(op, "QAND") == 0 ? "and" : strcmp(op, "QXOR") == 0 ? "eor" : "orr");
			push(o, "x0");
		} else if (strcmp(op, "QSHL") == 0 || strcmp(op, "QSHR") == 0 || strcmp(op, "QUSHR") == 0) {
			pop(o, "w1"); pop(o, "x0");
			fprintf(o, "\t%s\tx0,x0,x1\n", strcmp(op, "QSHL") == 0 ? "lslv" : strcmp(op, "QUSHR") == 0 ? "lsrv" : "asrv");
			push(o, "x0");
		} else if (strncmp(op, "QCMP", 4) == 0) {
			const char* cc = strcmp(op, "QCMPLT") == 0 ? "lt" : strcmp(op, "QCMPGT") == 0 ? "gt" :
			                 strcmp(op, "QCMPLE") == 0 ? "le" : strcmp(op, "QCMPGE") == 0 ? "ge" :
			                 strcmp(op, "QCMPEQ") == 0 ? "eq" : strcmp(op, "QCMPNE") == 0 ? "ne" :
			                 strcmp(op, "QCMPULT") == 0 ? "lo" : strcmp(op, "QCMPUGT") == 0 ? "hi" :
			                 strcmp(op, "QCMPULE") == 0 ? "ls" : strcmp(op, "QCMPUGE") == 0 ? "hs" : NULL;
			if (!cc) fatal("unknown long long comparison");
			pop(o, "x1"); pop(o, "x0");
			fprintf(o, "\tcmp\tx0,x1\n\tcset\tw0,%s\n", cc);
			push(o, "w0");
		} else if (strcmp(op, "I2Q") == 0) {
			pop(o, "w0");
			fputs("\tsxtw\tx0,w0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "I2QUNDER") == 0) {
			fputs("\tldr\tw0,[sp,#16]\n\tsxtw\tx0,w0\n\tstr\tx0,[sp,#16]\n", o);
		} else if (strcmp(op, "U2Q") == 0) {
			/* Zero extension of an unsigned int: a write to a W register clears the upper half. */
			pop(o, "w0");
			fputs("\tmov\tw0,w0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "U2QUNDER") == 0) {
			fputs("\tldr\tw0,[sp,#16]\n\tstr\tx0,[sp,#16]\n", o);
		} else if (strcmp(op, "Q2P") == 0 || strcmp(op, "P2Q") == 0) {
			/* LP64: long long and pointers are both 64-bit stack slots; nothing to convert. */
		} else if (strcmp(op, "Q2I") == 0) {
			pop(o, "x0");
			push(o, "w0");
		} else if (strcmp(op, "D2Q") == 0) {
			pop(o, "x0");
			fputs("\tfmov\td0,x0\n\tfcvtzs\tx0,d0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "Q2D") == 0) {
			pop(o, "x0");
			fputs("\tscvtf\td0,x0\n\tfmov\tx0,d0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "D2UQ") == 0) {
			pop(o, "x0");
			fputs("\tfmov\td0,x0\n\tfcvtzu\tx0,d0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "UQ2D") == 0) {
			pop(o, "x0");
			fputs("\tucvtf\td0,x0\n\tfmov\tx0,d0\n", o);
			push(o, "x0");
		} else if (strcmp(op, "SWAP") == 0) {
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
			fprintf(o, "%stc_%s:\n", pfx, x->args[0]);
		} else if (strcmp(op, "JMP") == 0 && x->argc == 1) {
			fprintf(o, "\tb\t%stc_%s\n", pfx, x->args[0]);
		} else if ((strcmp(op, "JZ") == 0 || strcmp(op, "JNZ") == 0) && x->argc == 1) {
			pop(o, "w0");
			fprintf(o, "\tcb%s\tw0,%stc_%s\n", strcmp(op, "JZ") == 0 ? "z" : "nz", pfx, x->args[0]);
		} else if ((strcmp(op, "CALL") == 0 || strcmp(op, "CALLP") == 0) && (x->argc == 2 || x->argc == 3)) {
			char fullSym[128];
			int n = number(x->args[1], x->line);
			if (findFunction(x->args[0]) < 0) fatal("unknown function");
			sprintf(fullSym, "%s%s", fpfx, x->args[0]);
			emitAapcsCall(o, fullSym, n, strcmp(op, "CALLP") == 0 ? CALL_RET_PTR : CALL_RET_INT, findSig(x), nextCallBuf(x, &bufCursor));
		} else if (strcmp(op, "PUSHFN") == 0 && x->argc == 1) {
			char fullSym[128];
			if (findFunction(x->args[0]) < 0) fatal("unknown function in PUSHFN");
			sprintf(fullSym, "%s%s", fpfx, x->args[0]);
			emitCodeSymAddr(o, "x0", fullSym);
			push(o, "x0");
		} else if (strcmp(op, "PUSHFNEXT") == 0 && x->argc == 1) {
			char fullSym[128];
			sprintf(fullSym, "%s%s", pfx, x->args[0]);
			emitCodeSymAddr(o, "x0", fullSym);
			push(o, "x0");
		} else if ((strcmp(op, "CALLIND") == 0 || strcmp(op, "CALLINDP") == 0) && (x->argc == 1 || x->argc == 2)) {
			int n = number(x->args[0], x->line);
			emitAapcsCall(o, NULL, n, strcmp(op, "CALLINDP") == 0 ? CALL_RET_PTR : CALL_RET_INT, findSig(x), nextCallBuf(x, &bufCursor));
		} else if ((strcmp(op, "CALLEXT") == 0 || strcmp(op, "CALLEXTP") == 0 || strcmp(op, "CALLEXTD") == 0) &&
		           (x->argc >= 3 && x->argc <= 5)) {
			char fullSym[128];
			int n = number(x->args[1], x->line);
			int rk = strcmp(op, "CALLEXTD") == 0 ? CALL_RET_DOUBLE :
			         strcmp(op, "CALLEXTP") == 0 ? CALL_RET_PTR : CALL_RET_INT;
			sprintf(fullSym, "%s%s", pfx, x->args[0]);
			emitAapcsCall(o, fullSym, n, rk, findSig(x), nextCallBuf(x, &bufCursor));
		} else if (strcmp(op, "RET") == 0 || strcmp(op, "RETP") == 0) {
			if (strcmp(op, "RETP") == 0) pop(o, "x0"); else pop(o, "w0");
			if (f->sig != NULL && f->sig[0] == 'd') fputs("\tfmov\td0,x0\n", o);
			if (f->sig != NULL && f->sig[0] == 'f') fputs("\tfmov\td0,x0\n\tfcvt\ts0,d0\n", o);
			if (f->sig != NULL && !f->isVariadic && sigRetNeedsBuf(f->sig)) {
				/* Structure result: x0 holds its address. Small ones go to x0/x1 or d0..d3, a
				   large one is copied into the caller's buffer (x8, saved in the prologue). */
				char c = f->sig[0];
				int j;
				if (c >= 'E' && c <= 'H') {
					for (j = sigDRegs(c) - 1; j >= 0; j--) fprintf(o, "\tldr\td%d,[x0,#%d]\n", j, 8 * j);
				} else if (c == 'A' || c == 'B') {
					if (c == 'B') fputs("\tldr\tx1,[x0,#8]\n", o);
					fputs("\tldr\tx0,[x0]\n", o);
				} else {
					int size = atoi(f->sig + 1);
					emitLoadFpSlot(o, "", "x8", -(f->structArea + 16));
					for (j = 0; j + 8 <= size; j += 8) fprintf(o, "\tldr\tx9,[x0,#%d]\n\tstr\tx9,[x8,#%d]\n", j, j);
					if (j + 4 <= size) { fprintf(o, "\tldr\tw9,[x0,#%d]\n\tstr\tw9,[x8,#%d]\n", j, j); j += 4; }
					if (j + 2 <= size) { fprintf(o, "\tldrh\tw9,[x0,#%d]\n\tstrh\tw9,[x8,#%d]\n", j, j); j += 2; }
					if (j < size) fprintf(o, "\tldrb\tw9,[x0,#%d]\n\tstrb\tw9,[x8,#%d]\n", j, j);
					fputs("\tmov\tx0,x8\n", o);
				}
			}
			if (f->conv == FUNC_ATTR_CONV_NAKED) {
				fputs("\tret\n", o);
			} else if (f->isVariadic) {
				fprintf(o, "\tmov\tsp,x29\n\tldp\tx29,x30,[sp],#16\n\tadd\tsp,sp,#%d\n\tret\n", VA_SAVE_BYTES);
			} else {
				fputs("\tmov\tsp,x29\n\tldp\tx29,x30,[sp],#16\n\tret\n", o);
			}
		} else if (strcmp(op, "DROP") == 0) {
			fputs("\tadd\tsp,sp,#16\n", o);
		} else if (strcmp(op, "PRINT") == 0) {
			pop(o, "w0"); fprintf(o, "\tbl\t%stc_putint\n", pfx);
		} else if (strcmp(op, "PRINTU") == 0) {
			pop(o, "w0"); fprintf(o, "\tbl\t%stc_putuint\n", pfx);
		} else if (strcmp(op, "PRINTC") == 0) {
			pop(o, "w0"); fprintf(o, "\tbl\t%stc_putchar\n", pfx);
		} else if (strcmp(op, "GLOBAL") == 0 || strcmp(op, "GARRAY") == 0 ||
		           strcmp(op, "GINIT") == 0 || strcmp(op, "GINITD") == 0 || strcmp(op, "GINITF") == 0 ||
		           strcmp(op, "GINITQ") == 0 || strcmp(op, "GINITAT") == 0 ||
		           strcmp(op, "GINITADDR") == 0 || strcmp(op, "GINITADDRAT") == 0) {
			/* Static locals were handled in pass 1. */
		} else {
			sprintf(msg, "IR line %d: unknown opcode %s", x->line, op);
			fatal(msg);
		}
	}
	fputs("\n", o);
}

/* ================================================================ Global Data Emission */

/*-------------------------------------------------------------------------------------------------
 * Function:    assignQ9DataOffsets
 * Description: Compute x28-relative byte offsets for all non-declOnly globals in Q9-OS ABI mode
 *              (initialized data first, then BSS).
 * Parameter:   int* idataBytesOut                    receives total initialized data size
 *              int* totalBytesOut                    receives total data + BSS size
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void assignQ9DataOffsets(int* idataBytesOut, int* totalBytesOut) {
	int gi, off = 0;
	/* Pass A: initialized globals */
	for (gi = 0; gi < globalCount; gi++) {
		Global* g = &globals[gi];
		int align, sz;
		if (g->declOnly) continue;
		if (!(globalHasInit(g))) continue;
		align = 1 << globalAlignP2(g);
		sz = globalElemSize(g) * g->length;
		off = (off + align - 1) & ~(align - 1);
		g->q9DataOff = off;
		off += sz;
	}
	*idataBytesOut = (off + 7) & ~7;
	off = *idataBytesOut;
	/* Pass B: zero-initialized (BSS) globals */
	for (gi = 0; gi < globalCount; gi++) {
		Global* g = &globals[gi];
		int align, sz;
		if (g->declOnly) continue;
		if (globalHasInit(g)) continue;
		align = 1 << globalAlignP2(g);
		sz = globalElemSize(g) * g->length;
		off = (off + align - 1) & ~(align - 1);
		g->q9DataOff = off;
		off += sz;
	}
	*totalBytesOut = (off + 15) & ~15;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitInitializedArray
 * Description: Emit an initialized global array from its sparse GInitNode list without allocating
 *              fixed per-global 4096-element buffers.
 * Parameter:   FILE* o                               output file
 *              const Global* g                       global array descriptor
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitInitializedArray(FILE* o, const Global* g) {
	const char* pfx = symPrefix();
	int e;

	if (g->isDouble || g->isLongLong) {
		unsigned int* hiVals = (unsigned int*)calloc((size_t)g->length, sizeof(unsigned int));
		unsigned int* loVals = (unsigned int*)calloc((size_t)g->length, sizeof(unsigned int));
		GInitNode* nd;
		if (!hiVals || !loVals) fatal("out of memory emitting 64-bit global array");
		for (nd = g->initHead; nd != NULL; nd = nd->next) {
			if (nd->kind == INIT_QUAD && nd->idx >= 0 && nd->idx < g->length) {
				hiVals[nd->idx] = nd->hi;
				loVals[nd->idx] = nd->lo;
			}
		}
		for (e = 0; e < g->length; e++) {
			/* Both halves printed directly: same text as 0x%016llx of the combined value,
			   and QCC has no unsigned long long yet (KNOWN_BUGS 20). */
			fprintf(o, "\t.quad\t0x%08x%08x\n", hiVals[e], loVals[e]);
		}
		free((char *)hiVals);
		free((char *)loVals);
		return;
	}

	{
		int* vals = (int*)calloc((size_t)g->length, sizeof(int));
		const char** syms = (const char**)calloc((size_t)g->length, sizeof(char*) /* QCC: no const in sizeof, KNOWN_BUGS 21 */);
		GInitNode* nd;
		if (!vals || !syms) fatal("out of memory emitting global array");
		for (nd = g->initHead; nd != NULL; nd = nd->next) {
			if (nd->kind == INIT_SCALAR && nd->idx >= 0 && nd->idx < g->length) {
				vals[nd->idx] = nd->val;
			} else if (nd->kind == INIT_AT) {
				/* Little-endian byte decomposition for struct/packed GINITAT. */
				int b;
				for (b = 0; b < nd->fsz && (nd->idx + b) < g->length; b++) {
					vals[nd->idx + b] = (int)(((unsigned int)nd->val >> (8 * b)) & 0xffu);
				}
			} else if ((nd->kind == INIT_ADDR || nd->kind == INIT_ADDRAT) && nd->idx >= 0 && nd->idx < g->length) {
				syms[nd->idx] = nd->sym;
				vals[nd->idx] = nd->val;
			}
		}
		for (e = 0; e < g->length; e++) {
			if (syms[e] != NULL) {
				/* in a byte block (GINITADDRAT) the pointer takes eight of its bytes */
				int span = g->isChar ? 8 : 1;
				int tgi = findGlobal(syms[e]);
				char tsym[128];
				if (tgi >= 0) formatGlobalSym(tsym, &globals[tgi]);
				else if (findFunction(syms[e]) >= 0) sprintf(tsym, "%s%s", funcSymPrefix(), syms[e]);
				else sprintf(tsym, "%stc_g_%s", pfx, syms[e]);
				if (vals[e] != 0) fprintf(o, "\t.quad\t%s+%d\n", tsym, vals[e]);
				else fprintf(o, "\t.quad\t%s\n", tsym);
				e += span - 1;
			} else {
				fprintf(o, "\t.%s\t%d\n",
					g->isChar ? "byte" : g->isShort ? "short" : g->isPointer ? "quad" : "long",
					vals[e]);
			}
		}
		free((char *)vals);
		free((char *)syms);
	}
}

static void emitGlobals(FILE* o) {
	int gi, hasData = 0, hasBss = 0;

	for (gi = 0; gi < globalCount; gi++) {
		Global* g = &globals[gi];
		if (g->declOnly) continue;
		if (globalHasInit(g)) {
			hasData = 1;
		} else {
			hasBss = 1;
		}
	}

	if (targetMode == TARGET_DARWIN) {
		for (gi = 0; gi < globalCount; gi++) {
			Global* g = &globals[gi];
			if (g->declOnly) continue;
			if (!globalHasInit(g)) {
				if (!g->isStatic) fprintf(o, "\t.globl\t_tc_g_%s\n", g->name);
				fprintf(o, "\t.zerofill\t__DATA,__bss,_tc_g_%s,%d,%d\n", g->name,
					globalElemSize(g) * g->length, globalAlignP2(g));
			}
		}
		if (hasData) {
			fputs("\t.section\t__DATA,__data\n\t.p2align\t2\n", o);
			for (gi = 0; gi < globalCount; gi++) {
				Global* g = &globals[gi];
				if (g->declOnly) continue;
				if (globalHasInit(g)) {
					int p2 = globalAlignP2(g);
					if (p2 > 0) fprintf(o, "\t.p2align\t%d\n", p2);
					if (!g->isStatic) fprintf(o, "\t.globl\t_tc_g_%s\n", g->name);
					fprintf(o, "_tc_g_%s:\n", g->name);
					if (!g->isArray && !g->hasGinit) {
						fprintf(o, "\t.%s\t%d\n",
							g->isChar ? "byte" : g->isShort ? "short" : g->isPointer ? "quad" : "long",
							g->initialValue);
					} else {
						emitInitializedArray(o, g);
					}
				}
			}
		}
	} else {
		/* Q9-OS ARM64 ABI: .data (m_idata) and .bss (x28-relative offsets). */
		if (hasData) {
			fputs("\t.data\n\t.p2align\t3\n", o);
			for (gi = 0; gi < globalCount; gi++) {
				Global* g = &globals[gi];
				if (g->declOnly) continue;
				if (globalHasInit(g)) {
					int p2 = globalAlignP2(g);
					char gsym[128];
					formatGlobalSym(gsym, g);
					if (p2 > 0) fprintf(o, "\t.p2align\t%d\n", p2);
					if (!g->isStatic) fprintf(o, "\t.globl\t%s\n", gsym);
					fprintf(o, "// x28+%d\n%s:\n", g->q9DataOff, gsym);
					if (!g->isArray && !g->hasGinit) {
						fprintf(o, "\t.%s\t%d\n",
							g->isChar ? "byte" : g->isShort ? "short" : g->isPointer ? "quad" : "long",
							g->initialValue);
					} else {
						emitInitializedArray(o, g);
					}
				}
			}
		}
		if (hasBss) {
			fputs("\t.bss\n\t.p2align\t3\n", o);
			for (gi = 0; gi < globalCount; gi++) {
				Global* g = &globals[gi];
				if (g->declOnly) continue;
				if (!globalHasInit(g)) {
					int p2 = globalAlignP2(g);
					char gsym[128];
					formatGlobalSym(gsym, g);
					if (p2 > 0) fprintf(o, "\t.p2align\t%d\n", p2);
					if (!g->isStatic) fprintf(o, "\t.globl\t%s\n", gsym);
					fprintf(o, "// x28+%d\n%s:\n\t.zero\t%d\n",
						g->q9DataOff, gsym, globalElemSize(g) * g->length);
				}
			}
		}
	}
}

/* ================================================================ Pass 2: Streaming Emit */

/*-------------------------------------------------------------------------------------------------
 * Function:    pass2Emit
 * Description: Second streaming pass over the IR file. Reads one function at a time into fnArena,
 *              emits its ARM64 assembly immediately, resets fnArena, and finally emits globals.
 * Parameter:   const char* irPath                    IR input path
 *              FILE* o                               assembly output stream
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void pass2Emit(const char* irPath, FILE* o) {
	FILE* fp;
	char raw[LINE_LEN];
	char op[OP_LEN];
	const char* args[MAX_ARGS];
	char argsBuf[MAX_ARGS * ARG_BUF_LEN];
	int argc;
	int line = 0;
	int curFuncIdx = -1;
	int q9Idata = 0, q9TotalData = 0;

	if (!partMode && findFunction("main") < 0 && !hasModHeader) {
		fatal("IR: function main is missing");
	}

	if (targetMode == TARGET_Q9) {
		assignQ9DataOffsets(&q9Idata, &q9TotalData);
		fprintf(o, "// QCC ARM64/Q9-OS -- CPU: %s (%s)\n", cpuNames[cpuProfileIdx], cpuDescs[cpuProfileIdx]);
		fprintf(o, "// Q9A64ABI 0xa647, x28-relative private data (idata=%d, total=%d)\n",
			q9Idata, q9TotalData);
		fprintf(o, "\t.arch\t%s\n", cpuArchs[cpuProfileIdx]);
		if (hasModHeader) {
			fprintf(o, "// MODHEADER name=%s type=%s attr=%s edition=%d stack=%d\n",
				modName ? modName : "unnamed",
				modType ? modType : "PROGRAM",
				modAttr ? modAttr : "0xa0",
				modEdition, (int)modStack);
		}
		if (modEntry) fprintf(o, "// ENTRY %s\n", modEntry);
		if (dispatchCount > 0) {
			int di;
			fputs("// DISPATCHTAB", o);
			for (di = 0; di < dispatchCount; di++) fprintf(o, " %s", dispatchTab[di]);
			fputs("\n", o);
		}
		fputs("\t.text\n\t.p2align\t2\n", o);
	} else {
		fprintf(o, "// QCC ARM64/Darwin -- CPU: %s (%s)\n", cpuNames[cpuProfileIdx], cpuDescs[cpuProfileIdx]);
		fputs("\t.text\n\t.p2align\t2\n", o);
	}

	fp = fopen(irPath, "r");
	if (!fp) fatal("cannot reopen IR for pass 2");

	while (fgets(raw, sizeof(raw), fp)) {
		line++;
		if (!parseIRLine(raw, line, op, args, argsBuf, &argc)) continue;

		if (strcmp(op, "FUNC") == 0) {
			curFuncIdx = findFunction(args[0]);
			if (curFuncIdx < 0) fatal("internal error: FUNC missing from pass 1");
			arenaReset(&fnArena);
			fnIrCount = 0;
		} else if (strcmp(op, "ENDFUNC") == 0) {
			if (curFuncIdx < 0) fatal("internal error: ENDFUNC without FUNC");
			if (fnIrCount > maxFnIrCount) maxFnIrCount = fnIrCount;
			emitFunction(o, &funcs[curFuncIdx]);
			arenaReset(&fnArena);
			fnIrCount = 0;
			curFuncIdx = -1;
		} else if (curFuncIdx >= 0) {
			Instr* ins = pushFnInstr();
			int ai;
			strcpy(ins->op, op);
			ins->line = line;
			ins->argc = argc;
			for (ai = 0; ai < argc && ai < MAX_ARGS; ai++) {
				ins->args[ai] = arenaStrdup(&fnArena, args[ai]);
			}
		} else if (strcmp(op, "Q9SRC") == 0 && argc >= 2) {
			fprintf(o, "// @Q9SRC %s %s\n", args[0], args[1]);
		}
	}
	fclose(fp);

	emitGlobals(o);
}

/* ================================================================ CLI & Entry */

static int findCpuProfile(const char* name) {
	int i;
	for (i = 0; i < CPU_PROFILE_COUNT; i++) {
		if (strcmp(cpuNames[i], name) == 0) return i;
	}
	return -1;
}

static void printUsage(FILE* out, const char* prog) {
	int i;
	fprintf(out, "usage: %s <input.ir> <output.s> [options]\n", prog);
	fprintf(out, "  -part                multi-file module (no main required)\n");
	fprintf(out, "  -target=darwin|q9    output ABI (default: darwin)\n");
	fprintf(out, "  -mcpu=<cpu>          target CPU profile:\n");
	for (i = 0; i < CPU_PROFILE_COUNT; i++) {
		fprintf(out, "                         %-14s %s\n", cpuNames[i], cpuDescs[i]);
	}
	fprintf(out, "  --stats              print arena memory and IR statistics to stderr\n");
	fprintf(out, "  -?, -h, --help       show this help\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Command line entry: qirarm64 <input.ir> <output.s> [-part] [-target=...] [-mcpu=...]
 *              [--stats].
 * Parameter:   int argc                              argument count
 *              char* argv[]                          arguments
 * Return:      int                                   0 on success, 2 on a usage error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char* argv[]) {
	FILE* out;
	int i;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-?") == 0 || strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			printUsage(stdout, argv[0]);
			return 0;
		}
	}

	if (argc < 3) {
		printUsage(stderr, argv[0]);
		return 2;
	}

	for (i = 3; i < argc; i++) {
		if (strcmp(argv[i], "-part") == 0) {
			partMode = 1;
		} else if (strcmp(argv[i], "--stats") == 0) {
			showStats = 1;
		} else if (strncmp(argv[i], "-target=", 8) == 0) {
			const char* t = argv[i] + 8;
			if (strcmp(t, "darwin") == 0) targetMode = TARGET_DARWIN;
			else if (strcmp(t, "q9") == 0) targetMode = TARGET_Q9;
			else { fprintf(stderr, "unknown target: %s\n", t); return 2; }
		} else if (strncmp(argv[i], "-mcpu=", 6) == 0 || strncmp(argv[i], "--cpu=", 6) == 0) {
			const char* c = argv[i] + 6;
			cpuProfileIdx = findCpuProfile(c);
			if (cpuProfileIdx < 0) {
				fprintf(stderr, "unknown CPU profile: %s\n", c);
				printUsage(stderr, argv[0]);
				return 2;
			}
		} else {
			fprintf(stderr, "unknown option: %s\n", argv[i]);
			return 2;
		}
	}

	if (cpuProfileIdx < 0) {
		cpuProfileIdx = findCpuProfile(targetMode == TARGET_Q9 ? "cortex-a72" : "apple-silicon");
	}

	arenaInit(&permArena, ARENA_CHUNK_BYTES);
	arenaInit(&fnArena, ARENA_CHUNK_BYTES);
	initTables();

	pass1Collect(argv[1]);

	out = fopen(argv[2], "w");
	if (!out) fatal("cannot write output");
	pass2Emit(argv[1], out);
	fclose(out);

	if (showStats) {
		size_t tablesBytes = (size_t)funcCap * sizeof(Function) +
		                     (size_t)globalCap * sizeof(Global) +
		                     (size_t)fnIrCap * sizeof(Instr);
		size_t totalAlloc = permArena.allocBytes + fnArena.allocBytes + tablesBytes;
		fprintf(stderr,
			"qirarm64 stats: target=%s cpu=%s ir_lines=%d funcs=%d globals=%d max_fn_ir=%d\n"
			"  permArena: live=%zu B peak=%zu B alloc=%zu B\n"
			"  fnArena:   peak=%zu B alloc=%zu B\n"
			"  tables:    %zu B  total_heap=%zu B (%.1f KB)\n",
			targetMode == TARGET_Q9 ? "q9" : "darwin",
			cpuNames[cpuProfileIdx],
			(int)totalIrLines, funcCount, globalCount, maxFnIrCount,
			permArena.liveBytes, permArena.peakBytes, permArena.allocBytes,
			fnArena.peakBytes, fnArena.allocBytes,
			tablesBytes, totalAlloc, (double)totalAlloc / 1024.0);
	}

	arenaFree(&fnArena);
	arenaFree(&permArena);
	free((char *)fnIr);
	free((char *)funcs);
	free((char *)globals);
	return 0;
}
