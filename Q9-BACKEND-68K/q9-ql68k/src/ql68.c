/*-------------------------------------------------------------------------------------------------
 * File:        ql68.c
 *
 * Description: ql68: ROF linker of the Q9 tool chain. Reads ROF objects and libraries and produces
 *              a loadable 68k module (or a raw binary image).
 *              Usage: ql68 [options] <input.r> -O=<module>
 * Owner:       afoe / cla
 * Version:     0.27
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-04| 0.01| Initial version                                                          | afoe
 * 26-09-11| 0.10| English source header format                                             | cla
 * 26-09-27| 0.11| Target buffer and symbol limits raised (64 MB target system)             | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 * 26-12-05| 0.21| Allocate ROF input and module output in reusable blocks                   | luc
 * 26-12-05| 0.22| Bound debug-name scans and align block helpers                           | luc
 * 26-12-08| 0.23| Host QL_SYM 65536, QL_POOL 2 MB: self-compiling qcir needs more symbols  | ada
 * 26-12-08| 0.24| Dynamic tables: psects, pointer lists, symbols, jump table, library      | ada
 * 26-12-17| 0.25| -r= with a base of $80000000 or more (CB030 ROM at $FE000000) gave a     | cla
 *         |     | module instead of raw output: switch and base are separate now           |
 *         |     | index                                                                    |
 * 26-12-17| 0.26| Trap library (type 11): mod_exec header like a program, but the name     | cla
 *         |     | after the code (was the 12-byte driver header: wrong stack, no IData)   |
 * 26-12-17| 0.27| -s=<file>: link map in the format of the reference linker (psects with   | cla
 *         |     | their bases, globals as "name COD|DAT offset"); was accepted and ignored |
 *---------+-----+--------------------------------------------------------------------------+------
 */
/*
 * The layout rules implemented here follow the 68k module format and the ROF
 * object format; each rule is covered by the golden-file regression tests.
 * The README summarizes the format facts.
 *
 * Written in the same subset as qr68 and qcpp so ql68 can later self-host:
 * no unions, no "->", no floating point, literal array sizes, no adjacent string literals and no two-stage indexing
 * of pointer arrays (QCC does not support the latter two forms).
 */

extern int printf(const char *fmt, ...);
extern int sprintf(char *dst, const char *fmt, ...);
extern int puts(const char *s);
extern void exit(int code);
extern char *fopen(const char *path, const char *mode);
extern int fclose(char *fp);
extern int fread(char *buf, int size, int n, char *fp);
extern int fwrite(const char *buf, int size, int n, char *fp);
extern char *malloc(int size);
extern char *realloc(char *p, int size);

/* ROF offsets use a 32 MiB virtual range backed by lazy 4 KiB blocks. */
#define QL_BLOCK_SIZE 4096
#define QL_BLOCK_SHIFT 12
#define QL_BLOCK_MASK 4095
#define QL_IN 33554432
#define QL_OUT 33554432
#define QL_BLOCK_COUNT 8192
static char *inBlocks[QL_BLOCK_COUNT];
static char *outBlocks[QL_BLOCK_COUNT];
static int inLen;
static int outLen;
static char inputName[256];



/* ------------------------------------------------------------------ ROF */
/* One entry per psect. Exactly one is the root psect; only it has a non-zero
   type/language value and only it supplies the module header. */
/* Since 2026-12-08 the psect tables, the pointer lists, the symbol table, the jump table and the
   library index grow on demand (qlGrow*); ROF_MAX, IREF_MAX, SYM_MAX, POOL_MAX, JT_MAX and
   LIBROF_MAX are their current capacities. */
static int ROF_MAX;

static int rofN;
static int rofRoot;          /* Root psect index. */
static int *rTyLan;
static int *rAttRev;
static int *rEdition;
static int *rStat;    /* Uninitialized data (ds in vsect). */
static int *rIDat;    /* Initialized data (dc in vsect). */
static int *rRem;     /* Reserved remote data (ds in vsect remote). */
static int *rCod;
static int *rStk;
static int *rEntry;
static int *rTrap;
static int *rNameAt;  /* Offsets IN inBuf */
static int *rCodeAt;
static int *rIDataAt;
static int *rGlobAt;
static int *rGlobN;
static int *rExtAt;
static int *rExtN;
static int *rLocalAt;
static int *rLocalN;
static int *rDebugAt;
static int *rDebugN;
static int *rFile;    /* Input file index (inPath), -1 for a library member. */

/* Psect locations after layout in the module and data areas. */
static int *bCode;    /* Code module offset. */
static int *bUninit;  /* ds-data offset. */
static int *bInit;    /* dc-data offset. */
static int *bRemote;  /* Remote-data offset. */
static int *bIDataMod;/* dc-data module offset. */

/* Data-pointer bias. In a program (mod_exec), a6 points $8000 beyond the
   data-area start so a 16-bit displacement reaches the full 64 KiB window.
   A driver receives static storage directly in a2 and has no bias. */
static int dataBias;         /* Data-pointer bias for program modules. */

/* -r=<base>: raw binary output instead of a module (optRawOn), base in optRaw. */
static int optRawOn;           /* 1 = -r / -r=: raw binary output */
static unsigned long optRaw;   /* base address of the raw output (32 bits) */
/* In raw output, add the base to code references in code, but not to data
   pointers in data; the startup code applies those through pointer lists. */
static int rawCodeBias;

static char modName[256];
static int optOwner = 65536;       /* M$Owner $00010000 without -gu=. */
static int optAccess = 1365;       /* M$Accs $0555 without -p=. */
static int optEdition = -1;        /* -e=: override the psect value. */
/* -M=<n>[K]: stack-size increment. The number is always in KiB, so -M=1
   and -M=1K both add 1024, while -M=100 adds 102400. */
static int optStackAdd;
/* -b=<n>: align code and data starts to n (n = 2, 4, 8, 16). Every code
   section is aligned and padded with zero bytes, but pointer lists are
   not. */
static int optAlign = 1;
/* -x=<n>: align only the beginning of the code area. Example with an entry
   at code offset 4: -x=8 starts code at $50 while the entry is at $54.
   Only the first psect's code area is aligned. */
static int optXAlign = 1;
/* -S: keep the module in memory (sticky). Adds bit $4000 to the attribute
   word ($8000 -> $c000). */
static int optSticky = 0;
/* -R=<n>: revision number in the low byte of the same word. */
static int optRevision = -1;

/* Pointer lists for the IRefs section. */
static int IREF_MAX;
static int *irefCode;
static int irefCodeN;
static int *irefData;
static int irefDataN;

#define QL_LIB    16
#define QL_ARGS   1024              /* Arguments after expanding -z=. */
#define QL_ZBUF    65536            /* Text of -z= files. */

/* --- Jump table for -a -------------------------------------------------
   A `bsr.w target` reaches only +-32 KiB. For a more distant target, the
   linker with -a creates a 6-byte `jmp $xxxxxxxx` entry ($4ef9) in
   initialized data and changes the call to `jsr d16(a6)` ($4eae); the
   displacement is the entry's data distance including the $8000 bias.

   ql68 creates only entries that are actually needed; no table size is
   estimated in advance and no unused `4ef9 00000000` entries are left in
   the data area. ql68 knows all inputs and selected library modules during
   layout and therefore needs no estimate.

   The table does not move CODE because it resides in data, so two passes
   are sufficient: one counts and one writes. */
static int optJumpTab;         /* -a. */
static int optSourceLines;      /* -g: write a .lines sidecar. */
static const char *optMapPath;  /* -s=<file>: write a link map. */
static int curFile = -1;        /* Input file index while its ROFs are parsed. */
static int jtPlan;             /* 1 = counting pass. */
static int JT_MAX;
static int *jtSym;             /* One entry per symbol, not per call. */
static int jtN;
static int jtBase;             /* Data offset of the table. */
static int jtAt;               /* File offset of the table. */

/*---------------------------------------------------------------------------------------------------
 * Function:    jtFind
 * Description: Look up the jump-table entry of a symbol.
 * Parameter:   int si                                symbol index
 * Return:      int                                   entry index, -1 if none
 *---------------------------------------------------------------------------------------------------*/
static int jtFind(int si)
{
	int i;

	for (i = 0; i < jtN; i++) {
		if (jtSym[i] == si)
			return i;
	}
	return -1;
}

/* Symbol table for resolving external references: library globals and
   symbols defined by the linker itself. */
static int POOL_MAX;
static char *symPool;
static int symPoolTop;
static int SYM_MAX;
static int *symName;           /* Index in symPool */
static int *symValue;
static int *symType;           /* Type word as in the ROF: 6 = equ, 4 = code ... */
static int symN;

static const char *libPath[QL_LIB];
static int libN;

/* Offsets of the ROFs of all libraries in inBuf (see libIndex). */
static int LIBROF_MAX;
static int *libRofAt;
static int libRofN;

/*---------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print an error message with an optional detail and terminate with status 1.
 * Parameter:   const char* msg                       message text
 *              const char* detail                    detail appended to the message
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void fatal(const char *msg, const char *detail)
{
	printf("ql68: %s%s\n", msg, detail);
	exit(1);
}

/*---------------------------------------------------------------------------------------------------
 * Function:    strLen
 * Description: Return the length of a NUL-terminated string.
 * Parameter:   const char* s                         string
 * Return:      int                                   number of characters
 *---------------------------------------------------------------------------------------------------*/
