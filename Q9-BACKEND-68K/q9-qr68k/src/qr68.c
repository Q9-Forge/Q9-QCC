/*-------------------------------------------------------------------------------------------------
 * File:        qr68.c
 *
 * Description: qr68k: 68k assembler of the Q9 tool chain. Reads 68k assembly source in the
 *              native assembler syntax and writes a relocatable object file in the ROF format.
 *              Usage: qr68 [options] <input.a> <output.r>
 * Owner:       afoe / cla
 * Version:     0.35
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-03| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.20| English source header format                                             | cla
 * 26-11-30| 0.30| Migration: English, neutral wording, headers                             | cla
 * 26-12-05| 0.31| Stream source files and allocate output blocks on demand                  | luc
 * 26-12-08| 0.32| Host PENT 65536, SYM 65536 (hashes 8192/16384): self-compiling qcir      | ada
 *         |     | needs more after the C99 work                                            |
 * 26-12-08| 0.33| Dynamic tables: name pool and entries, symbols, references, QCC lines    | ada
 * 26-12-17| 0.34| bsr to a local target beyond the word range: position-independent far   | cla
 *         |     | call sequence instead of an error (Q9-OS #111, q9sh)                     |
 * 26-12-17| 0.35| -m2 and above: long branch forms bra.l/bsr.l/Bcc.l (32-bit distance),    | cla
 *         |     | also to external names; too far word branches become .l; -m in usage    |
 *         |     | operand "(expr,pc)" (32-bit PC distance, full extension word $0170)      |
 *---------+-----+--------------------------------------------------------------------------+------
 */
/*
 * OVERVIEW
 *
 * qr68 is the assembler stage of the Q9 tool chain. The preprocessor (qcpp)
 * and the compiler (QCC) produce 68k assembly text; qr68 turns it into a
 * ROF object file for the linker.
 *
 * ---------------------------------------------------------------------------
 * ROF OBJECT FORMAT
 *
 * All counts (globals, externals, references) are 32-bit long words. Layout:
 *
 *   Header (56 bytes, all big-endian):
 *     0  sync            4   $DEADFACE
 *     4  ty_lan          2   type/language    (psect parameter 2)
 *     6  att_rev         2   attributes/rev   (psect parameter 3)
 *     8  valid           2   0
 *    10  series          2   assembler id; qr68 writes 249
 *    12  rdate           6   year-1900, month, day, hour, minute, second
 *    18  edition         2   (psect parameter 4)
 *    20  statstorage     4   static data size (vsect)
 *    24  idatsz          4   initialized data size
 *    28  codsz           4   code size
 *    32  stksz           4   (psect parameter 5)
 *    36  code_begin      4   entry point (psect parameter 6)
 *    40  utrap           4   trap entry (psect parameter 7, otherwise -1)
 *    44  remotestatsiz   4
 *    48  remoteidatsiz   4
 *    52  debugsiz        4
 *
 *   followed by:
 *     Psect name, NUL-terminated
 *     Number of globals (4)
 *       each global: name (NUL-terminated), type (2), address (4)
 *     Code (codsz bytes), padded with NOP ($4E71) to a multiple of 4
 *     Initialized data (idatsz bytes)
 *     Number of external names (4)
 *       each name: name (NUL-terminated), reference count (4),
 *                  each reference: type (2), code offset (4)
 *     Number of local references (4)
 *       each reference: type (2), offset (4)
 *     Number of common blocks (4)
 *
 * Type words, for example: global code label = $0004; external 32-bit
 * absolute code reference = $0038. The other cases are described where they
 * are produced (refTypeFor(), writeRof()).
 *
 * ---------------------------------------------------------------------------
 * TESTS
 *
 * The output is reproducible except for the six timestamp bytes in the
 * header, and -fdate= fixes those as well. The golden-file regression tests
 * in tests/ (make test) compare the object files byte for byte.
 *
 * ---------------------------------------------------------------------------
 * SCOPE
 *
 * Symbols, expressions, psect/vsect/ends, dc/ds/align, equ/set, do/org, use,
 * macros, rept, conditional assembly, the 68000..68060 integer instruction
 * set including MMU, cache and bit-field instructions, and a subset of the
 * 68881/68882 floating-point instructions. Unsupported input fails with a
 * diagnostic instead of producing a guess.
 *
 * Written in the QCC subset used by qcpp (no unions, no "->", no float,
 * literal array sizes and explicit runtime declarations), so qr68 can compile
 * itself.
 */

/* --------------------------------------------------------------- libc ---- */
extern char *fopen(const char *path, const char *mode);
extern int fclose(char *f);
extern int fseek(char *f, int offset, int origin);
extern char *malloc(int size);
extern char *realloc(char *p, int size);
extern int fread(char *buf, int size, int n, char *f);
extern int fwrite(const char *buf, int size, int n, char *f);
extern int printf(const char *fmt, ...);
extern void exit(int code);

/* ------------------------------------------------------------ Limits ----- */
/* Target builds use smaller tables because QCC places zero-initialized fields
   in the module's initialized data area. Non-remote vsect data is limited to
   64 KiB through d16(a6). These sizes cover hand-written assembly sources; the
   Q9-OS kernel uses 232 symbols and large hand-written driver sources about
   1,400. */
#ifdef _Q9OS
/* Target limits include a virtual address range for reusable expansion blocks. */
#define QR_POOLHASH  8192
#define QR_SRC   33554432
#define QR_SYMHASH   8192
#define QR_CODE  16777216
#define QR_IDATA  8388608
#define QR_MACTEXT 131072
#else
/* POOLHASH raised to the target value on 2026-12-08: the self-compilation of qcir (qcc_p.c)
   passed 32768 names after the C99 work. Host only. */
#define QR_POOLHASH  8192
/* Increased from 16 to 32 MiB on 2026-09-07: building QCC as a 68k module
   produces a 20.7 MiB assembly source (277,744 lines), the largest source
   currently passed through qr68. Target sizes below remain unchanged. */
#define QR_SRC   33554432
/* Symbol hash raised to 16384 on 2026-12-08: the self-compilation of qcir (qcc_p.c) passed
   32768 symbols after the C99 work. Host only. */
#define QR_SYMHASH  16384
#define QR_CODE  16777216
#define QR_IDATA  8388608
#define QR_MACTEXT 131072
#endif

/* ------------------------------------------------------------- Limits ---- */
/* Array sizes are literals because QCC constSize accepts only numbers; the
   mirror values are checked by selfCheck(). */
/* Since 2026-12-08 the name pool, the name entries, the symbols, the references and the QCC line
   table grow on demand (qrGrow*); POOL_MAX, PENT_MAX, SYM_MAX, REF_MAX and Q9_LINE_MAX are their
   current capacities. The hash heads keep their fixed size (the chains take any number of
   entries). */
static char *pool;
static int POOL_MAX;
static int poolTop;

/* Name hash table: poolHead[] points to the first chain entry, while
   pentOff/pentNext describe the entries. */
static int POOLHASH_MAX = QR_POOLHASH;
static int poolHead[QR_POOLHASH];
static int PENT_MAX;
static int *pentOff;
static int *pentNext;
static int pentN;

/* Expansion addresses use a fixed virtual range backed by reusable blocks. */
#define QR_BLOCK_SHIFT 12
#define QR_BLOCK_SIZE 4096
#define QR_BLOCK_MASK 4095
#define QR_EXP_BLOCKS (QR_SRC / QR_BLOCK_SIZE)
static char *expBlocks[QR_EXP_BLOCKS];
static int SRC_MAX = QR_SRC;
static int expTop;

/* One buffered source stream is reopened on file changes and passes. */
static char sourceBuf[QR_BLOCK_SIZE];
static char *sourceFile;
static int sourceFileId = -1;
static int sourceBase = -1;
static int sourceCount;

static int FILE_MAX = 64;
static int flName[64];
static int flStart[64];
static int flEnd[64];
static int flN;

/* Symbols */
static int SYM_MAX;
/* 2026-09-27: marker array for the alphabetical output of globals (it was a
   local array: with 32768 symbols that was a 128 KB stack frame, more than a
   16-bit displacement can address). */
static int *marked;
static int *symName;
static int *symValue;
static int *symSect;     /* See SECT_* constants. */
static int *symDefined;
static int *symGlobal;
static int *symUsed;
static int *symPass;     /* Pass of the last definition; see ifdef. */
static int SYMHASH_MAX = QR_SYMHASH;
static int symHead[QR_SYMHASH];
static int *symNext;
/* Pool index of the external name bound to this symbol, or -1. "IRQCtrl equ
   u_icr" binds a name to an external symbol; every use of IRQCtrl must then
   create a reference to u_icr. Otherwise the ROF silently lacks references and
   the linker never installs the address. */
static int *symExt;
/* "set" symbols: the assembler semantics use exactly ONE sizing pass, and the
   output pass sees the values as they stood at the END of that first pass.
   Example "dc.w A / dc.w B / A set B / B set 5" stores $0000 and $0005: at the
   dc.w, A still holds what the first pass left behind (0, because B was still
   unknown there). qr68 instead iterates until the LENGTHS are stable and would
   otherwise produce 5. Therefore the state after the first pass is saved and
   restored before the output pass. Device descriptor sources depend on exactly
   this: "WrtPrecomp set Cylnders" appears there BEFORE the macro expansion
   that sets Cylnders. */
static int *symIsSet;
static int *symSnapVal;
static int *symSnapSect;
static int *symSnapped;
static int symN;

/* Code output */
static char *codeBlocks[QR_CODE / QR_BLOCK_SIZE];
static int CODE_MAX = QR_CODE;
static int codeN;

/* Initialized data (vsect). */
static char *idataBlocks[QR_IDATA / QR_BLOCK_SIZE];
static int IDATA_MAX = QR_IDATA;
static int idataN;

/* References to external names and local symbols. */
static int REF_MAX;
static int *refName;     /* Name pool index (external), or -1. */
static int *refType;
static int *refOffs;
static int *refLocal;    /* 1 = local reference (own symbol) */
static int *refDone;     /* Marked while emitting external names. */
static int refN;

static char lxTmp[4096];
static int LXTMP_MAX = 4096;

static char outBuf[8192];
static int outN;
static char *outFp;

/* Section identifiers */
static int SECT_NONE = 0;
static int SECT_CODE = 1;
static int SECT_IDATA = 2;     /* vsect: initialized data */
static int SECT_UDATA = 3;     /* vsect: reserved data (ds) */
static int SECT_ABS = 4;       /* equ/set: absolute value */
static int SECT_EXTERN = 5;
static int SECT_RDATA = 6;     /* vsect remote: reserved remote data (ds) */

/* Psect parameters. */
static int psName;
static int psTyLan;
static int psAttRev;
static int psEdition;
static int psStack;
static int psEntry;
static int psTrap;
static int psSeen;

/* Initialized (dc) and reserved (ds) vsect data each have their OWN address
   space, both starting at zero. Example "d1 dc.l / d2 dc.l / u1 ds.b 4 / u2
   ds.b 4": the addresses are 0,4 and 0,4, with idatsz=8 and statstorage=8. */
static int idataPC;
static int udataPC;
static int statStorage;        /* Reserved size in the vsect. */

/* "vsect remote" -- a THIRD address space, also starting at zero.
 *
 * PURPOSE: a non-remote vsect is addressed through d16(a6) and therefore
 * fits in 64 KB; the linker rejects larger allocations. Remote data is not
 * included in that window; the linker places it in the data area AFTER the
 * initialized data. Example with 8000 bytes of non-remote data, 8
 * initialized bytes and 70000 remote bytes: blk -> 0, iblk -> 8000,
 * rblk -> 8008, M$Mem = 78008. The data area is shared; remote changes the
 * order and disables the 64K check.
 *
 * Until 2026-09-07 qr68 silently discarded "remote": ROFs with and without
 * remote were identical and remotestatsiz remained zero. This blocked the
 * data-model change because the result could not pass through the linker.
 *
 * In the ROF, the size is stored in remotestatsiz (offset 44); symbols carry
 * type word $0002 (non-remote $0000, initialized $0001, remote $0002). */
static int rdataPC;
static int remoteStatStorage;  /* Reserved size in the remote vsect. */
static int inRemoteVsect;      /* 1 while a "vsect remote" is open. */

/* Fixed timestamp for reproducible output. -fdate= overrides it, so tests can
   set any timestamp. */
static int dtYear = 126;       /* Year - 1900. */
static int dtMonth = 1;
static int dtDay = 1;
static int dtHour = 0;
static int dtMin = 0;
static int dtSec = 0;

static int optVerbose;
static int optBranch;          /* -b: choose branch sizes explicitly. */
static int optMpu;             /* -m<n>: target CPU. */
static int optMpuSet;          /* 1 = -m<n> was specified. */
static int pass;               /* Pass number, starting at 1. */
static int emitting;           /* 1 = final pass; emit into the buffers. */
static int symMoved;           /* 1 = a value changed during this pass. */

/* The org counter is NOT the location within a section: "org" sets it,
   "do.b/.w/.l" place names on it, and "." reads it. Definition files describe
   their structures this way. Example: "org 4 / A do.b 1 / B do.w 1 / C do.l 2"
   gives A=4, B=6, C=8 -- do.w and do.l first align to an EVEN address (not to
   their own width), do.b does not. And "org" does not move the location in the
   section at all: after "nop / org 8" the next label is at 2. */
static int orgPC;

/* Current source-line state. */
static int curFile;
static int curLine;
static int curSect;
static int curPC;              /* Offset within the current section. */
static int Q9_LINE_MAX;
static int q9SourceLine;
static int q9SourceName;
static int q9LineN;
static int *q9LineOffset;
static int *q9LineNumber;
static int *q9LineSource;
/* Location where the CURRENT statement starts. This is exactly what "*"
   returns for the entire statement: "dc.w *,*,*" at offset 2 produces three
   values of $0002. Using the advancing location would be wrong from the second
   value onward; existing sources rely on this behavior. */
static int stmtPC;

/* ============================================================= Characters == */
/*-------------------------------------------------------------------------------------------------
 * Function:    isSpaceCh
 * Description: Test whether a character is white space (blank or tab).
 * Parameter:   int c                                 character code
 * Return:      int                                   1 if white space
 *-------------------------------------------------------------------------------------------------*/