static int strLen(const char *s)
{
	int n;

	n = 0;
	while (s[n] != 0)
		n++;
	return n;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    qlGrowInts
 * Description: Grow an int table from oldN to newN elements, the new part cleared.
 * Parameter:   int* p                                table, 0 at first
 *              int oldN                              old number of elements
 *              int newN                              new number of elements
 * Return:      int*                                  the (possibly moved) table
 *---------------------------------------------------------------------------------------------------*/
static int *qlGrowInts(int *p, int oldN, int newN)
{
	int *q;
	int i;

	q = (int *)realloc((char *)p, newN * 4);
	if (q == 0)
		fatal("out of memory for a table", "");
	for (i = oldN; i < newN; i++)
		q[i] = 0;
	return q;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    qlNewCap
 * Description: New capacity for a table that has to hold need elements: doubled, at least first.
 * Parameter:   int cap                               current capacity
 *              int need                              number of elements needed
 *              int first                             capacity of the first allocation
 * Return:      int                                   new capacity
 *---------------------------------------------------------------------------------------------------*/
static int qlNewCap(int cap, int need, int first)
{
	int n;

	n = cap > 0 ? cap * 2 : first;
	while (n < need)
		n = n * 2;
	return n;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    qlGrowRof
 * Description: Make all psect tables hold need psects.
 * Parameter:   int need                              psects needed
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void qlGrowRof(int need)
{
	int n;

	if (need <= ROF_MAX)
		return;
	n = qlNewCap(ROF_MAX, need, 256);
	rTyLan = qlGrowInts(rTyLan, ROF_MAX, n);
	rAttRev = qlGrowInts(rAttRev, ROF_MAX, n);
	rEdition = qlGrowInts(rEdition, ROF_MAX, n);
	rStat = qlGrowInts(rStat, ROF_MAX, n);
	rIDat = qlGrowInts(rIDat, ROF_MAX, n);
	rRem = qlGrowInts(rRem, ROF_MAX, n);
	rCod = qlGrowInts(rCod, ROF_MAX, n);
	rStk = qlGrowInts(rStk, ROF_MAX, n);
	rEntry = qlGrowInts(rEntry, ROF_MAX, n);
	rTrap = qlGrowInts(rTrap, ROF_MAX, n);
	rNameAt = qlGrowInts(rNameAt, ROF_MAX, n);
	rCodeAt = qlGrowInts(rCodeAt, ROF_MAX, n);
	rIDataAt = qlGrowInts(rIDataAt, ROF_MAX, n);
	rGlobAt = qlGrowInts(rGlobAt, ROF_MAX, n);
	rGlobN = qlGrowInts(rGlobN, ROF_MAX, n);
	rExtAt = qlGrowInts(rExtAt, ROF_MAX, n);
	rExtN = qlGrowInts(rExtN, ROF_MAX, n);
	rLocalAt = qlGrowInts(rLocalAt, ROF_MAX, n);
	rLocalN = qlGrowInts(rLocalN, ROF_MAX, n);
	rDebugAt = qlGrowInts(rDebugAt, ROF_MAX, n);
	rDebugN = qlGrowInts(rDebugN, ROF_MAX, n);
	rFile = qlGrowInts(rFile, ROF_MAX, n);
	bCode = qlGrowInts(bCode, ROF_MAX, n);
	bUninit = qlGrowInts(bUninit, ROF_MAX, n);
	bInit = qlGrowInts(bInit, ROF_MAX, n);
	bRemote = qlGrowInts(bRemote, ROF_MAX, n);
	bIDataMod = qlGrowInts(bIDataMod, ROF_MAX, n);
	ROF_MAX = n;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    qlGrowIref
 * Description: Make both pointer lists hold need entries.
 * Parameter:   int need                              entries needed
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void qlGrowIref(int need)
{
	int n;

	if (need <= IREF_MAX)
		return;
	n = qlNewCap(IREF_MAX, need, 4096);
	irefCode = qlGrowInts(irefCode, IREF_MAX, n);
	irefData = qlGrowInts(irefData, IREF_MAX, n);
	IREF_MAX = n;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    qlGrowSym
 * Description: Make the symbol table hold need symbols and the name pool needBytes bytes.
 * Parameter:   int need                              symbols needed
 *              int needBytes                         name pool bytes needed
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void qlGrowSym(int need, int needBytes)
{
	int n;
	int i;

	if (need > SYM_MAX) {
		n = qlNewCap(SYM_MAX, need, 4096);
		symName = qlGrowInts(symName, SYM_MAX, n);
		symValue = qlGrowInts(symValue, SYM_MAX, n);
		symType = qlGrowInts(symType, SYM_MAX, n);
		SYM_MAX = n;
	}
	if (needBytes > POOL_MAX) {
		n = qlNewCap(POOL_MAX, needBytes, 65536);
		symPool = realloc(symPool, n);
		if (symPool == 0)
			fatal("out of memory for a table", "");
		for (i = POOL_MAX; i < n; i++)
			symPool[i] = 0;
		POOL_MAX = n;
	}
}

/*---------------------------------------------------------------------------------------------------
 * Function:    qlGrowJt
 * Description: Make the jump table hold need entries.
 * Parameter:   int need                              entries needed
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void qlGrowJt(int need)
{
	int n;

	if (need <= JT_MAX)
		return;
	n = qlNewCap(JT_MAX, need, 256);
	jtSym = qlGrowInts(jtSym, JT_MAX, n);
	JT_MAX = n;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    qlGrowLibRof
 * Description: Make the library index hold need ROFs.
 * Parameter:   int need                              ROFs needed
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void qlGrowLibRof(int need)
{
	int n;

	if (need <= LIBROF_MAX)
		return;
	n = qlNewCap(LIBROF_MAX, need, 1024);
	libRofAt = qlGrowInts(libRofAt, LIBROF_MAX, n);
	LIBROF_MAX = n;
}

/* ---------------------------------------------------------------- Input */
/*---------------------------------------------------------------------------------------------------
 * Function:    inputByte
 * Description: Read one byte from the lazy ROF block table.
 * Parameter:   int at                                virtual input offset
 * Return:      int                                   byte value
 *---------------------------------------------------------------------------------------------------*/
static int inputByte(int at)
{
	int block;
	char *data;
	block = at >> QL_BLOCK_SHIFT;
	data = inBlocks[block];
	if (!data) return 0;
	return data[at & QL_BLOCK_MASK] & 255;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    inputSet
 * Description: Store one byte in the lazy ROF block table.
 * Parameter:   int at                                virtual input offset
 *              int value                             byte value
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void inputSet(int at, int value)
{
	int block;
	char *data;
	block = at >> QL_BLOCK_SHIFT;
	data = inBlocks[block];
	if (!data) {
		data = malloc(QL_BLOCK_SIZE);
		if (!data) fatal("out of memory for input blocks", "");
		inBlocks[block] = data;
	}
	data[at & QL_BLOCK_MASK] = value;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    inStrEq
 * Description: Compare a virtual input string with a contiguous string.
 * Parameter:   int at                                virtual input offset
 *              const char *s                         comparison string
 * Return:      int                                   1 if equal, otherwise 0
 *---------------------------------------------------------------------------------------------------*/
static int inStrEq(int at, const char *s)
{
	int i;
	i = 0;
	while (s[i] != 0) {
		if (inputByte(at + i) != (s[i] & 255)) return 0;
		i++;
	}
	return inputByte(at + i) == 0;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    inCopyStr
 * Description: Copy a virtual input string to a contiguous buffer.
 * Parameter:   int at                                virtual input offset
 *              char *dst                             destination
 *              int cap                               destination capacity
 * Return:      int                                   copied bytes excluding NUL
 *---------------------------------------------------------------------------------------------------*/
static int inCopyStr(int at, char *dst, int cap)
{
	int i;
	if (cap <= 0) return 0;
	for (i = 0; i < cap - 1; i++) {
		dst[i] = inputByte(at + i);
		if (!dst[i]) return i;
	}
	dst[i] = 0;
	return i;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    inputString
 * Description: Copy a NUL-terminated ROF name to a contiguous scratch buffer.
 * Parameter:   int at                                virtual input offset
 * Return:      const char*                           copied name
 *---------------------------------------------------------------------------------------------------*/
static const char *inputString(int at)
{
	inCopyStr(at, inputName, sizeof(inputName));
	return inputName;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    inputAppend
 * Description: Read the next input block into the virtual ROF input buffer.
 * Parameter:   char *fp                              input stream
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void inputAppend(char *fp)
{
	char chunk[QL_BLOCK_SIZE];
	int got, i;
	while (inLen < QL_IN) {
		int want;
		want = QL_IN - inLen;
		if (want > QL_BLOCK_SIZE) want = QL_BLOCK_SIZE;
		got = fread(chunk, 1, want, fp);
		if (got <= 0) return;
		for (i = 0; i < got; i++) inputSet(inLen + i, chunk[i]);
		inLen += got;
		if (got < want) return;
	}
	if (fread(chunk, 1, 1, fp) > 0) fatal("input buffer full (QL_IN)", "");
}

/*---------------------------------------------------------------------------------------------------
 * Function:    outputByte
 * Description: Read one byte from the lazy module output blocks.
 * Parameter:   int at                                output offset
 * Return:      int                                   byte value
 *---------------------------------------------------------------------------------------------------*/
static int outputByte(int at)
{
	int block;
	char *data;
	block = at >> QL_BLOCK_SHIFT;
	data = outBlocks[block];
	if (!data) return 0;
	return data[at & QL_BLOCK_MASK] & 255;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    outputSet
 * Description: Store one byte in the lazy module output blocks.
 * Parameter:   int at                                output offset
 *              int value                             byte value
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void outputSet(int at, int value)
{
	int block;
	char *data;
	block = at >> QL_BLOCK_SHIFT;
	data = outBlocks[block];
	if (!data) {
		data = malloc(QL_BLOCK_SIZE);
		if (!data) fatal("out of memory for output blocks", "");
		outBlocks[block] = data;
	}
	data[at & QL_BLOCK_MASK] = value;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    be16
 * Description: Read a big-endian 16-bit value from the input buffer.
 * Parameter:   int at                                offset in inBuf
 * Return:      int                                   value 0..65535
 *---------------------------------------------------------------------------------------------------*/
static int be16(int at)
{
	return ((inputByte(at) & 255) << 8) | (inputByte(at + 1) & 255);
}

/*---------------------------------------------------------------------------------------------------
 * Function:    be32
 * Description: Read a big-endian 32-bit value from the input buffer.
 * Parameter:   int at                                offset in inBuf
 * Return:      int                                   value
 *---------------------------------------------------------------------------------------------------*/
static int be32(int at)
{
	return ((inputByte(at) & 255) << 24) | ((inputByte(at + 1) & 255) << 16) |
	       ((inputByte(at + 2) & 255) << 8) | (inputByte(at + 3) & 255);
}

/* Skip a NUL-terminated name and return the following offset. */
/*---------------------------------------------------------------------------------------------------
 * Function:    skipName
 * Description: Skip a NUL-terminated name in the input buffer.
 * Parameter:   int at                                offset of the name in inBuf
 * Return:      int                                   offset behind the terminating NUL
 *---------------------------------------------------------------------------------------------------*/
static int skipName(int at)
{
	while (at < inLen && inputByte(at) != 0)
		at++;
	return at + 1;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    strEq
 * Description: Compare two NUL-terminated strings for equality.
 * Parameter:   const char* a                         first string
 *              const char* b                         second string
 * Return:      int                                   1 if equal, 0 otherwise
 *---------------------------------------------------------------------------------------------------*/
static int strEq(const char *a, const char *b)
{
	int i;

	i = 0;
	while (a[i] != 0 && a[i] == b[i])
		i++;
	return a[i] == b[i];
}

/*---------------------------------------------------------------------------------------------------
 * Function:    symAdd
 * Description: Append a symbol to the symbol table; the name is copied into the name pool.
 * Parameter:   const char* name                      symbol name
 *              int value                             symbol value
 *              int type                              ROF type word (0, 1, 2, 4 or 6)
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void symAdd(const char *name, int value, int type)
{
	int n;
	int i;

	n = strLen(name);
	qlGrowSym(symN + 1, symPoolTop + n + 2);
	symName[symN] = symPoolTop;
	for (i = 0; i <= n; i++)
		symPool[symPoolTop + i] = name[i];
	symPoolTop = symPoolTop + n + 1;
	symValue[symN] = value;
	symType[symN] = type;
	symN++;
}

/* Return -1 when unknown. The most recently registered definition wins so
   linker-defined symbols override library definitions with the same name. */
/*---------------------------------------------------------------------------------------------------
 * Function:    symFind
 * Description: Find a symbol by name; the most recently added definition wins.
 * Parameter:   const char* name                      symbol name
 * Return:      int                                   symbol index, -1 if unknown
 *---------------------------------------------------------------------------------------------------*/
static int symFind(const char *name)
{
	int i;

	for (i = symN - 1; i >= 0; i--) {
		if (strEq(&symPool[symName[i]], name))
			return i;
	}
	return -1;
}

/* The ROF header is 56 bytes and uses 32-bit counts, which is edition 9.1.
   Edition 9.0 used 16-bit counts and is not compatible with this parser. */
/*---------------------------------------------------------------------------------------------------
 * Function:    rofParse
 * Description: Parse the ROF at the given offset and record its header fields and section offsets
 *              as the next psect.
 * Parameter:   int at0                               offset of the ROF in inBuf
 * Return:      int                                   offset behind the ROF
 *---------------------------------------------------------------------------------------------------*/
static int rofParse(int at0)
{
	int at;
	int i;
	int k;
	int debugSize;

	qlGrowRof(rofN + 1);
	k = rofN;
	rofN++;

	if (at0 + 56 > inLen)
		fatal("input is too short for a ROF header", "");
	if ((inputByte(at0) & 255) != 0xDE || (inputByte(at0 + 1) & 255) != 0xAD ||
	    (inputByte(at0 + 2) & 255) != 0xFA || (inputByte(at0 + 3) & 255) != 0xCE)
		fatal("not a ROF file (sync is not $DEADFACE)", "");

	rFile[k] = curFile;
	rTyLan[k] = be16(at0 + 4);
	rAttRev[k] = be16(at0 + 6);
	if (be16(at0 + 8) != 0)
		fatal("the ROF is marked as faulty", "");
	rEdition[k] = be16(at0 + 18);
	rStat[k] = be32(at0 + 20);
	rIDat[k] = be32(at0 + 24);
	rCod[k] = be32(at0 + 28);
	rStk[k] = be32(at0 + 32);
	rEntry[k] = be32(at0 + 36);
	rTrap[k] = be32(at0 + 40);
	/* remotestatsiz: reserved remote data. It does not count against the
	   64 KiB limit and follows initialized data in the data area. The
	   remoteidatsiz field at offset 48 remains unsupported because qr68 does
	   not generate it. */
	rRem[k] = be32(at0 + 44);
	if (be32(at0 + 48) != 0)
		fatal("remote INITIALIZED data is not supported yet", "");
	debugSize = be32(at0 + 52);
	rDebugN[k] = debugSize;

	at = at0 + 56;
	rNameAt[k] = at;
	at = skipName(at);

	rGlobN[k] = be32(at);
	rGlobAt[k] = at + 4;
	at = rGlobAt[k];
	for (i = 0; i < rGlobN[k]; i++) {
		at = skipName(at);
		at = at + 6;               /* type word and value */
	}

	rCodeAt[k] = at;
	at = at + rCod[k];
	rIDataAt[k] = at;
	at = at + rIDat[k];

	rExtN[k] = be32(at);
	rExtAt[k] = at + 4;
	at = rExtAt[k];
	for (i = 0; i < rExtN[k]; i++) {
		at = skipName(at);
		at = at + 4 + be32(at) * 6;
	}

	rLocalN[k] = be32(at);
	rLocalAt[k] = at + 4;
	at = rLocalAt[k] + rLocalN[k] * 6;

	/* Four trailing longwords precede the optional compatible debug
	   section. QCC stores STABS type-2 source names and type-1 line
	   records there; the linker does not need them to resolve code/data refs. */
	at += 16;
	rDebugAt[k] = at;
	if (debugSize > 0) {
		if (at + debugSize > inLen) fatal("ROF debug section truncated", "");
		if ((inputByte(at) & 255) != 0 || (inputByte(at + 1) & 255) != 0 ||
		    (inputByte(at + 2) & 255) != 1 || (inputByte(at + 3) & 255) != 6)
			fatal("unknown ROF debug format", "");
	}
	return at + debugSize;
}

/* A library is simply a sequence of ROFs, not a special format. The length
   of one ROF is 56 + name + globals + code + initialized data + external
   references + local references + four trailing longwords. */
/* Sizes read while indexing a library. */

/* Skip the ROF at at and return the following offset. */
/*---------------------------------------------------------------------------------------------------
 * Function:    rofSkip
 * Description: Compute the end of the ROF at the given offset without recording it.
 * Parameter:   int at                                offset of the ROF in inBuf
 * Return:      int                                   offset behind the ROF
 *---------------------------------------------------------------------------------------------------*/
static int rofSkip(int at)
{
	int n;
	int i;
	int cods;
	int idat;
	int debugSize;

	debugSize = be32(at + 52);
	idat = be32(at + 24);
	cods = be32(at + 28);
	at = skipName(at + 56);
	n = be32(at);
	at = at + 4;
	for (i = 0; i < n; i++) {
		at = skipName(at);
		at = at + 6;
	}
	at = at + cods + idat;
	n = be32(at);
	at = at + 4;
	for (i = 0; i < n; i++) {
		at = skipName(at);
		at = at + 4 + be32(at) * 6;
	}
	n = be32(at);
	return at + 4 + n * 6 + 16 + debugSize;
}

/* Is a name referenced by an included ROF but not defined there? In that
   case the linker must fetch the defining module from a library. */
/*---------------------------------------------------------------------------------------------------
 * Function:    nameIsOpen
 * Description: Check whether a name is referenced by an included ROF but not defined by any of
 *              them.
 * Parameter:   const char* name                      symbol name
 * Return:      int                                   1 if unresolved, 0 otherwise
 *---------------------------------------------------------------------------------------------------*/
static int nameIsOpen(const char *name)
{
	int k;
	int i;
	int at;
	int gebraucht;

	gebraucht = 0;
	for (k = 0; k < rofN && !gebraucht; k++) {
		at = rExtAt[k];
		for (i = 0; i < rExtN[k]; i++) {
			if (inStrEq(at, name)) {
				gebraucht = 1;
				break;
			}
			at = skipName(at);
			at = at + 4 + be32(at) * 6;
		}
	}
	if (!gebraucht)
		return 0;
	for (k = 0; k < rofN; k++) {
		at = rGlobAt[k];
		for (i = 0; i < rGlobN[k]; i++) {
			if (inStrEq(at, name))
				return 0;
			at = skipName(at);
			at = at + 6;
		}
	}
	return 1;
}

/* Does the ROF at at define this name? Ignore equ symbols: they are already
   in the symbol table and must not pull a constant-only psect into the
   module. */
/*---------------------------------------------------------------------------------------------------
 * Function:    rofDefines
 * Description: Check whether the ROF at the given offset defines a non-equ global with this name.
 * Parameter:   int at                                offset of the ROF in inBuf
 *              const char* name                      symbol name
 * Return:      int                                   1 if defined, 0 otherwise
 *---------------------------------------------------------------------------------------------------*/
static int rofDefines(int at, const char *name)
{
	int n;
	int i;
	int t;

	at = skipName(at + 56);
	n = be32(at);
	at = at + 4;
	for (i = 0; i < n; i++) {
		int nameAt;

		nameAt = at;
		at = skipName(at);
		t = be16(at);
		at = at + 6;
		if (t != 6 && inStrEq(nameAt, name))
			return 1;
	}
	return 0;
}

/* Read and index a library. Linking happens later in libLink(), and only
   required modules are included. Keep the library in the same buffer as
   inputs so rofParse() can parse it without conversion. Register equ symbols
   immediately because constant-only libraries still provide needed values. */
/*---------------------------------------------------------------------------------------------------
 * Function:    libScan
 * Description: Append a library file to the input buffer, index its ROFs and register its equ
 *              symbols.
 * Parameter:   const char* path                      library file
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void libScan(const char *path)
{
	char *fp;
	int at;
	int n;
	int i;
	int got;

	fp = fopen(path, "rb");
	if (fp == 0)
		fatal("cannot read library: ", path);
	at = inLen;
	inputAppend(fp);
	fclose(fp);
	got = inLen - at;
	if (got <= 0) {
		/* Distinguish an actually empty file from a full input buffer where
		   fread cannot read any additional bytes. */
		if (inLen >= QL_IN)
			fatal("input buffer full (QL_IN): ", path);
		fatal("library is empty: ", path);
	}

	while (at + 56 <= inLen) {
		if ((inputByte(at) & 255) != 0xDE || (inputByte(at + 1) & 255) != 0xAD ||
		    (inputByte(at + 2) & 255) != 0xFA || (inputByte(at + 3) & 255) != 0xCE)
			fatal("no ROF sync found in library: ", path);
		qlGrowLibRof(libRofN + 1);
		libRofAt[libRofN] = at;
		libRofN++;

		n = be32(skipName(at + 56));
		i = skipName(at + 56) + 4;
		while (n > 0) {
			int nameAt;
			int t;
			int v;

			nameAt = i;
			i = skipName(i);
			t = be16(i);
			v = be32(i + 2);
			i = i + 6;
			if (t == 6)
				symAdd(inputString(nameAt), v, t);
			n--;
		}
		at = rofSkip(at);
	}
}

/* Library search is demand-driven, not library-order driven. The open
   references are processed in order, and for each one the module that
   defines it is pulled in. Example: for a library ordered (qprintf,
   printf_p, qiob, qsys), _initarg from the startup code pulls in qiob,
   whose _os_exit pulls in qsys; then printf from the program pulls in
   qprintf, whose tc_printf_a pulls in printf_p. The resulting module order
   is qiob, qsys, qprintf, printf_p.
   Linking in library order would produce the same size but different
   addresses and therefore a different module. Library order still decides
   which module is found, not the order in which selected modules are laid out. */
/*---------------------------------------------------------------------------------------------------
 * Function:    libLink
 * Description: Include library modules on demand until no open reference can be resolved from a
 *              library.
 * Parameter:   none
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void libLink(void)
{
	int fortschritt;
	int k;
	int i;
	int j;
	int at;

	fortschritt = 1;
	while (fortschritt) {
		fortschritt = 0;
		/* Find the first unresolved name in included-ROF order and then in
		   reference order within each ROF. */
		for (k = 0; k < rofN && !fortschritt; k++) {
			at = rExtAt[k];
			for (i = 0; i < rExtN[k]; i++) {
				int nameAt;

				nameAt = at;
				at = skipName(at);
				at = at + 4 + be32(at) * 6;
				if (!nameIsOpen(inputString(nameAt)))
					continue;
				for (j = 0; j < libRofN; j++) {
					if (rofDefines(libRofAt[j], inputString(nameAt))) {
						rofParse(libRofAt[j]);
						fortschritt = 1;
						break;
					}
				}
				if (fortschritt)
					break;
			}
		}
	}
}

/* -------------------------------------------------------------- Output */
/*---------------------------------------------------------------------------------------------------
 * Function:    put8
 * Description: Append one byte to the output buffer.
 * Parameter:   int v                                 byte value
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void put8(int v)
{
	if (outLen >= QL_OUT)
		fatal("output buffer full (QL_OUT)", "");
	outputSet((outLen), (v & 255));
	outLen++;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    put16
 * Description: Append a big-endian 16-bit value to the output buffer.
 * Parameter:   int v                                 value
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void put16(int v)
{
	put8(v >> 8);
	put8(v);
}

/* Pad with zero bytes up to the next alignment boundary. */
/*---------------------------------------------------------------------------------------------------
 * Function:    alignTo
 * Description: Pad the output with zero bytes up to the next multiple of n.
 * Parameter:   int n                                 alignment
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void alignTo(int n)
{
	while ((outLen % n) != 0)
		put8(0);
}

/* Round up to the next multiple of n. */
/*---------------------------------------------------------------------------------------------------
 * Function:    alignUp
 * Description: Round a value up to the next multiple of n.
 * Parameter:   int v                                 value
 *              int n                                 alignment
 * Return:      int                                   rounded value
 *---------------------------------------------------------------------------------------------------*/
static int alignUp(int v, int n)
{
	while ((v % n) != 0)
		v++;
	return v;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    put32
 * Description: Append a big-endian 32-bit value to the output buffer.
 * Parameter:   int v                                 value
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void put32(int v)
{
	put8(v >> 24);
	put8(v >> 16);
	put8(v >> 8);
	put8(v);
}

/*---------------------------------------------------------------------------------------------------
 * Function:    patch32
 * Description: Overwrite a big-endian 32-bit value in the output buffer.
 * Parameter:   int at                                offset in outBuf
 *              int v                                 value
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void patch32(int at, int v)
{
	outputSet((at), ((v >> 24) & 255));
	outputSet((at + 1), ((v >> 16) & 255));
	outputSet((at + 2), ((v >> 8) & 255));
	outputSet((at + 3), (v & 255));
}

/* Header parity: one's complement of the XOR of all header words from $00
   through $2d, as required by the module format. */
/*---------------------------------------------------------------------------------------------------
 * Function:    headerParity
 * Description: Compute the module header parity word over the bytes $00..$2d.
 * Parameter:   none
 * Return:      int                                   parity word
 *---------------------------------------------------------------------------------------------------*/
static int headerParity(void)
{
	int p;
	int o;

	p = 0;
	for (o = 0; o < 0x2E; o = o + 2)
		p = p ^ (((outputByte(o) & 255) << 8) | (outputByte(o + 1) & 255));
	return (~p) & 0xFFFF;
}

/* 24-bit CRC with polynomial $800063 and initial value $FFFFFF. Store the
   complement of the result over the module excluding the three CRC bytes.
   Verifying the complete module including CRC yields the expected residue
   $800FE3. */
/*---------------------------------------------------------------------------------------------------
 * Function:    moduleCrc
 * Description: Compute the 24-bit module CRC over the first len output bytes.
 * Parameter:   int len                               number of bytes
 * Return:      int                                   complemented CRC
 *---------------------------------------------------------------------------------------------------*/
static int moduleCrc(int len)
{
	int crc;
	int i;
	int k;

	crc = 0xFFFFFF;
	for (i = 0; i < len; i++) {
		crc = crc ^ ((outputByte(i) & 255) << 16);
		for (k = 0; k < 8; k++) {
			if (crc & 0x800000)
				crc = ((crc << 1) ^ 0x800063) & 0xFFFFFF;
			else
				crc = (crc << 1) & 0xFFFFFF;
		}
	}
	return crc ^ 0xFFFFFF;
}

/* Emit one pointer list of the IRefs section: groups of
   <msw><count><lsw...>, terminated by a group with count 0.

   The order is NOT sorted but reverse encounter order: the native linker
   convention is to PREPEND each new entry. The ROF delivers its local
   references in descending offset order, so with a single psect the result
   merely looks ascending; a second psect shows the real rule. Example: two
   psects with one code pointer each at data offset $10 (root) and $18
   (second) give the list $18, $10. Entries are prepended while collecting,
   so the list is already in the right order here. */
/*---------------------------------------------------------------------------------------------------
 * Function:    putIrefList
 * Description: Write one IRefs pointer list as msw/count/lsw groups with a terminating zero group.
 * Parameter:   int* offs                             list of data offsets
 *              int n                                 number of entries
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void putIrefList(int *offs, int n)
{
	int i;
	int j;
	int msw;

	i = 0;
	while (i < n) {
		msw = (offs[i] >> 16) & 0xFFFF;
		j = i;
		while (j < n && ((offs[j] >> 16) & 0xFFFF) == msw)
			j++;
		put16(msw);
		put16(j - i);
		while (i < j) {
			put16(offs[i] & 0xFFFF);
			i++;
		}
	}
	put16(0);
	put16(0);
}

/* Prepend an entry; see putIrefList(). */
/*---------------------------------------------------------------------------------------------------
 * Function:    irefAdd
 * Description: Prepend an entry to a pointer list.
 * Parameter:   int data                              0 = code pointer list, 1 = data pointer list
 *              int value                             data offset to add
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void irefAdd(int data, int value)
{
	int *offs;
	int n;
	int i;

	qlGrowIref((data ? irefDataN : irefCodeN) + 1);
	if (data) {
		offs = irefData;
		n = irefDataN;
		irefDataN = n + 1;
	} else {
		offs = irefCode;
		n = irefCodeN;
		irefCodeN = n + 1;
	}
	for (i = n; i > 0; i--)
		offs[i] = offs[i - 1];
	offs[0] = value;
}

/* Resolve local references of one psect. Add the target-section base to the
   value at each reference site, and add each data longword to the appropriate
   pointer list so the loader can adjust it again at load time.

   Type word as in qr68 (fully documented there):
     Bit 5     the reference is LOCATED in code (otherwise in data)
     Bit 3..4  size: 01 = 1, 10 = 2, 11 = 4 bytes
     Bit 2     the TARGET is code; otherwise bits 0..1 select the data section
     Bit 6/7   subtract / relative */
/* Do not guard the intermediate field width. An expression such as
   "move.b A-B+C(a1),d0" with large symbol values A and B produces THREE
   references to the SAME byte displacement. ql68 applies them one after
   the other and truncates to the field width each time. Nothing is lost:
   this is arithmetic modulo 256, and (a-b+c) mod 256 comes out right no
   matter where it is truncated. The native linker convention is the same
   and reports nothing. A guard on the INTERMEDIATE value fires wrongly
   here: A alone may exceed the field (e.g. $1005c), and only the
   subtraction of B turns it into a small displacement. The final value of
   a field is known only after ALL references to it have been applied; a
   single reference is no place for a range check.

   A local reference is never redirected through the jump table; -a applies
   to external references only (see farCall). */
/*---------------------------------------------------------------------------------------------------
 * Function:    applyLocalRefs
 * Description: Resolve the local references of one psect in the output buffer and collect loader
 *              pointers.
 * Parameter:   int k                                 psect index
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void applyLocalRefs(int k)
{
	int i;
	int at;
	int type;
	int offs;
	int size;
	int inCode;
	int toCode;
	int base;
	int here;
	int v;

	for (i = 0; i < rLocalN[k]; i++) {
		at = rLocalAt[k] + i * 6;
		type = be16(at);
		offs = be32(at + 2);
		if (type & 0x0080)
			fatal("relative local reference is not supported yet", "");
		size = (type >> 3) & 3;
		if (size < 1 || size > 3)
			fatal("reference without a supported size", "");
		inCode = (type >> 5) & 1;
		toCode = (type >> 2) & 1;
		if (toCode)
			base = bCode[k];
		else if (type & 1)
			base = bInit[k];       /* Initialized data. */
		else if (type & 2)
			base = bRemote[k];     /* Reserved remote data. */
		else
			base = bUninit[k];     /* Reserved data. */
		/* Bit 6: subtract the value. This forms the difference of two
		   symbols in one expression: "A-B+C(a1)" yields three references
		   to the same offset, one of them with this bit. */
		if (type & 0x0040)
			base = -base;
		/* Access to local data uses a6, and a6 does NOT point to the start
		   of the data area but $8000 beyond it, so a 16-bit displacement
		   reaches +-32K. Example: "move.l ptr(a6),d1" with ptr at data
		   offset $000c becomes $800c. A 32-bit pointer IN the data stays
		   unbiased. */
		if (inCode && !toCode && (size == 2 || size == 3))
			base = base + dataBias;
		if (inCode && toCode)
			base = base + rawCodeBias;
		if (inCode)
			here = bCode[k] + offs;
		else
			here = bIDataMod[k] + offs;
		if (size == 1) {
			v = outputByte(here) & 255;
			outputSet((here), ((v + base) & 255));
		} else if (size == 2) {
			v = ((outputByte(here) & 255) << 8) | (outputByte(here + 1) & 255);
			v = v + base;
			outputSet((here), ((v >> 8) & 255));
			outputSet((here + 1), (v & 255));
		} else {
			v = ((outputByte(here) & 255) << 24) |
			    ((outputByte(here + 1) & 255) << 16) |
			    ((outputByte(here + 2) & 255) << 8) |
			    (outputByte(here + 3) & 255);
			patch32(here, v + base);
		}
		/* Only a data longword is a pointer that the loader must adjust again.
		   A shorter field, such as a 16-bit code displacement, is final here. */
		if (!inCode && size == 3 && !(type & 0x0040)) {
			if (toCode)
				irefAdd(0, bInit[k] + offs);
			else
				irefAdd(1, bInit[k] + offs);
		}
	}
}

/* Resolve a symbol value. Absolute equ symbols are used as-is; code and data
   symbols are stored with their psect base. */
/*---------------------------------------------------------------------------------------------------
 * Function:    symResolve
 * Description: Return the value of a symbol as used for reference resolution.
 * Parameter:   int si                                symbol index
 * Return:      int                                   symbol value
 *---------------------------------------------------------------------------------------------------*/
static int symResolve(int si)
{
	return symValue[si];
}

/* Fill the entries with "jmp $xxxxxxxx" for the resolved symbol. Both -a
   forms share one entry: the branch uses the JMP, while the address access
   reads the field behind it (see farCall). */
/*---------------------------------------------------------------------------------------------------
 * Function:    putJumpTable
 * Description: Write the jump-table entries and register their target addresses in the pointer
 *              lists.
 * Parameter:   none
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void putJumpTable(void)
{
	int i;

	for (i = 0; i < jtN; i++) {
		outputSet((jtAt + i * 6), (0x4e));
		outputSet((jtAt + i * 6 + 1), (0xf9));
		patch32(jtAt + i * 6 + 2, symResolve(jtSym[i]));
		/* The target address is in DATA and must be adjusted by the loader as
		   a code or data pointer, depending on its target type. */
		if (symType[jtSym[i]] == 4)
			irefAdd(0, jtBase + i * 6 + 2);
		else
			irefAdd(1, jtBase + i * 6 + 2);
	}
}

/* Handle a call that no longer fits its word. Without -a, abort as the
   native linker convention requires, instead of emitting an invalid
   displacement. With -a, assign the symbol a jump-table entry and rewrite
   the call. */
/*---------------------------------------------------------------------------------------------------
 * Function:    farCall
 * Description: Redirect a PC-relative reference that does not fit its word through the jump table
 *              (-a).
 * Parameter:   int si                                symbol index
 *              int here                              output offset of the displacement
 *              const char* name                      symbol name for messages
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void farCall(int si, int here, const char *name)
{
	int e;
	int op;
	int disp;
	int reg;

	if (!optJumpTab)
		fatal("reference too far for a word, this requires -a: ",
		      name);
	e = jtFind(si);
	if (e < 0) {
		qlGrowJt(jtN + 1);
		e = jtN;
		jtSym[jtN] = si;
		jtN++;
	}
	if (jtPlan)
		return;

	/* Two forms share ROF type word $00b0 (code, two bytes, relative).
	   Distinguish them by opcode:

	     bsr.w target      $6100  ->  jsr d16(a6)         $4eae
	     lea d16(pc),An    $41fa  ->  movea.l d16(a6),An  $206e | reg<<9

	   Both forms use the same table entry ("jmp $xxxxxxxx"), but their
	   displacements point differently: the jump targets the entry start and
	   executes the jmp, while the address form loads the field at entry + 2.

	   Example from linking qr68 against qclib: six references to
	   tc_extcall_tmp all became "movea.l $8282(a6),a0", while the entry
	   itself was at $8280. */
	op = ((outputByte(here - 2) & 255) << 8) | (outputByte(here - 1) & 255);
	if (op == 0x6100) {
		outputSet((here - 2), (0x4E));
		outputSet((here - 1), (0xAE));
		disp = jtBase + e * 6;
	} else if ((op & 0xF1FF) == 0x41FA) {
		reg = (op >> 9) & 7;
		op = 0x206E | (reg << 9);
		outputSet((here - 2), ((op >> 8) & 255));
		outputSet((here - 1), (op & 255));
		disp = jtBase + e * 6 + 2;
	} else {
		/* -a is defined only for distant BSRs and LEAs. Other forms are
		   not supported, so abort instead of writing a doubtful encoding. */
		fatal("-a supports only bsr.w and lea d16(pc): ", name);
		return;
	}
	disp = disp + 0x8000;             /* data distance including the a6 bias */
	outputSet((here), ((disp >> 8) & 255));
	outputSet((here + 1), (disp & 255));
}

/* Resolve external references of one psect. Add the symbol value to the
   reference site; the assembler has already emitted the constant expression
   part. If bit 7 is set, the reference is relative to its site. */
/*---------------------------------------------------------------------------------------------------
 * Function:    applyExtRefs
 * Description: Resolve the external references of one psect in the output buffer and collect loader
 *              pointers.
 * Parameter:   int k                                 psect index
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void applyExtRefs(int k)
{
	int i;
	int j;
	int at;
	int nameAt;
	int nrefs;
	int si;
	int type;
	int offs;
	int size;
	int inCode;
	int here;
	int v;
	int val;
	int rel;

	at = rExtAt[k];
	for (i = 0; i < rExtN[k]; i++) {
		nameAt = at;
		at = skipName(at);
		nrefs = be32(at);
		at = at + 4;
		si = symFind(inputString(nameAt));
		if (si < 0)
			fatal("unresolved name: ", inputString(nameAt));
		for (j = 0; j < nrefs; j++) {
			type = be16(at);
			offs = be32(at + 2);
			at = at + 6;
			rel = (type >> 7) & 1;
			size = (type >> 3) & 3;
			inCode = (type >> 5) & 1;
			if (inCode)
				here = bCode[k] + offs;
			else
				here = bIDataMod[k] + offs;
			val = symResolve(si);
			if (inCode && symType[si] == 4)
				val = val + rawCodeBias;
			else if (inCode && symType[si] != 6 &&
				 (size == 2 || size == 3))
				val = val + dataBias;
			/* Bit 6: subtract, i.e. add the negative of the symbol's
			   value. */
			if (type & 0x0040)
				val = -val;
			if (rel)
				val = val - here;
			if (size == 1) {
				v = outputByte(here) & 255;
				outputSet((here), ((v + val) & 255));
			} else if (size == 2) {
				v = ((outputByte(here) & 255) << 8) | (outputByte(here + 1) & 255);
				v = v + val;
				/* A PC-relative code reference that no longer fits in the
				   word is the case handled by -a. Check only after all
				   contributions have been added; an intermediate check is wrong. */
				if (rel && inCode && (v < -32768 || v > 32767)) {
					farCall(si, here, inputString(nameAt));
					continue;
				}
				outputSet((here), ((v >> 8) & 255));
				outputSet((here + 1), (v & 255));
			} else if (size == 3) {
				v = ((outputByte(here) & 255) << 24) |
				    ((outputByte(here + 1) & 255) << 16) |
				    ((outputByte(here + 2) & 255) << 8) |
				    (outputByte(here + 3) & 255);
				patch32(here, v + val);
				/* A data longword pointing to code or data needs another loader
				   adjustment; an absolute equ symbol does not. */
				if (!inCode && symType[si] != 6 && !(type & 0x0040)) {
					if (symType[si] == 4)
						irefAdd(0, bInit[k] + offs);
					else
						irefAdd(1, bInit[k] + offs);
				}
			} else {
				fatal("external reference without a supported size: ", inputString(nameAt));
			}
		}
	}
}

/* Register all psect globals with their section base. Type words follow the
   ROF object format: 0 uninitialized data, 1 initialized data, 2 remote
   data, 4 code and 6 equ. Unsupported types are rejected. */
/*---------------------------------------------------------------------------------------------------
 * Function:    addGlobals
 * Description: Register all globals of one psect in the symbol table with their section base.
 * Parameter:   int k                                 psect index
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void addGlobals(int k)
{
	int at;
	int i;
	int nameAt;
	int t;
	int v;

	at = rGlobAt[k];
	for (i = 0; i < rGlobN[k]; i++) {
		nameAt = at;
		at = skipName(at);
		t = be16(at);
		v = be32(at + 2);
		at = at + 6;
		if (t == 4)
			symAdd(inputString(nameAt), bCode[k] + v, t);
		else if (t == 1)
			symAdd(inputString(nameAt), bInit[k] + v, t);
		else if (t == 0)
			symAdd(inputString(nameAt), bUninit[k] + v, t);
		else if (t == 2)
			symAdd(inputString(nameAt), bRemote[k] + v, t);
		else if (t == 6)
			symAdd(inputString(nameAt), v, t);
		else
			fatal("global with unsupported type word: ", inputString(nameAt));
	}
}

/*---------------------------------------------------------------------------------------------------
 * Function:    emit
 * Description: Lay out all psects and write the complete module (or raw image) into the output
 *              buffer.
 * Parameter:   none
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void emit(void)
{
	int isDesc;
	int isDrvr;
	int isTrap;
	int nameAt;
	int idataAt;
	int irefAt;
	int totalUninit;
	int totalInit;
	int totalRemote;
	int i;
	int k;
	int n;
	int crc;

	/* Module layout by kind:
	     descriptor  mod_dev    -- no fixed extension at all
	     driver      mod_driver -- only _mexec/_mexcpt/_mdata (12 bytes)
	     otherwise   mod_exec   -- 24 bytes with stack, IData, IRefs
	   For descriptors and drivers the ROF CODE supplies the rest of the
	   extension, and there is neither an IData nor an IRefs section; the
	   structures have no such fields. The name is placed AFTER the code
	   there, and before the code for mod_exec.
	   Example driver: _mexec = $3c points to the routine table, which is
	   the first 14 code bytes; _mdata = $114 is the 276 bytes of ds; the
	   name is at $664 = $3c + 1576. */
	/* Header extension size depends on the LANGUAGE, not the type:

	     Language 0  no extension, code at $30, name after code
	     Other       12-byte _mexec/_mexcpt/_mdata extension, code at $3c
	     Type 1      mod_exec with 24-byte extension, name before code,
	     Type 11     (trap library) the same extension, but the name AFTER
	                 the code: the code starts at $48 with the two entry
	                 longwords "dc.l init, term" of the library,
	                 followed by IData and IRefs sections

	   A type-only rule would be wrong: type 12 occurs in both forms
	   depending on the language. */
	i = (rTyLan[rofRoot] >> 8) & 255;
	isDesc = (rTyLan[rofRoot] & 255) == 0;
	isTrap = !isDesc && i == 11;
	isDrvr = !isDesc && i != 1 && !isTrap;
	dataBias = 0;
	rawCodeBias = 0;
	if (!isDesc && !isDrvr)
		dataBias = -0x8000;

	/* --- Lay out data: reserved data first, then initialized data, psect by
	   psect in command-line order. */
	/* With -b=<n>, each psect block gets its own boundary in the data area,
	   not in the file offset. Without -b, optAlign is 1 and alignUp is a no-op. */
	totalUninit = 0;
	for (k = 0; k < rofN; k++) {
		bUninit[k] = totalUninit;
		totalUninit = totalUninit + alignUp(rStat[k], optAlign);
	}
	totalInit = 0;
	for (k = 0; k < rofN; k++) {
		bInit[k] = totalUninit + totalInit;
		totalInit = totalInit + alignUp(rIDat[k], optAlign);
	}
	/* The jump table is placed at the END of initialized data and ends at
	   M$Data. During the counting pass jtN is still zero; this is harmless
	   because the table is in data and does not move code. */
	jtBase = totalUninit + totalInit;
	totalInit = totalInit + jtN * 6;

	/* --- REMOTE DATA, after all other data ----------------------------
	   Example: one psect with 8000 bytes non-remote, 8 bytes initialized
	   and 70000 bytes remote data:
	     blk  (non-remote)   -> data offset     0
	     iblk (initialized)  -> data offset  8000
	     rblk (remote)       -> data offset  8008
	     M$Mem = 78008
	   The order is therefore: non-remote uninitialized, initialized,
	   remote. The data area is the same as without remote; "remote" only
	   disables the 64 KB check and moves the remote data out of the 16-bit
	   window.

	   THE JUMP TABLE STAYS AT THE END OF THE INITIALIZED DATA, also with
	   remote data (two entries: with remote at data offsets 4 and 10
	   directly behind 4 bytes of initialized data, without remote at 8004
	   and 8010). That is why this block comes AFTER the table size. In the
	   counting pass jtN is still 0 and the remote bases are too low; this
	   is harmless because only the second pass writes, and jtN is final
	   then. */
	totalRemote = 0;
	for (k = 0; k < rofN; k++) {
		bRemote[k] = totalUninit + totalInit + totalRemote;
		totalRemote = totalRemote + alignUp(rRem[k], optAlign);
	}

	/* --- 64 KiB LIMIT FOR NON-REMOTE DATA ------------------------------
	   A non-remote vsect is addressed via "d16(a6)". With the $8000 bias a
	   16-bit displacement covers exactly the offsets 0..65535 (0 becomes
	   -$8000, 65535 becomes $7fff), which is why the limit is 64 KB and
	   not 32 KB.

	   Boundary cases:
	     65536 bytes -> module, 65540 bytes -> abort
	     65000 + 400 initialized -> module
	     65400 + 400 initialized -> abort
	   So the SUM of reserved and initialized data counts, and values less
	   than or equal to 65536 are allowed. The jump table resides in
	   initialized data and counts toward the limit, so check after sizing it.
	   The limit also applies to -r= and is independent of -M=.

	   This check prevents a module with a valid-looking header but unreachable
	   data references.

	   Remote data is exempt from the limit; it lies outside the 16-bit
	   window, so this check covers only non-remote data. */
	if (totalUninit + totalInit > 65536)
		fatal("more than 64 KiB non-remote data -- d16(a6) cannot reach it", "");

	/* --- Raw binary output: no header, name or CRC. Code starts at the file
	   beginning, followed by IData and IRefs. The $8000 data bias is omitted;
	   in this mode the startup code sets up the data pointer, including any
	   bias, itself. */
	if (optRawOn) {
		dataBias = 0;
		rawCodeBias = (int)optRaw;
		for (k = 0; k < rofN; k++) {
			alignTo(optAlign);
			bCode[k] = outLen;
			for (i = 0; i < rCod[k]; i++)
				put8(inputByte(rCodeAt[k] + i));
		}
		alignTo(optAlign);
		idataAt = outLen;
		put32(totalUninit);
		put32(totalInit);
		for (k = 0; k < rofN; k++) {
			bIDataMod[k] = outLen;
			for (i = 0; i < rIDat[k]; i++)
				put8(inputByte(rIDataAt[k] + i));
			for (i = rIDat[k]; i < alignUp(rIDat[k], optAlign); i++)
				put8(0);
		}
		for (k = 0; k < rofN; k++)
			addGlobals(k);
		symAdd("bname", 0, 6);
		symAdd("_bname", 0, 6);
		symAdd("btext", 0, 6);
		symAdd("_btext", 0, 6);
		symAdd("etext", idataAt, 6);
		symAdd("_bidata", idataAt, 6);
		/* Type 0 (data), not 6 (equ): "end" denotes the data-area end and
		   receives the a6 bias like every other data reference. */
		/* "end" denotes the end of the entire data area, including remote data. */
		symAdd("end", totalUninit + totalInit + totalRemote, 0);
		symAdd("_enddata", totalUninit + totalInit + totalRemote, 0);
		for (k = 0; k < rofN; k++) {
			applyLocalRefs(k);
			applyExtRefs(k);
		}
		irefAt = outLen;
		putIrefList(irefCode, irefCodeN);
		putIrefList(irefData, irefDataN);
		symAdd("edata", irefAt, 6);
		symAdd("_birefs", irefAt, 6);
		/* If exactly one list is empty, the native raw format has four
		   additional zero bytes. This applies only to raw output; regular
		   modules are padded to an even total length instead. */
		if ((irefCodeN == 0) != (irefDataN == 0))
			put32(0);
		return;
	}

	/* --- Header. Size fields are patched after layout. ------------------ */
	put16(0x4AFC);                 /* M$ID    */
	put16(1);                      /* M$SysRev */
	put32(0);                      /* M$Size, patched later. */
	put32(optOwner);               /* M$Owner */
	put32(0);                      /* M$Name, patched later. */
	put16(optAccess);              /* M$Accs  */
	put16(rTyLan[rofRoot]);
	n = rAttRev[rofRoot];
	if (optSticky)
		n = n | 0x4000;
	if (optRevision >= 0)
		n = (n & 0xFF00) | (optRevision & 255);
	put16(n);
	if (optEdition >= 0)
		put16(optEdition);
	else
		put16(rEdition[rofRoot]);
	put32(0);                      /* M$Usage  */
	put32(0);                      /* M$Symbol */
	put16(0);                      /* M$Ident  */
	for (i = 0; i < 6; i++)
		put8(0);                   /* Reserve  */
	put32(0);                      /* M$HdExt  */
	put16(0);                      /* M$HdExtSz */
	put16(0);                      /* M$Parity, patched later. */
	if (isDrvr) {
		put32(0);              /* _mexec, patched later. */
		put32(0);              /* _mexcpt, patched later if present. */
		put32(totalUninit + totalInit + totalRemote);   /* _mdata */
	} else if (!isDesc) {
		put32(0);              /* M$Exec, patched later. */
		/* M$Excpt, patched later. If the seventh psect parameter is absent,
		   the ROF records utrap = -1 and the field stays zero. Otherwise use
		   the same calculation as M$Exec: code base + utrap. */
		put32(0);
		put32(totalUninit + totalInit + totalRemote);   /* M$Data  */
		put32(rStk[rofRoot] + optStackAdd);      /* M$Stack */
		put32(0);                         /* M$IData, patched later. */
		put32(0);                         /* M$IRefs, patched later. */
	}

	/* A DEVICE descriptor (type 15) has no mod_exec extension: its ROF code
	   IS the header extension and directly follows the common header at
	   $30; after it come only the name and the CRC, with neither an IData
	   nor an IRefs section. */
	if (isDesc || isDrvr) {
		if (totalInit != 0)
			fatal("this module type has no initialized data (-i is not supported)", "");
		/* Multiple psects are allowed here too, e.g. a generic tick part
		   plus a port-specific part of a clock module. The code follows the
		   command-line order, as for mod_exec. */
		for (k = 0; k < rofN; k++) {
			bCode[k] = outLen;
			bIDataMod[k] = 0;
			for (i = 0; i < rCod[k]; i++)
				put8(inputByte(rCodeAt[k] + i));
		}
		nameAt = outLen;
		n = strLen(modName);
		for (i = 0; i < n; i++)
			put8(modName[i]);
		put8(0);
		if ((outLen % 2) != 0)
			put8(0);
		for (k = 0; k < rofN; k++)
			addGlobals(k);
		symAdd("bname", nameAt, 6);
		symAdd("_bname", nameAt, 6);
		symAdd("btext", 0, 6);
		symAdd("_btext", 0, 6);
		symAdd("etext", outLen, 6);
		symAdd("_etext", outLen, 6);
		for (k = 0; k < rofN; k++) {
			applyLocalRefs(k);
			applyExtRefs(k);
		}
		if (irefCodeN != 0 || irefDataN != 0)
			fatal("a descriptor with data pointers is not supported yet", "");
		if (((outLen + 3) % 2) != 0)
			put8(0);
		patch32(0x0C, nameAt);
		if (isDrvr) {
			patch32(0x30, bCode[rofRoot] + rEntry[rofRoot]);
			if (rTrap[rofRoot] != -1)
				patch32(0x34, bCode[rofRoot] + rTrap[rofRoot]);
		}
		patch32(0x04, outLen + 3);
		outputSet((0x2E), ((headerParity() >> 8) & 255));
		outputSet((0x2F), (headerParity() & 255));
		crc = moduleCrc(outLen);
		put8(crc >> 16);
		put8(crc >> 8);
		put8(crc);
		return;
	}

	/* --- Name, padded to an even offset (a trap library: after the code) -- */
	if (!isTrap) {
		nameAt = outLen;
		n = strLen(modName);
		for (i = 0; i < n; i++)
			put8(modName[i]);
		put8(0);
		if ((outLen % 2) != 0)
			put8(0);
	}

	/* --- Code for all psects, in command-line order -------------------- */
	alignTo(optXAlign);
	for (k = 0; k < rofN; k++) {
		alignTo(optAlign);
		bCode[k] = outLen;
		for (i = 0; i < rCod[k]; i++)
			put8(inputByte(rCodeAt[k] + i));
	}
	if (isTrap) {
		nameAt = outLen;
		n = strLen(modName);
		for (i = 0; i < n; i++)
			put8(modName[i]);
		put8(0);
		if ((outLen % 2) != 0)
			put8(0);
	}

	/* --- Initialized data: <offset><count><bytes> --------------------- */
	alignTo(optAlign);
	idataAt = outLen;
	put32(totalUninit);
	put32(totalInit);
	for (k = 0; k < rofN; k++) {
		bIDataMod[k] = outLen;
		for (i = 0; i < rIDat[k]; i++)
			put8(inputByte(rIDataAt[k] + i));
		for (i = rIDat[k]; i < alignUp(rIDat[k], optAlign); i++)
			put8(0);
	}
	/* Reserve space for the jump table; fill it after references have been
	   resolved and target values are known. */
	jtAt = outLen;
	for (i = 0; i < jtN * 6; i++)
		put8(0);

	/* All section bases are known now. */
	for (k = 0; k < rofN; k++)
		addGlobals(k);

	/* Symbols created by the linker itself. Add them AFTER libraries and
	   globals so they override definitions with the same name. */
	symAdd("bname", nameAt, 6);
	symAdd("_bname", nameAt, 6);
	symAdd("btext", 0, 6);
	symAdd("_btext", 0, 6);
	symAdd("etext", outLen, 6);
	symAdd("_etext", outLen, 6);
	/* Type 0 (data), not 6 (equ): "end" denotes the end of the data area and
	 * therefore receives the a6 bias like every other data reference: data
	 * offset $250 becomes $ffff8250 in code. */
	symAdd("end", totalUninit + totalInit + totalRemote, 0);
	symAdd("_enddata", totalUninit + totalInit + totalRemote, 0);

	for (k = 0; k < rofN; k++) {
		applyLocalRefs(k);
		applyExtRefs(k);
	}

	/* --- Pointer lists -------------------------------------------------- */
	irefAt = outLen;
	putJumpTable();
	putIrefList(irefCode, irefCodeN);
	putIrefList(irefData, irefDataN);

	/* --- Pad to an even total size, then append the CRC. ---------------- */
	if (((outLen + 3) % 2) != 0)
		put8(0);

	patch32(0x0C, nameAt);
	patch32(0x30, bCode[rofRoot] + rEntry[rofRoot]);
	if (rTrap[rofRoot] != -1)
		patch32(0x34, bCode[rofRoot] + rTrap[rofRoot]);
	patch32(0x40, idataAt);
	patch32(0x44, irefAt);
	patch32(0x04, outLen + 3);

	outputSet((0x2E), ((headerParity() >> 8) & 255));
	outputSet((0x2F), (headerParity() & 255));

	crc = moduleCrc(outLen);
	put8(crc >> 16);
	put8(crc >> 8);
	put8(crc);
}

/* Write the Q9-Flux sidecar map. STABS source-name records (type 2) select
   the current filename; type-1 records carry code offset and line/column. */
/*---------------------------------------------------------------------------------------------------
 * Function:    writeLineMap
 * Description: Write the <module>.lines source line map from the STABS line records of all psects.
 * Parameter:   const char* outPath                   output module path
 *              int requested                         1 if -g was given
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void writeLinkMap(const char *mapPath, const char *outPath);
static void writeLineMap(const char *outPath, int requested)
{
	int k, pos, end, kind, offset, lineCol, line, col, i, srcEnd, srcLen, sourceTag, dirLen, pathLen;
	int haveSource, lineCount;
	char path[512], text[256], source[128], srcText[256];
	char *fp;
	const char *src;
	source[0] = 0;
	haveSource = 0;
	lineCount = 0;
	for (k = 0; k < rofN; k++) {
		haveSource = 0;
		if (rDebugN[k] < 4) continue;
		pos = rDebugAt[k] + 4;
		end = rDebugAt[k] + rDebugN[k];
		while (pos + 2 <= end) {
			if (pos + 2 < end && inputByte(pos) == 0 && inputByte(pos + 1) == 0 &&
			    (inputByte(pos + 2) == 1 || inputByte(pos + 2) == 2 || inputByte(pos + 2) == 3 || inputByte(pos + 2) == 4)) pos++;
			kind = be16(pos); pos += 2;
			if (kind == 2) {
				if (pos + 4 > end) break;
				pos += 4;
				srcEnd = pos;
				while (srcEnd < end && inputByte(srcEnd) != 0) srcEnd++;
				if (srcEnd >= end) break;
				srcLen = inCopyStr(pos, srcText, sizeof(srcText));
				src = srcText;
				sourceTag = -1;
				for (i = 0; i + 3 < srcLen; i++) {
					if (src[i] == ':' && src[i + 1] == 'S' && src[i + 2] == 'C' && src[i + 3] == ':') { sourceTag = i; break; }
				}
				if (sourceTag >= 0) {
					if (sourceTag >= (int)sizeof(source)) sourceTag = (int)sizeof(source) - 1;
					for (i = 0; i < sourceTag; i++) source[i] = src[i];
					source[sourceTag] = 0;
					haveSource = source[0] != 0;
				}
				pos = srcEnd + 1;
			} else if (kind == 1) {
				if (pos + 8 > end) break;
				offset = be32(pos); lineCol = be32(pos + 4); pos += 8;
				line = (unsigned int)lineCol >> 12; col = lineCol & 0xFFF;
				if (line && haveSource) lineCount++;
			} else if (kind == 3 || kind == 4) {
				if (pos + 4 > end) break;
				pos += 4;
			} else break;
		}
	}
	if (lineCount == 0 && !requested) return;
	dirLen = 0;
	for (i = 0; outPath[i]; i++) if (outPath[i] == '/' || outPath[i] == '\\') dirLen = i + 1;
	pathLen = dirLen + strLen(modName) + 7;
	if (pathLen >= (int)sizeof(path)) fatal("output path for .lines too long", outPath);
	for (i = 0; i < dirLen; i++) path[i] = outPath[i];
	for (k = 0; modName[k]; k++) {
		char ch = modName[k];
		path[i++] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + ('a' - 'A')) : ch;
	}
	path[i++] = '.'; path[i++] = 'l'; path[i++] = 'i'; path[i++] = 'n'; path[i++] = 'e'; path[i++] = 's'; path[i] = 0;
	fp = fopen(path, "wb");
	if (!fp) fatal("cannot write source line map: ", path);
	if (lineCount == 0) { fclose(fp); return; }
	for (k = 0; k < rofN; k++) {
		if (rDebugN[k] < 4) continue;
		pos = rDebugAt[k] + 4;
		end = rDebugAt[k] + rDebugN[k];
		haveSource = 0;
		while (pos + 2 <= end) {
			if (pos + 2 < end && inputByte(pos) == 0 && inputByte(pos + 1) == 0 &&
			    (inputByte(pos + 2) == 1 || inputByte(pos + 2) == 2 || inputByte(pos + 2) == 3 || inputByte(pos + 2) == 4)) pos++;
			kind = be16(pos); pos += 2;
			if (kind == 2) {
				if (pos + 4 > end) break;
				pos += 4; srcEnd = pos;
				while (srcEnd < end && inputByte(srcEnd) != 0) srcEnd++;
				if (srcEnd >= end) break;
				srcLen = inCopyStr(pos, srcText, sizeof(srcText));
				src = srcText;
				sourceTag = -1;
				for (i = 0; i + 3 < srcLen; i++) {
					if (src[i] == ':' && src[i + 1] == 'S' && src[i + 2] == 'C' && src[i + 3] == ':') { sourceTag = i; break; }
				}
				if (sourceTag >= 0) {
					if (sourceTag >= (int)sizeof(source)) sourceTag = (int)sizeof(source) - 1;
					for (i = 0; i < sourceTag; i++) source[i] = src[i];
					source[sourceTag] = 0;
					haveSource = source[0] != 0;
				}
				pos = srcEnd + 1;
			} else if (kind == 1) {
				if (pos + 8 > end) break;
				offset = be32(pos); lineCol = be32(pos + 4); pos += 8;
				line = (unsigned int)lineCol >> 12; col = lineCol & 0xFFF;
				if (line && haveSource) {
					sprintf(text, "0x%08x %s:%u:%u\n", (unsigned)(bCode[k] + offset), source, (unsigned)line, (unsigned)col);
					fwrite(text, 1, strLen(text), fp);
				}
			} else if (kind == 3 || kind == 4) {
				if (pos + 4 > end) break;
				pos += 4;
			} else break;
		}
	}
	fclose(fp);
}

/* ---------------------------------------------------------------- main */
/*---------------------------------------------------------------------------------------------------
 * Function:    usage
 * Description: Print the help text and terminate with status 2.
 * Parameter:   none
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void usage(void)
{
	puts("ql68 -- linker of the Q9 tool chain, builds 68k modules from ROF");
	puts("Usage: ql68 [options] <root.r> [<more.r> ...] -O=<module>");
	puts("  -O=<file>, -o=<file>    output module");
	puts("  -n=<name>               module name (default: from the output name)");
	puts("  -l=<file>               library (a sequence of ROFs)");
	puts("  -gu=<group>.<user>      module owner");
	puts("  -p=<hex>                access permissions in the module header");
	puts("  -e=<n>                  edition number");
	puts("  -r[=<hex>]              raw binary output at this address (default 0)");
	puts("  -z=<file>               read file names and options from it, one per line");
	puts("  -M=<n>[K]               stack increment, the number counts in K");
	puts("  -b=<n>                  align code and data to n (2/4/8/16)");
	puts("  -x=<n>                  align only the code start (2/4/8/16)");
	puts("  -a                      jump table for calls that are too far");
	puts("  -g                      write the Flux source line map <module>.lines");
	puts("  -s=<file>               write the link map (psect bases, globals)");
	puts("  -S                      module stays in memory (sticky)");
	puts("  -R=<n>                  revision number (below 256)");
	exit(2);
}

static int argStarts(const char *a, const char *p);

/* Options that do NOT change the module. Accept and ignore them so existing
   makefile invocations written for the native linker continue to work
   unchanged:
     -m[=]  module map, optionally into a file
     -s[=]  the same map with symbols
     -w     map sorted alphabetically instead of by address
     -j     print the jump table calculation
     -g     debugger symbol module next to it (separate file); a plain -g
            is handled in main() and writes the source line map
     -v     verbose
     -c     strict ANSI behavior
     -i     allow initialized data in a system module
     -q     quiet
     -f=    additional FILE permissions -- not the module header, use -p=
     -mt<x> handling of non-thread-safe code
   Single letters may also be combined into bundles: "-swam" means
   -s -w -a -m, and "-gwj" is accepted the same way. -a remains in this
   compatibility list so ROM makefile bundles pass through; option parsing
   extracts it and enables the jump table. */
/*---------------------------------------------------------------------------------------------------
 * Function:    harmlessOpt
 * Description: Check whether an option is one that does not change the module.
 * Parameter:   const char* a                         option text
 * Return:      int                                   1 if accepted and ignored, 0 otherwise
 *---------------------------------------------------------------------------------------------------*/
static int harmlessOpt(const char *a)
{
	int i;

	if (a[1] == 0)
		return 0;
	if (argStarts(a, "-m=") || argStarts(a, "-s=") ||
	    argStarts(a, "-f=") || argStarts(a, "-mt"))
		return 1;
	for (i = 1; a[i] != 0; i++) {
		if (a[i] != 's' && a[i] != 'w' && a[i] != 'a' && a[i] != 'm' &&
		    a[i] != 'j' && a[i] != 'g' && a[i] != 'v' && a[i] != 'c' &&
		    a[i] != 'i' && a[i] != 'q')
			return 0;
	}
	return 1;
}

/*---------------------------------------------------------------------------------------------------
 * Function:    argStarts
 * Description: Check whether a string starts with a prefix.
 * Parameter:   const char* a                         string
 *              const char* p                         prefix
 * Return:      int                                   prefix length if it matches, 0 otherwise
 *---------------------------------------------------------------------------------------------------*/
static int argStarts(const char *a, const char *p)
{
	int i;

	i = 0;
	while (p[i] != 0) {
		if (a[i] != p[i])
			return 0;
		i++;
	}
	return i;
}

/* Derive the module name from the output name, not from the psect. Directory
   components are removed. */
/*---------------------------------------------------------------------------------------------------
 * Function:    nameFromPath
 * Description: Set the module name from a path, without directory components.
 * Parameter:   const char* path                      file path
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void nameFromPath(const char *path)
{
	int i;
	int start;
	int n;

	n = strLen(path);
	start = 0;
	for (i = 0; i < n; i++) {
		if (path[i] == '/' || path[i] == '\\')
			start = i + 1;
	}
	i = 0;
	while (start + i < n && i < 255) {
		modName[i] = path[start + i];
		i++;
	}
	modName[i] = 0;
}

/* --- Argument list after expanding -z= -------------------------------- */
static char *argList[QL_ARGS];
static int argN;
static char zBuf[QL_ZBUF];
static int zLen;

static void argAdd(char *a);

/* -z=<file>: each line is one argument. File names and options may be mixed
   in any order; lines replace the -z= option, and nested -z= files are
   expanded recursively. */
/*---------------------------------------------------------------------------------------------------
 * Function:    loadZ
 * Description: Read an option file for -z= and add each line as one argument.
 * Parameter:   const char* path                      option file
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void loadZ(const char *path)
{
	char *fp;
	int got;
	int start;
	int i;

	fp = fopen(path, "rb");
	if (fp == 0)
		fatal("-z=: cannot read file: ", path);
	got = fread(&zBuf[zLen], 1, QL_ZBUF - zLen - 1, fp);
	fclose(fp);
	if (got <= 0)
		return;
	i = zLen;
	start = i;
	zLen = zLen + got;
	zBuf[zLen] = 0;
	zLen++;
	while (i < zLen) {
		if (zBuf[i] == '\r' || zBuf[i] == '\n' || zBuf[i] == 0) {
			zBuf[i] = 0;
			if (i > start)
				argAdd(&zBuf[start]);
			start = i + 1;
		}
		i++;
	}
}

/*---------------------------------------------------------------------------------------------------
 * Function:    argAdd
 * Description: Add one argument to the argument list; -z=<file> is expanded in place.
 * Parameter:   char* a                               argument text
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void argAdd(char *a)
{
	int k;

	if (a[0] == '-' && a[1] == 'z') {
		k = argStarts(a, "-z=");
		if (k > 0 && a[k] != 0) {
			loadZ(&a[k]);
			return;
		}
		if (a[2] == 0)
			fatal("-z without a file reads standard input; ql68 only supports fopen -- use -z=<file>", "");
	}
	if (argN >= QL_ARGS)
		fatal("too many arguments (QL_ARGS)", "");
	argList[argN] = a;
	argN++;
}

/* Input files named on the command line (at most one per argument). */
static const char *inPath[QL_ARGS];

/*---------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Parse the options, read the inputs and libraries, link and write the module.
 * Parameter:   int argc                              argument count
 *              char** argv                           argument vector
 * Return:      int                                   process status, 0 on success
 *---------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
	int inPathN;
	const char *outPath;
	char *fp;
	int at;
	int i;
	int k;

	inPathN = 0;
	outPath = 0;
	modName[0] = 0;
	/* Build the argument list first; argAdd expands each -z= in place. After
	   this, a line from the option file is indistinguishable from an argv word. */
	argN = 0;
	zLen = 0;
	for (i = 1; i < argc; i++)
		argAdd(argv[i]);
	for (i = 0; i < argN; i++) {
		char *a;

		a = argList[i];
		k = argStarts(a, "-O=");
		if (k == 0)
			k = argStarts(a, "-o=");
		if (k > 0 && a[k] != 0) {
			outPath = &a[k];
			continue;
		}
		k = argStarts(a, "-n=");
		if (k > 0 && a[k] != 0) {
			nameFromPath(&a[k]);
			continue;
		}
		k = argStarts(a, "-l=");
		if (k > 0 && a[k] != 0) {
			if (libN >= QL_LIB)
				fatal("too many libraries (QL_LIB)", "");
			libPath[libN] = &a[k];
			libN++;
			continue;
		}
		k = argStarts(a, "-gu=");
		if (k > 0 && a[k] != 0) {
			/* "-gu=<group>.<user>"; the two numbers form the upper and lower
			   halves of M$Owner. */
			int g;
			int u;

			g = 0;
			while (a[k] >= '0' && a[k] <= '9') {
				g = g * 10 + (a[k] - '0');
				k++;
			}
			if (a[k] != '.')
				fatal("-gu= expects <group>.<user>: ", a);
			k++;
			u = 0;
			while (a[k] >= '0' && a[k] <= '9') {
				u = u * 10 + (a[k] - '0');
				k++;
			}
			optOwner = ((g & 0xFFFF) << 16) | (u & 0xFFFF);
			continue;
		}
		k = argStarts(a, "-p=");
		if (k > 0 && a[k] != 0) {
			/* Hexadecimal, as in the native linker convention. */
			int v;
			int c;

			v = 0;
			while (a[k] != 0) {
				c = a[k];
				if (c >= '0' && c <= '9')
					v = v * 16 + (c - '0');
				else if (c >= 'a' && c <= 'f')
					v = v * 16 + (c - 'a' + 10);
				else if (c >= 'A' && c <= 'F')
					v = v * 16 + (c - 'A' + 10);
				else
					fatal("-p= expects a hex number: ", a);
				k++;
			}
			optAccess = v & 0xFFFF;
			continue;
		}
		k = argStarts(a, "-M=");
		if (k > 0 && a[k] != 0) {
			int v;

			v = 0;
			while (a[k] >= '0' && a[k] <= '9') {
				v = v * 10 + (a[k] - '0');
				k++;
			}
			if (a[k] == 'K' || a[k] == 'k')
				k++;
			if (a[k] != 0)
				fatal("-M= expects a number, optionally with K: ", a);
			optStackAdd = v * 1024;
			continue;
		}
		k = argStarts(a, "-b=");
		if (k > 0 && a[k] != 0) {
			int v;

			v = 0;
			while (a[k] >= '0' && a[k] <= '9') {
				v = v * 10 + (a[k] - '0');
				k++;
			}
			if (a[k] != 0)
				fatal("-b= expects a number: ", a);
			if (v != 2 && v != 4 && v != 8 && v != 16)
				fatal("-b= accepts only 2, 4, 8 and 16: ", a);
			optAlign = v;
			continue;
		}
		k = argStarts(a, "-r=");
		if (k > 0 && a[k] != 0) {
			unsigned long v;
			int c;
			int n;

			/* Unsigned and at most 8 digits: a ROM at the top of the
			   address space ($FE000000 on the CB030) is a normal base. */
			v = 0;
			n = 0;
			while (a[k] != 0) {
				c = a[k];
				if (c >= '0' && c <= '9')
					v = v * 16 + (unsigned long)(c - '0');
				else if (c >= 'a' && c <= 'f')
					v = v * 16 + (unsigned long)(c - 'a' + 10);
				else if (c >= 'A' && c <= 'F')
					v = v * 16 + (unsigned long)(c - 'A' + 10);
				else
					fatal("-r= expects a hex number: ", a);
				n++;
				if (n > 8)
					fatal("-r= expects at most 8 hex digits: ", a);
				k++;
			}
			optRaw = v;
			optRawOn = 1;
			continue;
		}
		if (a[0] == '-' && a[1] == 'r' && a[2] == 0) {
			/* "-r[=<base>]" has a default base of 0; "-r" and "-r=0"
			   produce the same output. */
			optRaw = 0;
			optRawOn = 1;
			continue;
		}
		k = argStarts(a, "-e=");
		if (k > 0 && a[k] != 0) {
			int v;

			v = 0;
			while (a[k] >= '0' && a[k] <= '9') {
				v = v * 10 + (a[k] - '0');
				k++;
			}
			optEdition = v;
			continue;
		}
		k = argStarts(a, "-R=");
		if (k > 0 && a[k] != 0) {
			int v;

			v = 0;
			while (a[k] >= '0' && a[k] <= '9') {
				v = v * 10 + (a[k] - '0');
				k++;
			}
			if (a[k] != 0 || v > 255)
				fatal("-R= expects a number below 256: ", a);
			optRevision = v;
			continue;
		}
		k = argStarts(a, "-x=");
		if (k > 0 && a[k] != 0) {
			int v;

			v = 0;
			while (a[k] >= '0' && a[k] <= '9') {
				v = v * 10 + (a[k] - '0');
				k++;
			}
			if (a[k] != 0)
				fatal("-x= expects a number: ", a);
			if (v != 2 && v != 4 && v != 8 && v != 16)
				fatal("-x= accepts only 2, 4, 8 and 16: ", a);
			optXAlign = v;
			continue;
		}
		k = argStarts(a, "-t=");
		if (k > 0 && a[k] != 0) {
			/* Only the 68k module format is supported. Other target names
			   denote different module formats; abort instead of silently
			   writing the wrong format. */
			if (!argStarts(&a[k], "os9_68k"))
				fatal("ql68 accepts only -t=os9_68k: ", a);
			continue;
		}
		if (a[0] == '-' && a[1] == 'S' && a[2] == 0) {
			optSticky = 1;
			continue;
		}
		if (a[0] == '-' && a[1] == 'g' && a[2] == 0) {
			optSourceLines = 1;
			continue;
		}
		if (argStarts(a, "-s=") && a[3] != 0) {
			optMapPath = &a[3];
			continue;
		}
		if (a[0] == '-' && harmlessOpt(a)) {
			/* -a enables the jump table, including when it appears as a
			   letter in a bundle ("-swam"). Look only at the pure letter
			   forms -- in "-m=path_a" or "-f=..." an 'a' is plain text. */
			if (argStarts(a, "-m=") == 0 && argStarts(a, "-s=") == 0 &&
			    argStarts(a, "-f=") == 0 && argStarts(a, "-mt") == 0) {
				int b;

				for (b = 1; a[b] != 0; b++) {
					if (a[b] == 'a')
						optJumpTab = 1;
				}
			}
			continue;
		}
		if (a[0] == '-' && a[1] != 0) {
			printf("ql68: unknown option %s\n", a);
			usage();
		}
		if (inPathN >= QL_ARGS)
			fatal("too many input files (QL_ARGS): ", a);
		inPath[inPathN] = a;
		inPathN++;
	}
	if (inPathN == 0 || outPath == 0)
		usage();
	if (modName[0] == 0)
		nameFromPath(outPath);

	/* Read all input files consecutively into one buffer. A file may contain
	   multiple ROFs, as libraries do, so read through each file's end. */
	inLen = 0;
	for (i = 0; i < inPathN; i++) {
		int start;

		fp = fopen(inPath[i], "rb");
		if (fp == 0)
			fatal("cannot read input: ", inPath[i]);
		start = inLen;
		inputAppend(fp);
		fclose(fp);
		at = start;
		curFile = i;
		while (at < inLen)
			at = rofParse(at);
	}
	curFile = -1;           /* library members picked later */

	/* Index libraries now, then include only required modules in one pass.
	   The old order worked only while libraries contained constants alone. */
	for (i = 0; i < libN; i++)
		libScan(libPath[i]);
	libLink();

	/* Find the root psect: it is the only one with a non-zero type/language
	   value. It is NOT necessarily first -- a command line may well pass a
	   pure symbol file before the root ROF, e.g.
	     ql68 ... defs.l main.r -O=...
	   */
	rofRoot = -1;
	for (k = 0; k < rofN; k++) {
		if (rTyLan[k] != 0) {
			if (rofRoot >= 0)
				fatal("more than one root psect in the inputs", "");
			rofRoot = k;
		}
	}
	if (rofRoot < 0)
		fatal("none of the inputs has a root psect (type/language is 0) -- a module is built only from one", "");
	/* Count first, then write. The counting pass determines how many calls
	   are too far; the table lies in the DATA and does not move the code,
	   so the second pass is final. Without -a, farCall aborts already in
	   the first pass. */
	if (optJumpTab) {
		int symKeep;
		int poolKeep;

		symKeep = symN;
		poolKeep = symPoolTop;
		jtPlan = 1;
		emit();
		jtPlan = 0;
		if (jtN > 0) {
			outLen = 0;
			symN = symKeep;
			symPoolTop = poolKeep;
			irefCodeN = 0;
			irefDataN = 0;
			emit();
		}
	} else {
		emit();
	}

	fp = fopen(outPath, "wb");
	if (fp == 0)
		fatal("cannot write output: ", outPath);
	{
		char chunk[QL_BLOCK_SIZE];
		int offset, count, j;
		for (offset = 0; offset < outLen; offset += count) {
			count = outLen - offset;
			if (count > QL_BLOCK_SIZE) count = QL_BLOCK_SIZE;
			for (j = 0; j < count; j++) chunk[j] = outputByte(offset + j);
			fwrite(chunk, 1, count, fp);
		}
	}
	fclose(fp);
	writeLineMap(outPath, optSourceLines);
	if (optMapPath != 0)
		writeLinkMap(optMapPath, outPath);
	return 0;
}

/* Link map (-s=<file>), in the layout of the reference linker so the existing readers work
   unchanged (Q9-Flux Q9_SYMBOL_DIR, kernel_68k tools/q9rof_lines.py and build.sh):

     Linkage map for module '<name>' in file <output>
     '<psect>' psect from file: <input>
     \tC:<code> M:<ds data> D:<dc data> RM:<remote> RD:<remote>
      <global> COD <offset> | <global> MEM <offset> | ...   (three per line)

   COD is code (module offset), MEM uninitialized and DAT initialized or remote data (offset in
   the data area); equ symbols are not listed. The root psect also lists the symbols of the
   linker (_btext, btext, _bdata, bdata, _etext, etext, _bname, bname, _enddata, end), as the
   reference linker does. A psect taken from a library shows "(library)". */
/*---------------------------------------------------------------------------------------------------
 * Function:    mapEntry
 * Description: Put one "name KIND offset |" entry into the link map, three per line.
 * Parameter:   char* fp                              map file
 *              int* col                              entries on the current line
 *              const char* name                      symbol name
 *              const char* kind                      COD, MEM or DAT
 *              int v                                 offset
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void mapEntry(char *fp, int *col, const char *name, const char *kind, int v);
static void mapLinkerSym(char *fp, int *col, const char *name, const char *kind);
/*---------------------------------------------------------------------------------------------------
 * Function:    writeLinkMap
 * Description: Write the link map with the bases and globals of every psect.
 * Parameter:   const char* mapPath                   map file
 *              const char* outPath                   output module (for the title line)
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void mapEntry(char *fp, int *col, const char *name, const char *kind, int v)
{
	char text[320];

	sprintf(text, " %-9s %s %08x |", name, kind, (unsigned)v);
	fwrite(text, 1, strLen(text), fp);
	*col = *col + 1;
	if (*col == 3) {
		fwrite("\n", 1, 1, fp);
		*col = 0;
	}
}

/*---------------------------------------------------------------------------------------------------
 * Function:    mapLinkerSym
 * Description: Put one symbol of the linker into the link map, if this module layout defines it
 *              (a driver or system module has no "end"; its etext is the end of the name).
 * Parameter:   char* fp                              map file
 *              int* col                              entries on the current line
 *              const char* name                      symbol name
 *              const char* kind                      COD or DAT
 * Return:      void
 *---------------------------------------------------------------------------------------------------*/