static int isSpaceCh(int c)
{
	if (c == ' ' || c == 9 || c == 11 || c == 12 || c == 13)
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isDigitCh
 * Description: Test whether a character is a decimal digit.
 * Parameter:   int c                                 character code
 * Return:      int                                   1 if digit
 *-------------------------------------------------------------------------------------------------*/
static int isDigitCh(int c)
{
	if (c >= '0' && c <= '9')
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isAlphaCh
 * Description: Test whether a character may start a symbol name (letter, "_", "." or "$").
 * Parameter:   int c                                 character code
 * Return:      int                                   1 if it may start a name
 *-------------------------------------------------------------------------------------------------*/
static int isAlphaCh(int c)
{
	if (c >= 'a' && c <= 'z')
		return 1;
	if (c >= 'A' && c <= 'Z')
		return 1;
	if (c == '_' || c == '.' || c == '$')
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isSymCh
 * Description: Test whether a character may appear inside a symbol name.
 * Parameter:   int c                                 character code
 * Return:      int                                   1 if it is a name character
 *-------------------------------------------------------------------------------------------------*/
static int isSymCh(int c)
{
	if (isAlphaCh(c) || isDigitCh(c))
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    lowerCh
 * Description: Convert an ASCII letter to lowercase; other characters are returned unchanged.
 * Parameter:   int c                                 character code
 * Return:      int                                   lowercase character code
 *-------------------------------------------------------------------------------------------------*/
static int lowerCh(int c)
{
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strLen
 * Description: Return the length of a NUL-terminated string.
 * Parameter:   const char *s                         string
 * Return:      int                                   length in bytes
 *-------------------------------------------------------------------------------------------------*/
static int strLen(const char *s)
{
	int n;

	n = 0;
	while (s[n] != 0)
		n++;
	return n;
}

/* ================================================================== Pool == */
static void fatal(const char *msg, const char *detail);
static void qrGrowPool(int need);
static void qrGrowPent(int need);
static void qrGrowSym(int need);
static void qrGrowRef(int need);
static void qrGrowLines(int need);

/*-------------------------------------------------------------------------------------------------
 * Function:    poolAt
 * Description: Return the text of a name stored in the name pool.
 * Parameter:   int idx                               pool index
 * Return:      char*                                 NUL-terminated name
 *-------------------------------------------------------------------------------------------------*/
static char *poolAt(int idx)
{
	return &pool[idx];
}

/* Name hash kept small so it remains inexpensive on the 68030. */
/*-------------------------------------------------------------------------------------------------
 * Function:    nameHash
 * Description: Compute the hash bucket of a name of the given length.
 * Parameter:   const char *s                         name text
 *              int n                                 name length
 * Return:      int                                   bucket index
 *-------------------------------------------------------------------------------------------------*/
static int nameHash(const char *s, int n)
{
	int h;
	int i;

	h = 0;
	for (i = 0; i < n; i++)
		h = h * 31 + (s[i] & 255);
	if (h < 0)
		h = -h;
	return h & (POOLHASH_MAX - 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    internN
 * Description: Store a name of the given length in the name pool, or find it when it is already
 *              there.
 * Parameter:   const char *s                         name text
 *              int n                                 name length
 * Return:      int                                   pool index of the name
 *-------------------------------------------------------------------------------------------------*/
static int internN(const char *s, int n)
{
	int j;
	int idx;
	int same;
	int h;
	int e;

	/* Use a hash table: linear search through the name pool was the most
	   expensive part for 12,000 names. Each chain entry stores a pool offset. */
	h = nameHash(s, n);
	e = poolHead[h];
	while (e >= 0) {
		idx = pentOff[e];
		same = 1;
		for (j = 0; j < n; j++) {
			if (pool[idx + j] != s[j]) {
				same = 0;
				j = n;
			}
		}
		if (same && pool[idx + n] == 0)
			return idx;
		e = pentNext[e];
	}
	qrGrowPool(poolTop + n + 2);
	qrGrowPent(pentN + 1);
	idx = poolTop;
	for (j = 0; j < n; j++)
		pool[idx + j] = s[j];
	pool[idx + n] = 0;
	poolTop = poolTop + n + 1;
	pentOff[pentN] = idx;
	pentNext[pentN] = poolHead[h];
	poolHead[h] = pentN;
	pentN++;
	return idx;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    intern
 * Description: Store a NUL-terminated name in the name pool, or find it when it is already there.
 * Parameter:   const char *s                         name text
 * Return:      int                                   pool index of the name
 *-------------------------------------------------------------------------------------------------*/
static int intern(const char *s)
{
	return internN(s, strLen(s));
}

/* Consume the QCC comment transport emitted by qir68k. The filename is
   hex-encoded so spaces and assembler comment syntax cannot corrupt it. */
/*-------------------------------------------------------------------------------------------------
 * Function:    q9SourceMarker
 * Description: Recognize the QCC source-position marker in the current line and record the original
 *              C file and line for the debug line table.
 * Parameter:   none
 * Return:      int                                   1 if the line was a marker
 *-------------------------------------------------------------------------------------------------*/
static int q9SourceMarker(void)
{
	const char *p = lxTmp;
	char file[512];
	int line = 0, n = 0, hi, lo;
	if (*p == '*' || *p == ';') p++;
	if (p[0] != '@' || p[1] != 'Q' || p[2] != '9' || p[3] != 'S' ||
	    p[4] != 'R' || p[5] != 'C' || p[6] != ' ') return 0;
	p += 7;
	if (*p < '0' || *p > '9') return 0;
	while (*p >= '0' && *p <= '9') { if (line < 1000000) line = line * 10 + (*p - '0'); p++; }
	if (*p++ != ' ') return 0;
	while (p[0] && p[1] && n + 1 < (int)sizeof(file)) {
		hi = p[0] >= '0' && p[0] <= '9' ? p[0] - '0' : p[0] >= 'a' && p[0] <= 'f' ? p[0] - 'a' + 10 : p[0] >= 'A' && p[0] <= 'F' ? p[0] - 'A' + 10 : -1;
		lo = p[1] >= '0' && p[1] <= '9' ? p[1] - '0' : p[1] >= 'a' && p[1] <= 'f' ? p[1] - 'a' + 10 : p[1] >= 'A' && p[1] <= 'F' ? p[1] - 'A' + 10 : -1;
		if (hi < 0 || lo < 0) return 0;
		file[n++] = (char)(hi * 16 + lo); p += 2;
	}
	file[n] = 0;
	if (line <= 0 || n == 0) return 0;
	q9SourceLine = line;
	q9SourceName = intern(file);
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9LineAdd
 * Description: Add an entry to the QCC line table unless it repeats the previous entry.
 * Parameter:   int offset                            code offset
 *              int line                              C source line
 *              int source                            pool index of the C source file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9LineAdd(int offset, int line, int source)
{
	if (q9LineN > 0 && q9LineOffset[q9LineN - 1] == offset &&
	    q9LineNumber[q9LineN - 1] == line && q9LineSource[q9LineN - 1] == source)
		return;
	qrGrowLines(q9LineN + 1);
	q9LineOffset[q9LineN] = offset;
	q9LineNumber[q9LineN] = line;
	q9LineSource[q9LineN] = source;
	q9LineN++;
}

/* ========================================================= Diagnostics === */
/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print a diagnostic with file name and line number and terminate the program.
 * Parameter:   const char *msg                       message text
 *              const char *detail                    additional detail, may be empty
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char *msg, const char *detail)
{
	const char *fn;

	fn = "<no file>";
	if (curFile >= 0 && curFile < FILE_MAX && flName[curFile] > 0)
		fn = poolAt(flName[curFile]);
	printf("qr68: %s:%d: %s%s\n", fn, curLine, msg, detail);
	exit(1);
}

/* ================================================================== Files = */
/*-------------------------------------------------------------------------------------------------
 * Function:    fileLoad
 * Description: Verify that a source file can be opened and register its path.
 * Parameter:   const char *path                      file path
 * Return:      int                                   file id, -1 if the file cannot be opened
 *-------------------------------------------------------------------------------------------------*/
static int fileLoad(const char *path)
{
	char *fp;
	int id;

	fp = fopen(path, "r");
	if (fp == 0)
		return -1;
	fclose(fp);
	if (flN >= FILE_MAX)
		fatal("too many files (FILE_MAX)", "");
	id = flN;
	flName[id] = intern(path);
	flStart[id] = 0;
	flEnd[id] = -1;
	flN++;
	if (optVerbose)
		printf("qr68: source: %s\n", path);
	return id;
}

/* Reuse the registered path when an include appears on another pass. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fileFind
 * Description: Look up a file that is already loaded.
 * Parameter:   const char *path                      file path
 * Return:      int                                   file id, -1 if not loaded
 *-------------------------------------------------------------------------------------------------*/
static int fileFind(const char *path)
{
	int name;
	int i;

	name = intern(path);
	for (i = 0; i < flN; i++) {
		if (flName[i] == name)
			return i;
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fileGet
 * Description: Return the id of a file, loading it on first use.
 * Parameter:   const char *path                      file path
 * Return:      int                                   file id, -1 if the file cannot be opened
 *-------------------------------------------------------------------------------------------------*/
static int fileGet(const char *path)
{
	int id;

	id = fileFind(path);
	if (id >= 0)
		return id;
	return fileLoad(path);
}

/* ================================================================ Symbols = */
/* Symbols are found through their pool index, which is already unique, so a
   hash of that index is sufficient. */
/*-------------------------------------------------------------------------------------------------
 * Function:    symBucket
 * Description: Return the hash bucket of a symbol name.
 * Parameter:   int name                              pool index of the name
 * Return:      int                                   bucket index
 *-------------------------------------------------------------------------------------------------*/
static int symBucket(int name)
{
	int h;

	h = name & (SYMHASH_MAX - 1);
	return h;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    symFind
 * Description: Look up a symbol by name.
 * Parameter:   int name                              pool index of the name
 * Return:      int                                   symbol index, -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int symFind(int name)
{
	int i;

	i = symHead[symBucket(name)];
	while (i >= 0) {
		if (symName[i] == name)
			return i;
		i = symNext[i];
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    symIntern
 * Description: Look up a symbol by name and create it when it does not exist yet.
 * Parameter:   int name                              pool index of the name
 * Return:      int                                   symbol index
 *-------------------------------------------------------------------------------------------------*/
static int symIntern(int name)
{
	int s;

	s = symFind(name);
	if (s >= 0)
		return s;
	qrGrowSym(symN + 1);
	s = symN;
	symNext[s] = symHead[symBucket(name)];
	symHead[symBucket(name)] = s;
	symName[s] = name;
	symValue[s] = 0;
	symSect[s] = SECT_NONE;
	symDefined[s] = 0;
	symGlobal[s] = 0;
	symUsed[s] = 0;
	symPass[s] = 0;
	symExt[s] = -1;
	symIsSet[s] = 0;
	symSnapped[s] = 0;
	symN++;
	return s;
}

/* Define or confirm a symbol. With track enabled, changes from the previous
   pass count as movement; addresses remain provisional until stable. Tracking
   is disabled for set because its value may change several times per pass. */
/*-------------------------------------------------------------------------------------------------
 * Function:    symDefine
 * Description: Define a symbol or confirm its definition; with tracking, a changed value marks the
 *              pass as not yet stable.
 * Parameter:   int name                              pool index of the name
 *              int value                             value
 *              int sect                              section (SECT_*)
 *              int global                            1 if the symbol is global
 *              int track                             1 if changes count as movement
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void symDefine(int name, int value, int sect, int global, int track)
{
	int s;

	s = symIntern(name);
	if (symDefined[s] && pass == 1 && track)
		fatal("symbol defined twice: ", poolAt(name));
	if (track && symDefined[s] &&
	    (symValue[s] != value || symSect[s] != sect))
		symMoved = 1;
	symValue[s] = value;
	symSect[s] = sect;
	symDefined[s] = 1;
	symPass[s] = pass;
	if (global)
		symGlobal[s] = 1;
}

/* ============================================================= Line reader */
/* Return the logical character: CR, CR+LF and LF are all reported as LF. Text
   files on the target system end lines with CR; without normalization the
   complete file becomes one line. */
static int rdPeekCh;
static int rdPeekPos;
static int rdPeekLine;
static int rdPos;

/*-------------------------------------------------------------------------------------------------
 * Function:    sourceByte
 * Description: Read a source byte through a reusable buffer or from an expansion block.
 * Parameter:   int position                          byte offset in the current source
 * Return:      int                                   byte value or -1 at end of source
 *-------------------------------------------------------------------------------------------------*/
static int sourceByte(int position)
{
	int base;
	int block;
	char *chunk;

	if (flEnd[curFile] >= 0) {
		if (position >= flEnd[curFile]) return -1;
		block = position >> QR_BLOCK_SHIFT;
		chunk = expBlocks[block];
		return chunk[position & QR_BLOCK_MASK] & 255;
	}
	if (sourceFileId != curFile) {
		if (sourceFile) fclose(sourceFile);
		sourceFile = fopen(poolAt(flName[curFile]), "r");
		if (!sourceFile) fatal("cannot reopen source: ", poolAt(flName[curFile]));
		sourceFileId = curFile;
		sourceBase = -1;
	}
	base = position & ~QR_BLOCK_MASK;
	if (base != sourceBase) {
		if (fseek(sourceFile, base, 0) != 0) fatal("cannot seek source: ", poolAt(flName[curFile]));
		sourceCount = fread(sourceBuf, 1, QR_BLOCK_SIZE, sourceFile);
		sourceBase = base;
	}
	if (position - sourceBase >= sourceCount) return -1;
	return sourceBuf[position - sourceBase] & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rdPeek
 * Description: Return the next logical source character without consuming it; CR, CR+LF and LF are
 *              all returned as LF.
 * Parameter:   none
 * Return:      int                                   character code, -1 at end of file
 *-------------------------------------------------------------------------------------------------*/
static int rdPeek(void)
{
	int c;

	c = sourceByte(rdPos);
	if (c < 0) {
		rdPeekCh = -1;
		rdPeekPos = rdPos;
		rdPeekLine = curLine;
		return -1;
	}
	if (c == 13) {
		rdPeekCh = 10;
		rdPeekPos = rdPos + 1;
		if (sourceByte(rdPeekPos) == 10) rdPeekPos++;
		rdPeekLine = curLine + 1;
		return 10;
	}
	rdPeekCh = c;
	rdPeekPos = rdPos + 1;
	rdPeekLine = curLine;
	if (c == 10) rdPeekLine++;
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rdTake
 * Description: Consume the character returned by rdPeek().
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void rdTake(void)
{
	rdPos = rdPeekPos;
	curLine = rdPeekLine;
}

/* Include stack for "use". */
static int USE_MAX = 16;
static int useFile[16];
static int usePos[16];
static int useLine[16];
static int useExp[16];         /* Expansion-stack position at entry. */
static int useDepth;

/* Read one line into lxTmp without its newline. Return 0 at the outermost
   end of file; an included-file end silently returns to its includer. */
/*-------------------------------------------------------------------------------------------------
 * Function:    readLine
 * Description: Read the next source line into lxTmp, returning from included files and macro
 *              expansions at their end.
 * Parameter:   none
 * Return:      int                                   1 if a line was read, 0 at the end of the main file
 *-------------------------------------------------------------------------------------------------*/
static int readLine(void)
{
	int n;
	int c;

	n = 0;
	c = rdPeek();
	while (c < 0 && useDepth > 0) {
		useDepth--;
		curFile = useFile[useDepth];
		rdPos = usePos[useDepth];
		curLine = useLine[useDepth];
		expTop = useExp[useDepth];
		c = rdPeek();
	}
	if (c < 0)
		return 0;
	while (1) {
		c = rdPeek();
		if (c < 0)
			break;
		rdTake();
		if (c == 10)
			break;
		if (n + 1 >= LXTMP_MAX)
			fatal("line too long (LXTMP_MAX)", "");
		lxTmp[n] = c;
		n++;
	}
	lxTmp[n] = 0;
	return 1;
}

/* ========================================================= Expressions ==== */
/* Native assembler syntax: $hex, %binary, @octal, 'z' character, and decimal;
   operators + - * / & (and) ! (or) << >>, unary - + ^ (not), and parentheses.
   "*" alone is the current location; "." is the org counter. "^" is unary (not
   XOR), and "~" is not supported. */
static const char *exP;
static int exSect;             /* Section referenced by the result. */
static int exExtern;           /* External-name pool index, or -1. */
/* The RELOCATABLE TERMS of an expression, with signs. "PD_PAR-PD_OPT+M$DTyp"
   is not resolved; instead THREE references are stored at the same offset:
   $0030, $0070 (the $40 means "subtract") and $0030. Likewise "dc.l EA+EB"
   gives two references and "dc.l base+base" two local ones. Only a DIFFERENCE
   of two module-local quantities is computed, and no reference is emitted at
   all -- even across section boundaries ("dc.l dat-base" with dat in the
   vsect: value 0, no reference). The indirection tables of QCC's -largedata
   depend on exactly this.

   Terms are stored in three slots: 0 and 1 for instruction operands, and 2 for
   the expression currently being evaluated. */
static int TERM_MAX = 8;
static int termSect[24];       /* SECT_CODE/IDATA/UDATA/EXTERN */
static int termName[24];       /* Pool index for EXTERN, otherwise -1 */
static int termNeg[24];        /* 1 = term is subtracted */
static int termN[3];
static int TERM_CUR = 2;       /* Slot of the active expression */

/*-------------------------------------------------------------------------------------------------
 * Function:    termAdd
 * Description: Append a relocatable term to the expression currently being evaluated.
 * Parameter:   int sect                              section of the term (SECT_*)
 *              int name                              pool index of an external name, or -1
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void termAdd(int sect, int name)
{
	if (termN[2] >= TERM_MAX)
		fatal("too many relocatable terms in one expression (TERM_MAX)",
		      "");
	termSect[16 + termN[2]] = sect;
	termName[16 + termN[2]] = name;
	termNeg[16 + termN[2]] = 0;
	termN[2]++;
}

/* Remove pairs consisting of an added and a subtracted module-local term; such
   differences are evaluated. External names remain, including EA-EB. */
/*-------------------------------------------------------------------------------------------------
 * Function:    termFold
 * Description: Remove pairs of added and subtracted module-local terms from the current expression.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void termFold(void)
{
	int i;
	int j;
	int k;

	i = 0;
	while (i < termN[2]) {
		if (termSect[16 + i] == SECT_EXTERN || termNeg[16 + i]) {
			i++;
			continue;
		}
		j = 0;
		while (j < termN[2] &&
		       (termSect[16 + j] == SECT_EXTERN || !termNeg[16 + j]))
			j++;
		if (j >= termN[2]) {
			i++;
			continue;
		}
		/* Remove i and j, starting with the higher index. */
		if (j < i) {
			k = i;
			i = j;
			j = k;
		}
		for (k = j; k + 1 < termN[2]; k++) {
			termSect[16 + k] = termSect[16 + k + 1];
			termName[16 + k] = termName[16 + k + 1];
			termNeg[16 + k] = termNeg[16 + k + 1];
		}
		termN[2]--;
		for (k = i; k + 1 < termN[2]; k++) {
			termSect[16 + k] = termSect[16 + k + 1];
			termName[16 + k] = termName[16 + k + 1];
			termNeg[16 + k] = termNeg[16 + k + 1];
		}
		termN[2]--;
		i = 0;
	}
}

/* 1 means the expression contains a name that cannot be known yet. This is
   possible only on the first pass; later an unknown name is truly external.
   While open, only operand length is counted; value and range checks wait for
   the next pass. */
static int exOpen;

static int exprTop(void);

/*-------------------------------------------------------------------------------------------------
 * Function:    exSkip
 * Description: Skip white space in the expression text.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void exSkip(void)
{
	while (exP[0] != 0 && isSpaceCh(exP[0] & 255))
		exP = exP + 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exDigitVal
 * Description: Return the value of a digit in the given number base.
 * Parameter:   int c                                 character code
 *              int base                              number base
 * Return:      int                                   digit value, -1 if not a valid digit
 *-------------------------------------------------------------------------------------------------*/
static int exDigitVal(int c, int base)
{
	int v;

	v = -1;
	if (c >= '0' && c <= '9')
		v = c - '0';
	else if (c >= 'a' && c <= 'f')
		v = c - 'a' + 10;
	else if (c >= 'A' && c <= 'F')
		v = c - 'A' + 10;
	if (v < 0 || v >= base)
		return -1;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exNumber
 * Description: Read an unsigned number in the given base from the expression text.
 * Parameter:   int base                              number base
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int exNumber(int base)
{
	int v;
	int d;

	v = 0;
	d = exDigitVal(exP[0] & 255, base);
	if (d < 0)
		fatal("number expected", "");
	while (d >= 0) {
		v = v * base + d;
		exP = exP + 1;
		d = exDigitVal(exP[0] & 255, base);
	}
	return v;
}

/* An expression refers either to nothing (SECT_ABS) or to one relocatable
   section. The operators enforce this: SYM-SYM in one section is absolute,
   while SYM+SYM is not. */
/* Does the subexpression read since mark contain a relocatable term? Such a
   value cannot be multiplied, divided, shifted or bitwise-combined. Fold
   cancellations first because "(*-BaudTabl)/2" is an absolute constant.
   Only the current subexpression counts, not the complete expression. */
/*-------------------------------------------------------------------------------------------------
 * Function:    exNeedAbsSince
 * Description: Abort when the subexpression read since a mark contains a relocatable term.
 * Parameter:   int mark                              term count at the start of the subexpression
 *              const char *what                      name of the operation for the message
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void exNeedAbsSince(int mark, const char *what)
{
	if (exOpen)
		return;
	termFold();
	if (termN[2] > mark)
		fatal("section reference not possible in this expression: ", what);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exPrimary
 * Description: Evaluate a primary expression: number, character constant, symbol, location, unary
 *              operator or parenthesized expression.
 * Parameter:   none
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int exPrimary(void)
{
	int v;
	int n;
	int name;
	int s;

	exSkip();
	if (exP[0] == 0)
		fatal("expression ends prematurely", "");

	if (exP[0] == '(') {
		exP = exP + 1;
		v = exprTop();
		exSkip();
		if (exP[0] != ')')
			fatal("\")\" missing in expression", "");
		exP = exP + 1;
		return v;
	}
	if (exP[0] == '-') {
		int mark;

		exP = exP + 1;
		mark = termN[2];
		v = -exPrimary();
		exNeedAbsSince(mark, "unary minus");
		return v;
	}
	if (exP[0] == '+') {
		exP = exP + 1;
		return exPrimary();
	}
	if (exP[0] == '^') {
		/* In the native syntax "^" is unary NOT, not XOR: dc.b ^$0f
		   yields $f0, while $ff^$0f is rejected. "~" is not supported. */
		{
			int mark;

			exP = exP + 1;
			mark = termN[2];
			v = ~exPrimary();
			exNeedAbsSince(mark, "unary not");
		}
		return v;
	}
	if (exP[0] == '$') {
		exP = exP + 1;
		exSect = SECT_ABS;
		return exNumber(16);
	}
	if (exP[0] == '%') {
		exP = exP + 1;
		exSect = SECT_ABS;
		return exNumber(2);
	}
	if (exP[0] == '@') {
		exP = exP + 1;
		exSect = SECT_ABS;
		return exNumber(8);
	}
	if (exP[0] == 39) {
		/* Character constant: 'A' or multiple characters. */
		exP = exP + 1;
		exSect = SECT_ABS;
		v = 0;
		while (exP[0] != 0 && exP[0] != 39) {
			v = (v << 8) | (exP[0] & 255);
			exP = exP + 1;
		}
		if (exP[0] == 39)
			exP = exP + 1;
		return v;
	}
	if (exP[0] == '*') {
		/* Current location in the section. Outside a section it is
		   undefined ("undefined org"). */
		exP = exP + 1;
		if (curSect == SECT_NONE)
			fatal("\"*\" outside a section", "");
		exSect = curSect;
		termAdd(curSect, -1);
		return stmtPC;
	}
	if (exP[0] == '.' && !isSymCh(exP[1] & 255)) {
		/* "." is the org counter, not the section location. "SIZE equ ."
		   returns the post-directive value, including inside a psect. */
		exP = exP + 1;
		exSect = SECT_ABS;
		return orgPC;
	}
	if (isDigitCh(exP[0] & 255)) {
		exSect = SECT_ABS;
		/* "0x100" is accepted in addition to "$100"; uppercase "0X10"
		   is rejected. */
		if (exP[0] == '0' && exP[1] == 'x') {
			exP = exP + 2;
			return exNumber(16);
		}
		return exNumber(10);
	}

	if (isAlphaCh(exP[0] & 255)) {
		n = 0;
		while (isSymCh(exP[0] & 255)) {
			lxTmp[LXTMP_MAX - 512 + n] = exP[0];
			n++;
			if (n >= 250)
				fatal("symbol name too long", "");
			exP = exP + 1;
		}
		name = internN(&lxTmp[LXTMP_MAX - 512], n);
		s = symIntern(name);
		symUsed[s] = 1;
		if (!symDefined[s]) {
			/* A forward reference is normal on the first pass. If it remains
			   undefined afterwards, it is external and recorded by the caller. */
			exExtern = name;
			exSect = SECT_EXTERN;
			termAdd(SECT_EXTERN, name);
			if (pass == 1)
				exOpen = 1;
			return 0;
		}
		exSect = symSect[s];
		if (exSect == SECT_NONE)
			exSect = SECT_ABS;
		if (exSect == SECT_CODE || exSect == SECT_IDATA ||
		    exSect == SECT_UDATA || exSect == SECT_RDATA) {
			termAdd(exSect, -1);
		} else if (exSect == SECT_EXTERN && symExt[s] >= 0) {
			exExtern = symExt[s];
			termAdd(SECT_EXTERN, symExt[s]);
		}
		return symValue[s];
	}

	fatal("unexpected character in expression: ", exP);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exMul
 * Description: Evaluate a product or quotient.
 * Parameter:   none
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int exMul(void)
{
	int v;
	int r;
	int mark;

	mark = termN[2];
	v = exPrimary();
	while (1) {
		exSkip();
		if (exP[0] == '*' && exP[1] != 0) {
			exNeedAbsSince(mark, "multiplication");
			exP = exP + 1;
			mark = termN[2];
			v = v * exPrimary();
			exNeedAbsSince(mark, "multiplication");
			continue;
		}
		if (exP[0] == '/') {
			exNeedAbsSince(mark, "division");
			exP = exP + 1;
			mark = termN[2];
			r = exPrimary();
			exNeedAbsSince(mark, "division");
			if (r == 0)
				fatal("division by zero in expression", "");
			v = v / r;
			continue;
		}
		break;
	}
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exAdd
 * Description: Evaluate a sum or difference.
 * Parameter:   none
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int exAdd(void)
{
	int v;
	int r;
	int mark;
	int i;

	v = exMul();
	while (1) {
		exSkip();
		if (exP[0] != '+' && exP[0] != '-')
			break;
		if (exP[0] == '+') {
			exP = exP + 1;
			v = v + exMul();
		} else {
			exP = exP + 1;
			mark = termN[2];
			r = exMul();
			v = v - r;
			/* Every term added on the right contributes negatively. */
			for (i = mark; i < termN[2]; i++)
				termNeg[16 + i] = !termNeg[16 + i];
		}
	}
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exShift
 * Description: Evaluate a shift expression.
 * Parameter:   none
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int exShift(void)
{
	int v;
	int mark;

	mark = termN[2];
	v = exAdd();
	while (1) {
		exSkip();
		if (exP[0] == '<' && exP[1] == '<') {
			exNeedAbsSince(mark, "shift operator");
			exP = exP + 2;
			mark = termN[2];
			v = v << exAdd();
			exNeedAbsSince(mark, "shift operator");
			continue;
		}
		if (exP[0] == '>' && exP[1] == '>') {
			exNeedAbsSince(mark, "shift operator");
			exP = exP + 2;
			mark = termN[2];
			v = v >> exAdd();
			exNeedAbsSince(mark, "shift operator");
			continue;
		}
		break;
	}
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    exprTop
 * Description: Evaluate a complete expression including the bitwise operators.
 * Parameter:   none
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int exprTop(void)
{
	int v;
	int mark;

	mark = termN[2];
	v = exShift();
	while (1) {
		exSkip();
		if (exP[0] == '&') {
			exNeedAbsSince(mark, "AND operation");
			exP = exP + 1;
			mark = termN[2];
			v = v & exShift();
			exNeedAbsSince(mark, "AND operation");
			continue;
		}
		if (exP[0] == '!' || exP[0] == '|') {
			/* In the native syntax "!" is bitwise OR; "|" also
			   works. Both forms are accepted because existing
			   sources use each spelling. */
			exNeedAbsSince(mark, "OR operation");
			exP = exP + 1;
			mark = termN[2];
			v = v | exShift();
			exNeedAbsSince(mark, "OR operation");
			continue;
		}
		break;
	}
	return v;
}

/* Evaluate an expression string. exSect/exExtern describe the referenced
   section or external symbol afterwards. */
/*-------------------------------------------------------------------------------------------------
 * Function:    evalExpr
 * Description: Evaluate an expression string; exSect and exExtern describe the referenced section
 *              or external symbol afterwards.
 * Parameter:   const char *s                         expression text
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int evalExpr(const char *s)
{
	int v;

	exP = s;
	exSect = SECT_ABS;
	exExtern = -1;
	exOpen = 0;
	termN[2] = 0;
	v = exprTop();
	/* The complete expression must be consumed. Without this check an unknown
	   numeric form could silently produce a wrong value. */
	exSkip();
	if (exP[0] != 0)
		fatal("rest of expression cannot be evaluated: ", exP);
	termFold();
	/* exSect/exExtern describe the single remaining term, when there is one;
	   branch and PC-relative checks depend on this information. */
	exSect = SECT_ABS;
	exExtern = -1;
	if (termN[2] > 0) {
		exSect = termSect[16];
		if (exSect == SECT_EXTERN)
			exExtern = termName[16];
	}
	return v;
}

/* ================================================================ Output ==== */
/*-------------------------------------------------------------------------------------------------
 * Function:    outFlush
 * Description: Write the buffered output bytes to the object file.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outFlush(void)
{
	if (outN > 0) {
		if (fwrite(outBuf, 1, outN, outFp) != outN)
			fatal("output could not be written", "");
		outN = 0;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outByte
 * Description: Append one byte to the object file.
 * Parameter:   int b                                 byte value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outByte(int b)
{
	if (outN >= 8192)
		outFlush();
	outBuf[outN] = b & 255;
	outN++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outWord
 * Description: Append one big-endian word to the object file.
 * Parameter:   int w                                 word value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outWord(int w)
{
	outByte(w >> 8);
	outByte(w);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outLong
 * Description: Append one big-endian long word to the object file.
 * Parameter:   int l                                 long word value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outLong(int l)
{
	outByte(l >> 24);
	outByte(l >> 16);
	outByte(l >> 8);
	outByte(l);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outStrZ
 * Description: Append a NUL-terminated string including the NUL to the object file.
 * Parameter:   const char *s                         string
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outStrZ(const char *s)
{
	int i;

	i = 0;
	while (s[i] != 0) {
		outByte(s[i]);
		i++;
	}
	outByte(0);
}

/* ============================================================ Emit code ==== */
/*-------------------------------------------------------------------------------------------------
 * Function:    putBlockByte
 * Description: Store one byte in a lazily allocated output block.
 * Parameter:   char **blocks                         output block table
 *              int position                          byte offset
 *              int value                             byte value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void putBlockByte(char **blocks, int position, int value)
{
	int block;
	char *chunk;

	block = position >> QR_BLOCK_SHIFT;
	if (!blocks[block]) {
		blocks[block] = malloc(QR_BLOCK_SIZE);
		if (!blocks[block]) fatal("out of memory for output", "");
	}
	chunk = blocks[block];
	chunk[position & QR_BLOCK_MASK] = value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getBlockByte
 * Description: Read one byte from an allocated output block.
 * Parameter:   char **blocks                         output block table
 *              int position                          byte offset
 * Return:      int                                   byte value
 *-------------------------------------------------------------------------------------------------*/
static int getBlockByte(char **blocks, int position)
{
	char *chunk;
	chunk = blocks[position >> QR_BLOCK_SHIFT];
	return chunk[position & QR_BLOCK_MASK] & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitByte
 * Description: Emit one byte into the current section and advance its location; bytes are stored
 *              only in the output pass.
 * Parameter:   int b                                 byte value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitByte(int b)
{
	/* Count codeN and idataN on every pass, not only while emitting: they are
	   also the current section locations. Store bytes only on the final pass;
	   otherwise addresses after an ends directive would be wrong during sizing. */
	if (curSect == SECT_CODE) {
		if (codeN >= CODE_MAX)
			fatal("code buffer full (CODE_MAX)", "");
		if (emitting)
			putBlockByte(codeBlocks, codeN, b & 255);
		codeN++;
	} else if (curSect == SECT_IDATA) {
		if (idataN >= IDATA_MAX)
			fatal("data buffer full (IDATA_MAX)", "");
		if (emitting)
			putBlockByte(idataBlocks, idataN, b & 255);
		idataN++;
		idataPC++;
		curPC = idataPC;
		return;
	} else if (curSect == SECT_UDATA || curSect == SECT_RDATA) {
		fatal("data in a reserved section", "");
	} else {
		fatal("code or data outside psect/vsect", "");
	}
	curPC++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitWord
 * Description: Emit one big-endian word into the current section.
 * Parameter:   int w                                 word value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitWord(int w)
{
	emitByte(w >> 8);
	emitByte(w);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLong
 * Description: Emit one big-endian long word into the current section.
 * Parameter:   int l                                 long word value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLong(int l)
{
	emitByte(l >> 24);
	emitByte(l >> 16);
	emitByte(l >> 8);
	emitByte(l);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    addRef
 * Description: Record a reference to an external name or a local symbol (output pass only).
 * Parameter:   int name                              pool index of an external name, or -1
 *              int type                              reference type word
 *              int offs                              offset of the reference
 *              int local                             1 for a local reference
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void addRef(int name, int type, int offs, int local)
{
	if (!emitting)
		return;
	qrGrowRef(refN + 1);
	refName[refN] = name;
	refType[refN] = type;
	refOffs[refN] = offs;
	refLocal[refN] = local;
	refN++;
}

/* A reference type word consists of three parts:
     $20          the reference is IN the code (without the bit: in the
                  initialized data),
     $18/$10/$08  its size -- long word / word / byte,
     low bits     the TARGET section, as for globals: code 4, initialized
                  data 1, reserved data 0; an external name also 0.
   Examples: dc.l/dc.w/dc.b on a code label ($3c/$34/$2c), dc.l on initialized
   ($39) and on reserved data ($38), the same cases inside the vsect ($1c/$19)
   and "move.w #dat,d0" ($31). */
/*-------------------------------------------------------------------------------------------------
 * Function:    refTypeFor
 * Description: Build the reference type word for the current section, reference size and target
 *              section.
 * Parameter:   int size                              reference size in bytes
 *              int target                            target section (SECT_*)
 * Return:      int                                   type word
 *-------------------------------------------------------------------------------------------------*/
static int refTypeFor(int size, int target)
{
	int t;

	t = 0;
	if (curSect == SECT_CODE)
		t = 0x20;
	else if (curSect != SECT_IDATA)
		fatal("reference in a section without a known type word", "");
	if (size == 4)
		t = t | 0x18;
	else if (size == 2)
		t = t | 0x10;
	else if (size == 1)
		t = t | 0x08;
	else
		fatal("internal error: reference size", "");
	if (target == SECT_CODE)
		t = t | 4;
	else if (target == SECT_IDATA)
		t = t | 1;
	else if (target == SECT_RDATA)
		t = t | 2;
	else if (target != SECT_UDATA && target != SECT_EXTERN)
		fatal("internal error: reference target", "");
	return t;
}

/* PC-relative reference to an external name: use the same type word plus $80.
   "bsr ext", "bra ext", "beq ext", "lea ext(pc),a0" and "move.l ext(pc),d0"
   all give $00b0 = $80|$30, i.e. relative, word size, in code, unknown target.
   The short branch form is not allowed here ("illegal external reference"). */
/*-------------------------------------------------------------------------------------------------
 * Function:    refPcExtern
 * Description: Record a PC-relative reference to an external name at the current location.
 * Parameter:   int ext                               pool index of the external name
 *              int size                              reference size in bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void refPcExtern(int ext, int size)
{
	addRef(ext, 0x80 | refTypeFor(size, SECT_EXTERN), curPC, 0);
}

/* Add one reference for each relocatable expression term, all at the same
   location, as the ROF format expects. The location is the current position,
   so call this BEFORE emitting the bytes. "slot" selects the term slot: 0/1
   for the operands of an instruction, TERM_CUR for the expression just
   evaluated. */
/*-------------------------------------------------------------------------------------------------
 * Function:    refTerms
 * Description: Record one reference for each relocatable term of an operand or expression at the
 *              current location.
 * Parameter:   int slot                              term slot (0, 1 or TERM_CUR)
 *              int size                              reference size in bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void refTerms(int slot, int size)
{
	int i;
	int base;
	int t;

	base = slot * TERM_MAX;
	for (i = 0; i < termN[slot]; i++) {
		if (termSect[base + i] == SECT_EXTERN) {
			t = refTypeFor(size, SECT_EXTERN);
			if (termNeg[base + i])
				t = t | 0x40;
			addRef(termName[base + i], t, curPC, 0);
		} else {
			t = refTypeFor(size, termSect[base + i]);
			if (termNeg[base + i])
				t = t | 0x40;
			addRef(-1, t, curPC, 1);
		}
	}
}

/* ============================================================== selfCheck = */
/* Hash tables start empty; empty is represented by -1 because zero is a
   valid entry. */
/*-------------------------------------------------------------------------------------------------
 * Function:    qrGrowMem
 * Description: Grow a table from oldBytes to newBytes, the new part cleared.
 * Parameter:   char *p                               table, 0 at first
 *              int oldBytes                          old size in bytes
 *              int newBytes                          new size in bytes
 * Return:      char *                                the (possibly moved) table
 *-------------------------------------------------------------------------------------------------*/
static char *qrGrowMem(char *p, int oldBytes, int newBytes)
{
	char *q;
	int i;

	q = realloc(p, newBytes);
	if (q == 0)
		fatal("out of memory for a table", "");
	for (i = oldBytes; i < newBytes; i++)
		q[i] = 0;
	return q;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qrGrowInts
 * Description: Grow an int table from oldN to newN elements, the new part cleared.
 * Parameter:   int *p                                table, 0 at first
 *              int oldN                              old number of elements
 *              int newN                              new number of elements
 * Return:      int *                                 the (possibly moved) table
 *-------------------------------------------------------------------------------------------------*/
static int *qrGrowInts(int *p, int oldN, int newN)
{
	return (int *)qrGrowMem((char *)p, oldN * 4, newN * 4);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qrNewCap
 * Description: New capacity for a table that has to hold need elements: doubled, at least first.
 * Parameter:   int cap                               current capacity
 *              int need                              number of elements needed
 *              int first                             capacity of the first allocation
 * Return:      int                                   new capacity
 *-------------------------------------------------------------------------------------------------*/
static int qrNewCap(int cap, int need, int first)
{
	int n;

	n = cap > 0 ? cap * 2 : first;
	while (n < need)
		n = n * 2;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qrGrowPool
 * Description: Make the name pool hold need bytes.
 * Parameter:   int need                              bytes needed
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void qrGrowPool(int need)
{
	int n;

	if (need <= POOL_MAX)
		return;
	n = qrNewCap(POOL_MAX, need, 65536);
	pool = qrGrowMem(pool, POOL_MAX, n);
	POOL_MAX = n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qrGrowPent
 * Description: Make the name entry tables hold need entries.
 * Parameter:   int need                              entries needed
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void qrGrowPent(int need)
{
	int n;

	if (need <= PENT_MAX)
		return;
	n = qrNewCap(PENT_MAX, need, 4096);
	pentOff = qrGrowInts(pentOff, PENT_MAX, n);
	pentNext = qrGrowInts(pentNext, PENT_MAX, n);
	PENT_MAX = n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qrGrowSym
 * Description: Make all symbol tables hold need symbols.
 * Parameter:   int need                              symbols needed
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void qrGrowSym(int need)
{
	int n;

	if (need <= SYM_MAX)
		return;
	n = qrNewCap(SYM_MAX, need, 4096);
	marked = qrGrowInts(marked, SYM_MAX, n);
	symName = qrGrowInts(symName, SYM_MAX, n);
	symValue = qrGrowInts(symValue, SYM_MAX, n);
	symSect = qrGrowInts(symSect, SYM_MAX, n);
	symDefined = qrGrowInts(symDefined, SYM_MAX, n);
	symGlobal = qrGrowInts(symGlobal, SYM_MAX, n);
	symUsed = qrGrowInts(symUsed, SYM_MAX, n);
	symPass = qrGrowInts(symPass, SYM_MAX, n);
	symNext = qrGrowInts(symNext, SYM_MAX, n);
	symExt = qrGrowInts(symExt, SYM_MAX, n);
	symIsSet = qrGrowInts(symIsSet, SYM_MAX, n);
	symSnapVal = qrGrowInts(symSnapVal, SYM_MAX, n);
	symSnapSect = qrGrowInts(symSnapSect, SYM_MAX, n);
	symSnapped = qrGrowInts(symSnapped, SYM_MAX, n);
	SYM_MAX = n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qrGrowRef
 * Description: Make all reference tables hold need references.
 * Parameter:   int need                              references needed
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void qrGrowRef(int need)
{
	int n;

	if (need <= REF_MAX)
		return;
	n = qrNewCap(REF_MAX, need, 4096);
	refName = qrGrowInts(refName, REF_MAX, n);
	refType = qrGrowInts(refType, REF_MAX, n);
	refOffs = qrGrowInts(refOffs, REF_MAX, n);
	refLocal = qrGrowInts(refLocal, REF_MAX, n);
	refDone = qrGrowInts(refDone, REF_MAX, n);
	REF_MAX = n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qrGrowLines
 * Description: Make the QCC line table hold need entries.
 * Parameter:   int need                              entries needed
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void qrGrowLines(int need)
{
	int n;

	if (need <= Q9_LINE_MAX)
		return;
	n = qrNewCap(Q9_LINE_MAX, need, 4096);
	q9LineOffset = qrGrowInts(q9LineOffset, Q9_LINE_MAX, n);
	q9LineNumber = qrGrowInts(q9LineNumber, Q9_LINE_MAX, n);
	q9LineSource = qrGrowInts(q9LineSource, Q9_LINE_MAX, n);
	Q9_LINE_MAX = n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    hashInit
 * Description: Mark all hash table heads as empty.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void hashInit(void)
{
	int i;

	for (i = 0; i < POOLHASH_MAX; i++)
		poolHead[i] = -1;
	for (i = 0; i < SYMHASH_MAX; i++)
		symHead[i] = -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    selfCheck
 * Description: Verify that the size constants match the declared array sizes.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void selfCheck(void)
{
	int slot;

	/* pool, names, symbols and references grow on demand (qrGrow*) and are not checked here */
	slot = (int)sizeof(symHead) / SYMHASH_MAX;
	if ((int)sizeof(lxTmp) != LXTMP_MAX)
		fatal("internal error: LXTMP_MAX does not match lxTmp[]", "");
	if ((int)sizeof(flName) != FILE_MAX * slot)
		fatal("internal error: FILE_MAX does not match flName[]", "");
	if ((int)sizeof(poolHead) != POOLHASH_MAX * slot)
		fatal("internal error: POOLHASH_MAX does not match poolHead[]", "");
	if ((int)sizeof(symHead) != SYMHASH_MAX * slot)
		fatal("internal error: SYMHASH_MAX does not match symHead[]", "");

}

/* ========================================================= Line splitting */
/* Native source format: label in column 1, indented mnemonic, then operands,
   then comment. "*" in column 1 is a comment line. A label with ":" is GLOBAL:
   "start: rts" becomes a global ROF entry, while "start rts" does not. */
static char lnLabel[256];
static char lnOp[64];          /* Lowercase; instructions are case-insensitive. */
static char lnOpRaw[64];       /* Original spelling; macro names are not. */
static char lnArg[1024];
static int lnGlobal;

/*-------------------------------------------------------------------------------------------------
 * Function:    splitLine
 * Description: Split the current source line into label, mnemonic and operand field.
 * Parameter:   none
 * Return:      int                                   1 if the line contains a statement, 0 for a comment or empty line
 *-------------------------------------------------------------------------------------------------*/
static int splitLine(void)
{
	int i;
	int n;
	int c;
	int inStr;

	lnLabel[0] = 0;
	lnOp[0] = 0;
	lnOpRaw[0] = 0;
	lnArg[0] = 0;
	lnGlobal = 0;

	i = 0;
	c = lxTmp[0] & 255;
	if (c == 0)
		return 0;
	if (c == '*' || c == ';')
		return 0;

	/* Label field. It ends at whitespace OR a colon, also when the
	   mnemonic follows WITHOUT a separator: "DC_GetCluts:do.b 1" occurs in
	   existing sources and is valid ("lab1:nop" gives $4e71 with the
	   global label lab1 at 0). Without this rule "DC_GetCluts:do.b" became
	   the label and "1" the mnemonic. */
	if (!isSpaceCh(c)) {
		n = 0;
		while (lxTmp[i] != 0 && !isSpaceCh(lxTmp[i] & 255) &&
		       lxTmp[i] != ':') {
			if (n + 1 >= 256)
				fatal("label too long", "");
			lnLabel[n] = lxTmp[i];
			n++;
			i++;
		}
		lnLabel[n] = 0;
		if (lxTmp[i] == ':') {
			lnGlobal = 1;
			i++;
		}
	}

	/* Mnemonic. */
	while (lxTmp[i] != 0 && isSpaceCh(lxTmp[i] & 255))
		i++;
	n = 0;
	/* The mnemonic ends at whitespace, or directly before an operand that
	   starts with a character that never occurs in a mnemonic:
	     "ifeq(CPUType-SYS360)"  yes
	     "move.l(a0),d0"         yes  -> $2010
	     "andi.l#^$ff,d7"        yes
	     "moveq#7,d3"            yes
	     "bra.s*+2"              yes  (only the branch distance is reported)
	     "move.l-(a0),d4"        yes
	     "move.l$1234.w,d2"      NO -- "$" still belongs to the mnemonic
	                             ("bad mnemonic")
	   Therefore "$" is NOT a separator; the other four characters are. */
	while (lxTmp[i] != 0 && !isSpaceCh(lxTmp[i] & 255) &&
	       lxTmp[i] != '(' && lxTmp[i] != '#' && lxTmp[i] != '*' &&
	       lxTmp[i] != '-') {
		if (n + 1 >= 64)
			fatal("mnemonic too long", "");
		lnOpRaw[n] = lxTmp[i];
		lnOp[n] = lowerCh(lxTmp[i] & 255);
		n++;
		i++;
	}
	lnOp[n] = 0;
	lnOpRaw[n] = 0;

	/* Operands end at whitespace except inside quotes ("dc.b \"a b\"" must
	   remain a single field). */
	while (lxTmp[i] != 0 && isSpaceCh(lxTmp[i] & 255))
		i++;
	n = 0;
	inStr = 0;
	while (lxTmp[i] != 0) {
		c = lxTmp[i] & 255;
		if (c == '"' || c == 39) {
			if (inStr == 0)
				inStr = c;
			else if (inStr == c)
				inStr = 0;
		}
		if (inStr == 0 && isSpaceCh(c))
			break;
		if (n + 1 >= 1024)
			fatal("operand field too long", "");
		lnArg[n] = c;
		n++;
		i++;
	}
	lnArg[n] = 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    opIs
 * Description: Compare the mnemonic of the current line with a string.
 * Parameter:   const char *s                         string to compare
 * Return:      int                                   1 if equal
 *-------------------------------------------------------------------------------------------------*/
static int opIs(const char *s)
{
	int i;

	i = 0;
	while (s[i] != 0) {
		if (lnOp[i] != s[i])
			return 0;
		i++;
	}
	if (lnOp[i] != 0)
		return 0;
	return 1;
}

/* Return a mnemonic size suffix ("move.l" -> 'l'), or zero when absent. */
/*-------------------------------------------------------------------------------------------------
 * Function:    opSize
 * Description: Return the size suffix of the current mnemonic ("move.l" -> 'l').
 * Parameter:   none
 * Return:      int                                   suffix character, 0 if none
 *-------------------------------------------------------------------------------------------------*/
static int opSize(void)
{
	int i;

	i = 0;
	while (lnOp[i] != 0) {
		if (lnOp[i] == '.' && lnOp[i + 1] != 0 && lnOp[i + 2] == 0)
			return lnOp[i + 1];
		i++;
	}
	return 0;
}

/* Copy the mnemonic without its size suffix to buf. */
/*-------------------------------------------------------------------------------------------------
 * Function:    opBase
 * Description: Copy the current mnemonic without its size suffix.
 * Parameter:   char *buf                             destination buffer
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void opBase(char *buf)
{
	int i;

	i = 0;
	while (lnOp[i] != 0) {
		if (lnOp[i] == '.' && lnOp[i + 1] != 0 && lnOp[i + 2] == 0)
			break;
		buf[i] = lnOp[i];
		i++;
	}
	buf[i] = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    baseIs
 * Description: Compare two strings for equality.
 * Parameter:   const char *base                      mnemonic base
 *              const char *s                         string to compare
 * Return:      int                                   1 if equal
 *-------------------------------------------------------------------------------------------------*/
static int baseIs(const char *base, const char *s)
{
	int i;

	i = 0;
	while (s[i] != 0) {
		if (base[i] != s[i])
			return 0;
		i++;
	}
	if (base[i] != 0)
		return 0;
	return 1;
}

/* ============================================================== psect ==== */
/* psect name,ty_lan,att_rev,edition,stack,entry[,trapentry] The seven values
   are copied unchanged into the ROF header. If the seventh value is absent,
   utrap is -1. */
/*-------------------------------------------------------------------------------------------------
 * Function:    doPsect
 * Description: Process a psect directive and take over its header parameters.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doPsect(void)
{
	const char *p;
	int n;
	int vals[8];
	int nv;
	int i;
	int depth;

	if (psSeen)
		fatal("second psect", "");
	psSeen = 1;

	p = lnArg;
	n = 0;
	while (p[n] != 0 && p[n] != ',')
		n++;
	psName = internN(p, n);
	if (n == 0)
		fatal("psect without name", "");

	for (i = 0; i < 8; i++)
		vals[i] = 0;
	nv = 0;
	if (p[n] == ',')
		n++;
	while (p[n] != 0 && nv < 8) {
		int start;

		start = n;
		depth = 0;
		while (p[n] != 0) {
			if (p[n] == '(')
				depth++;
			else if (p[n] == ')')
				depth--;
			else if (p[n] == ',' && depth == 0)
				break;
			n++;
		}
		{
			int k;
			int len;

			len = n - start;
			for (k = 0; k < len; k++)
				lxTmp[LXTMP_MAX - 1024 + k] = p[start + k];
			lxTmp[LXTMP_MAX - 1024 + len] = 0;
		}
		vals[nv] = evalExpr(&lxTmp[LXTMP_MAX - 1024]);
		nv++;
		if (p[n] == ',')
			n++;
	}

	psTyLan = vals[0];
	psAttRev = vals[1];
	psEdition = vals[2];
	psStack = vals[3];
	psEntry = vals[4];
	if (nv >= 6)
		psTrap = vals[5];
	else
		psTrap = -1;

	curSect = SECT_CODE;
	curPC = 0;
}

/* ========================================================== dc / ds ====== */
/* Objects at least one word wide are aligned to an even address. Example "dc.b
   1,2,3 / nop": nop starts at 4 and the fill byte is at 3. */
/*-------------------------------------------------------------------------------------------------
 * Function:    alignEven
 * Description: Align the current location to an even address.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void alignEven(void)
{
	if (curSect == SECT_RDATA) {
		if ((rdataPC % 2) != 0) {
			rdataPC++;
			if (rdataPC > remoteStatStorage)
				remoteStatStorage = rdataPC;
			curPC = rdataPC;
		}
		return;
	}
	if (curSect == SECT_UDATA) {
		/* Reserved data is counted but not emitted. */
		if ((udataPC % 2) != 0) {
			udataPC++;
			if (udataPC > statStorage)
				statStorage = udataPC;
			curPC = udataPC;
		}
		return;
	}
	if (curSect != SECT_CODE && curSect != SECT_IDATA)
		return;
	if ((curPC % 2) != 0)
		emitByte(0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doDc
 * Description: Process a dc directive: emit constants and strings.
 * Parameter:   int size                              size suffix ('b', 'w' or 'l')
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doDc(int size)
{
	const char *p;
	int i;
	int v;
	int depth;
	int start;
	int len;
	int k;
	int q;

	p = lnArg;
	i = 0;
	if (p[0] == 0)
		fatal("dc without operands", "");

	while (p[i] != 0) {
		/* A string is recognized only inside double quotes. A
		   character literal is a NUMBER, not text: "dc.b 'abc'" is
		   rejected with "value out of range" (it is the value
		   $616263), while "dc.b \"a\"+1" is rejected with "bad
		   operand" -- text cannot take part in arithmetic. Values: 'a'
		   -> $61, 'ab' -> $6162, 'abcd' -> $61626364, and arithmetic
		   is allowed: ')'+$80 -> $a9, 2*'a' -> $c2, 'a'&$0f -> $01.
		   Existing sources depend on this, e.g. (dc.b
		   "...Volatile",')'+$80); read as text, this produced two
		   bytes too many. */
		if (p[i] == '"') {
			i++;
			while (p[i] != 0 && p[i] != '"') {
				emitByte(p[i] & 255);
				i++;
			}
			if (p[i] == '"')
				i++;
			if (p[i] == ',')
				i++;
			continue;
		}
		start = i;
		depth = 0;
		q = 0;
		while (p[i] != 0) {
			if (q != 0) {
				/* A comma inside quotes is not a separator;
				   "dc.b ','+1" is one operand. */
				if (p[i] == q)
					q = 0;
			} else if (p[i] == '"' || p[i] == 39) {
				q = p[i];
			} else if (p[i] == '(') {
				depth++;
			} else if (p[i] == ')') {
				depth--;
			} else if (p[i] == ',' && depth == 0) {
				break;
			}
			i++;
		}
		len = i - start;
		for (k = 0; k < len; k++)
			lxTmp[LXTMP_MAX - 2048 + k] = p[start + k];
		lxTmp[LXTMP_MAX - 2048 + len] = 0;
		v = evalExpr(&lxTmp[LXTMP_MAX - 2048]);

		if (size == 'b') {
			refTerms(TERM_CUR, 1);
			emitByte(v);
		} else if (size == 'w') {
			alignEven();
			refTerms(TERM_CUR, 2);
			emitWord(v);
		} else {
			alignEven();
			refTerms(TERM_CUR, 4);
			emitLong(v);
		}
		if (p[i] == ',')
			i++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doDs
 * Description: Process a ds directive: reserve storage.
 * Parameter:   int size                              size suffix ('b', 'w' or 'l')
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doDs(int size)
{
	int count;
	int bytes;

	count = evalExpr(lnArg);
	bytes = count;
	if (size == 'w')
		bytes = count * 2;
	else if (size == 'l')
		bytes = count * 4;

	if (curSect == SECT_RDATA) {
		rdataPC = rdataPC + bytes;
		if (rdataPC > remoteStatStorage)
			remoteStatStorage = rdataPC;
		curPC = rdataPC;
		return;
	}
	if (curSect == SECT_UDATA) {
		udataPC = udataPC + bytes;
		if (udataPC > statStorage)
			statStorage = udataPC;
		curPC = udataPC;
		return;
	}
	if (curSect == SECT_CODE) {
		int i;

		for (i = 0; i < bytes; i++)
			emitByte(0);
		return;
	}
	fatal("ds without section", "");
}

/* CODE is padded with a no-op. A preceding odd byte is padded with zero
   because the no-op is a word. Initialized data is padded with zero. Without
   -m, or below -m2, use NOP ($4E71); from -m2 onward use TRAPF ($51FC), the
   68020 two-byte no-op. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fillWord
 * Description: Return the no-op word used for padding code (NOP or, from -m2 on, TRAPF).
 * Parameter:   none
 * Return:      int                                   padding word
 *-------------------------------------------------------------------------------------------------*/
static int fillWord(void)
{
	if (optMpuSet && optMpu >= 2)
		return 0x51FC;
	return 0x4E71;
}

/* "do.b/.w/.l [count]" places a name at the org counter and advances it.
   Return the address assigned to the line's label. */
/*-------------------------------------------------------------------------------------------------
 * Function:    doDo
 * Description: Process a do directive: place the label on the org counter and advance the counter.
 * Parameter:   int size                              size suffix ('b', 'w' or 'l')
 * Return:      int                                   address assigned to the label
 *-------------------------------------------------------------------------------------------------*/
static int doDo(int size)
{
	int count;
	int w;
	int at;

	if (size == 0)
		size = 'w';
	w = 1;
	if (size == 'w')
		w = 2;
	else if (size == 'l')
		w = 4;
	else if (size != 'b')
		fatal("do accepts only .b, .w and .l: ", lnOp);
	if (w > 1 && (orgPC % 2) != 0)
		orgPC++;
	count = 1;
	if (lnArg[0] != 0)
		count = evalExpr(lnArg);
	at = orgPC;
	orgPC = orgPC + count * w;
	return at;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doAlign
 * Description: Process an align directive.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doAlign(void)
{
	int a;

	a = 2;
	if (lnArg[0] != 0)
		a = evalExpr(lnArg);
	if (a < 1)
		fatal("align with invalid size", "");
	if (curSect == SECT_RDATA) {
		while ((rdataPC % a) != 0)
			rdataPC++;
		if (rdataPC > remoteStatStorage)
			remoteStatStorage = rdataPC;
		curPC = rdataPC;
		return;
	}
	if (curSect == SECT_UDATA) {
		/* Reserved data is counted but not emitted. */
		while ((udataPC % a) != 0)
			udataPC++;
		if (udataPC > statStorage)
			statStorage = udataPC;
		curPC = udataPC;
		return;
	}
	if (curSect == SECT_CODE) {
		if ((curPC % a) != 0 && (curPC % 2) != 0)
			emitByte(0);
		while ((curPC % a) != 0)
			emitWord(fillWord());
		return;
	}
	while ((curPC % a) != 0)
		emitByte(0);
}

/* =========================================================== Operands ==== */
/* Addressing modes as an internal model. The number is NOT the instruction
   mode field; eaModeBits()/eaRegBits() provide that. Syntax rules:
   - the parenthesized form "(4,a5)" is NOT accepted ("parenthesis needed");
     use "4(a5)";
   - a bare expression is ALWAYS absolute long, even if it fits in 16 bits
     ("move.l $1000,d0" -> 2039); ".w" on the operand forces short;
   - "0(a5)" remains displacement form (41ed 0000); only "(a5)" is indirect.
     This form is not shortened. */
static int AM_DN = 0;
static int AM_AN = 1;
static int AM_IND = 2;
static int AM_POST = 3;
static int AM_PRE = 4;
static int AM_DISP = 5;
static int AM_IDX = 6;
static int AM_ABSW = 7;
static int AM_ABSL = 8;
static int AM_PCD = 9;
static int AM_PCIDX = 10;
static int AM_IMM = 11;
/* "(expr,pc)" from -m2 on: PC-relative with a 32-bit base displacement, mode 7/3 with a full
   extension word $0170 (index suppressed, base displacement long) and the displacement long
   behind it. It reaches any distance, also to an external name (reference type $00b8). */
static int AM_PCL = 12;

static int oMode[2];
static int oReg[2];
static int oVal[2];
static int oSect[2];
static int oExt[2];
static int oIdx[2];            /* 0..7 = dN, 8..15 = aN, -1 = none */
static int oIdxL[2];           /* 1 = .l, 0 = .w */
static int oIdxScale[2];       /* Binary logarithm of scale: 0..3 */
static int oOpen[2];           /* 1 = value still unresolved on first pass */
static int oN;                 /* Number of operands on this line */

static char opTxt0[512];
static char opTxt1[512];
/* The third operand exists only for pack/unpk and cas. It has NO slot in
   oMode[]/oReg[]/...: their index 2 belongs to the scratch area of the
   expression evaluator (termN[2]). The three instructions do without: for
   pack/unpk the third operand is a plain immediate value, for cas the first
   two are plain data registers, so the third can be parsed in slot 0. */
static char opTxt2[512];
/* A fourth operand is needed only by ptest ("ptestr #0,(a1),#3,a2"). */
static char opTxt3[512];
static char exBuf[1024];

/* Copy s[from..to) to exBuf. */
/*-------------------------------------------------------------------------------------------------
 * Function:    subStr
 * Description: Copy part of a string into exBuf.
 * Parameter:   const char *s                         source string
 *              int from                              first index
 *              int to                                index after the last character
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void subStr(const char *s, int from, int to)
{
	int i;

	if (to - from >= 1024)
		fatal("subexpression too long", "");
	for (i = from; i < to; i++)
		exBuf[i - from] = s[i];
	exBuf[to - from] = 0;
}

/* "d3" -> 3, "a3" and "sp" -> 8+3, otherwise -1. */
/*-------------------------------------------------------------------------------------------------
 * Function:    regNum
 * Description: Recognize a register name: d0..d7, a0..a7 or sp.
 * Parameter:   const char *s                         register text
 *              int n                                 text length
 * Return:      int                                   0..7 for dN, 8..15 for aN, -1 if no register
 *-------------------------------------------------------------------------------------------------*/
static int regNum(const char *s, int n)
{
	int c0;
	int c1;

	if (n != 2)
		return -1;
	c0 = lowerCh(s[0] & 255);
	c1 = lowerCh(s[1] & 255);
	if (c1 >= '0' && c1 <= '7') {
		if (c0 == 'd')
			return c1 - '0';
		if (c0 == 'a')
			return 8 + c1 - '0';
	}
	if (c0 == 's' && c1 == 'p')
		return 8 + 7;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    putOperand
 * Description: Copy one operand of the operand field into its operand text buffer.
 * Parameter:   int k                                 operand number
 *              int from                              start index in the operand field
 *              int to                                end index in the operand field
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void putOperand(int k, int from, int to)
{
	int i;
	int len;
	char *d;

	len = to - from;
	if (len >= 512)
		fatal("operand too long: ", lnArg);
	if (k == 0)
		d = opTxt0;
	else if (k == 1)
		d = opTxt1;
	else if (k == 2)
		d = opTxt2;
	else if (k == 3)
		d = opTxt3;
	else
		fatal("more than four operands: ", lnArg);
	for (i = 0; i < len; i++)
		d[i] = lnArg[from + i];
	d[len] = 0;
}

/* Split the operand field at top-level commas. Parentheses and quotes count;
   "move.b #',',d0" has two operands. */
/*-------------------------------------------------------------------------------------------------
 * Function:    splitOperands
 * Description: Split the operand field at top-level commas into operand texts.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void splitOperands(void)
{
	int i;
	int n;
	int depth;
	int q;
	int start;
	int c;

	oN = 0;
	opTxt0[0] = 0;
	opTxt1[0] = 0;
	opTxt2[0] = 0;
	opTxt3[0] = 0;
	n = strLen(lnArg);
	if (n == 0)
		return;
	start = 0;
	depth = 0;
	q = 0;
	for (i = 0; i <= n; i++) {
		c = 0;
		if (i < n)
			c = lnArg[i] & 255;
		if (i < n && q != 0) {
			if (c == q)
				q = 0;
			continue;
		}
		if (i < n && (c == '"' || c == 39)) {
			q = c;
			continue;
		}
		if (i < n && c == '(') {
			depth++;
			continue;
		}
		if (i < n && c == ')') {
			depth--;
			continue;
		}
		if (i == n || (c == ',' && depth == 0)) {
			putOperand(oN, start, i);
			oN++;
			start = i + 1;
		}
	}
}

/* Copy the terms of the last evaluated expression into an operand slot;
   otherwise the second operand would overwrite them. */
/*-------------------------------------------------------------------------------------------------
 * Function:    termCopy
 * Description: Copy the terms of the last evaluated expression into an operand slot.
 * Parameter:   int k                                 operand slot
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void termCopy(int k)
{
	int i;

	termN[k] = termN[2];
	for (i = 0; i < termN[2]; i++) {
		termSect[k * TERM_MAX + i] = termSect[16 + i];
		termName[k * TERM_MAX + i] = termName[16 + i];
		termNeg[k * TERM_MAX + i] = termNeg[16 + i];
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseOperand
 * Description: Parse an operand text into addressing mode, registers and value.
 * Parameter:   const char *s                         operand text
 *              int k                                 operand slot
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseOperand(const char *s, int k)
{
	int n;
	int i;
	int c;
	int depth;
	int lp;
	int post;
	int ie;
	int comma;
	int blen;
	int r;
	int isPc;
	int found;
	int e;

	oMode[k] = -1;
	oReg[k] = 0;
	oVal[k] = 0;
	oSect[k] = SECT_ABS;
	oExt[k] = -1;
	oOpen[k] = 0;
	termN[k] = 0;
	oIdx[k] = -1;
	oIdxL[k] = 1;
	oIdxScale[k] = 0;

	n = strLen(s);
	if (n == 0)
		fatal("empty operand in: ", lnOp);

	if (s[0] == '#') {
		subStr(s, 1, n);
		oVal[k] = evalExpr(exBuf);
		oSect[k] = exSect;
		oExt[k] = exExtern;
		oOpen[k] = exOpen;
		termCopy(k);
		oMode[k] = AM_IMM;
		return;
	}
	r = regNum(s, n);
	if (r >= 0) {
		if (r < 8) {
			oMode[k] = AM_DN;
			oReg[k] = r;
		} else {
			oMode[k] = AM_AN;
			oReg[k] = r - 8;
		}
		return;
	}
	if (n >= 5 && s[0] == '-' && s[1] == '(' && s[n - 1] == ')') {
		r = regNum(&s[2], n - 3);
		if (r >= 8) {
			oMode[k] = AM_PRE;
			oReg[k] = r - 8;
			return;
		}
	}

	/* Parenthesized form: the opening parenthesis matching the final ")"
	   separates displacement from base register. */
	post = 0;
	ie = n;
	if (n >= 4 && s[n - 1] == '+' && s[n - 2] == ')') {
		post = 1;
		ie = n - 1;
	}
	lp = -1;
	if (ie >= 2 && s[ie - 1] == ')') {
		depth = 0;
		found = 0;
		i = ie - 1;
		while (i >= 0 && !found) {
			c = s[i] & 255;
			if (c == ')') {
				depth++;
			} else if (c == '(') {
				depth--;
				if (depth == 0) {
					lp = i;
					found = 1;
				}
			}
			i--;
		}
	}
	if (lp >= 0) {
		comma = -1;
		depth = 0;
		for (i = lp + 1; i < ie - 1; i++) {
			c = s[i] & 255;
			if (c == '(')
				depth++;
			else if (c == ')')
				depth--;
			else if (c == ',' && depth == 0) {
				comma = i;
				break;
			}
		}
		if (comma >= 0)
			blen = comma - (lp + 1);
		else
			blen = (ie - 1) - (lp + 1);
		r = regNum(&s[lp + 1], blen);
		isPc = 0;
		if (blen >= 2 && lowerCh(s[lp + 1] & 255) == 'p' &&
		    lowerCh(s[lp + 2] & 255) == 'c') {
			if (blen == 2)
				isPc = 1;
			/* "pcr" is a second spelling and behaves identically;
			   both "target(pc)" and "target(pcr)" count from the
			   extension word. */
			else if (blen == 3 && lowerCh(s[lp + 3] & 255) == 'r')
				isPc = 1;
		}
		if (r >= 8 || isPc) {
			if (!isPc)
				oReg[k] = r - 8;
			if (lp > 0) {
				subStr(s, 0, lp);
				oVal[k] = evalExpr(exBuf);
				oSect[k] = exSect;
				oExt[k] = exExtern;
				oOpen[k] = exOpen;
				termCopy(k);
			}
			if (comma >= 0) {
				int il;
				int ilen;

				ilen = (ie - 1) - (comma + 1);
				/* Scaling by 1, 2, 4, or 8 follows the width
				   ("d0.l*4"). It is accepted only from -m2
				   onward; below that it is rejected ("illegal
				   addressing mode"). Sources for the 68020 and
				   CPU32 use it. */
				if (ilen >= 2 && s[comma + ilen - 1] == '*') {
					c = s[comma + 1 + ilen - 1] & 255;
					if (c == '1')
						oIdxScale[k] = 0;
					else if (c == '2')
						oIdxScale[k] = 1;
					else if (c == '4')
						oIdxScale[k] = 2;
					else if (c == '8')
						oIdxScale[k] = 3;
					else
						fatal("scale is neither *1, *2, *4 nor *8: ", s);
					if (!(optMpuSet && optMpu >= 2))
						fatal("scaled index requires -m2 or higher: ", s);
					ilen = ilen - 2;
				}
				if (ilen > 2 && s[comma + 1 + ilen - 2] == '.') {
					c = lowerCh(s[comma + ilen] & 255);
					if (c == 'w')
						oIdxL[k] = 0;
					else if (c == 'l')
						oIdxL[k] = 1;
					else
						fatal("index width is neither .w nor .l: ", s);
					ilen = ilen - 2;
				}
				il = regNum(&s[comma + 1], ilen);
				if (il < 0)
					fatal("index register not recognized: ", s);
				oIdx[k] = il;
				oMode[k] = AM_IDX;
				if (isPc)
					oMode[k] = AM_PCIDX;
				if (post)
					fatal("\"+\" on an index form: ", s);
				return;
			}
			if (post) {
				if (isPc || lp != 0)
					fatal("postincrement only as \"(aN)+\": ", s);
				oMode[k] = AM_POST;
				return;
			}
			if (isPc) {
				oMode[k] = AM_PCD;
				return;
			}
			if (lp == 0) {
				oMode[k] = AM_IND;
				return;
			}
			oMode[k] = AM_DISP;
			return;
		}
		/* "(expr,pc)": PC-relative with a 32-bit distance (68020 and later). */
		if (lp == 0 && comma > 1 && !post && (ie - 1) - (comma + 1) == 2 &&
		    lowerCh(s[comma + 1] & 255) == 'p' && lowerCh(s[comma + 2] & 255) == 'c') {
			if (!(optMpuSet && optMpu >= 2))
				fatal("(expr,pc) requires -m2 or higher: ", s);
			subStr(s, 1, comma);
			oVal[k] = evalExpr(exBuf);
			oSect[k] = exSect;
			oExt[k] = exExtern;
			oOpen[k] = exOpen;
			termCopy(k);
			oMode[k] = AM_PCL;
			return;
		}
		/* Otherwise the parentheses were part of the expression; fall through. */
	}
	if (post)
		fatal("\"+\" without parenthesized form: ", s);

	/* Bare expression: absolute. Without a suffix the long form is ALWAYS
	   selected; ".w" selects the short one. (A symbol that itself ends in
	   ".w" or ".l" is read here as a size suffix -- the native syntax has
	   the same ambiguity.) */
	e = n;
	oMode[k] = AM_ABSL;
	if (n > 2 && s[n - 2] == '.') {
		c = lowerCh(s[n - 1] & 255);
		if (c == 'w') {
			oMode[k] = AM_ABSW;
			e = n - 2;
		} else if (c == 'l') {
			e = n - 2;
		}
	}
	subStr(s, 0, e);
	oVal[k] = evalExpr(exBuf);
	oSect[k] = exSect;
	oExt[k] = exExtern;
	oOpen[k] = exOpen;
	termCopy(k);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    eaModeBits
 * Description: Return the mode field of the effective address of an operand.
 * Parameter:   int k                                 operand slot
 * Return:      int                                   mode bits
 *-------------------------------------------------------------------------------------------------*/
static int eaModeBits(int k)
{
	int m;

	m = oMode[k];
	if (m == AM_DN)
		return 0;
	if (m == AM_AN)
		return 1;
	if (m == AM_IND)
		return 2;
	if (m == AM_POST)
		return 3;
	if (m == AM_PRE)
		return 4;
	if (m == AM_DISP)
		return 5;
	if (m == AM_IDX)
		return 6;
	return 7;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    eaRegBits
 * Description: Return the register field of the effective address of an operand.
 * Parameter:   int k                                 operand slot
 * Return:      int                                   register bits
 *-------------------------------------------------------------------------------------------------*/
static int eaRegBits(int k)
{
	int m;

	m = oMode[k];
	if (m >= AM_DN && m <= AM_IDX)
		return oReg[k];
	if (m == AM_ABSW)
		return 0;
	if (m == AM_ABSL)
		return 1;
	if (m == AM_PCD)
		return 2;
	if (m == AM_PCIDX || m == AM_PCL)
		return 3;
	return 4;                      /* AM_IMM */
}

/*-------------------------------------------------------------------------------------------------
 * Function:    eaBits
 * Description: Return the six-bit effective address field of an operand.
 * Parameter:   int k                                 operand slot
 * Return:      int                                   mode and register bits
 *-------------------------------------------------------------------------------------------------*/
static int eaBits(int k)
{
	return (eaModeBits(k) << 3) | eaRegBits(k);
}

/* Emit an operand's extension words in the standard order: source first, then
   target. "size" is the instruction size and matters only for immediate
   operands. */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitEa
 * Description: Emit the extension words of an operand together with its references.
 * Parameter:   int k                                 operand slot
 *              int size                              instruction size in bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitEa(int k, int size)
{
	int m;
	int d;

	m = oMode[k];
	if (m == AM_DN || m == AM_AN || m == AM_IND || m == AM_POST ||
	    m == AM_PRE)
		return;
	if (m == AM_PCL) {
		/* Full extension word, then the 32-bit distance from the extension word. An external
		   name gets a long PC-relative reference on the distance; its constant part counts
		   from the extension word, two bytes before the reference site (hence + 2). */
		int extAt;

		extAt = curPC;
		emitWord(0x0170);
		if (oOpen[k]) {
			emitLong(0);
			return;
		}
		if (oExt[k] >= 0) {
			refPcExtern(oExt[k], 4);
			emitLong(oVal[k] + 2);
			return;
		}
		if (oSect[k] != SECT_CODE && oSect[k] != SECT_ABS)
			fatal("PC reference to another section: ", lnArg);
		d = oVal[k];
		if (termN[k] > 0)
			d = d - extAt;
		emitLong(d);
		return;
	}
	if (oOpen[k]) {
		/* First pass with an unknown name: count length only. Value, section,
		   and range checks are performed on later passes. */
		if (m == AM_ABSL || (m == AM_IMM && size == 4))
			emitLong(0);
		else
			emitWord(0);
		return;
	}
	if (m == AM_DISP) {
		/* A relocatable displacement is normal: this is how the C ABI
		   of the target system accesses its own data through a6
		   ("move.l #x,_stklimit(a6)"). The reference has type
		   $30|target section on the displacement word -- $0030 for
		   reserved data, $0031 for initialized data, $0030 for an
		   external name. */
		refTerms(k, 2);
		if (oVal[k] < -32768 || oVal[k] > 32767)
			fatal("displacement does not fit in 16 bits: ", lnArg);
		emitWord(oVal[k]);
		return;
	}
	if (m == AM_IDX || m == AM_PCIDX) {
		d = oVal[k];
		if (m == AM_IDX && termN[k] > 0) {
			/* A relocatable displacement is also possible here:
			   "move.b d0,dat(a2,d5.w)" gives a BYTE reference to
			   the low byte of the extension word ($0028 at offset
			   9). Some drivers access their data this way. */
			if (d < -128 || d > 127)
				fatal("index displacement does not fit in 8 bits: ",
				      lnArg);
			emitByte(((oIdx[k] & 15) << 4) | (oIdxL[k] << 3) |
				 (oIdxScale[k] << 1));
			refTerms(k, 1);
			emitByte(d & 255);
			return;
		}
		if (oExt[k] >= 0)
			fatal("external name in an index form: ", lnArg);
		if (m == AM_PCIDX) {
			if (oSect[k] != SECT_CODE && oSect[k] != SECT_ABS)
				fatal("PC reference to another section: ", lnArg);
			/* Only a reference to a code location is calculated; a fixed value
			   is emitted directly (see AM_PCD). */
			if (termN[k] > 0)
				d = d - curPC;
		} else if (oSect[k] != SECT_ABS) {
			fatal("relocatable displacement in an index form: ",
			      lnArg);
		}
		if (d < -128 || d > 127)
			fatal("index displacement does not fit in 8 bits: ", lnArg);
		emitWord(((oIdx[k] & 15) << 12) | (oIdxL[k] << 11) |
			 (oIdxScale[k] << 9) | (d & 255));
		return;
	}
	if (m == AM_PCD) {
		/* PC-relative reference to a local code location: the distance
		   is fixed, and the linker needs NO reference for it ("lea
		   start(pc),a3" -- the ROF contains nothing for it). An
		   external name does need one -- and the displacement word
		   then contains the CONSTANT part of the expression, not 0:
		   "ext(pc)" -> $0000, "ext+4(pc)" -> $0004, "ext-8(pc)" ->
		   $fff8, "lea ext+2(pc),a0" -> $0002 (all with reference type
		   $00b0). Vector tables use this, e.g. "move.l
		   VectTbl+4(pc),4(a0)". */
		if (oExt[k] >= 0) {
			refPcExtern(oExt[k], 2);
			if (oVal[k] < -32768 || oVal[k] > 32767)
				fatal("PC distance does not fit in 16 bits: ", lnArg);
			emitWord(oVal[k]);
			return;
		}
		if (oSect[k] != SECT_CODE && oSect[k] != SECT_ABS)
			fatal("PC reference to another section: ", lnArg);
		/* If the expression points to a CODE location, the distance is
		   calculated ("lea target(pc),a1" -> $ffec). If it is a fixed
		   value instead, it is stored UNCHANGED as the distance: "jmp
		   3(pc)" gives $0003, as does "lea VALUE(pc),a2" with "VALUE
		   equ 6" -> $0006. The same holds for "pc" and "pcr" -- the
		   expression makes the difference, not the spelling. Clock
		   drivers use "jmp 3(pc)". */
		d = oVal[k];
		if (termN[k] > 0)
			d = d - curPC;
		if (d < -32768 || d > 32767)
			fatal("PC distance does not fit in 16 bits: ", lnArg);
		emitWord(d);
		return;
	}
	if (m == AM_ABSW) {
		refTerms(k, 2);
		emitWord(oVal[k]);
		return;
	}
	if (m == AM_ABSL) {
		refTerms(k, 4);
		emitLong(oVal[k]);
		return;
	}
	/* AM_IMM */
	if (size == 1) {
		/* A byte immediate is stored in the LOW byte of the extension
		   word, and a reference to it is byte-sized and points exactly
		   there: "move.b #ext,d0" gives $0028 at offset 3. The I-forms
		   behave differently, so they get the word size from their
		   caller -- "cmpi.b #-1,d0" stores $ffff, "move.b #-1,d0" only
		   $00ff. */
		emitByte(0);
		refTerms(k, 1);
		emitByte(oVal[k] & 255);
		return;
	}
	if (size == 2) {
		refTerms(k, 2);
		emitWord(oVal[k]);
		return;
	}
	refTerms(k, 4);
	emitLong(oVal[k]);
}

/* ================================================================== use == */
/* Search rules, which differ from what intuition suggests:
     use file.a     -> exactly this path, i.e. relative to the WORKING
                       directory (NOT to the directory of the including file),
     use "file.a"   -> first the directory of the including file, then the
                       working directory (see doUse()),
     use <file.a>   -> the directories given with -u=.
   The system definition directory is not searched implicitly; qr68 reads no
   environment variable for it, so that directory must be supplied with -u=. */
static int USEDIR_MAX = 16;
static int useDirs[16];
static int useDirN;

/* Command-line symbols (-a). They are set at the start of EVERY pass so
   "ifdef" can see them. */
static int ARGDEF_MAX = 32;
static int argDefName[32];
static int argDefVal[32];
static int argDefN;

static char pathBuf[512];
static char dirBuf[512];

/*-------------------------------------------------------------------------------------------------
 * Function:    pathJoin
 * Description: Join a directory and a file name into pathBuf.
 * Parameter:   const char *dir                       directory
 *              const char *name                      file name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void pathJoin(const char *dir, const char *name)
{
	int i;
	int n;

	n = 0;
	i = 0;
	while (dir[i] != 0) {
		if (n + 2 >= 512)
			fatal("path too long: ", name);
		pathBuf[n] = dir[i];
		n++;
		i++;
	}
	if (n > 0 && pathBuf[n - 1] != '/') {
		pathBuf[n] = '/';
		n++;
	}
	i = 0;
	while (name[i] != 0) {
		if (n + 1 >= 512)
			fatal("path too long: ", name);
		pathBuf[n] = name[i];
		n++;
		i++;
	}
	pathBuf[n] = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doUse
 * Description: Process a use directive: find the file and continue reading in it.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doUse(void)
{
	int n;
	int i;
	int angled;
	int quoted;
	int id;
	int from;

	n = strLen(lnArg);
	if (n == 0)
		fatal("use without file name", "");
	angled = 0;
	quoted = 0;
	from = 0;
	/* Remove the closing character only when it is present. For "<" a ")"
	   is also accepted as closing character: existing sources contain the
	   typo "use <file.d)", and they must still assemble. */
	if (lnArg[0] == '<') {
		angled = 1;
		from = 1;
		if (lnArg[n - 1] == '>' || lnArg[n - 1] == ')')
			n = n - 1;
	} else if (lnArg[0] == '"' && lnArg[n - 1] == '"') {
		quoted = 1;
		from = 1;
		n = n - 1;
	}
	for (i = from; i < n; i++)
		lxTmp[LXTMP_MAX - 3072 + i - from] = lnArg[i];
	lxTmp[LXTMP_MAX - 3072 + n - from] = 0;

	id = -1;
	if (quoted) {
		/* The quoted form first searches the directory of the
		   INCLUDING file: "use \"neighbour.a\"" finds the neighbour
		   even when the working directory is elsewhere, while the bare
		   "use neighbour.a" does not. Device descriptor sources depend
		   on this. If nothing is found there, the working directory is
		   tried. */
		int cut;
		int k;
		const char *fn;

		fn = poolAt(flName[curFile]);
		cut = -1;
		for (k = 0; fn[k] != 0; k++) {
			if (fn[k] == '/')
				cut = k;
		}
		if (cut >= 0) {
			for (k = 0; k < cut; k++)
				dirBuf[k] = fn[k];
			dirBuf[cut] = 0;
			pathJoin(dirBuf, &lxTmp[LXTMP_MAX - 3072]);
			id = fileGet(pathBuf);
		}
	}
	if (id < 0 && angled) {
		for (i = 0; i < useDirN && id < 0; i++) {
			pathJoin(poolAt(useDirs[i]), &lxTmp[LXTMP_MAX - 3072]);
			id = fileGet(pathBuf);
		}
		if (id < 0)
			fatal("use: file not found in any -u= directory: ",
			      &lxTmp[LXTMP_MAX - 3072]);
	}
	if (id < 0) {
		id = fileGet(&lxTmp[LXTMP_MAX - 3072]);
		if (id < 0)
			fatal("use: file not readable: ",
			      &lxTmp[LXTMP_MAX - 3072]);
	}

	if (useDepth >= USE_MAX)
		fatal("use nested too deeply (USE_MAX): ", lnArg);
	useFile[useDepth] = curFile;
	usePos[useDepth] = rdPos;
	useLine[useDepth] = curLine;
	useExp[useDepth] = expTop;
	useDepth++;
	curFile = id;
	rdPos = flStart[id];
	curLine = 1;
}

/* ================================================================ Macros == */
/* Macro syntax:
     NAME macro / ... / endm  -- the name is in the LABEL field,
     \1 .. \9   the arguments, substituted TEXTUALLY, also inside quotes
                ("dc.b \"\\5\",0"),
     \#         the number of arguments, as TWO decimal digits ("03"),
     \@         a running number with FIVE digits ("lok00001"), starting at 1
                with the first expansion,
     \0         yields nothing (a size letter on a macro invocation is not
                supported -- "SIZ.b" is a "bad mnemonic").
   A missing argument becomes NOTHING -- this must not abort, because macros
   check "\#" and use higher arguments only in a branch that conditional
   assembly skips anyway. Macro names are case-sensitive ("mactest" does not
   find "MacTest"), therefore lnOpRaw is used instead of lnOp. */
static int MAC_MAX = 128;
static int macName[128];
static int macStart[128];
static int macEnd[128];
static int macN;

static char macText[QR_MACTEXT];
static int MACTEXT_MAX = QR_MACTEXT;
static int macTop;

static int macDefining;        /* 1 = lines are being added to the body. */
static int macCounter;         /* For \@. */
static int repActive;           /* 1 = collecting a rept body. */
static int repCount;

/*-------------------------------------------------------------------------------------------------
 * Function:    macFind
 * Description: Look up a macro by name.
 * Parameter:   int name                              pool index of the name
 * Return:      int                                   macro index, -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int macFind(int name)
{
	int i;

	for (i = 0; i < macN; i++) {
		if (macName[i] == name)
			return i;
	}
	return -1;
}

/* Append the RAW line to the body of the most recently started macro. */
/*-------------------------------------------------------------------------------------------------
 * Function:    macAppendLine
 * Description: Append a raw source line to the body of the macro being defined.
 * Parameter:   const char *line                      source line
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void macAppendLine(const char *line)
{
	int i;

	i = 0;
	while (line[i] != 0) {
		if (macTop + 2 >= MACTEXT_MAX)
			fatal("macro storage full (MACTEXT_MAX)", "");
		macText[macTop] = line[i];
		macTop++;
		i++;
	}
	macText[macTop] = 10;
	macTop++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    expPut
 * Description: Store one character in the downward-growing expansion storage.
 * Parameter:   int c                                 character
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void expPut(int c)
{
	int block;
	char *chunk;

	if (expTop <= 0) fatal("macro expansion storage full", "");
	expTop--;
	block = expTop >> QR_BLOCK_SHIFT;
	if (!expBlocks[block]) {
		expBlocks[block] = malloc(QR_BLOCK_SIZE);
		if (!expBlocks[block]) fatal("out of memory for macro expansion", "");
	}
	chunk = expBlocks[block];
	chunk[expTop & QR_BLOCK_MASK] = c;
}

/* Write body [from..to) backwards into expansion storage and substitute
   placeholders. The storage grows downward, so the result is forward-ordered. */
/*-------------------------------------------------------------------------------------------------
 * Function:    macSubstitute
 * Description: Copy a macro body into expansion storage and substitute its placeholders.
 * Parameter:   int from                              start of the body in macText
 *              int to                                end of the body in macText
 *              char *argp[]                          argument texts
 *              int argN                              number of arguments
 *              int serial                            serial number for \@
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void macSubstitute(int from, int to, char *argp[], int argN,
			  int serial)
{
	int i;
	int k;
	int d;
	const char *a;

	i = to;
	while (i > from) {
		i--;
		/* "\Ln" -- the LENGTH of argument n, as two decimal digits
		   ("a0" gives "02", an empty argument "00"). Macros use it to
		   check the kind of an argument: "ifne \L1-2 / fail ... must
		   be a An register". Read backwards, there are three
		   characters here. */
		if (i > from + 1 && macText[i - 2] == '\\' &&
		    lowerCh(macText[i - 1] & 255) == 'l' &&
		    macText[i] >= '1' && macText[i] <= '9') {
			d = macText[i] - '1';
			i = i - 2;
			k = 0;
			if (d < argN)
				k = strLen(argp[d]);
			expPut('0' + (k % 10));
			expPut('0' + ((k / 10) % 10));
			continue;
		}
		if (i > from && macText[i - 1] == '\\') {
			/* The placeholder consists of two characters; they are seen
			   here in reverse order. */
			k = macText[i] & 255;
			i--;
			if (k >= '1' && k <= '9') {
				d = k - '1';
				if (d < argN) {
					a = argp[d];
					k = strLen(a);
					while (k > 0) {
						k--;
						expPut(a[k] & 255);
					}
				}
				continue;
			}
			if (k == '#') {
				expPut('0' + (argN % 10));
				expPut('0' + ((argN / 10) % 10));
				continue;
			}
			if (k == '@') {
				d = serial;
				for (k = 0; k < 5; k++) {
					expPut('0' + (d % 10));
					d = d / 10;
				}
				continue;
			}
			if (k == '0')
				continue;      /* Emits nothing. */
			fatal("unknown placeholder in macro (only \\1..\\9, \\#, \\@, \\0)",
			      "");
		}
		expPut(macText[i] & 255);
	}
}

static char macArgBuf[1024];
static char *macArgP[9];

/* Split the invocation operand field into up to nine arguments. Split at EVERY
   comma; parentheses do NOT count. "REGMOVE2 d0,(a0,d2.w)" therefore has THREE
   arguments ("d0", "(a0", "d2.w)"), and existing macro libraries rely on
   exactly this: the macro reassembles them with "move.b \1,\2,\3" after
   checking "\#-3". Quotes, however, do count: "#',',b" is two arguments. */
/*-------------------------------------------------------------------------------------------------
 * Function:    macSplitArgs
 * Description: Split the operand field of a macro invocation into arguments.
 * Parameter:   none
 * Return:      int                                   number of arguments
 *-------------------------------------------------------------------------------------------------*/
static int macSplitArgs(void)
{
	int i;
	int n;
	int q;
	int out;
	int argN;
	int c;

	n = strLen(lnArg);
	argN = 0;
	out = 0;
	if (n == 0)
		return 0;
	q = 0;
	macArgP[0] = &macArgBuf[0];
	argN = 1;
	for (i = 0; i <= n; i++) {
		c = 0;
		if (i < n)
			c = lnArg[i] & 255;
		if (i < n && q != 0) {
			if (c == q)
				q = 0;
		} else if (i < n && (c == '"' || c == 39)) {
			q = c;
		} else if (i == n || c == ',') {
			if (out + 1 >= 1024)
				fatal("macro arguments too long: ", lnArg);
			macArgBuf[out] = 0;
			out++;
			if (i < n) {
				if (argN >= 9)
					fatal("more than nine macro arguments: ", lnArg);
				macArgP[argN] = &macArgBuf[out];
				argN++;
			}
			continue;
		}
		if (out + 1 >= 1024)
			fatal("macro arguments too long: ", lnArg);
		macArgBuf[out] = c;
		out++;
	}

	/* Surrounding double quotes are removed from an argument. A macro with
	   the body
	     dc.b "\1",0 / dc.b \L1
	   and the invocation M "abc" yields $61 $62 $63 $00 and the length $03
	   -- \1 is "abc" WITHOUT the quotes, and \Ln does not count them
	   either. Substituting them would give "dc.b ""abc"",0", which is a
	   "bad operand". Descriptor macros depend on this: they pass the
	   driver name already quoted (Desc ...,IRQPrior,"drvname") and the
	   body inserts it into dc.b "\5",0. */
	/* The intermediate pointer is intentional: "macArgP[i][k]" would be a
	   two-level index on a pointer array, which QCC does not support
	   ("array is not two-dimensional"). */
	for (i = 0; i < argN; i++) {
		char *ap;
		int al;

		ap = macArgP[i];
		al = strLen(ap);
		if (al >= 2 && ap[0] == '"' && ap[al - 1] == '"') {
			ap[al - 1] = 0;
			macArgP[i] = ap + 1;
		}
	}
	return argN;
}

/* Expand the macro body into expansion storage and read from there using the
   same stack as "use". */
/*-------------------------------------------------------------------------------------------------
 * Function:    macExpand
 * Description: Expand a macro invocation and continue reading in the expansion.
 * Parameter:   int m                                 macro index
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void macExpand(int m)
{
	int argN;
	int saved;
	int slot;

	argN = macSplitArgs();
	macCounter++;
	saved = expTop;
	macSubstitute(macStart[m], macEnd[m], macArgP, argN, macCounter);

	if (useDepth >= USE_MAX)
		fatal("macros nested too deeply (USE_MAX): ", lnOpRaw);
	if (flN > FILE_MAX - USE_MAX - 1)
		fatal("too many files for the macro stack (FILE_MAX)", "");
	slot = FILE_MAX - 1 - useDepth;
	flName[slot] = macName[m];
	flStart[slot] = expTop;
	flEnd[slot] = saved;

	useFile[useDepth] = curFile;
	usePos[useDepth] = rdPos;
	useLine[useDepth] = curLine;
	useExp[useDepth] = saved;
	useDepth++;
	curFile = slot;
	rdPos = expTop;
	curLine = 1;
}

/* Like macExpand, but for "rept": ALL repetitions are placed in ONE expansion.
   Pushing them one by one would overflow the stack -- boot code contains e.g.
   "REPT (MBBBoundary-MBBLenB)/4", which means dozens of repetitions depending
   on the module size. */
/*-------------------------------------------------------------------------------------------------
 * Function:    repExpand
 * Description: Expand a rept block with all its repetitions and continue reading in the expansion.
 * Parameter:   int m                                 macro index of the rept body
 *              int count                             number of repetitions
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void repExpand(int m, int count)
{
	int saved;
	int slot;
	int i;

	if (count <= 0)
		return;
	saved = expTop;
	for (i = 0; i < count; i++) {
		macCounter++;
		macSubstitute(macStart[m], macEnd[m], macArgP, 0, macCounter);
	}
	if (useDepth >= USE_MAX)
		fatal("rept nested too deeply (USE_MAX)", "");
	if (flN > FILE_MAX - USE_MAX - 1)
		fatal("too many files for the macro stack (FILE_MAX)", "");
	slot = FILE_MAX - 1 - useDepth;
	flName[slot] = macName[m];
	flStart[slot] = expTop;
	flEnd[slot] = saved;
	useFile[useDepth] = curFile;
	usePos[useDepth] = rdPos;
	useLine[useDepth] = curLine;
	useExp[useDepth] = saved;
	useDepth++;
	curFile = slot;
	rdPos = expTop;
	curLine = 1;
}

/* ================================================ Conditional assembly ==== */
/* ifeq/ifne/ifgt/ifge/iflt/ifle <expression>, ifdef/ifndef <name>, else, endc.
   The expression is compared against ZERO: "ifeq ZERO" with ZERO=0 assembles
   its block, "ifeq ONE" with ONE=1 does not. Blocks nest, and a skipped block
   may contain anything, even text that cannot be assembled. The operand of
   "endc" is usually a comment -- it is ignored. */
static int COND_MAX = 32;
static int condActive[32];     /* 1 = this branch is assembled */
static int condAny[32];        /* 1 = a branch was already true */
static int condN;
static int condSkipN;          /* Number of levels currently skipped */

/*-------------------------------------------------------------------------------------------------
 * Function:    condDirective
 * Description: Test whether a mnemonic is a conditional assembly directive.
 * Parameter:   const char *base                      mnemonic base
 * Return:      int                                   1 if conditional directive
 *-------------------------------------------------------------------------------------------------*/
static int condDirective(const char *base)
{
	if (baseIs(base, "else") || baseIs(base, "endc"))
		return 1;
	if (base[0] != 'i' || base[1] != 'f')
		return 0;
	if (baseIs(base, "ifeq") || baseIs(base, "ifne") ||
	    baseIs(base, "ifgt") || baseIs(base, "ifge") ||
	    baseIs(base, "iflt") || baseIs(base, "ifle") ||
	    baseIs(base, "ifdef") || baseIs(base, "ifndef"))
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    condPush
 * Description: Open a new conditional assembly level.
 * Parameter:   int active                            1 if the branch is assembled
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void condPush(int active)
{
	if (condN >= COND_MAX)
		fatal("conditional assembly nested too deeply (COND_MAX)", "");
	condActive[condN] = active;
	condAny[condN] = active;
	condN++;
	if (!active)
		condSkipN++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doCond
 * Description: Process a conditional assembly directive.
 * Parameter:   const char *base                      mnemonic base
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doCond(const char *base)
{
	int v;
	int active;
	int s;

	if (baseIs(base, "endc")) {
		if (condN <= 0)
			/* An extra "endc" is silently ignored -- it occurs in
			   existing sources (eight "if", nine "endc"), which
			   must still assemble. */
			return;
		condN--;
		if (!condActive[condN])
			condSkipN--;
		return;
	}
	if (baseIs(base, "else")) {
		if (condN <= 0)
			fatal("else without if", "");
		if (!condActive[condN - 1])
			condSkipN--;
		active = 0;
		if (!condAny[condN - 1] && condSkipN == 0)
			active = 1;
		condActive[condN - 1] = active;
		if (active)
			condAny[condN - 1] = 1;
		else
			condSkipN++;
		return;
	}

	/* An if inside a skipped block is only counted; its expression may be
	   unevaluable. */
	if (condSkipN > 0) {
		condPush(0);
		condAny[condN - 1] = 1;
		return;
	}

	if (baseIs(base, "ifdef") || baseIs(base, "ifndef")) {
		/* "Defined" means defined during THIS pass. Otherwise the
		   condition in the first pass would differ from the later ones
		   (the symbol table persists) -- and the assembler semantics
		   decide in the first pass. */
		s = symFind(intern(lnArg));
		v = 0;
		if (s >= 0 && symDefined[s] && symPass[s] == pass)
			v = 1;
		if (baseIs(base, "ifndef"))
			v = !v;
		condPush(v);
		return;
	}

	v = evalExpr(lnArg);
	if (exOpen || termN[2] > 0)
		fatal("unknown name in a condition: ",
		      lnArg);
	active = 0;
	if (baseIs(base, "ifeq"))
		active = (v == 0);
	else if (baseIs(base, "ifne"))
		active = (v != 0);
	else if (baseIs(base, "ifgt"))
		active = (v > 0);
	else if (baseIs(base, "ifge"))
		active = (v >= 0);
	else if (baseIs(base, "iflt"))
		active = (v < 0);
	else if (baseIs(base, "ifle"))
		active = (v <= 0);
	condPush(active);
}

/* =============================================================== Opcodes == */
/* Encodings follow the M68000PRM; tests/insn.a covers every generated form.

   Implicit transformations (part of the native assembler semantics):
   - "add.l #4,d0" becomes ADDQ, "sub.l #4,a0" becomes SUBQ -- values 1..8,
     even if the symbol is defined only later. Anything outside 1..8 stays
     ADDI/SUBI.
   - "add.l #9,a0" becomes ADDA, "cmp.l a1,a0" becomes CMPA, "move.l a5,a0"
     becomes MOVEA: an address register as destination selects the A-form.
   - "and.l #4,d0" becomes ANDI, likewise or/eor/cmp -- there is no short form
     there. NOT transformed: "move.l #7,d0" stays MOVE (no MOVEQ), "bra" stays
     the word form even when the short form would fit, "lea 0(a5),a0" remains
     displacement form. */

/*-------------------------------------------------------------------------------------------------
 * Function:    sizeBytes
 * Description: Return the size in bytes of a size suffix.
 * Parameter:   int c                                 size suffix ('b', 'w' or 'l')
 * Return:      int                                   1, 2 or 4
 *-------------------------------------------------------------------------------------------------*/
static int sizeBytes(int c)
{
	if (c == 'b')
		return 1;
	if (c == 'w')
		return 2;
	if (c == 'l')
		return 4;
	fatal("size letter is neither .b nor .w nor .l: ", lnOp);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sizeField
 * Description: Return the standard two-bit size field of a size suffix.
 * Parameter:   int c                                 size suffix ('b', 'w' or 'l')
 * Return:      int                                   0, 1 or 2
 *-------------------------------------------------------------------------------------------------*/
static int sizeField(int c)
{
	if (c == 'b')
		return 0;
	if (c == 'w')
		return 1;
	if (c == 'l')
		return 2;
	fatal("size letter is neither .b nor .w nor .l: ", lnOp);
	return 0;
}

/* Immediate size for I-forms (addi/subi/andi/ori/eori/cmpi): a byte immediate
   is stored as a full WORD, sign-extended and with a word reference. */
/*-------------------------------------------------------------------------------------------------
 * Function:    immBytes
 * Description: Return the immediate size for I-form instructions; a byte immediate takes a whole
 *              word.
 * Parameter:   int c                                 size suffix ('b', 'w' or 'l')
 * Return:      int                                   2 or 4
 *-------------------------------------------------------------------------------------------------*/
static int immBytes(int c)
{
	if (c == 'b')
		return 2;
	return sizeBytes(c);
}

/* MOVE size field: byte 1, word 3, long 2. */
/*-------------------------------------------------------------------------------------------------
 * Function:    moveSizeField
 * Description: Return the size field of the MOVE instruction.
 * Parameter:   int c                                 size suffix ('b', 'w' or 'l')
 * Return:      int                                   1, 3 or 2
 *-------------------------------------------------------------------------------------------------*/
static int moveSizeField(int c)
{
	if (c == 'b')
		return 1;
	if (c == 'w')
		return 3;
	if (c == 'l')
		return 2;
	fatal("size letter is neither .b nor .w nor .l: ", lnOp);
	return 0;
}

/* Condition field: exactly two characters, otherwise -1. */
/*-------------------------------------------------------------------------------------------------
 * Function:    condOf
 * Description: Return the condition code of a two-character condition name.
 * Parameter:   const char *s                         condition text
 * Return:      int                                   condition code, -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int condOf(const char *s)
{
	int a;
	int b;

	if (strLen(s) != 2)
		return -1;
	a = lowerCh(s[0] & 255);
	b = lowerCh(s[1] & 255);
	if (a == 'h' && b == 'i')
		return 2;
	if (a == 'l' && b == 's')
		return 3;
	if (a == 'c' && b == 'c')
		return 4;
	if (a == 'h' && b == 's')
		return 4;
	if (a == 'c' && b == 's')
		return 5;
	if (a == 'l' && b == 'o')
		return 5;
	if (a == 'n' && b == 'e')
		return 6;
	if (a == 'e' && b == 'q')
		return 7;
	if (a == 'v' && b == 'c')
		return 8;
	if (a == 'v' && b == 's')
		return 9;
	if (a == 'p' && b == 'l')
		return 10;
	if (a == 'm' && b == 'i')
		return 11;
	if (a == 'g' && b == 'e')
		return 12;
	if (a == 'l' && b == 't')
		return 13;
	if (a == 'g' && b == 't')
		return 14;
	if (a == 'l' && b == 'e')
		return 15;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    needOps
 * Description: Abort unless the line has the required number of operands.
 * Parameter:   int want                              required operand count
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void needOps(int want)
{
	if (oN != want)
		fatal("wrong number of operands: ", lnOp);
}

/* For instructions WITHOUT operands, the third field is already the comment;
   existing sources contain many "rte   * comment" lines without a preceding
   semicolon. It is therefore discarded rather than checked. */
/*-------------------------------------------------------------------------------------------------
 * Function:    dropOps
 * Description: Discard the operands of the current line (the field is a comment).
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void dropOps(void)
{
	oN = 0;
	opTxt0[0] = 0;
	opTxt1[0] = 0;
	opTxt2[0] = 0;
	opTxt3[0] = 0;
}

/* Special registers that occur as operand text and are NOT expressions: 1 =
   ccr, 2 = sr, 3 = usp, otherwise 0. They must be caught before parseOperand()
   reads them as symbol names. */
/*-------------------------------------------------------------------------------------------------
 * Function:    specialReg
 * Description: Recognize the special registers ccr, sr and usp in operand text.
 * Parameter:   const char *s                         operand text
 * Return:      int                                   1 = ccr, 2 = sr, 3 = usp, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int specialReg(const char *s)
{
	int n;
	char a;
	char b;
	char c;

	n = strLen(s);
	if (n < 2 || n > 3)
		return 0;
	a = lowerCh(s[0] & 255);
	b = lowerCh(s[1] & 255);
	c = 0;
	if (n == 3)
		c = lowerCh(s[2] & 255);
	if (n == 3 && a == 'c' && b == 'c' && c == 'r')
		return 1;
	/* "cc" is also accepted for the condition-code register (but not "c"
	   or "ccrx"). It occurs in existing sources -- apparently a typo that
	   the native syntax accepts. */
	if (n == 2 && a == 'c' && b == 'c')
		return 1;
	if (n == 2 && a == 's' && b == 'r')
		return 2;
	if (n == 3 && a == 'u' && b == 's' && c == 'p')
		return 3;
	return 0;
}

/* Like baseIs(), but case-insensitive. For keywords that occur as OPERANDS:
   control registers (movec), MMU registers (pmove), cache identifiers. They
   are accepted in any case: "movec d0,DFC" gives $4E7B $0001, "pmove (A0),TC"
   gives $f010 $4000, "cinva BC" gives $f4d8, all as in lowercase. Existing
   sources use both spellings. Register names (regNum) and ccr/sr/usp
   (specialReg) were already case-insensitive, these three tables were not --
   hence this function. CAUTION: this does not apply to SYMBOL names, which are
   case-sensitive (see above). kwIs() may therefore only be applied to fixed
   keyword lists, never to symbol comparisons. */
/*-------------------------------------------------------------------------------------------------
 * Function:    kwIs
 * Description: Compare a keyword case-insensitively with a lowercase literal.
 * Parameter:   const char *s                         text to test
 *              const char *lit                       lowercase keyword
 * Return:      int                                   1 if equal
 *-------------------------------------------------------------------------------------------------*/
static int kwIs(const char *s, const char *lit)
{
	int i;

	i = 0;
	while (lit[i] != 0) {
		if (lowerCh(s[i] & 255) != lit[i])
			return 0;
		i++;
	}
	if (s[i] != 0)
		return 0;
	return 1;
}

/* Control registers for movec, with their encodings (movec d0,vbr gives $4E7B
   $0801, movec a0,usp gives $8800): sfc 0, dfc 1, cacr 2, usp $800, vbr $801,
   caar $802, msp $803, isp $804. Plus those of the 68040/68060 ("movec d0,tc"
   -> $4E7B $0003): tc 3, itt0 4, itt1 5, dtt0 6, dtt1 7, mmusr $805, urp $806,
   srp $807, buscr 8, pcr $808. "srp" and "mmusr" have the same names for pmove
   but denote something else there -- see mmuReg(); the two tables are separate
   on purpose. -1 = unknown. */
/*-------------------------------------------------------------------------------------------------
 * Function:    controlReg
 * Description: Return the movec encoding of a control register name.
 * Parameter:   const char *s                         register name
 * Return:      int                                   register code, -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int controlReg(const char *s)
{
	if (kwIs(s, "sfc"))
		return 0x000;
	if (kwIs(s, "dfc"))
		return 0x001;
	if (kwIs(s, "cacr"))
		return 0x002;
	if (kwIs(s, "tc"))
		return 0x003;
	if (kwIs(s, "itt0"))
		return 0x004;
	if (kwIs(s, "itt1"))
		return 0x005;
	if (kwIs(s, "dtt0"))
		return 0x006;
	if (kwIs(s, "dtt1"))
		return 0x007;
	if (kwIs(s, "buscr"))
		return 0x008;
	if (kwIs(s, "usp"))
		return 0x800;
	if (kwIs(s, "vbr"))
		return 0x801;
	if (kwIs(s, "caar"))
		return 0x802;
	if (kwIs(s, "msp"))
		return 0x803;
	if (kwIs(s, "isp"))
		return 0x804;
	if (kwIs(s, "mmusr"))
		return 0x805;
	if (kwIs(s, "urp"))
		return 0x806;
	if (kwIs(s, "srp"))
		return 0x807;
	if (kwIs(s, "pcr"))
		return 0x808;
	return -1;
}

/* MMU registers for pmove, with their encodings in the extension word: "pmove
   (a0),tc" gives $f010 $4000, srp $4800, crp $4c00, tt0 $0800, tt1 $0c00,
   mmusr $6000. "psr" is accepted as a second spelling for mmusr; "pcsr" is
   rejected. -1 = unknown. */
/*-------------------------------------------------------------------------------------------------
 * Function:    mmuReg
 * Description: Return the pmove extension word of an MMU register name.
 * Parameter:   const char *s                         register name
 * Return:      int                                   extension word, -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int mmuReg(const char *s)
{
	if (kwIs(s, "tc"))
		return 0x4000;
	if (kwIs(s, "srp"))
		return 0x4800;
	if (kwIs(s, "crp"))
		return 0x4C00;
	if (kwIs(s, "tt0"))
		return 0x0800;
	if (kwIs(s, "tt1"))
		return 0x0C00;
	if (kwIs(s, "mmusr"))
		return 0x6000;
	if (kwIs(s, "psr"))
		return 0x6000;
	return -1;
}

/* Function-code field of pflush/ptest (bits 4..0): "#n" becomes 1nnnn ("pflush
   #15,#0" -> $301f), "dN" becomes 01nnn ("pflush d7,#0" -> $300f); "sfc" is
   00000 and "dfc" is 00001. */
/*-------------------------------------------------------------------------------------------------
 * Function:    pmmuFc
 * Description: Return the function-code field of pflush/ptest.
 * Parameter:   const char *s                         operand text
 * Return:      int                                   function-code bits
 *-------------------------------------------------------------------------------------------------*/
static int pmmuFc(const char *s)
{
	int r;
	int v;

	if (kwIs(s, "sfc"))
		return 0x00;
	if (kwIs(s, "dfc"))
		return 0x01;
	r = regNum(s, strLen(s));
	if (r >= 0 && r < 8)
		return 0x08 | r;
	if (s[0] != '#')
		fatal("function code is neither #n nor dN, sfc, dfc: ", lnArg);
	subStr(s, 1, strLen(s));
	v = evalExpr(exBuf);
	if (exOpen)
		return 0x10;
	if (exExtern >= 0 || exSect != SECT_ABS)
		fatal("function code must be a fixed value: ", lnArg);
	if (v < 0 || v > 15)
		fatal("function code outside 0..15: ", lnArg);
	return 0x10 | v;
}

/* A fixed immediate value as operand text ("#7"), for instructions that do not
   allow relocatable values. */
/*-------------------------------------------------------------------------------------------------
 * Function:    immValue
 * Description: Evaluate a fixed immediate operand ("#n") and check its range.
 * Parameter:   const char *s                         operand text
 *              int lo                                lowest allowed value
 *              int hi                                highest allowed value
 *              const char *what                      message prefix for errors
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int immValue(const char *s, int lo, int hi, const char *what)
{
	int v;

	if (s[0] != '#')
		fatal(what, lnArg);
	subStr(s, 1, strLen(s));
	v = evalExpr(exBuf);
	if (exOpen)
		return lo;
	if (exExtern >= 0 || exSect != SECT_ABS)
		fatal(what, lnArg);
	if (v < lo || v > hi)
		fatal(what, lnArg);
	return v;
}

/* Bit-field suffix "{offset:width}". It must be cut off the operand text
   before parseOperand() sees it -- that function does not know braces.
   splitOperands() does not count them and does not need to: the suffix
   contains no comma. */
static char bfOffTxt[256];
static char bfWidTxt[256];

/*-------------------------------------------------------------------------------------------------
 * Function:    bfSplit
 * Description: Cut a bit-field suffix "{offset:width}" off an operand and store its parts in
 *              bfOffTxt/bfWidTxt.
 * Parameter:   char *s                               operand text, modified
 * Return:      int                                   1 if a suffix was found
 *-------------------------------------------------------------------------------------------------*/
static int bfSplit(char *s)
{
	int n;
	int i;
	int lb;
	int colon;
	int depth;
	int j;
	int c;

	n = strLen(s);
	if (n < 1 || s[n - 1] != '}')
		return 0;
	lb = -1;
	for (i = 0; i < n && lb < 0; i++) {
		if (s[i] == '{')
			lb = i;
	}
	if (lb < 0)
		fatal("\"}\" without \"{\" in operand: ", lnArg);
	if (lb == 0)
		fatal("bit-field suffix without preceding operand: ", lnArg);
	colon = -1;
	depth = 0;
	for (i = lb + 1; i < n - 1 && colon < 0; i++) {
		c = s[i] & 255;
		if (c == '(')
			depth++;
		else if (c == ')')
			depth--;
		else if (c == ':' && depth == 0)
			colon = i;
	}
	if (colon < 0)
		fatal("bit field without \":\" between offset and width: ", lnArg);
	if (colon - (lb + 1) >= 256 || (n - 1) - (colon + 1) >= 256)
		fatal("bit-field specification too long: ", lnArg);
	j = 0;
	for (i = lb + 1; i < colon; i++) {
		bfOffTxt[j] = s[i];
		j++;
	}
	bfOffTxt[j] = 0;
	j = 0;
	for (i = colon + 1; i < n - 1; i++) {
		bfWidTxt[j] = s[i];
		j++;
	}
	bfWidTxt[j] = 0;
	if (bfOffTxt[0] == 0 || bfWidTxt[0] == 0)
		fatal("empty bit-field specification: ", lnArg);
	s[lb] = 0;
	return 1;
}

/* One field of the bit-field suffix. "dN" denotes a data register; bfField()
   reports this through bfIsReg, just as evalExpr() reports its side results
   through exSect/exExtern/exOpen. (QCC supports pointer output parameters too;
   this form is just the more uniform one here.) Otherwise the field is an
   expression -- also a compound one: "d0{WID:WID+1}" with "WID equ 3" gives
   $00c4. The value is truncated to 5 bits; "{0:32}" therefore becomes width 0,
   which means exactly 32 in the encoding. A negative value is rejected
   ("illegal addressing mode"). */
static int bfIsReg;

/*-------------------------------------------------------------------------------------------------
 * Function:    bfField
 * Description: Evaluate one field of a bit-field suffix; bfIsReg tells whether it was a data
 *              register.
 * Parameter:   const char *s                         field text
 * Return:      int                                   value or register number
 *-------------------------------------------------------------------------------------------------*/
static int bfField(const char *s)
{
	int r;
	int v;
	int open;
	int sect;
	int ext;

	bfIsReg = 0;
	r = regNum(s, strLen(s));
	if (r >= 0 && r < 8) {
		bfIsReg = 1;
		return r;
	}
	subStr(s, 0, strLen(s));
	v = evalExpr(exBuf);
	open = exOpen;
	sect = exSect;
	ext = exExtern;
	if (!open) {
		if (ext >= 0 || sect != SECT_ABS)
			fatal("bit-field specification must be a fixed value: ", lnArg);
		if (v < 0)
			fatal("negative bit-field specification: ", lnArg);
	}
	return v & 31;
}

/* Register list "d0-d7/a0-a6" -> mask in NORMAL order: bit 0 = d0 ... bit 7 =
   d7, bit 8 = a0 ... bit 15 = a7. Returns -1 if the text is not a list --
   movem uses this to decide which of the two operands is the list. */
/*-------------------------------------------------------------------------------------------------
 * Function:    regList
 * Description: Convert a register list into a movem mask in normal order.
 * Parameter:   const char *s                         operand text
 * Return:      int                                   mask, -1 if the text is not a register list
 *-------------------------------------------------------------------------------------------------*/
static int regList(const char *s)
{
	int n;
	int i;
	int mask;
	int r1;
	int r2;
	int start;
	int len;
	int k;

	n = strLen(s);
	if (n == 0)
		return -1;
	mask = 0;
	i = 0;
	while (i < n) {
		start = i;
		while (i < n && s[i] != '/' && s[i] != '-')
			i++;
		len = i - start;
		r1 = regNum(&s[start], len);
		if (r1 < 0)
			return -1;
		if (i < n && s[i] == '-') {
			i++;
			start = i;
			while (i < n && s[i] != '/')
				i++;
			r2 = regNum(&s[start], i - start);
			if (r2 < 0 || r2 < r1)
				return -1;
		} else {
			r2 = r1;
		}
		for (k = r1; k <= r2; k++)
			mask = mask | (1 << k);
		if (i < n) {
			if (s[i] != '/')
				return -1;
			i++;
			if (i >= n)
				return -1;
		}
	}
	return mask;
}

/* For -(An), movem stores the mask in REVERSE order: bit 0 = a7 ... bit 15 =
   d0. "movem.l d0-d7/a0-a6,-(sp)" -> $FFFE versus "(sp)+,..." -> $7FFF. */
/*-------------------------------------------------------------------------------------------------
 * Function:    regMaskReverse
 * Description: Reverse the bit order of a movem mask for the -(An) form.
 * Parameter:   int mask                              mask
 * Return:      int                                   reversed mask
 *-------------------------------------------------------------------------------------------------*/
static int regMaskReverse(int mask)
{
	int r;
	int i;

	r = 0;
	for (i = 0; i < 16; i++) {
		if (mask & (1 << i))
			r = r | (1 << (15 - i));
	}
	return r;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    needNoSize
 * Description: Abort when an instruction without size has a size suffix.
 * Parameter:   int size                              size suffix or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void needNoSize(int size)
{
	if (size != 0)
		fatal("this instruction has no size letter: ", lnOp);
}

/* A data register operand, for instructions that allow only one. */
/*-------------------------------------------------------------------------------------------------
 * Function:    needDn
 * Description: Require a data register operand.
 * Parameter:   int k                                 operand slot
 * Return:      int                                   register number
 *-------------------------------------------------------------------------------------------------*/
static int needDn(int k)
{
	if (oMode[k] != AM_DN)
		fatal("data register expected: ", lnArg);
	return oReg[k];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    needAn
 * Description: Require an address register operand.
 * Parameter:   int k                                 operand slot
 * Return:      int                                   register number
 *-------------------------------------------------------------------------------------------------*/
static int needAn(int k)
{
	if (oMode[k] != AM_AN)
		fatal("address register expected: ", lnArg);
	return oReg[k];
}

/* Destination of a data instruction: anything except immediate and PC-relative. */
/*-------------------------------------------------------------------------------------------------
 * Function:    needAlterable
 * Description: Abort when an operand cannot be a destination.
 * Parameter:   int k                                 operand slot
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void needAlterable(int k)
{
	int m;

	m = oMode[k];
	if (m == AM_IMM || m == AM_PCD || m == AM_PCIDX || m == AM_PCL)
		fatal("this operand cannot be a destination: ", lnArg);
}

/* Control address, for jsr/jmp/lea/pea. */
/*-------------------------------------------------------------------------------------------------
 * Function:    needControl
 * Description: Abort when an operand is not a control addressing mode.
 * Parameter:   int k                                 operand slot
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void needControl(int k)
{
	int m;

	m = oMode[k];
	if (m == AM_DN || m == AM_AN || m == AM_POST || m == AM_PRE ||
	    m == AM_IMM)
		fatal("this operand is not a control address: ", lnArg);
}

/* bsr beyond the reach of the word form. The 68000 has no bsr.l; this sequence calls a target
   anywhere in the same section, position-independent and without changing a register, the
   condition codes aside. At the target the stack holds only the return address, exactly as
   after a bsr, so the callee may also take arguments from the stack:
       pea     Lret(pc)                $487A $0018
       move.l  a0,-(sp)                $2F08
       movea.l #target-L1,a0           $207C imm32
   L1: lea     L1(pc,a0.l),a0          $41FB $88FE   a0 = L1 + (target - L1)
       move.l  a0,-(sp)                $2F08
       movea.l 4(sp),a0                $206F $0004   a0 of the caller again
       move.l  (sp)+,(sp)              $2E9F         target over the saved a0
       rts                             $4E75         to the target
   Lret:                                             26 bytes
   Code only grows from pass to pass, so a distance only grows as well: a bsr that once needed
   this form keeps it, and the passes reach a fixed point. */
#define FAR_BSR_LEN         26          /* bytes of the far call sequence */
#define FAR_BSR_L1          12          /* offset of L1 in the sequence */
/*-------------------------------------------------------------------------------------------------
 * Function:    emitFarBsr
 * Description: Emit the far call sequence of a bsr to a local target (see above).
 * Parameter:   int v                                 target address in the current section
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFarBsr(int v)
{
	int imm;

	imm = v - (curPC + FAR_BSR_L1);
	emitWord(0x487A);
	emitWord(FAR_BSR_LEN - 2);
	emitWord(0x2F08);
	emitWord(0x207C);
	emitWord((imm >> 16) & 0xFFFF);
	emitWord(imm & 0xFFFF);
	emitWord(0x41FB);
	emitWord(0x88FE);
	emitWord(0x2F08);
	emitWord(0x206F);
	emitWord(0x0004);
	emitWord(0x2E9F);
	emitWord(0x4E75);
}

/* Long branch form of the 68020 and later (also CPU32): opcode $60FF | cond << 8 and a
   32-bit distance, measured like the word form from the address of the distance field. It
   reaches the whole address space, stays position-independent and changes no register. */
/*-------------------------------------------------------------------------------------------------
 * Function:    longBranchOk
 * Description: Tell whether the target CPU (-m2 and above) has the long branch forms.
 * Parameter:   none
 * Return:      int                                   1 = bra.l/bsr.l/Bcc.l allowed
 *-------------------------------------------------------------------------------------------------*/
static int longBranchOk(void)
{
	return optMpuSet && optMpu >= 2;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLongBranch
 * Description: Emit a long branch (bra.l, bsr.l, Bcc.l) to a local or external target.
 * Parameter:   int cond                              condition code
 *              int v                                 target address (local target)
 *              int ext                               external name index or -1
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLongBranch(int cond, int v, int ext)
{
	int d;

	emitWord(0x60FF | (cond << 8));
	if (exOpen) {
		emitWord(0);
		emitWord(0);
		return;
	}
	if (ext >= 0) {
		refPcExtern(ext, 4);
		emitWord(0);
		emitWord(0);
		return;
	}
	d = v - curPC;
	emitWord((d >> 16) & 0xFFFF);
	emitWord(d & 0xFFFF);
}

/* Branch instructions. */
/*-------------------------------------------------------------------------------------------------
 * Function:    doBranch
 * Description: Assemble a branch instruction (bra, bsr, Bcc).
 * Parameter:   int cond                              condition code
 *              int size                              size suffix or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doBranch(int cond, int size)
{
	int v;
	int d;

	int ext;

	needOps(1);
	subStr(opTxt0, 0, strLen(opTxt0));
	v = evalExpr(exBuf);
	ext = -1;
	if (!exOpen)
		ext = exExtern;
	if (ext < 0 && !exOpen && exSect != SECT_CODE && exSect != SECT_ABS)
		fatal("branch target is not in code: ", lnArg);
	if (ext >= 0 && (size == 's' || size == 'b'))
		fatal("short branch to an external name is not allowed: ",
		      lnArg);
	if (size == 'l') {
		if (!longBranchOk())
			fatal("long branch form needs a 68020 or later (-m2 and above): ",
			      lnOp);
		emitLongBranch(cond, v, ext);
		return;
	}
	/* Local target out of the word range: from -m2 on the long branch form (any branch),
	   below that the far call sequence (bsr only). Code only grows from pass to pass, so a
	   branch that once became long stays long. */
	if (ext < 0 && !exOpen && size != 's' && size != 'b') {
		d = v - (curPC + 2);
		if (d < -32768 || d > 32767) {
			if (longBranchOk()) {
				emitLongBranch(cond, v, ext);
				return;
			}
			if (cond == 1) {
				emitFarBsr(v);
				return;
			}
		}
	}

	/* With -b, the branch size is chosen AUTOMATICALLY and an explicit
	   size letter is ignored: "bra.w" to a near target becomes short,
	   "beq.s" to a far one becomes the word form. A target outside the
	   module stays the word form. A distance of 0 -- the target is the
	   next statement -- would drop the instruction ENTIRELY under -b. That
	   is harmless for bra/Bcc but not for bsr (the return address would be
	   missing); qr68 reports an error instead (see below). */
	if (optBranch) {
		if (exOpen && ext < 0) {
			/* First pass, target still unknown: assume the SHORT
			   form. This is not a detail but the difference
			   between two fixed points -- if the assumption were
			   the word form, branches that just fit would stay
			   long once they themselves become shorter (two
			   bsr/bcc with distance 126 show this). Because
			   branches only grow afterwards, the iteration reaches
			   a fixed point. */
			emitWord(0x6000 | (cond << 8));
			return;
		}
		if (ext < 0 && !exOpen) {
			d = v - (curPC + 2);
			if (d == 0) {
				/* Distance 0 means the target is the next
				   statement. Under -b the native assembler
				   semantics drop the instruction ENTIRELY.
				   qr68 does NOT, for a concrete reason: the
				   omission is self-fulfilling. If the branch
				   disappears, its target moves two bytes
				   closer and the distance STAYS 0 -- both
				   states are consistent, and which one is
				   chosen depends on the intermediate state
				   after the first pass. That cannot be
				   reproduced without carrying along a two-pass
				   intermediate state. During the sizing passes
				   the short form is counted (two bytes); if
				   the distance really is 0 at the end, qr68
				   aborts instead of emitting a wrong encoding
				   (where $6000 would be the WORD form). */
				if (emitting)
					fatal("branch to the immediately following statement cannot be resolved stably with -b: ",
					      lnArg);
				emitWord(0x6000 | (cond << 8));
				return;
			}
			if (d >= -128 && d <= 127) {
				emitWord(0x6000 | (cond << 8) | (d & 255));
				return;
			}
		}
		emitWord(0x6000 | (cond << 8));
		if (exOpen) {
			emitWord(0);
			return;
		}
		if (ext >= 0) {
			refPcExtern(ext, 2);
			emitWord(0);
			return;
		}
		d = v - curPC;
		if (d < -32768 || d > 32767)
			fatal("branch too far for the word form: ", lnArg);
		emitWord(d);
		return;
	}

	if (size == 's' || size == 'b') {
		if (exOpen) {
			emitWord(0x6000 | (cond << 8));
			return;
		}
		d = v - (curPC + 2);
		if (d < -128 || d > 127)
			fatal("short branch too far: ", lnArg);
		if (d == 0)
			fatal("short branch with distance 0 (would be the word form): ",
			      lnArg);
		emitWord(0x6000 | (cond << 8) | (d & 255));
		return;
	}
	if (size != 0 && size != 'w')
		fatal("branch size is neither .s/.b nor .w: ", lnOp);
	emitWord(0x6000 | (cond << 8));
	if (exOpen) {
		emitWord(0);
		return;
	}
	if (ext >= 0) {
		refPcExtern(ext, 2);
		emitWord(0);
		return;
	}
	d = v - curPC;
	if (d < -32768 || d > 32767)
		fatal("branch too far for the word form: ", lnArg);
	emitWord(d);
}

/* add/sub/and/or/eor/cmp in all forms of the native syntax. */
/*-------------------------------------------------------------------------------------------------
 * Function:    doArith
 * Description: Assemble add/sub/and/or/eor/cmp and their A, I and Q forms.
 * Parameter:   const char *base                      mnemonic base
 *              int size                              size suffix or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doArith(const char *base, int size)
{
	int isAdd;
	int isSub;
	int isCmp;
	int isEor;
	int op;
	int iop;
	int sf;
	int q;
	int qop;
	int aop;
	int sp;

	isAdd = baseIs(base, "add");
	isSub = baseIs(base, "sub");
	isCmp = baseIs(base, "cmp");
	isEor = baseIs(base, "eor");
	op = 0;
	iop = 0;
	if (isAdd) {
		op = 0xD000;
		iop = 0x0600;
	} else if (isSub) {
		op = 0x9000;
		iop = 0x0400;
	} else if (isCmp) {
		op = 0xB000;
		iop = 0x0C00;
	} else if (isEor) {
		op = 0xB000;
		iop = 0x0A00;
	} else if (baseIs(base, "and")) {
		op = 0xC000;
		iop = 0x0200;
	} else if (baseIs(base, "or")) {
		op = 0x8000;
		iop = 0x0000;
	} else {
		fatal("internal error: doArith with ", lnOp);
	}
	if (size == 0)
		size = 'w';
	sf = sizeField(size);
	needOps(2);

	/* The BASIC FORM also accepts ccr/sr: "and.w #$fe,ccr" becomes $023c,
	   "or.w #1,ccr" becomes $003c and "and.w #$fe,sr" becomes $027c.
	   Without this, "ccr" would be read as a symbol name and the line
	   would be four bytes too long. */
	sp = specialReg(opTxt1);
	if (sp == 1 || sp == 2) {
		int cop;

		if (!isAdd && !isSub && !isCmp) {
			if (size != 'w' && size != 'b')
				fatal("to ccr/sr only .b/.w: ", lnOp);
			parseOperand(opTxt0, 0);
			if (oMode[0] != AM_IMM)
				fatal("to ccr/sr an immediate value is required: ",
				      lnArg);
			cop = 0x0000;
			if (baseIs(base, "and"))
				cop = 0x0200;
			else if (baseIs(base, "eor"))
				cop = 0x0A00;
			if (sp == 1)
				emitWord(cop | 0x3C);
			else
				emitWord(cop | 0x7C);
			emitEa(0, 2);
			return;
		}
		fatal("this operation cannot target ccr/sr: ", lnOp);
	}

	parseOperand(opTxt0, 0);
	parseOperand(opTxt1, 1);

	/* Address register as destination -> A-form. */
	if (oMode[1] == AM_AN) {
		if (!isAdd && !isSub && !isCmp)
			fatal("this operation has no address register destination: ",
			      lnOp);
		if (size == 'b')
			fatal("the A-form does not exist for bytes: ", lnOp);
		/* Immediate values 1..8 also become ADDQ/SUBQ here ("sub.l
		   #4,a0" -> 5988, "add.l #9,a0" -> ADDA). */
		if (oMode[0] == AM_IMM && (isAdd || isSub) &&
		    oExt[0] < 0 && oSect[0] == SECT_ABS &&
		    oVal[0] >= 1 && oVal[0] <= 8) {
			q = oVal[0] & 7;
			qop = 0x5000;
			if (isSub)
				qop = 0x5100;
			emitWord(qop | (q << 9) | (sf << 6) | eaBits(1));
			return;
		}
		aop = 0x0C0;
		if (size == 'l')
			aop = 0x1C0;
		emitWord(op | (oReg[1] << 9) | aop | eaBits(0));
		emitEa(0, sizeBytes(size));
		return;
	}

	/* Immediate source -> Q-form (add/sub only, values 1..8) or I-form. */
	if (oMode[0] == AM_IMM) {
		needAlterable(1);
		if ((isAdd || isSub) && oExt[0] < 0 && oSect[0] == SECT_ABS &&
		    oVal[0] >= 1 && oVal[0] <= 8) {
			q = oVal[0] & 7;
			qop = 0x5000;
			if (isSub)
				qop = 0x5100;
			emitWord(qop | (q << 9) | (sf << 6) | eaBits(1));
			emitEa(1, sizeBytes(size));
			return;
		}
		emitWord(iop | (sf << 6) | eaBits(1));
		emitEa(0, immBytes(size));
		emitEa(1, sizeBytes(size));
		return;
	}

	/* Data register source and memory destination -> the "Dn to ea"
	   direction. EOR supports only this form. */
	if (oMode[0] == AM_DN && oMode[1] != AM_DN) {
		if (isCmp)
			fatal("cmp can only compare to a data register: ",
			      lnArg);
		needAlterable(1);
		emitWord(op | (oReg[0] << 9) | ((sf + 4) << 6) | eaBits(1));
		emitEa(1, sizeBytes(size));
		return;
	}
	if (isEor) {
		if (oMode[0] != AM_DN)
			fatal("eor needs a data register as source: ", lnArg);
		emitWord(op | (oReg[0] << 9) | ((sf + 4) << 6) | eaBits(1));
		emitEa(1, sizeBytes(size));
		return;
	}
	if (oMode[1] != AM_DN)
		fatal("a data register is required as destination here: ", lnArg);
	if (oMode[0] == AM_AN && size == 'b')
		fatal("an address register is not allowed as byte source: ",
		      lnArg);
	emitWord(op | (oReg[1] << 9) | (sf << 6) | eaBits(0));
	emitEa(0, sizeBytes(size));
}

/* asl/asr/lsl/lsr/rol/ror/roxl/roxr. */
/*-------------------------------------------------------------------------------------------------
 * Function:    doShift
 * Description: Assemble a shift or rotate instruction.
 * Parameter:   int type                              shift kind (0 = as, 1 = ls, 2 = rox, 3 = ro)
 *              int dr                                direction (1 = left, 0 = right)
 *              int size                              size suffix or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doShift(int type, int dr, int size)
{
	int cnt;

	if (oN < 1 || oN > 2)
		fatal("wrong number of operands: ", lnOp);
	if (oN == 1) {
		/* Memory form: exactly one bit, always word size. */
		if (size != 0 && size != 'w')
			fatal("the memory form of a shift is always word size: ",
			      lnOp);
		parseOperand(opTxt0, 0);
		needAlterable(0);
		if (oMode[0] == AM_DN || oMode[0] == AM_AN)
			fatal("the memory form needs a memory address: ", lnArg);
		emitWord(0xE0C0 | (type << 9) | (dr << 8) | eaBits(0));
		emitEa(0, 2);
		return;
	}
	needOps(2);
	if (size == 0)
		size = 'w';
	parseOperand(opTxt0, 0);
	parseOperand(opTxt1, 1);
	needDn(1);
	if (oMode[0] == AM_IMM) {
		if (!oOpen[0] && (oExt[0] >= 0 || oSect[0] != SECT_ABS))
			fatal("relocatable shift count: ", lnArg);
		if (!oOpen[0] && (oVal[0] < 1 || oVal[0] > 8))
			fatal("shift count outside 1..8: ", lnArg);
		cnt = oVal[0] & 7;
		emitWord(0xE000 | (cnt << 9) | (dr << 8) | (sizeField(size) << 6) |
			 (type << 3) | oReg[1]);
		return;
	}
	if (oMode[0] != AM_DN)
		fatal("shift count is neither immediate nor data register: ", lnArg);
	emitWord(0xE000 | (oReg[0] << 9) | (dr << 8) | (sizeField(size) << 6) |
		 0x20 | (type << 3) | oReg[1]);
}

/* One sized operand: clr/neg/negx/not/tst. */
/*-------------------------------------------------------------------------------------------------
 * Function:    doOneEa
 * Description: Assemble an instruction with one sized operand (clr/neg/negx/not/tst).
 * Parameter:   int op                                base opcode
 *              int size                              size suffix or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doOneEa(int op, int size)
{
	needOps(1);
	if (size == 0)
		size = 'w';
	parseOperand(opTxt0, 0);
	needAlterable(0);
	emitWord(op | (sizeField(size) << 6) | eaBits(0));
	emitEa(0, sizeBytes(size));
}

/* ---------------------------------------------------------------------
 * Floating point (68881/68882). Only verified encodings are implemented;
 * forms that are not covered are REPORTED, not guessed. That is why
 * several fatal() calls appear below where an encoding would be
 * conceivable.
 *
 * Layout: first word $F200 | <ea>, then a second word
 *
 *   15-13  mode: 000 register->register, 010 memory->FPn,
 *          011 FPn->memory, 110 FMOVEM to registers,
 *          111 FMOVEM to memory
 *   12-10  for mode 000 the SOURCE REGISTER, otherwise the format
 *          (0=L 1=S 2=X 3=P 4=W 5=D 6=B; 7 means FMOVECR)
 *    9-7   destination register
 *    6-0   opmode ($00 fmove, $22 fadd, $28 fsub, $23 fmul, $20 fdiv,
 *          $38 fcmp, $3A ftst, $03 fintrz, $01 fint, $04 fsqrt,
 *          $18 fabs, $1A fneg)
 *
 * followed by the ea extension words as for any other instruction.
 * ------------------------------------------------------------------ */

/* "fp3" -> 3, otherwise -1. Leading and trailing spaces are allowed; anything
   else makes it no register. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fpRegOf
 * Description: Recognize an FPU data register name.
 * Parameter:   const char *s                         register text
 * Return:      int                                   register number, -1 if none
 *-------------------------------------------------------------------------------------------------*/
static int fpRegOf(const char *s)
{
	int i;

	i = 0;
	while (s[i] == ' ' || s[i] == 9)
		i++;
	if (lowerCh(s[i] & 255) != 'f')
		return -1;
	if (lowerCh(s[i + 1] & 255) != 'p')
		return -1;
	if (s[i + 2] < '0' || s[i + 2] > '7')
		return -1;
	i = i + 3;
	while (s[i] == ' ' || s[i] == 9)
		i++;
	if (s[i] != 0)
		return -1;
	return s[i - 1] - '0';
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fpFmtOf
 * Description: Return the FPU source format code of a size suffix.
 * Parameter:   int size                              size suffix
 * Return:      int                                   format code, -1 if none
 *-------------------------------------------------------------------------------------------------*/
static int fpFmtOf(int size)
{
	if (size == 'l')
		return 0;
	if (size == 's')
		return 1;
	if (size == 'x')
		return 2;
	if (size == 'p')
		return 3;
	if (size == 'w')
		return 4;
	if (size == 'd')
		return 5;
	if (size == 'b')
		return 6;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fpOpmodeOf
 * Description: Return the FPU opmode of a floating-point mnemonic.
 * Parameter:   const char *base                      mnemonic base
 * Return:      int                                   opmode, -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int fpOpmodeOf(const char *base)
{
	if (baseIs(base, "fmove"))
		return 0x00;
	if (baseIs(base, "fint"))
		return 0x01;
	if (baseIs(base, "fintrz"))
		return 0x03;
	if (baseIs(base, "fsqrt"))
		return 0x04;
	if (baseIs(base, "fabs"))
		return 0x18;
	if (baseIs(base, "fneg"))
		return 0x1a;
	if (baseIs(base, "fdiv"))
		return 0x20;
	if (baseIs(base, "fadd"))
		return 0x22;
	if (baseIs(base, "fmul"))
		return 0x23;
	if (baseIs(base, "fsub"))
		return 0x28;
	if (baseIs(base, "fcmp"))
		return 0x38;
	if (baseIs(base, "ftst"))
		return 0x3a;
	return -1;
}

/* Condition after "fb". The twelve here are the verified ones; the FPU knows
   more, but unverified conditions are not implemented. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fpCondOf
 * Description: Return the FPU condition code of a condition name.
 * Parameter:   const char *s                         condition text
 * Return:      int                                   condition code, -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int fpCondOf(const char *s)
{
	if (baseIs(s, "eq"))
		return 0x01;
	if (baseIs(s, "ogt"))
		return 0x02;
	if (baseIs(s, "oge"))
		return 0x03;
	if (baseIs(s, "olt"))
		return 0x04;
	if (baseIs(s, "ole"))
		return 0x05;
	if (baseIs(s, "or"))
		return 0x07;
	if (baseIs(s, "un"))
		return 0x08;
	if (baseIs(s, "ne"))
		return 0x0e;
	if (baseIs(s, "gt"))
		return 0x12;
	if (baseIs(s, "ge"))
		return 0x13;
	if (baseIs(s, "lt"))
		return 0x14;
	if (baseIs(s, "le"))
		return 0x15;
	return -1;
}

/* "fp1/fp0" or "fp0-fp3" to a mask. The bit order depends on the addressing
   mode: for -(sp) bit 0 = fp0, for (sp)+ bit 7 = fp0. */
/*-------------------------------------------------------------------------------------------------
 * Function:    fpListMask
 * Description: Convert an FPU register list into an fmovem mask.
 * Parameter:   const char *s                         register list text
 *              int reverse                           1 for the bit order of the -(An) form
 * Return:      int                                   mask, -1 if no list
 *-------------------------------------------------------------------------------------------------*/
static int fpListMask(const char *s, int reverse)
{
	int mask;
	int i;
	int a;
	int b;
	int n;

	mask = 0;
	i = 0;
	for (;;) {
		while (s[i] == ' ' || s[i] == 9)
			i++;
		if (lowerCh(s[i] & 255) != 'f' || lowerCh(s[i + 1] & 255) != 'p')
			return -1;
		if (s[i + 2] < '0' || s[i + 2] > '7')
			return -1;
		a = s[i + 2] - '0';
		b = a;
		i = i + 3;
		if (s[i] == '-') {
			i++;
			if (lowerCh(s[i] & 255) != 'f' || lowerCh(s[i + 1] & 255) != 'p')
				return -1;
			if (s[i + 2] < '0' || s[i + 2] > '7')
				return -1;
			b = s[i + 2] - '0';
			i = i + 3;
		}
		if (b < a)
			return -1;
		n = a;
		while (n <= b) {
			if (reverse)
				mask = mask | (1 << (7 - n));
			else
				mask = mask | (1 << n);
			n++;
		}
		while (s[i] == ' ' || s[i] == 9)
			i++;
		if (s[i] == 0)
			return mask;
		if (s[i] != '/')
			return -1;
		i++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doFpu
 * Description: Assemble a floating-point instruction.
 * Parameter:   const char *base                      mnemonic base
 *              int size                              size suffix or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doFpu(const char *base, int size)
{
	int fmt;
	int opmode;
	int src;
	int dst;
	int cond;
	int mask;
	int v;
	int d;

	/* --- conditional branches --- */
	if (base[1] == 'b') {
		cond = fpCondOf(&base[2]);
		if (cond < 0)
			fatal("unknown floating-point condition: ", lnOp);
		if (size != 0 && size != 'w')
			fatal("FBcc only in word form -- the long form is not supported: ", lnOp);
		needOps(1);
		subStr(opTxt0, 0, strLen(opTxt0));
		v = evalExpr(exBuf);
		if (!exOpen && exExtern >= 0)
			fatal("FBcc to an external name is not supported: ", lnArg);
		if (!exOpen && exSect != SECT_CODE && exSect != SECT_ABS)
			fatal("branch target is not in code: ", lnArg);
		d = 0;
		if (!exOpen)
			d = v - (curPC + 2);
		emitWord(0xF280 | cond);
		emitWord(d & 0xFFFF);
		return;
	}

	/* --- register save and restore --- */
	if (baseIs(base, "fmovem")) {
		if (size != 'x')
			fatal("fmovem supports only .x: ", lnOp);
		needOps(2);
		mask = fpListMask(opTxt0, 0);
		if (mask >= 0) {
			parseOperand(opTxt1, 1);
			if (oMode[1] != AM_PRE)
				fatal("fmovem to memory is supported only with -(an): ", lnArg);
			emitWord(0xF200 | eaBits(1));
			emitWord(0xE000 | mask);
			emitEa(1, 4);
			return;
		}
		mask = fpListMask(opTxt1, 1);
		if (mask < 0)
			fatal("fmovem needs an FP register list: ", lnArg);
		parseOperand(opTxt0, 0);
		if (oMode[0] != AM_POST)
			fatal("fmovem from memory is supported only with (an)+: ", lnArg);
		emitWord(0xF200 | eaBits(0));
		emitWord(0xD000 | mask);
		emitEa(0, 4);
		return;
	}

	/* --- built-in FPU constants --- */
	if (baseIs(base, "fmovecr")) {
		if (size != 'x')
			fatal("fmovecr supports only .x: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		if (oMode[0] != AM_IMM)
			fatal("fmovecr needs an immediate value: ", lnArg);
		dst = fpRegOf(opTxt1);
		if (dst < 0)
			fatal("fmovecr writes to an FP register: ", lnArg);
		emitWord(0xF200);
		emitWord(0x5C00 | (dst << 7) | (oVal[0] & 0x7F));
		return;
	}

	opmode = fpOpmodeOf(base);
	if (opmode < 0)
		fatal("floating-point instruction not yet supported: ", lnOp);
	fmt = fpFmtOf(size);
	if (fmt < 0)
		fatal("size letter matches no floating-point format: ", lnOp);

	/* --- ftst: only a source, no destination --- The source field is ALSO
	   written into the destination field ("ftst.x fp3" -> $0dba and
	   "ftst.d 8(a5)" -> $56ba). The FPU ignores the field; the native
	   encoding sets it this way. */
	if (opmode == 0x3a) {
		needOps(1);
		src = fpRegOf(opTxt0);
		if (src >= 0) {
			if (size != 'x')
				fatal("ftst on a register works only with .x: ", lnOp);
			emitWord(0xF200);
			emitWord((src << 10) | (src << 7) | opmode);
			return;
		}
		parseOperand(opTxt0, 0);
		if (oMode[0] == AM_IMM)
			fatal("floating-point immediates are not supported: ", lnArg);
		emitWord(0xF200 | eaBits(0));
		emitWord(0x4000 | (fmt << 10) | (fmt << 7) | opmode);
		emitEa(0, 4);
		return;
	}

	needOps(2);
	dst = fpRegOf(opTxt1);
	if (dst >= 0) {
		src = fpRegOf(opTxt0);
		if (src >= 0) {
			/* Register to register: the source field holds the
			   register number, not the format. */
			if (size != 'x')
				fatal("between FP registers only .x: ", lnOp);
			emitWord(0xF200);
			emitWord((src << 10) | (dst << 7) | opmode);
			return;
		}
		parseOperand(opTxt0, 0);
		if (oMode[0] == AM_IMM)
			fatal("floating-point immediates are not supported -- put the constant in the data area: ", lnArg);
		emitWord(0xF200 | eaBits(0));
		emitWord(0x4000 | (fmt << 10) | (dst << 7) | opmode);
		emitEa(0, 4);
		return;
	}

	/* --- FPn to memory --- */
	src = fpRegOf(opTxt0);
	if (src < 0)
		fatal("floating-point instruction without FP register: ", lnArg);
	if (opmode != 0x00)
		fatal("only fmove writes to memory: ", lnOp);
	parseOperand(opTxt1, 1);
	if (oMode[1] == AM_IMM)
		fatal("an immediate value is not a destination: ", lnArg);
	emitWord(0xF200 | eaBits(1));
	emitWord(0x6000 | (fmt << 10) | (src << 7));
	emitEa(1, 4);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doInstruction
 * Description: Assemble the instruction of the current line.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doInstruction(void)
{
	char base[64];
	int size;
	int cond;
	int v;

	opBase(base);
	size = opSize();
	splitOperands();

	/* --- no operands --- */
	if (baseIs(base, "rts")) {
		needNoSize(size);
		dropOps();
		emitWord(0x4E75);
		return;
	}
	if (baseIs(base, "nop")) {
		needNoSize(size);
		dropOps();
		emitWord(0x4E71);
		return;
	}
	if (baseIs(base, "rte")) {
		needNoSize(size);
		dropOps();
		emitWord(0x4E73);
		return;
	}
	if (baseIs(base, "rtr")) {
		needNoSize(size);
		dropOps();
		emitWord(0x4E77);
		return;
	}
	if (baseIs(base, "trapv")) {
		needNoSize(size);
		dropOps();
		emitWord(0x4E76);
		return;
	}
	if (baseIs(base, "reset")) {
		needNoSize(size);
		dropOps();
		emitWord(0x4E70);
		return;
	}
	if (baseIs(base, "illegal")) {
		needNoSize(size);
		dropOps();
		emitWord(0x4AFC);
		return;
	}
	/* System call pseudo-instruction: implemented directly, not as a macro
	   from an include file. The operand F$Link gives $4E40 (trap #0)
	   followed by a WORD containing the call code. */
	if (baseIs(base, "os9")) {
		int code;

		needNoSize(size);
		needOps(1);
		/* The call code may be an external name; such names are
		   defined in a library, not in a definition file. A word
		   reference is then created ($0030, e.g. for F$IRQ). */
		subStr(opTxt0, 0, strLen(opTxt0));
		code = evalExpr(exBuf);
		emitWord(0x4E40);
		if (!exOpen)
			refTerms(TERM_CUR, 2);
		emitWord(code);
		return;
	}
	if (baseIs(base, "trap")) {
		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		if (oMode[0] != AM_IMM ||
		    (!oOpen[0] && (oExt[0] >= 0 || oSect[0] != SECT_ABS)))
			fatal("trap needs a fixed immediate value: ", lnArg);
		if (!oOpen[0] && (oVal[0] < 0 || oVal[0] > 15))
			fatal("trap number outside 0..15: ", lnArg);
		emitWord(0x4E40 | oVal[0]);
		return;
	}
	if (baseIs(base, "stop")) {
		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		if (oMode[0] != AM_IMM ||
		    (!oOpen[0] && (oExt[0] >= 0 || oSect[0] != SECT_ABS)))
			fatal("stop needs a fixed immediate value: ", lnArg);
		emitWord(0x4E72);
		emitWord(oVal[0]);
		return;
	}
	if (baseIs(base, "unlk")) {
		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		emitWord(0x4E58 | needAn(0));
		return;
	}
	if (baseIs(base, "link")) {
		if (size != 0 && size != 'w' && size != 'l')
			fatal("link supports only .w and .l: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		v = needAn(0);
		if (oMode[1] != AM_IMM)
			fatal("link needs an immediate frame size: ",
			      lnArg);
		if (size == 'l') {
			/* 68020: "link.l a5,#4" -> $480d $00000004. */
			emitWord(0x4808 | v);
			emitEa(1, 4);
			return;
		}
		emitWord(0x4E50 | v);
		emitEa(1, 2);
		return;
	}

	/* --- branches --- */
	if (baseIs(base, "bra")) {
		doBranch(0, size);
		return;
	}
	if (baseIs(base, "bsr")) {
		doBranch(1, size);
		return;
	}
	if (base[0] == 'b') {
		cond = condOf(&base[1]);
		if (cond >= 2) {
			doBranch(cond, size);
			return;
		}
	}
	if (baseIs(base, "dbra") || baseIs(base, "dbf")) {
		needNoSize(size);
		needOps(2);
		parseOperand(opTxt0, 0);
		v = needDn(0);
		emitWord(0x51C8 | v);
		subStr(opTxt1, 0, strLen(opTxt1));
		v = evalExpr(exBuf);
		if (exOpen) {
			emitWord(0);
			return;
		}
		if (exExtern >= 0 || (exSect != SECT_CODE && exSect != SECT_ABS))
			fatal("dbra target is not in code: ", lnArg);
		v = v - curPC;
		if (v < -32768 || v > 32767)
			fatal("dbra target too far: ", lnArg);
		emitWord(v);
		return;
	}
	if (base[0] == 'd' && base[1] == 'b') {
		cond = condOf(&base[2]);
		if (cond >= 0) {
			needNoSize(size);
			needOps(2);
			parseOperand(opTxt0, 0);
			v = needDn(0);
			emitWord(0x50C8 | (cond << 8) | v);
			subStr(opTxt1, 0, strLen(opTxt1));
			v = evalExpr(exBuf);
			if (exOpen) {
				emitWord(0);
				return;
			}
			if (exExtern >= 0 ||
			    (exSect != SECT_CODE && exSect != SECT_ABS))
				fatal("dbcc target is not in code: ", lnArg);
			v = v - curPC;
			if (v < -32768 || v > 32767)
				fatal("dbcc target too far: ", lnArg);
			emitWord(v);
			return;
		}
	}
	if (baseIs(base, "jsr") || baseIs(base, "jmp")) {
		int jop;

		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		needControl(0);
		jop = 0x4E80;
		if (baseIs(base, "jmp"))
			jop = 0x4EC0;
		emitWord(jop | eaBits(0));
		emitEa(0, 4);
		return;
	}

	/* --- addresses --- */
	if (baseIs(base, "lea")) {
		if (size != 0 && size != 'l')
			fatal("lea supports only long: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		needControl(0);
		v = needAn(1);
		emitWord(0x41C0 | (v << 9) | eaBits(0));
		emitEa(0, 4);
		return;
	}
	if (baseIs(base, "pea")) {
		if (size != 0 && size != 'l')
			fatal("pea supports only long: ", lnOp);
		needOps(1);
		parseOperand(opTxt0, 0);
		needControl(0);
		emitWord(0x4840 | eaBits(0));
		emitEa(0, 4);
		return;
	}

	/* --- moves --- */
	if (baseIs(base, "moveq")) {
		if (size != 0 && size != 'l')
			fatal("moveq supports only long: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] != AM_IMM)
			fatal("moveq needs an immediate value: ", lnArg);
		/* Values beyond -128..127 are accepted here: "moveq #$ff,d0"
		   becomes $70ff and "moveq #-129,d0" becomes $707f; only from
		   256 on is "value out of range" reported. The value is simply
		   truncated to one byte. */
		if (termN[0] == 0 && !oOpen[0] &&
		    (oVal[0] < -256 || oVal[0] > 255))
			fatal("moveq value does not fit in a byte: ", lnArg);
		/* The value is stored in the low byte of the opcode; an
		   external name there is allowed and gives a BYTE reference to
		   exactly this byte ("moveq #ext,d1" -> $0028 at offset 1). */
		emitByte(0x70 | (needDn(1) << 1));
		refTerms(0, 1);
		emitByte(oVal[0] & 255);
		return;
	}
	if (baseIs(base, "movem")) {
		int mask;
		int toMem;
		int lbit;

		if (size == 0)
			size = 'w';
		if (size != 'w' && size != 'l')
			fatal("movem supports only .w and .l: ", lnOp);
		lbit = 0;
		if (size == 'l')
			lbit = 0x40;
		needOps(2);
		mask = regList(opTxt0);
		toMem = 1;
		if (mask < 0) {
			toMem = 0;
			mask = regList(opTxt1);
			if (mask < 0)
				fatal("movem without register list: ", lnArg);
			parseOperand(opTxt0, 0);
		} else {
			parseOperand(opTxt1, 1);
		}
		if (toMem) {
			needAlterable(1);
			if (oMode[1] == AM_DN || oMode[1] == AM_AN ||
			    oMode[1] == AM_POST)
				fatal("movem cannot write there: ", lnArg);
			emitWord(0x4880 | lbit | eaBits(1));
			if (oMode[1] == AM_PRE)
				emitWord(regMaskReverse(mask));
			else
				emitWord(mask);
			emitEa(1, sizeBytes(size));
		} else {
			if (oMode[0] == AM_DN || oMode[0] == AM_AN ||
			    oMode[0] == AM_PRE || oMode[0] == AM_IMM)
				fatal("movem cannot read from there: ", lnArg);
			emitWord(0x4C80 | lbit | eaBits(0));
			emitWord(mask);
			emitEa(0, sizeBytes(size));
		}
		return;
	}
	if (baseIs(base, "move") || baseIs(base, "movea")) {
		int sp0;
		int sp1;

		if (size == 0) {
		/* Without a size suffix, "move" is a word, but "movea" is a
		   LONG word: "movea PD_BUF(a1),a0" ($2069) versus "move d0,d1"
		   ($3200). Existing drivers are written this way. */
			size = 'w';
			if (baseIs(base, "movea"))
				size = 'l';
		}
		needOps(2);
		/* SR, CCR, and USP are not expressions; examples: "move.w
		   sr,d0" $40c0, "move.w ccr,d0" $42c0 (68010), "move.w d0,sr"
		   $46c0, "move.w d0,ccr" $44c0, "move.l usp,a0" $4e68, "move.l
		   a0,usp" $4e60. */
		sp0 = specialReg(opTxt0);
		sp1 = specialReg(opTxt1);
		if (sp0 == 3 || sp1 == 3) {
			if (size != 'l')
				fatal("usp is moved only as long: ", lnOp);
			if (sp0 == 3) {
				parseOperand(opTxt1, 1);
				emitWord(0x4E68 | needAn(1));
			} else {
				parseOperand(opTxt0, 0);
				emitWord(0x4E60 | needAn(0));
			}
			return;
		}
		if (sp0 == 1 || sp0 == 2) {
			if (size != 0 && size != 'w')
				fatal("sr/ccr are moved as word: ", lnOp);
			parseOperand(opTxt1, 1);
			needAlterable(1);
			if (oMode[1] == AM_AN)
				fatal("sr/ccr do not fit in an address register: ",
				      lnArg);
			if (sp0 == 2)
				emitWord(0x40C0 | eaBits(1));
			else
				emitWord(0x42C0 | eaBits(1));
			emitEa(1, 2);
			return;
		}
		if (sp1 == 1 || sp1 == 2) {
			if (size != 0 && size != 'w')
				fatal("sr/ccr are moved as word: ", lnOp);
			parseOperand(opTxt0, 0);
			if (oMode[0] == AM_AN)
				fatal("an address register is not allowed here: ",
				      lnArg);
			if (sp1 == 2)
				emitWord(0x46C0 | eaBits(0));
			else
				emitWord(0x44C0 | eaBits(0));
			emitEa(0, 2);
			return;
		}
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[1] == AM_AN && size == 'b')
			fatal("an address register cannot be a byte destination: ", lnArg);
		if (oMode[0] == AM_AN && size == 'b')
			fatal("an address register is not allowed as byte source: ",
			      lnArg);
		needAlterable(1);
		emitWord((moveSizeField(size) << 12) | (eaRegBits(1) << 9) |
			 (eaModeBits(1) << 6) | eaBits(0));
		emitEa(0, sizeBytes(size));
		emitEa(1, sizeBytes(size));
		return;
	}

	/* --- arithmetic --- */
	if (baseIs(base, "add") || baseIs(base, "sub") || baseIs(base, "and") ||
	    baseIs(base, "or") || baseIs(base, "eor") || baseIs(base, "cmp")) {
		doArith(base, size);
		return;
	}
	if (baseIs(base, "adda") || baseIs(base, "suba") || baseIs(base, "cmpa")) {
		int op;
		int aop;

		if (size == 0)
			size = 'w';
		if (size == 'b')
			fatal("the A-form does not exist for bytes: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		op = 0xD000;
		if (baseIs(base, "suba"))
			op = 0x9000;
		else if (baseIs(base, "cmpa"))
			op = 0xB000;
		aop = 0x0C0;
		if (size == 'l')
			aop = 0x1C0;
		emitWord(op | (needAn(1) << 9) | aop | eaBits(0));
		emitEa(0, sizeBytes(size));
		return;
	}
	if (baseIs(base, "addi") || baseIs(base, "subi") || baseIs(base, "andi") ||
	    baseIs(base, "ori") || baseIs(base, "eori") || baseIs(base, "cmpi")) {
		int op;
		int sp;

		if (size == 0)
			size = 'w';
		needOps(2);
		/* To CCR or SR: dedicated opcodes; the immediate value is a
		   whole word in BOTH cases: "ori #1,ccr" $003c $0001 (a
		   word-sized immediate with CCR), "andi #$fe,ccr" $023c, "eori
		   #1,ccr" $0a3c, "ori.w #$700,sr" $007c, "andi.w #$f8ff,sr"
		   $027c. */
		sp = specialReg(opTxt1);
		if (sp == 1 || sp == 2) {
			if (baseIs(base, "addi") || baseIs(base, "subi") ||
			    baseIs(base, "cmpi"))
				fatal("only ori/andi/eori can target ccr/sr: ", lnOp);
			if (size != 'w' && size != 'b')
				fatal("ori/andi/eori to ccr/sr: only .b/.w: ", lnOp);
			parseOperand(opTxt0, 0);
			if (oMode[0] != AM_IMM)
				fatal("the I-form needs an immediate value: ", lnArg);
			op = 0x0000;
			if (baseIs(base, "andi"))
				op = 0x0200;
			else if (baseIs(base, "eori"))
				op = 0x0A00;
			if (sp == 1)
				emitWord(op | 0x3C);
			else
				emitWord(op | 0x7C);
			emitEa(0, 2);
			return;
		}
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] != AM_IMM)
			fatal("the I-form needs an immediate value: ", lnArg);
		needAlterable(1);
		/* The EXPLICIT form is shortened too: "addi.b #1,d5" becomes
		   $5205, i.e. ADDQ. andi/ori/eori/cmpi have no short form and
		   stay unchanged. */
		if ((baseIs(base, "addi") || baseIs(base, "subi")) &&
		    termN[0] == 0 && !oOpen[0] && oVal[0] >= 1 && oVal[0] <= 8) {
			int q;
			int qop;

			q = oVal[0] & 7;
			qop = 0x5000;
			if (baseIs(base, "subi"))
				qop = 0x5100;
			emitWord(qop | (q << 9) | (sizeField(size) << 6) |
				 eaBits(1));
			emitEa(1, sizeBytes(size));
			return;
		}
		op = 0x0600;
		if (baseIs(base, "subi"))
			op = 0x0400;
		else if (baseIs(base, "andi"))
			op = 0x0200;
		else if (baseIs(base, "ori"))
			op = 0x0000;
		else if (baseIs(base, "eori"))
			op = 0x0A00;
		else if (baseIs(base, "cmpi"))
			op = 0x0C00;
		emitWord(op | (sizeField(size) << 6) | eaBits(1));
		emitEa(0, immBytes(size));
		emitEa(1, sizeBytes(size));
		return;
	}
	if (baseIs(base, "addq") || baseIs(base, "subq")) {
		int q;
		int qop;

		if (size == 0)
			size = 'w';
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] != AM_IMM ||
		    (!oOpen[0] && (oExt[0] >= 0 || oSect[0] != SECT_ABS)))
			fatal("addq/subq need a fixed immediate value: ", lnArg);
		if (!oOpen[0] && (oVal[0] < 1 || oVal[0] > 8))
			fatal("addq/subq only with 1..8: ", lnArg);
		needAlterable(1);
		q = oVal[0] & 7;
		qop = 0x5000;
		if (baseIs(base, "subq"))
			qop = 0x5100;
		emitWord(qop | (q << 9) | (sizeField(size) << 6) | eaBits(1));
		emitEa(1, sizeBytes(size));
		return;
	}
	if (baseIs(base, "muls") || baseIs(base, "mulu") ||
	    baseIs(base, "divs") || baseIs(base, "divu") ||
	    baseIs(base, "divsl") || baseIs(base, "divul")) {
		int op;
		int longDiv;

		/* The 68020 long form: "divu.l d1,d0" -> $4c41 $0000, "divs.l"
		   sets bit 11, and "divu.l d1,d2:d0" (remainder in d2) also
		   sets bit 10 and puts d2 into the low field. mulu/muls.l are
		   at $4c00. "divul"/"divsl" are the same instruction word with
		   a 32-bit dividend: they leave bit 10 CLEAR and still put the
		   remainder into the low field -- "divul.l d1,d2:d0" -> $4c41
		   $0002 versus "divu.l d1,d2:d0" -> $4c41 $0402, "divsl.l" ->
		   $0802. */
		longDiv = 0;
		if (baseIs(base, "divsl") || baseIs(base, "divul"))
			longDiv = 1;
		if (longDiv && size != 'l')
			fatal("divul/divsl exist only as long: ", lnOp);
		if (size == 'l') {
			int q;
			int r;
			int ext;
			int colon;
			int n2;
			int i2;

			needOps(2);
			parseOperand(opTxt0, 0);
			if (oMode[0] == AM_AN)
				fatal("an address register is not allowed here: ",
				      lnArg);
			colon = -1;
			n2 = strLen(opTxt1);
			for (i2 = 0; i2 < n2; i2++) {
				if (opTxt1[i2] == ':')
					colon = i2;
			}
			r = -1;
			if (colon >= 0) {
				r = regNum(opTxt1, colon);
				q = regNum(&opTxt1[colon + 1], n2 - colon - 1);
				if (r < 0 || r > 7 || q < 0 || q > 7)
					fatal("\"dr:dq\" needs two data registers: ",
					      lnArg);
			} else {
				q = regNum(opTxt1, n2);
				if (q < 0 || q > 7)
					fatal("data register expected: ", lnArg);
			}
			ext = q << 12;
			if (baseIs(base, "divs") || baseIs(base, "muls") ||
			    baseIs(base, "divsl"))
				ext = ext | 0x0800;
			if (r >= 0) {
				ext = ext | r;
				if (!longDiv)
					ext = ext | 0x0400;
			} else {
			/* Without "dr:", dq is written into the low field
			   again, NOT 0: "divu.l #x,d1" gives $1001, not $1000
			   (for d0 the difference is invisible). */
				ext = ext | q;
			}
			op = 0x4C40;
			if (baseIs(base, "muls") || baseIs(base, "mulu"))
				op = 0x4C00;
			emitWord(op | eaBits(0));
			emitWord(ext);
			emitEa(0, 4);
			return;
		}
		if (size != 0 && size != 'w')
			fatal("mul/div support only .w and .l: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		op = 0xC1C0;
		if (baseIs(base, "mulu"))
			op = 0xC0C0;
		else if (baseIs(base, "divs"))
			op = 0x81C0;
		else if (baseIs(base, "divu"))
			op = 0x80C0;
		if (oMode[0] == AM_AN)
			fatal("an address register is not allowed here: ", lnArg);
		emitWord(op | (needDn(1) << 9) | eaBits(0));
		emitEa(0, 2);
		return;
	}

	/* --- bit instructions --- */
	/* Static "btst #2,d6" is $0806 plus word $0002; dynamic "btst d1,d6"
	   is $0306. The kind is in bits 7..6 (btst 0, bchg 1, bclr 2, bset 3):
	   "bset #3,d0" $08c0, "bclr #3,(a0)" $0890, "bchg d1,d0" $0340. The
	   size is determined by the destination operand (data registers long,
	   memory byte-sized), not by a suffix. */
	if (baseIs(base, "btst") || baseIs(base, "bchg") ||
	    baseIs(base, "bclr") || baseIs(base, "bset")) {
		int kind;

		if (size != 0 && size != 'b' && size != 'l')
			fatal("bit instructions support only .b and .l: ", lnOp);
		kind = 0;
		if (baseIs(base, "bchg"))
			kind = 1;
		else if (baseIs(base, "bclr"))
			kind = 2;
		else if (baseIs(base, "bset"))
			kind = 3;
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[1] == AM_AN)
			fatal("an address register has no bits: ", lnArg);
		if (kind != 0)
			needAlterable(1);
		if (oMode[0] == AM_IMM) {
			emitWord(0x0800 | (kind << 6) | eaBits(1));
			emitEa(0, 2);
			emitEa(1, 1);
			return;
		}
		emitWord(0x0100 | (needDn(0) << 9) | (kind << 6) | eaBits(1));
		emitEa(1, 1);
		return;
	}

	/* --- cache instructions (68040) --- */
	/* Encoding: $F400 | cache<<6 | (write-back ? $20 : 0) | scope<<3 |
	   register. Cache: nc 0, dc 1, ic 2, bc 3; scope: line 1, page 2, all
	   3. "cinva bc" -> $f4d8, "cpushl dc,(a1)" -> $f469. */
	if (baseIs(base, "cinva") || baseIs(base, "cpusha") ||
	    baseIs(base, "cinvl") || baseIs(base, "cpushl") ||
	    baseIs(base, "cinvp") || baseIs(base, "cpushp")) {
		int cache;
		int scope;
		int push;
		int op;

		needNoSize(size);
		push = 0;
		if (base[1] == 'p')
			push = 0x20;
		scope = 3;
		if (base[strLen(base) - 1] == 'l')
			scope = 1;
		else if (base[strLen(base) - 1] == 'p')
			scope = 2;
		if (scope == 3)
			needOps(1);
		else
			needOps(2);
		cache = -1;
		if (kwIs(opTxt0, "nc"))
			cache = 0;
		else if (kwIs(opTxt0, "dc"))
			cache = 1;
		else if (kwIs(opTxt0, "ic"))
			cache = 2;
		else if (kwIs(opTxt0, "bc"))
			cache = 3;
		if (cache < 0)
			fatal("cache identifier is neither nc/dc/ic nor bc: ", lnArg);
		op = 0xF400 | (cache << 6) | push | (scope << 3);
		if (scope == 3) {
			emitWord(op);
			return;
		}
		parseOperand(opTxt1, 1);
		if (oMode[1] != AM_IND)
			fatal("cache instruction needs \"(aN)\": ", lnArg);
		emitWord(op | oReg[1]);
		return;
	}

	/* --- with extend and BCD: paired form --- */
	/* The DESTINATION is in bits 11..9, the source below, and bit 3
	   selects the memory form: "addx.w d2,d3" -> $d742, "addx.l
	   -(a2),-(a3)" -> $d78a. Base words: addx $d100, subx $9100, abcd
	   $c100, sbcd $8100. Without a size letter it is the WORD ("addx
	   d0,d1" -> $d340); abcd/sbcd always operate on a byte and have no
	   size field. */
	if (baseIs(base, "addx") || baseIs(base, "subx") ||
	    baseIs(base, "abcd") || baseIs(base, "sbcd")) {
		int op;
		int isBcd;

		isBcd = 0;
		if (baseIs(base, "abcd") || baseIs(base, "sbcd"))
			isBcd = 1;
		if (isBcd) {
			if (size != 0 && size != 'b')
				fatal("abcd/sbcd always operate on a byte: ", lnOp);
		} else if (size == 0) {
			size = 'w';
		}
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		op = 0xD100;
		if (baseIs(base, "subx"))
			op = 0x9100;
		else if (baseIs(base, "abcd"))
			op = 0xC100;
		else if (baseIs(base, "sbcd"))
			op = 0x8100;
		if (!isBcd)
			op = op | (sizeField(size) << 6);
		if (oMode[0] == AM_DN && oMode[1] == AM_DN) {
			emitWord(op | (oReg[1] << 9) | oReg[0]);
			return;
		}
		if (oMode[0] == AM_PRE && oMode[1] == AM_PRE) {
			emitWord(op | (oReg[1] << 9) | 8 | oReg[0]);
			return;
		}
		fatal("only dN,dM or -(aN),-(aM): ", lnArg);
	}

	/* Encoding: $4800 | ea, always one byte ("nbcd 8(a1)" -> $4829 $0008). */
	if (baseIs(base, "nbcd")) {
		if (size != 0 && size != 'b')
			fatal("nbcd always operates on a byte: ", lnOp);
		needOps(1);
		parseOperand(opTxt0, 0);
		if (oMode[0] == AM_AN)
			fatal("an address register is not allowed here: ", lnArg);
		needAlterable(0);
		emitWord(0x4800 | eaBits(0));
		emitEa(0, 1);
		return;
	}

	/* --- range checking --- */
	/* The size is in bits 8..7: word 3, long 2 ("chk.w (a0),d0" -> $4190,
	   "chk.l (a0),d2" -> $4510). Without a size letter it is the word
	   ("chk (a0),d3" -> $4790). The immediate has the instruction width:
	   "chk.w #7,d1" -> $43bc $0007, "chk.l #7,d1" -> $433c $00000007. */
	if (baseIs(base, "chk")) {
		int sz;

		if (size == 0)
			size = 'w';
		sz = 3;
		if (size == 'l')
			sz = 2;
		else if (size != 'w')
			fatal("chk supports only .w and .l: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] == AM_AN)
			fatal("an address register is not allowed here: ", lnArg);
		emitWord(0x4000 | (needDn(1) << 9) | (sz << 7) | eaBits(0));
		emitEa(0, sizeBytes(size));
		return;
	}

	/* Encoding: $00C0 | size<<9 | ea, followed by an extension word that
	   comes BEFORE the extension words of the operand ("chk2.w 8(a1),d3"
	   -> $02e9 $3800 $0008). In the extension word: bit 15 = address
	   register, bits 14..12 its number, bit 11 = chk2 (without the bit it
	   is cmp2). Without a suffix, use word size. */
	if (baseIs(base, "chk2") || baseIs(base, "cmp2")) {
		int ext;

		if (size == 0)
			size = 'w';
		if (size != 'b' && size != 'w' && size != 'l')
			fatal("chk2/cmp2 support .b, .w and .l: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		needControl(0);
		if (oMode[1] == AM_AN)
			ext = 0x8000 | (oReg[1] << 12);
		else
			ext = needDn(1) << 12;
		if (baseIs(base, "chk2"))
			ext = ext | 0x0800;
		emitWord(0x00C0 | (sizeField(size) << 9) | eaBits(0));
		emitWord(ext);
		emitEa(0, sizeBytes(size));
		return;
	}

	/* --- BCD pack and unpack (68020) --- */
	/* Same paired form as abcd, followed by the adjustment as a full word:
	   "pack d2,d3,#$1234" -> $8742 $1234, "unpk -(a2),-(a3),#$3030" ->
	   $878a $3030. Base words are pack $8140 and unpk $8180. */
	if (baseIs(base, "pack") || baseIs(base, "unpk")) {
		int op;
		int adj;

		needNoSize(size);
		needOps(3);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		adj = immValue(opTxt2, -32768, 65535,
			       "pack/unpk need the adjustment as a fixed immediate value: ");
		op = 0x8140;
		if (baseIs(base, "unpk"))
			op = 0x8180;
		if (oMode[0] == AM_DN && oMode[1] == AM_DN)
			emitWord(op | (oReg[1] << 9) | oReg[0]);
		else if (oMode[0] == AM_PRE && oMode[1] == AM_PRE)
			emitWord(op | (oReg[1] << 9) | 8 | oReg[0]);
		else
			fatal("only dN,dM or -(aN),-(aM): ", lnArg);
		emitWord(adj);
		return;
	}

	/* --- compare and swap (68020) --- */
	/* Encoding: "cas.w d0,d1,(a2)" -> $0cd2 $0040. The size is in bits
	   10..9: byte 1, word 2, long 3 -- one more than the usual size field.
	   In the extension word Du is in bits 8..6, Dc below; it comes BEFORE
	   the extension words of the operand ("cas.w d0,d1,8(a2)" -> $0cea
	   $0040 $0008). Without a size letter, the word. */
	if (baseIs(base, "cas")) {
		int dc;
		int du;

		if (size == 0)
			size = 'w';
		if (size != 'b' && size != 'w' && size != 'l')
			fatal("cas supports .b, .w and .l: ", lnOp);
		needOps(3);
		dc = regNum(opTxt0, strLen(opTxt0));
		du = regNum(opTxt1, strLen(opTxt1));
		if (dc < 0 || dc > 7 || du < 0 || du > 7)
			fatal("cas needs two data registers: ", lnArg);
		/* The third operand goes into slot 0; the first two are
			   plain register names and need none. */
		parseOperand(opTxt2, 0);
		needAlterable(0);
		if (oMode[0] == AM_DN || oMode[0] == AM_AN)
			fatal("cas needs a memory address: ", lnArg);
		emitWord(0x08C0 | ((sizeField(size) + 1) << 9) | eaBits(0));
		emitWord((du << 6) | dc);
		emitEa(0, sizeBytes(size));
		return;
	}

	/* --- breakpoint, return-and-discard, module call (68020) --- */
	/* "bkpt #7" -> $484f, "rtd #-4" -> $4e74 $fffc, "callm #255,8(a1)" ->
	   $06e9 $00ff $0008 (the argument count comes BEFORE the address),
	   "rtm d0" -> $06c0 and "rtm a3" -> $06cb. */
	if (baseIs(base, "bkpt")) {
		needNoSize(size);
		needOps(1);
		emitWord(0x4848 | immValue(opTxt0, 0, 7,
			 "bkpt needs a fixed number 0..7: "));
		return;
	}
	if (baseIs(base, "rtd")) {
		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		if (oMode[0] != AM_IMM)
			fatal("rtd needs an immediate value: ", lnArg);
		emitWord(0x4E74);
		emitEa(0, 2);
		return;
	}
	if (baseIs(base, "callm")) {
		int cnt;

		needNoSize(size);
		needOps(2);
		cnt = immValue(opTxt0, 0, 255,
			       "callm needs the argument count as a fixed immediate 0..255: ");
		parseOperand(opTxt1, 1);
		needControl(1);
		emitWord(0x06C0 | eaBits(1));
		emitWord(cnt);
		emitEa(1, 4);
		return;
	}
	if (baseIs(base, "rtm")) {
		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		if (oMode[0] == AM_DN)
			emitWord(0x06C0 | oReg[0]);
		else if (oMode[0] == AM_AN)
			emitWord(0x06C8 | oReg[0]);
		else
			fatal("rtm needs a register: ", lnArg);
		return;
	}

	/* --- PMMU: flush and test (68030) --- */
	/* Both emit $F000 | ea followed by an extension word -- before the
	   extension words of the operand ("ptestr #1,8(a0),#7" -> $f028 $9e11
	   $0008). pflush: bits 15..13 = 001, bits 12..10 = mode, bits 8..5 =
	   mask (FOUR bits -- from "#0" to "#8" the word grows in steps of
	   $20), bits 4..0 = function code. Mode: pflusha 1, otherwise 4 +
	   (pflushs ? 1 : 0) + (address given ? 2 : 0) -- $3010 / $3410 / $3810
	   / $3c10. ptest: bits 15..13 = 100, bits 12..10 = level, bit 9 =
	   read, bit 8 = an address register is given, bits 7..5 its number,
	   bits 4..0 the function code ("ptestr #0,(a1),#3,a2" -> $f011 $8f50). */
	if (baseIs(base, "pflusha")) {
		needNoSize(size);
		dropOps();
		emitWord(0xF000);
		emitWord(0x2400);
		return;
	}
	if (baseIs(base, "pflush") || baseIs(base, "pflushs")) {
		int mode;
		int fc;
		int mask;

		needNoSize(size);
		if (oN != 2 && oN != 3)
			fatal("pflush needs function code and mask: ", lnArg);
		mode = 4;
		if (baseIs(base, "pflushs"))
			mode = mode | 1;
		fc = pmmuFc(opTxt0);
		mask = immValue(opTxt1, 0, 15,
				"pflush needs the mask as a fixed immediate 0..15: ");
		if (oN == 3) {
			mode = mode | 2;
			parseOperand(opTxt2, 0);
			needControl(0);
			emitWord(0xF000 | eaBits(0));
			emitWord(0x2000 | (mode << 10) | (mask << 5) | fc);
			emitEa(0, 4);
			return;
		}
		emitWord(0xF000);
		emitWord(0x2000 | (mode << 10) | (mask << 5) | fc);
		return;
	}
	if (baseIs(base, "ptestr") || baseIs(base, "ptestw")) {
		int lvl;
		int fc;
		int ext;
		int an;

		needNoSize(size);
		if (oN != 3 && oN != 4)
			fatal("ptest needs function code, address and level: ", lnArg);
		fc = pmmuFc(opTxt0);
		lvl = immValue(opTxt2, 0, 7,
			       "ptest needs the level as a fixed immediate 0..7: ");
		parseOperand(opTxt1, 1);
		needControl(1);
		/* When the addressing mode needs extension words, the native
		   encoding stores the LEVEL in their place and the address is
		   lost entirely: "ptestr #1,16(a0),#3" gives $f028 $8e11 $0003
		   instead of $0010, and "ptestr #1,$1234.w,#3" gives $f039
		   $8e11 $00000003 instead of the address. The generated
		   instruction would test a completely different location. qr68
		   aborts here instead of reproducing the defect or silently
		   deviating -- the same decision as for bra.l. Only "(aN)" is
		   safe; that is the only form found in real code. */
		if (oMode[1] != AM_IND)
			fatal("ptest only with \"(aN)\": ", lnArg);
		ext = 0x8000 | (lvl << 10) | fc;
		if (baseIs(base, "ptestr"))
			ext = ext | 0x0200;
		if (oN == 4) {
			/* "ptestr #0,(a1),#3,a2" -> $f011 $8f50 -- bit 8
			   indicates that an address register is given, bits
			   7..5 contain its number. */
			parseOperand(opTxt3, 0);
			an = needAn(0);
			ext = ext | 0x0100 | (an << 5);
		}
		emitWord(0xF000 | eaBits(1));
		emitWord(ext);
		return;
	}
	/* "psave -(a7)" -> $f127, "prestore (a7)+" -> $f15f. */
	if (baseIs(base, "psave") || baseIs(base, "prestore")) {
		int op;

		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		op = 0xF100;
		if (baseIs(base, "prestore"))
			op = 0xF140;
		emitWord(op | eaBits(0));
		emitEa(0, 4);
		return;
	}
	/* "lpstop #$2700" -> $f800 $01c0 $2700 (CPU32/68060). */
	if (baseIs(base, "lpstop")) {
		needNoSize(size);
		needOps(1);
		parseOperand(opTxt0, 0);
		if (oMode[0] != AM_IMM)
			fatal("lpstop needs an immediate value: ", lnArg);
		emitWord(0xF800);
		emitWord(0x01C0);
		emitEa(0, 2);
		return;
	}

	/* --- bit-field instructions (68020) --- */
	/* Encoding: $E8C0 | selector<<8 | ea, followed by an extension word
	   that comes BEFORE the extension words of the operand ("bftst
	   8(a0){1:2}" -> $e8e8 $0042 $0008, "bfextu (a1,d1.l){d2:1},d7" ->
	   $e9f1 $7881 $1800). Its layout:
	     bits 14..12  data register (destination of bfextu/bfexts/bfffo,
	                  source of bfins; the four without register leave it 0)
	     bit 11       1 = the offset is in a data register
	     bits 10..6   offset or its register number
	     bit 5        1 = the width is in a data register
	     bits 4..0    width or its register number
	   Selectors: bftst 0, bfextu 1, bfchg 2, bfexts 3, bfclr 4, bfffo 5,
	   bfset 6, bfins 7. Because the extension word precedes the address, a
	   PC distance counts from the word AFTER it -- "bftst lab(pc){1:2}" at
	   offset $2a gives $ffd2, i.e. the distance from the address word at
	   $2e. This follows automatically because emitEa() works with curPC. */
	if (baseIs(base, "bftst") || baseIs(base, "bfextu") ||
	    baseIs(base, "bfchg") || baseIs(base, "bfexts") ||
	    baseIs(base, "bfclr") || baseIs(base, "bfffo") ||
	    baseIs(base, "bfset") || baseIs(base, "bfins")) {
		int kind;
		int eak;
		int dnk;
		int dn;
		int off;
		int wid;
		int doReg;
		int dwReg;
		char *eaTxt;

		needNoSize(size);
		kind = 0;
		if (baseIs(base, "bfextu"))
			kind = 1;
		else if (baseIs(base, "bfchg"))
			kind = 2;
		else if (baseIs(base, "bfexts"))
			kind = 3;
		else if (baseIs(base, "bfclr"))
			kind = 4;
		else if (baseIs(base, "bfffo"))
			kind = 5;
		else if (baseIs(base, "bfset"))
			kind = 6;
		else if (baseIs(base, "bfins"))
			kind = 7;
		dnk = -1;
		eak = 0;
		if (kind == 1 || kind == 3 || kind == 5) {
			dnk = 1;               /* "<ea>{o:b},dN" */
		} else if (kind == 7) {
			dnk = 0;               /* "dN,<ea>{o:b}" */
			eak = 1;
		}
		if (dnk < 0)
			needOps(1);
		else
			needOps(2);
		eaTxt = opTxt0;
		if (eak == 1)
			eaTxt = opTxt1;
		if (!bfSplit(eaTxt))
			fatal("bit-field instruction without \"{offset:width}\": ", lnArg);
		off = bfField(bfOffTxt);
		doReg = bfIsReg;
		wid = bfField(bfWidTxt);
		dwReg = bfIsReg;
		dn = 0;
		if (dnk >= 0) {
			if (dnk == 0)
				parseOperand(opTxt0, 0);
			else
				parseOperand(opTxt1, 1);
			dn = needDn(dnk);
		}
		parseOperand(eaTxt, eak);
		if (oMode[eak] != AM_DN)
			needControl(eak);
		emitWord(0xE8C0 | (kind << 8) | eaBits(eak));
		emitWord((dn << 12) | (doReg << 11) | (off << 6) |
			 (dwReg << 5) | wid);
		emitEa(eak, 4);
		return;
	}

	/* --- move one cache line (move16, 68040) --- */
	/* The form with two post-increments has an extension word ("move16
	   (a0)+,(a2)+" -> $f620 $a000: Ax in the low bits of the instruction
	   word, Ay in bits 14..12, bit 15 set); the four forms with an
	   absolute address have none -- the address follows directly:
	   "(a0)+,$12345678" -> $f600, "$12345678,(a1)+" -> $f609,
	   "(a2),$12345678" -> $f612, "$12345678,(a3)" -> $f61b. */
	if (baseIs(base, "move16")) {
		needNoSize(size);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] == AM_POST && oMode[1] == AM_POST) {
			emitWord(0xF620 | oReg[0]);
			emitWord(0x8000 | (oReg[1] << 12));
			return;
		}
		if (oMode[0] == AM_POST && oMode[1] == AM_ABSL) {
			emitWord(0xF600 | oReg[0]);
			emitEa(1, 4);
			return;
		}
		if (oMode[0] == AM_ABSL && oMode[1] == AM_POST) {
			emitWord(0xF608 | oReg[1]);
			emitEa(0, 4);
			return;
		}
		if (oMode[0] == AM_IND && oMode[1] == AM_ABSL) {
			emitWord(0xF610 | oReg[0]);
			emitEa(1, 4);
			return;
		}
		if (oMode[0] == AM_ABSL && oMode[1] == AM_IND) {
			emitWord(0xF618 | oReg[1]);
			emitEa(0, 4);
			return;
		}
		fatal("move16 supports only (aN)+,(aM)+ and the four forms with an absolute address: ", lnArg);
	}

	/* --- move MMU registers (pmove, 68030) --- */
	/* Encoding: $F000 | ea, then the extension word from mmuReg(); bit 9
	   gives the direction (0 = into the MMU register, 1 = out of it:
	   "pmove tc,(a0)" -> $f010 $4200), bit 8 is the FD of "pmovefd"
	   ("pmovefd (a0),tc" -> $f010 $4100). Here, too, the extension word
	   comes BEFORE the address ("pmove 8(a0),tc" -> $f028 $4000 $0008). */
	if (baseIs(base, "pmove") || baseIs(base, "pmovefd")) {
		int reg;
		int eak;

		needNoSize(size);
		needOps(2);
		reg = mmuReg(opTxt1);
		eak = 0;
		if (reg < 0) {
			reg = mmuReg(opTxt0);
			if (reg < 0)
				fatal("pmove without a known MMU register: ",
				      lnArg);
			reg = reg | 0x0200;
			eak = 1;
		}
		if (baseIs(base, "pmovefd"))
			reg = reg | 0x0100;
		if (eak == 0)
			parseOperand(opTxt0, 0);
		else
			parseOperand(opTxt1, 1);
		needControl(eak);
		emitWord(0xF000 | eaBits(eak));
		emitWord(reg);
		emitEa(eak, 4);
		return;
	}

	/* --- compare memory with memory --- */
	/* "cmpm.l (a0)+,(a5)+" -> $bb88; the FIRST operand is Ay (low field),
	   the second Ax (bits 11..9). */
	if (baseIs(base, "cmpm")) {
		if (size == 0)
			size = 'w';
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] != AM_POST || oMode[1] != AM_POST)
			fatal("cmpm compares only \"(aN)+,(aM)+\": ", lnArg);
		emitWord(0xB108 | (oReg[1] << 9) | (sizeField(size) << 6) |
			 oReg[0]);
		return;
	}

	/* --- transfer through a peripheral register (movep) --- */
	/* "movep.w d1,(a0)" -> $0388 $0000, "movep.l (a0),d0" -> $0148 $0000.
	   The operation mode is in bits 8..6: 4 = word from memory, 5 = long
	   word from memory, 6 = word to memory, 7 = long word to memory. A
	   missing displacement is 0. */
	if (baseIs(base, "movep")) {
		int opm;
		int dn;
		int an;
		int disp;

		if (size == 0)
			size = 'w';
		if (size != 'w' && size != 'l')
			fatal("movep supports only .w and .l: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		opm = 4;
		if (size == 'l')
			opm = opm + 1;
		if (oMode[0] == AM_DN) {
			opm = opm + 2;
			dn = oReg[0];
			if (oMode[1] != AM_DISP && oMode[1] != AM_IND)
				fatal("movep needs \"d(aN)\" as destination: ", lnArg);
			an = oReg[1];
			disp = oVal[1];
		} else {
			dn = needDn(1);
			if (oMode[0] != AM_DISP && oMode[0] != AM_IND)
				fatal("movep needs \"d(aN)\" as source: ", lnArg);
			an = oReg[0];
			disp = oVal[0];
		}
		emitWord(0x0108 | (dn << 9) | (opm << 6) | an);
		if (disp < -32768 || disp > 32767)
			fatal("movep displacement does not fit in 16 bits: ", lnArg);
		emitWord(disp);
		return;
	}

	/* --- exchange registers --- */
/* "exg d0,d1" $c141, "exg a0,a1" $c149, "exg d0,a1" $c189 -- and "exg a1,d0"
   gives the SAME $c189: the mixed form is swapped so that the data register is
   in the Rx field. */
	if (baseIs(base, "exg")) {
		if (size != 0 && size != 'l')
			fatal("exg always exchanges whole long words: ", lnOp);
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] == AM_DN && oMode[1] == AM_DN) {
			emitWord(0xC140 | (oReg[0] << 9) | oReg[1]);
			return;
		}
		if (oMode[0] == AM_AN && oMode[1] == AM_AN) {
			emitWord(0xC148 | (oReg[0] << 9) | oReg[1]);
			return;
		}
		if (oMode[0] == AM_DN && oMode[1] == AM_AN) {
			emitWord(0xC188 | (oReg[0] << 9) | oReg[1]);
			return;
		}
		if (oMode[0] == AM_AN && oMode[1] == AM_DN) {
			emitWord(0xC188 | (oReg[1] << 9) | oReg[0]);
			return;
		}
		fatal("exg exchanges only registers: ", lnArg);
	}

	/* --- control registers (68010) --- */
	if (baseIs(base, "movec")) {
		int cr;
		int rn;
		int ext;

		if (size != 0 && size != 'l')
			fatal("movec always moves a long word: ", lnOp);
		needOps(2);
		cr = controlReg(opTxt1);
		if (cr >= 0) {
			parseOperand(opTxt0, 0);
			rn = 0;
		} else {
			cr = controlReg(opTxt0);
			if (cr < 0)
				fatal("no control register given: ", lnArg);
			parseOperand(opTxt1, 1);
			rn = 1;
		}
		if (oMode[rn] == AM_DN) {
			ext = (oReg[rn] << 12) | cr;
		} else if (oMode[rn] == AM_AN) {
			ext = 0x8000 | (oReg[rn] << 12) | cr;
		} else {
			fatal("movec needs a register: ", lnArg);
			ext = 0;
		}
		if (rn == 0)
			emitWord(0x4E7B);
		else
			emitWord(0x4E7A);
		emitWord(ext);
		return;
	}
	/* --- via function codes (68010) --- */
	/* "moves.l d0,(a0)" $0e90 + $0800 (bit 11 = register to memory),
	   "moves.l (a0),d0" $0e90 + $0000. */
	if (baseIs(base, "moves")) {
		int ext;
		int rn;

		if (size == 0)
			size = 'w';
		needOps(2);
		parseOperand(opTxt0, 0);
		parseOperand(opTxt1, 1);
		if (oMode[0] == AM_DN || oMode[0] == AM_AN) {
			rn = 0;
			ext = 0x0800;
			needAlterable(1);
			emitWord(0x0E00 | (sizeField(size) << 6) | eaBits(1));
		} else if (oMode[1] == AM_DN || oMode[1] == AM_AN) {
			rn = 1;
			ext = 0;
			emitWord(0x0E00 | (sizeField(size) << 6) | eaBits(0));
		} else {
			fatal("moves needs a register on one side: ", lnArg);
			return;
		}
		if (oMode[rn] == AM_AN)
			ext = ext | 0x8000;
		ext = ext | (oReg[rn] << 12);
		emitWord(ext);
		if (rn == 0)
			emitEa(1, sizeBytes(size));
		else
			emitEa(0, sizeBytes(size));
		return;
	}

	/* --- one operand --- */
	if (baseIs(base, "clr")) {
		doOneEa(0x4200, size);
		return;
	}
	if (baseIs(base, "neg")) {
		doOneEa(0x4400, size);
		return;
	}
	if (baseIs(base, "negx")) {
		doOneEa(0x4000, size);
		return;
	}
	if (baseIs(base, "not")) {
		doOneEa(0x4600, size);
		return;
	}
	if (baseIs(base, "tst")) {
		needOps(1);
		if (size == 0)
			size = 'w';
		parseOperand(opTxt0, 0);
		emitWord(0x4A00 | (sizeField(size) << 6) | eaBits(0));
		emitEa(0, sizeBytes(size));
		return;
	}
	if (baseIs(base, "tas")) {
		if (size != 0 && size != 'b')
			fatal("tas supports only byte: ", lnOp);
		needOps(1);
		parseOperand(opTxt0, 0);
		needAlterable(0);
		emitWord(0x4AC0 | eaBits(0));
		emitEa(0, 1);
		return;
	}
	if (baseIs(base, "swap")) {
		if (size != 0 && size != 'w')
			fatal("swap supports only word: ", lnOp);
		needOps(1);
		parseOperand(opTxt0, 0);
		emitWord(0x4840 | needDn(0));
		return;
	}
	if (baseIs(base, "ext")) {
		needOps(1);
		parseOperand(opTxt0, 0);
		if (size == 'w')
			emitWord(0x4880 | needDn(0));
		else if (size == 'l')
			emitWord(0x48C0 | needDn(0));
		else
			fatal("ext needs .w or .l: ", lnOp);
		return;
	}
	if (baseIs(base, "extb")) {
		if (size != 'l')
			fatal("extb exists only as .l (68020): ", lnOp);
		needOps(1);
		parseOperand(opTxt0, 0);
		emitWord(0x49C0 | needDn(0));
		return;
	}

	/* --- shifts and rotates --- */
	if (baseIs(base, "asl")) {
		doShift(0, 1, size);
		return;
	}
	if (baseIs(base, "asr")) {
		doShift(0, 0, size);
		return;
	}
	if (baseIs(base, "lsl")) {
		doShift(1, 1, size);
		return;
	}
	if (baseIs(base, "lsr")) {
		doShift(1, 0, size);
		return;
	}
	if (baseIs(base, "roxl")) {
		doShift(2, 1, size);
		return;
	}
	if (baseIs(base, "roxr")) {
		doShift(2, 0, size);
		return;
	}
	if (baseIs(base, "rol")) {
		doShift(3, 1, size);
		return;
	}
	if (baseIs(base, "ror")) {
		doShift(3, 0, size);
		return;
	}

	/* --- conditional set --- */
	if (base[0] == 's') {
		cond = condOf(&base[1]);
		/* "st" and "sf" -- always true and always false. condOf() does
		   not know these because it requires two characters (otherwise
		   every "sX" would be a condition). */
		if (baseIs(base, "st"))
			cond = 0;
		else if (baseIs(base, "sf"))
			cond = 1;
		if (cond >= 0) {
			if (size != 0 && size != 'b')
				fatal("Scc supports only byte: ", lnOp);
			needOps(1);
			parseOperand(opTxt0, 0);
			needAlterable(0);
			if (oMode[0] == AM_AN)
				fatal("Scc cannot set an address register: ", lnArg);
			emitWord(0x50C0 | (cond << 8) | eaBits(0));
			emitEa(0, 1);
			return;
		}
	}

	/* --- conditional trap (trapcc, 68020) --- */
	/* Encoding: $50F8 | condition<<8 | form -- form 4 without operand
	   ("trapeq" -> $57fc), 2 with word ("trapeq.w #7" -> $57fa $0007), 3
	   with long word ("trapeq.l #7" -> $57fb $00000007). "trapt" and
	   "trapf" are the conditions 0 and 1; as with Scc, condOf() does not
	   know them because it requires two characters. "trap" and "trapv" are
	   handled further up and do not arrive here. */
	if (base[0] == 't' && base[1] == 'r' && base[2] == 'a' &&
	    base[3] == 'p') {
		cond = condOf(&base[4]);
		if (baseIs(base, "trapt"))
			cond = 0;
		else if (baseIs(base, "trapf"))
			cond = 1;
		if (cond >= 0) {
			if (size == 0) {
				/* Without a size suffix, trapcc has no
				   operands -- the third field is then already
				   the comment, see dropOps(). */
				dropOps();
				emitWord(0x50FC | (cond << 8));
				return;
			}
			if (size != 'w' && size != 'l')
				fatal("trapcc supports only .w and .l: ", lnOp);
			needOps(1);
			parseOperand(opTxt0, 0);
			if (oMode[0] != AM_IMM)
				fatal("trapcc needs an immediate value: ", lnArg);
			if (size == 'w') {
				emitWord(0x50FA | (cond << 8));
				emitEa(0, 2);
				return;
			}
			emitWord(0x50FB | (cond << 8));
			emitEa(0, 4);
			return;
		}
	}

	/* --- floating point --- Everything starting with f belongs to the
	   FPU; no basic 68k instruction starts with f. */
	if (base[0] == 'f') {
		doFpu(base, size);
		return;
	}

	fatal("instruction not yet supported: ", lnOp);
}

/* Does the statement emit at least one word? If so, it is aligned first --
   BEFORE the line's label gets its value. "dc.b 1 / lab: nop": lab has value
   2, not 1. */
/*-------------------------------------------------------------------------------------------------
 * Function:    lineAligns
 * Description: Test whether the current statement emits at least one word and must therefore be
 *              aligned first.
 * Parameter:   none
 * Return:      int                                   1 if the statement is aligned
 *-------------------------------------------------------------------------------------------------*/
static int lineAligns(void)
{
	char b[64];
	int sz;

	if (lnOp[0] == 0)
		return 0;
	if (curSect == SECT_NONE || curSect == SECT_ABS ||
	    curSect == SECT_EXTERN)
		return 0;
	opBase(b);
	if (baseIs(b, "equ") || baseIs(b, "set") || baseIs(b, "end") ||
	    baseIs(b, "psect") || baseIs(b, "vsect") || baseIs(b, "ends") ||
	    baseIs(b, "endsect") ||
	    baseIs(b, "nam") || baseIs(b, "ttl") || baseIs(b, "page") ||
	    baseIs(b, "pag") || baseIs(b, "opt") || baseIs(b, "spc") ||
	    baseIs(b, "fail") || baseIs(b, "align") || baseIs(b, "use") ||
	    baseIs(b, "org") || baseIs(b, "do"))
		return 0;
	sz = opSize();
	if (baseIs(b, "dc") || baseIs(b, "dcb") || baseIs(b, "ds")) {
		if (sz == 'b')
			return 0;
		return 1;
	}
	/* A macro invocation emits nothing itself; whatever the body emits is
	   aligned there. So two invocations that each expand to a "dc.b"
	   produce two consecutive bytes. */
	if (lnOpRaw[0] != 0 && macFind(intern(lnOpRaw)) >= 0)
		return 0;
	return 1;
}

/* ================================================================ One pass */
/*-------------------------------------------------------------------------------------------------
 * Function:    runPass
 * Description: Run one pass over the complete source.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void runPass(void)
{
	int size;
	char base[64];

	if (sourceFile) fclose(sourceFile);
	sourceFile = 0;
	sourceFileId = -1;
	sourceBase = -1;
	curFile = 0;
	rdPos = flStart[0];
	curLine = 1;
	curSect = SECT_NONE;
	curPC = 0;
	codeN = 0;
	idataN = 0;
	refN = 0;
	q9SourceLine = 0;
	q9SourceName = -1;
	q9LineN = 0;
	/* Also reset state SET by the source, not only state that it advances
	   -- otherwise the guard against a second psect fires in the second
	   pass. */
	psSeen = 0;
	useDepth = 0;
	orgPC = 0;
	condN = 0;
	condSkipN = 0;
	macN = 0;
	macTop = 0;
	macDefining = 0;
	repActive = 0;
	macCounter = 0;
	expTop = SRC_MAX;

	{
		int i;

		for (i = 0; i < argDefN; i++)
			symDefine(argDefName[i], argDefVal[i], SECT_ABS, 0, 0);
	}
	statStorage = 0;
	/* Reset REMOTE data just like local data; otherwise it keeps growing
	   across the passes and qr68 rightly reports that addresses do not
	   become stable. Exactly that happened in the first attempt. */
	remoteStatStorage = 0;
	rdataPC = 0;
	inRemoteVsect = 0;
	idataPC = 0;
	udataPC = 0;
	symMoved = 0;

	while (readLine()) {
		if (q9SourceMarker()) continue;
		if (!splitLine())
			continue;

		size = opSize();
		opBase(base);

		/* Collect a macro or rept body: until "endm"/"endr", EVERY
		   line goes raw into storage without being examined. This
		   comes before conditional assembly because an "ifeq" in the
		   body only applies at expansion. A "macro" inside a skipped
		   block is never reached. */
		if (macDefining) {
			if (baseIs(base, "endm") && !repActive) {
				macEnd[macN - 1] = macTop;
				macDefining = 0;
				continue;
			}
			if (baseIs(base, "endr") && repActive) {
				macEnd[macN - 1] = macTop;
				macDefining = 0;
				repActive = 0;
				repExpand(macN - 1, repCount);
				macN--;
				continue;
			}
			macAppendLine(lxTmp);
			continue;
		}

		/* Conditional assembly: inside a skipped block, only
		   if/else/endc are examined -- everything else there may even
		   be text that cannot be assembled (in a false ifdef branch,
		   not even an unknown name is reported). */
		if (condDirective(base)) {
			doCond(base);
			continue;
		}
		if (condSkipN > 0)
			continue;

		/* Macro definition; the name is in the label field, therefore
		   it is handled BEFORE label processing. */
		if (baseIs(base, "macro")) {
			if (lnLabel[0] == 0)
				fatal("macro without name in label field", "");
			if (macN >= MAC_MAX)
				fatal("too many macros (MAC_MAX): ", lnLabel);
			macName[macN] = intern(lnLabel);
			macStart[macN] = macTop;
			macEnd[macN] = macTop;
			macN++;
			macDefining = 1;
			continue;
		}
		if (baseIs(base, "rept")) {
			if (macN >= MAC_MAX)
				fatal("too many macros (MAC_MAX)", "");
			repCount = evalExpr(lnArg);
			if (repCount < 0)
				fatal("rept with negative count: ", lnArg);
			macName[macN] = intern("*rept*");
			macStart[macN] = macTop;
			macEnd[macN] = macTop;
			macN++;
			macDefining = 1;
			repActive = 1;
			continue;
		}
		if (baseIs(base, "endm") || baseIs(base, "endr"))
			fatal("endm/endr without macro/rept", "");

		/* In a vsect, the directive on the SAME line determines which
		   address space a label belongs to: "dc" to the initialized
		   data, "ds" to the reserved data. Therefore the section is
		   selected BEFORE the label. */
		if (curSect == SECT_IDATA || curSect == SECT_UDATA ||
		    curSect == SECT_RDATA) {
			if (baseIs(base, "ds")) {
				/* In a "vsect remote", ds goes into the REMOTE
				   area. dc stays in the initialized data --
				   for remote INITIALIZED data (remoteidatsiz)
				   there is no caller in this tool chain, so
				   only the verified case is implemented rather
				   than an assumption. */
				if (inRemoteVsect) {
					curSect = SECT_RDATA;
					curPC = rdataPC;
				} else {
					curSect = SECT_UDATA;
					curPC = udataPC;
				}
			} else if (baseIs(base, "dc") || baseIs(base, "dcb")) {
				curSect = SECT_IDATA;
				curPC = idataPC;
			} else if (baseIs(base, "ends") ||
				   baseIs(base, "endsect")) {
				/* Fall through. */
			} else if (lnOp[0] != 0 && !baseIs(base, "equ") &&
				   !baseIs(base, "set") && !baseIs(base, "align") &&
				   !baseIs(base, "use") && !baseIs(base, "org") &&
				   !baseIs(base, "do") && !baseIs(base, "nam") &&
				   !baseIs(base, "ttl") && !baseIs(base, "page") &&
				   !baseIs(base, "pag") && !baseIs(base, "opt") &&
				   !baseIs(base, "spc") && !baseIs(base, "end") &&
				   !baseIs(base, "fail")) {
				fatal("in a vsect only data and descriptive directives: ",
				      lnOp);
			}
		}

		/* Align before assigning the label value. */
		if (lineAligns())
			alignEven();

		/* From here the statement location is fixed; this is "*". */
		stmtPC = curPC;
		if (emitting && q9SourceLine > 0 && q9SourceName >= 0 &&
		    curSect == SECT_CODE && lnOp[0] != 0)
			q9LineAdd(stmtPC, q9SourceLine, q9SourceName);

		/* A colon label becomes GLOBAL only when it is INSIDE the
		   psect; labels before the psect line or after "ends" stay
		   local. Definition files depend on this: they obtain field
		   offsets with "use" before the psect line and must not create
		   globals. The symbol value is valid in both cases. */
		if (curSect == SECT_NONE)
			lnGlobal = 0;

		/* Set the label before the instruction changes the location. */
		if (lnLabel[0] != 0) {
			int name;

			name = intern(lnLabel);
			if (baseIs(base, "do")) {
				/* As with equ/set, the label does NOT receive the location
				   in the section, but the org counter. */
				symDefine(name, doDo(size), SECT_ABS,
					  lnGlobal, 1);
				continue;
			}
			if (opIs("equ") || opIs("set")) {
				int v;
				int sx;

				/* A "set" symbol is NEVER global, and a NEW
				   one with a colon is rejected (also from an
				   include file, also with -q, also inside an
				   ifdef bracket):
				     Z:  set 2               "illegal global symbol", no output
				     X   set 0 / X: set 1    accepted, X is NOT global
				   The second case occurs in practice: a
				   configuration file sets "Compat set 0" and a
				   system type file overrides it with "Compat:
				   set $00". qr68 used to turn this into a
				   global that must not exist. With "X: equ 1",
				   by contrast, the colon works normally. */
				if (opIs("set") && lnGlobal) {
					int si;

					si = symFind(name);
					if (si < 0 || !symDefined[si])
						fatal("new \"set\" symbol with colon (illegal global symbol): ",
						      lnLabel);
					lnGlobal = 0;
				}
				v = evalExpr(lnArg);
				/* If the right side contains EXACTLY ONE
				   external name, the symbol inherits it:
				   "IRQCtrl equ u_icr" must create a reference
				   to u_icr again on every use. With several --
				   e.g. "ILVLR4_default equ
				   ILVLR4a+ILVLR4b+..." with only unknown names
				   -- only the numeric value remains, and no
				   references are created for it. */
				if (termN[2] == 1 &&
				    termSect[16] == SECT_EXTERN) {
					sx = termName[16];
				} else {
					sx = -1;
					if (exSect == SECT_EXTERN)
						exSect = SECT_ABS;
				}
				/* "set" may change repeatedly within one pass
				   and therefore does not count as movement;
				   "equ" does. */
				symDefine(name, v, exSect, lnGlobal,
					  opIs("equ"));
				symExt[symIntern(name)] = sx;
				if (opIs("set"))
					symIsSet[symIntern(name)] = 1;
				continue;
			}
			symDefine(name, curPC, curSect, lnGlobal, 1);
		}

		if (lnOp[0] == 0)
			continue;

		if (baseIs(base, "psect")) {
			doPsect();
			continue;
		}
		if (baseIs(base, "vsect")) {
			/* "vsect remote"; anything else after vsect would be a
			   typo, and silently ignoring it would be exactly the
			   deficiency fixed here. */
			inRemoteVsect = 0;
			if (lnArg[0] != 0) {
				if (baseIs(lnArg, "remote"))
					inRemoteVsect = 1;
				else
					fatal("vsect accepts only \"remote\": ", lnArg);
			}
			curSect = SECT_IDATA;
			curPC = idataPC;
			continue;
		}
		if (baseIs(base, "ends") || baseIs(base, "endsect")) {
			inRemoteVsect = 0;
			if (curSect == SECT_IDATA || curSect == SECT_UDATA ||
			    curSect == SECT_RDATA) {
				curSect = SECT_CODE;
				curPC = codeN;
			} else {
				curSect = SECT_NONE;
			}
			continue;
		}
		if (baseIs(base, "dc")) {
			if (size == 0)
				size = 'w';
			doDc(size);
			continue;
		}
		if (baseIs(base, "ds")) {
			if (size == 0)
				size = 'w';
			doDs(size);
			continue;
		}
		if (baseIs(base, "align")) {
			doAlign();
			continue;
		}
		if (baseIs(base, "use")) {
			doUse();
			continue;
		}
		if (baseIs(base, "org")) {
			orgPC = evalExpr(lnArg);
			continue;
		}
		if (baseIs(base, "do")) {
			doDo(size);
			continue;
		}
		if (baseIs(base, "end")) {
			break;
		}
		/* Descriptive only; no effect on output. */
		if (baseIs(base, "nam") || baseIs(base, "ttl") ||
		    baseIs(base, "page") || baseIs(base, "opt") ||
		    baseIs(base, "spc") || baseIs(base, "pag"))
			continue;
		if (baseIs(base, "fail"))
			fatal("fail: ", lnArg);
		if (baseIs(base, "equ") || baseIs(base, "set"))
			fatal("equ/set without label", "");

		if (lnOpRaw[0] != 0) {
			int m;

			m = macFind(intern(lnOpRaw));
			if (m >= 0) {
				macExpand(m);
				continue;
			}
		}

		doInstruction();
	}
}

/* Save the state of "set" symbols after the first pass. */
/*-------------------------------------------------------------------------------------------------
 * Function:    symSnapshot
 * Description: Save the state of the "set" symbols after the first pass.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void symSnapshot(void)
{
	int i;

	for (i = 0; i < symN; i++) {
		if (!symIsSet[i])
			continue;
		symSnapVal[i] = symValue[i];
		symSnapSect[i] = symSect[i];
		symSnapped[i] = 1;
	}
}

/* Restore it before the output pass so that the output pass sees the values
   left by the first sizing pass (see symIsSet). */
/*-------------------------------------------------------------------------------------------------
 * Function:    symRestore
 * Description: Restore the saved state of the "set" symbols before the output pass.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void symRestore(void)
{
	int i;

	for (i = 0; i < symN; i++) {
		if (!symSnapped[i])
			continue;
		symValue[i] = symSnapVal[i];
		symSect[i] = symSnapSect[i];
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    reportPass
 * Description: Print the statistics of a pass with -v.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void reportPass(void)
{
	if (!optVerbose)
		return;
	if (symMoved)
		printf("qr68: pass %d: %d bytes code, %d bytes data, %d symbols, moved\n",
		       pass, codeN, idataN, symN);
	else
		printf("qr68: pass %d: %d bytes code, %d bytes data, %d symbols\n",
		       pass, codeN, idataN, symN);
}

/* Compare two names by byte value for alphabetical
   order of globals in the ROF. */
/*-------------------------------------------------------------------------------------------------
 * Function:    nameLess
 * Description: Compare two pool names by byte value.
 * Parameter:   int a                                 pool index of the first name
 *              int b                                 pool index of the second name
 * Return:      int                                   1 if the first name sorts before the second
 *-------------------------------------------------------------------------------------------------*/
static int nameLess(int a, int b)
{
	int i;
	int ca;
	int cb;

	i = 0;
	while (1) {
		ca = pool[a + i] & 255;
		cb = pool[b + i] & 255;
		if (ca != cb)
			return (ca < cb);
		if (ca == 0)
			return 0;
		i++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9DebugSize
 * Description: Compute the size of the debug section that holds the QCC line table.
 * Parameter:   none
 * Return:      int                                   size in bytes
 *-------------------------------------------------------------------------------------------------*/
static int q9DebugSize(void)
{
	int i, size, lastSource;
	size = q9LineN ? 4 : 0;
	lastSource = -1;
	for (i = 0; i < q9LineN; i++) {
		if (q9LineSource[i] != lastSource) {
			const char *path = poolAt(q9LineSource[i]);
			size += 7 + strLen(path) + 6; /* type/value + :SC:Q9 + NUL */
			lastSource = q9LineSource[i];
		}
		size += 10; /* type 1, code offset, packed line/column */
	}
	return size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9WriteDebug
 * Description: Write the debug section with the QCC line table.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9WriteDebug(void)
{
	int i, lastSource;
	char stab[512];
	if (q9LineN == 0) return;
	outLong(0x00000106);
	lastSource = -1;
	for (i = 0; i < q9LineN; i++) {
		if (q9LineSource[i] != lastSource) {
			const char *path = poolAt(q9LineSource[i]);
			int j, n = strLen(path);
			if (n + 7 >= (int)sizeof(stab)) fatal("QCC source file name too long", "");
			for (j = 0; j < n; j++) stab[j] = path[j];
			stab[n++] = ':'; stab[n++] = 'S'; stab[n++] = 'C'; stab[n++] = ':';
			stab[n++] = 'Q'; stab[n++] = '9'; stab[n] = 0;
			outWord(2); outLong(0); outStrZ(stab);
			lastSource = q9LineSource[i];
		}
		outWord(1);
		outLong(q9LineOffset[i]);
		outLong(q9LineNumber[i] << 12);
	}
}

/* ============================================================ Write ROF ==== */
/*-------------------------------------------------------------------------------------------------
 * Function:    writeRof
 * Description: Write the complete ROF object file.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeRof(void)
{
	int i;
	int nGlob;
	int nExtNames;
	int j;
	int seen;

	/* Code is padded to a multiple of four: first a ZERO byte if the
	   length is odd, then no-ops. A single "rts" gives codsz=4 with $4E71
	   after it, and a source ending at an odd length (644475) is brought
	   to 644476 with exactly ONE $00. Without the first step an odd length
	   would never reach a multiple of four. The second step depends on
	   -m<n> (see fillWord() and the option parsing): it is omitted
	   entirely with -m0/-m1. */
	if ((codeN % 2) != 0) {
		if (codeN >= CODE_MAX)
			fatal("code buffer full (CODE_MAX)", "");
		putBlockByte(codeBlocks, codeN, 0);
		codeN++;
	}
	if (!(optMpuSet && optMpu <= 1)) {
		while ((codeN % 4) != 0) {
			if (codeN + 1 >= CODE_MAX)
				fatal("code buffer full (CODE_MAX)", "");
			putBlockByte(codeBlocks, codeN, (fillWord() >> 8) & 255);
			putBlockByte(codeBlocks, codeN + 1, fillWord() & 255);
			codeN = codeN + 2;
		}
	}

	/* The two data sizes are also padded to a multiple of four: "ds.b
	   1/2/3" gives statstorage 4, "ds.b 5" gives 8 and "ds.b 9" gives 12,
	   and a single "dc.b 1" gives idatsz 4 with three zero bytes in the
	   content. */
	while ((idataN % 4) != 0) {
		if (idataN >= IDATA_MAX)
			fatal("data buffer full (IDATA_MAX)", "");
		putBlockByte(idataBlocks, idataN, 0);
		idataN++;
	}
	while ((statStorage % 4) != 0)
		statStorage++;

	nGlob = 0;
	for (i = 0; i < symN; i++) {
		if (symGlobal[i] && symDefined[i])
			nGlob++;
	}

	outLong(0xDEADFACE);
	outWord(psTyLan);
	outWord(psAttRev);
	outWord(0);                    /* valid */
	outWord(249);                  /* series -- assembler id 249 */
	outByte(dtYear);
	outByte(dtMonth);
	outByte(dtDay);
	outByte(dtHour);
	outByte(dtMin);
	outByte(dtSec);
	outWord(psEdition);
	outLong(statStorage);
	outLong(idataN);
	outLong(codeN);
	outLong(psStack);
	outLong(psEntry);
	outLong(psTrap);
	outLong(remoteStatStorage);    /* remotestatsiz */
	outLong(0);                    /* remoteidatsiz -- no caller */
	outLong(q9DebugSize());       /* debugsiz */
	outStrZ(poolAt(psName));

	/* Global definitions, sorted ALPHABETICALLY by the byte values of the
	   name. This is not cosmetic: the object format expects this order (a
	   source with the order value/buffer/start is written as
	   buffer/start/value). Type words: code $0004, initialized data $0001,
	   reserved data $0000, reserved REMOTE data $0002. */
	outLong(nGlob);
	{
		int done;
		int best;

		for (i = 0; i < symN; i++)
			marked[i] = 0;
		for (done = 0; done < nGlob; done++) {
			best = -1;
			for (i = 0; i < symN; i++) {
				if (!symGlobal[i] || !symDefined[i] || marked[i])
					continue;
				if (best < 0) {
					best = i;
					continue;
				}
				if (nameLess(symName[i], symName[best]))
					best = i;
			}
			if (best < 0)
				fatal("internal error: globals cannot be counted", "");
			marked[best] = 1;
			outStrZ(poolAt(symName[best]));
			if (symSect[best] == SECT_CODE)
				outWord(0x0004);
			else if (symSect[best] == SECT_IDATA)
				outWord(0x0001);
			else if (symSect[best] == SECT_UDATA)
				outWord(0x0000);
			else if (symSect[best] == SECT_RDATA)
				outWord(0x0002);
			else if (symSect[best] == SECT_ABS)
				/* A global equ with a fixed value: type $0006,
				   and the address field holds the value
				   itself. */
				outWord(0x0006);
			else
				fatal("global type not yet supported: ",
				      poolAt(symName[best]));
			outLong(symValue[best]);
		}
	}

	/* Code */
	for (i = 0; i < codeN; i++)
		outByte(getBlockByte(codeBlocks, i));

	/* Initialized data */
	for (i = 0; i < idataN; i++)
		outByte(getBlockByte(idataBlocks, i));

	/* External names with their references: one entry per name, followed
	   by all its occurrences (three jsr to two different names give two
	   entries). */
	nExtNames = 0;
	for (i = 0; i < refN; i++)
		refDone[i] = 0;
	for (i = 0; i < refN; i++) {
		if (refLocal[i])
			continue;
		seen = 0;
		for (j = 0; j < i; j++) {
			if (!refLocal[j] && refName[j] == refName[i])
				seen = 1;
		}
		if (!seen)
			nExtNames++;
	}
	/* Names are ALPHABETICAL, like globals: a source that needs "realloc"
	   first and then "_os_write" writes "_os_write" first ($5f before
	   $72). The references under one name, however, are ordered by
	   increasing offset. */
	outLong(nExtNames);
	{
		int done;
		int best;
		int cnt;

		for (done = 0; done < nExtNames; done++) {
			best = -1;
			for (i = 0; i < refN; i++) {
				if (refLocal[i])
					continue;
				seen = 0;
				for (j = 0; j < refN; j++) {
					if (refLocal[j])
						continue;
					if (refName[j] != refName[i])
						continue;
					if (refDone[j])
						seen = 1;
				}
				if (seen)
					continue;
				if (best < 0 ||
				    nameLess(refName[i], refName[best]))
					best = i;
			}
			if (best < 0)
				fatal("internal error: external names cannot be counted", "");
			cnt = 0;
			for (j = 0; j < refN; j++) {
				if (!refLocal[j] && refName[j] == refName[best]) {
					cnt++;
					refDone[j] = 1;
				}
			}
			outStrZ(poolAt(refName[best]));
			outLong(cnt);
			for (j = 0; j < refN; j++) {
				if (!refLocal[j] && refName[j] == refName[best]) {
					outWord(refType[j]);
					outLong(refOffs[j]);
				}
			}
		}
	}

	/* Local references: first those in CODE, then those in initialized
	   data -- each group with DESCENDING offset. The order does not depend
	   on the source order (vsect before or after the code) but on the
	   group. The group is in the type word: bit $20 = in code. External
	   references, in contrast, are ordered by increasing offset. */
	{
		int cnt;
		int inCode;

		cnt = 0;
		for (i = 0; i < refN; i++) {
			if (refLocal[i])
				cnt++;
		}
		outLong(cnt);
		for (inCode = 1; inCode >= 0; inCode--) {
			for (i = refN - 1; i >= 0; i--) {
				if (!refLocal[i])
					continue;
				if (inCode && (refType[i] & 0x20) == 0)
					continue;
				if (!inCode && (refType[i] & 0x20) != 0)
					continue;
				outWord(refType[i]);
				outLong(refOffs[i]);
			}
		}
	}

	/* Finally, FOUR long words are written, zero in all known cases. Their
	   meaning is not documented (presumably common block variables).
	   Nothing is filled in blindly here; zeros are the known correct
	   content. */
	outLong(0);
	outLong(0);
	outLong(0);
	outLong(0);
	q9WriteDebug();
	outFlush();
}

/* ================================================================== main == */
/*-------------------------------------------------------------------------------------------------
 * Function:    argEq
 * Description: Compare a command-line argument with a string.
 * Parameter:   const char *a                         argument
 *              const char *b                         string to compare
 * Return:      int                                   1 if equal
 *-------------------------------------------------------------------------------------------------*/
static int argEq(const char *a, const char *b)
{
	int i;

	i = 0;
	while (a[i] != 0 && b[i] != 0) {
		if (a[i] != b[i])
			return 0;
		i++;
	}
	if (a[i] != b[i])
		return 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    argStarts
 * Description: Test whether a command-line argument starts with a prefix.
 * Parameter:   const char *a                         argument
 *              const char *pre                       prefix
 * Return:      int                                   prefix length if it matches, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int argStarts(const char *a, const char *pre)
{
	int i;

	i = 0;
	while (pre[i] != 0) {
		if (a[i] != pre[i])
			return 0;
		i++;
	}
	return i;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    usage
 * Description: Print the usage text and terminate.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void usage(void)
{
	printf("qr68 -- 68k assembler of the Q9 tool chain, ROF object output\n");
	printf("Usage: qr68 [options] <input.a> <output.r>\n");
	printf("   or: qr68 [options] -o=<output.r> <input.a>\n");
	printf("  -o=<file>, -O=<file>  output file (instead of the second\n");
	printf("                        positional argument)\n");
	printf("  -v                    report the number of bytes read and written\n");
	printf("  -u=<dir>              search directory for \"use <file>\"\n");
	printf("  -a<sym>[=<value>]     define a symbol (without value: 1)\n");
	printf("  -b                    choose branch sizes automatically\n");
	printf("  -m<n>                 target CPU: 0 = 68000, 1 = 68010, 2 = 68020/CPU32,\n");
	printf("                        3 = 68030, 4 = 68040, 6 = 68060; from 2 on also\n");
	printf("                        bra.l/bsr.l/Bcc.l, too far branches become long,\n");
	printf("                        and the operand (expr,pc) with a 32-bit distance\n");
	printf("  -q                    accepted and ignored (syntax compatibility)\n");
	printf("  -fdate=Y,M,D,H,Mi,S   set the timestamp in the ROF header\n");
	printf("                        (Y = year-1900; for reproducible output)\n");
	exit(2);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseDate
 * Description: Parse the value of -fdate= into the header timestamp.
 * Parameter:   const char *s                         comma-separated date and time
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseDate(const char *s)
{
	int vals[6];
	int nv;
	int v;
	int i;

	for (i = 0; i < 6; i++)
		vals[i] = 0;
	nv = 0;
	i = 0;
	while (s[i] != 0 && nv < 6) {
		v = 0;
		while (s[i] >= '0' && s[i] <= '9') {
			v = v * 10 + (s[i] - '0');
			i++;
		}
		vals[nv] = v;
		nv++;
		if (s[i] == ',')
			i++;
		else if (s[i] != 0)
			fatal("-fdate= expects comma-separated numbers", "");
	}
	if (nv != 6)
		fatal("-fdate= needs six values: year-1900,month,day,hour,minute,second", "");
	dtYear = vals[0];
	dtMonth = vals[1];
	dtDay = vals[2];
	dtHour = vals[3];
	dtMin = vals[4];
	dtSec = vals[5];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Parse the options, assemble the input in several passes and write the ROF object.
 * Parameter:   int argc                              number of arguments
 *              char **argv                           argument vector
 * Return:      int                                   0 on success
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
	int i;
	int k;
	const char *inPath;
	const char *outPath;
	int id;

	inPath = 0;
	outPath = 0;
	curFile = -1;
	curLine = 0;
	selfCheck();
	hashInit();

	for (i = 1; i < argc; i++) {
		char *a;

		a = argv[i];
		if (argEq(a, "-v")) {
			optVerbose = 1;
			continue;
		}
		if (argEq(a, "-b")) {
			optBranch = 1;
			continue;
		}
		if (argEq(a, "-qb") || argEq(a, "-bq")) {
			optBranch = 1;
			continue;
		}
		if (argEq(a, "-bt") || argEq(a, "-y") || argEq(a, "-j") ||
		    argStarts(a, "-p") > 0) {
			/* These switches change the output and are not
			   implemented: -bt/-y make branches long, -j creates a
			   branch table; -p aligns all org counters. */
			printf("qr68: option %s changes the output and is not implemented\n",
			       a);
			exit(2);
		}
		if (a[0] == '-' && a[1] == 'm' && a[2] != 0) {
			/* -m<n> selects the target CPU and CHANGES THE OUTPUT.
			   For a psect with a single "rts":
			     without -m   codsz=4, padded with $4e71 (nop)
			     -m0 / -m1    codsz=2, NOT padded to 4 at all
			     -m2 .. -m6   codsz=4, padded with $51fc
			   $51fc is "trapf", the two-byte no-op of the 68020.
			   The same applies to "align" in the middle of code.
			   From -m2 on, the SCALED INDEX is also accepted;
			   below that it is rejected ("illegal addressing
			   mode"). Cache modules (-m3/-m4) and CPU32 ports
			   (-m2) depend on this. */
			optMpu = 0;
			k = 2;
			while (a[k] >= '0' && a[k] <= '9') {
				optMpu = optMpu * 10 + (a[k] - '0');
				k++;
			}
			if (a[k] != 0)
				fatal("-m expects a number: ", a);
			optMpuSet = 1;
			continue;
		}
		if (a[0] == '-' && a[1] == 'd' && a[2] != 0) {
			/* -d<n> is the number of lines per listing page; it affects
			   the listing only. */
			continue;
		}
		if (argEq(a, "-l") || argEq(a, "-g") || argEq(a, "-e") ||
		    argEq(a, "-s") || argEq(a, "-n") || argEq(a, "-x") ||
		    argEq(a, "-c") || argEq(a, "-f") || argEq(a, "-r")) {
			/* Listing and diagnostic switches of the native
			   assembler syntax: accepted and ignored, so that
			   existing makefiles run unchanged. */
			continue;
		}
		if (a[0] == '-' && a[1] == 'q') {
			/* Suppresses warnings; qr68 reports only errors
			   anyway. Accepted so that existing makefiles run
			   unchanged -- also WITH appended text: some makefiles
			   write "-qQUADS360" (apparently a mistyped "-a"), and
			   the suffix is silently discarded. "-qQUADS360" does
			   NOT define the symbol QUADS360; it acts exactly like
			   a bare "-q". ("-qb" is caught by the branch above.) */
			continue;
		}
		if (a[0] == '-' && a[1] == 'a' && a[2] != 0) {
			/* -a<sym>[=<value>] or -a=<sym>[=<value>]: symbol on
			   the command line. Without a value it is 1. */
			k = 2;
			if (a[2] == '=')
				k = 3;
			if (argDefN >= ARGDEF_MAX)
				fatal("too many -a symbols (ARGDEF_MAX)", "");
			{
				int j;
				int val;

				j = k;
				while (a[j] != 0 && a[j] != '=')
					j++;
				argDefName[argDefN] = internN(&a[k], j - k);
				val = 1;
				if (a[j] == '=')
					val = evalExpr(&a[j + 1]);
				argDefVal[argDefN] = val;
				argDefN++;
			}
			continue;
		}
		k = argStarts(a, "-u=");
		if (k > 0 && a[k] != 0) {
			if (useDirN >= USEDIR_MAX)
				fatal("too many -u= directories (USEDIR_MAX)", "");
			useDirs[useDirN] = intern(&a[k]);
			useDirN++;
			continue;
		}
		k = argStarts(a, "-o=");
		if (k == 0)
			k = argStarts(a, "-O=");
		if (k > 0 && a[k] != 0) {
			/* This is how makefiles name the output. Both
			   spellings occur ("-o=$(RDIR)/$@" and "-O=$@"), and
			   the position relative to the source does not matter.
			   There is no default output name; qr68 treats a
			   missing output as a usage error and reports it
			   instead of silently doing nothing. */
			if (outPath != 0) {
				printf("qr68: output file given twice: %s\n", a);
				exit(2);
			}
			outPath = &a[k];
			continue;
		}
		k = argStarts(a, "-fdate=");
		if (k > 0 && a[k] != 0) {
			parseDate(&a[k]);
			continue;
		}
		if (argEq(a, "-h") || argEq(a, "-?"))
			usage();
		if (a[0] == '-' && a[1] != 0) {
			printf("qr68: unknown option %s\n", a);
			usage();
		}
		if (inPath == 0)
			inPath = a;
		else if (outPath == 0)
			outPath = a;
		else
			usage();
	}
	if (inPath == 0 || outPath == 0)
		usage();

	id = fileLoad(inPath);
	if (id < 0) {
		printf("qr68: input not readable: %s\n", inPath);
		exit(1);
	}

	/* Several sizing passes, followed by one output pass. Two fixed passes
	   are NOT enough: "add.l #4,d0" is shortened to ADDQ even when the
	   value is defined only further down. The instruction length thus
	   depends on symbol values, so a forward reference can shift all
	   addresses after it. The loop stops only when nothing has moved in
	   two consecutive passes -- a single clean pass is not enough, because
	   the first one does not know the forward references yet and therefore
	   reports stability incorrectly. */
	{
		int ruhig;

		emitting = 0;
		pass = 0;
		ruhig = 0;
		while (ruhig < 2) {
			pass++;
			if (pass > 12)
				fatal("addresses do not become stable (more than 12 passes)",
				      "");
			runPass();
			reportPass();
			if (pass == 1)
				symSnapshot();
			if (symMoved)
				ruhig = 0;
			else
				ruhig++;
		}
		emitting = 1;
		pass++;
		symRestore();
		runPass();
		reportPass();
	}

	if (!psSeen)
		fatal("no psect in the source", "");

	outFp = fopen(outPath, "wb");
	if (outFp == 0) {
		printf("qr68: output not writable: %s\n", outPath);
		exit(1);
	}
	writeRof();
	fclose(outFp);
	if (optVerbose)
		printf("qr68: written: %d bytes code, %d bytes data to %s\n",
		       codeN, idataN, outPath);
	return 0;
}