static void mapLinkerSym(char *fp, int *col, const char *name, const char *kind)
{
	int si;

	si = symFind(name);
	if (si >= 0)
		mapEntry(fp, col, name, kind, symResolve(si));
}

static void writeLinkMap(const char *mapPath, const char *outPath)
{
	char *fp;
	int k;
	int i;
	int at;
	int nameAt;
	int t;
	int v;
	int col;
	char text[320];
	char name[256];

	fp = fopen(mapPath, "wb");
	if (!fp) fatal("cannot write link map: ", mapPath);
	sprintf(text, "Linkage map for module '%s' in file %s\n\n\n", modName, outPath);
	fwrite(text, 1, strLen(text), fp);
	for (k = 0; k < rofN; k++) {
		inCopyStr(rNameAt[k], name, sizeof(name));
		sprintf(text, "'%s' psect from file: %s\n", name,
			rFile[k] >= 0 ? inPath[rFile[k]] : "(library)");
		fwrite(text, 1, strLen(text), fp);
		sprintf(text, "\tC:%08x M:%08x D:%08x RM:%08x RD:%08x\n", (unsigned)bCode[k],
			(unsigned)bUninit[k], (unsigned)bInit[k], (unsigned)bRemote[k], (unsigned)bRemote[k]);
		fwrite(text, 1, strLen(text), fp);
		col = 0;
		if (k == rofRoot) {
			mapLinkerSym(fp, &col, "_btext", "COD");
			mapLinkerSym(fp, &col, "_bdata", "DAT");
			mapLinkerSym(fp, &col, "btext", "COD");
			mapLinkerSym(fp, &col, "bdata", "DAT");
		}
		at = rGlobAt[k];
		for (i = 0; i < rGlobN[k]; i++) {
			nameAt = at;
			at = skipName(at);
			t = be16(at);
			v = be32(at + 2);
			at = at + 6;
			if (t == 6) continue;
			inCopyStr(nameAt, name, sizeof(name));
			if (t == 4) v = bCode[k] + v;
			else if (t == 1) v = bInit[k] + v;
			else if (t == 0) v = bUninit[k] + v;
			else v = bRemote[k] + v;
			mapEntry(fp, &col, name, t == 4 ? "COD" : (t == 0 ? "MEM" : "DAT"), v);
		}
		if (k == rofRoot) {
			mapLinkerSym(fp, &col, "_etext", "COD");
			mapLinkerSym(fp, &col, "etext", "COD");
			mapLinkerSym(fp, &col, "_bname", "COD");
			mapLinkerSym(fp, &col, "bname", "COD");
			mapLinkerSym(fp, &col, "_enddata", "DAT");
			mapLinkerSym(fp, &col, "end", "DAT");
		}
		if (col) fwrite("\n", 1, 1, fp);
		fwrite("\n", 1, 1, fp);
	}
	fclose(fp);
}
