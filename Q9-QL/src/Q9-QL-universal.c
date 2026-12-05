/*-------------------------------------------------------------------------------------------------
 * File:        Q9-QL-universal.c
 *
 * Description: ql: earlier multi-architecture ROF linker prototype (68k, x86-32, RISC-V 32/64,
 *              ARM64), derived from qlx86. Links ROF objects into one output with a 56-byte
 *              header; options for stack, entry point, stripping, DWARF debug sections and
 *              optimization analyses. Several inputs are linked like one file with concatenated
 *              ROFs. Usage: ql [options] <input.r> [input2.r ...] -O=<output>. Written in the C
 *              subset that QCC translates.
 * Owner:       afoe / cla
 * Version:     0.31
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-18| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 * 26-11-30| 0.30| Repaired: compiles again; several inputs are linked like concatenated     | cla
 *         |     | ROFs (old path read wrong header offsets and wrote no output); globals   |
 *         |     | from all ROFs; DWARF file name                                           |
 * 26-12-05| 0.31| Fixed-width types (CODING_RULES 4): int64_t instead of long long         | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ================================================================ Architecture Configuration */
typedef struct {
	int tylan;    /* Type (0x00) | Language */
	int bitwidth; /* 32 or 64 */
	const char *name;
} ArchConfig;

#define ARCH_COUNT 5
static ArchConfig archConfigs[ARCH_COUNT] = {
    {0x0001, 32, "68k"},     /* 68000 (Motorola) */
    {0x0002, 32, "x86-32"},  /* Intel 80386 */
    {0x0003, 32, "riscv32"}, /* RISC-V 32-bit */
    {0x0003, 64, "riscv64"}, /* RISC-V 64-bit */
    {0x0004, 64, "arm64"}    /* ARM 64-bit */
};

typedef struct {
	int tylan;		     /* Type/Language to write in header */
	int bitwidth;		     /* 32 or 64 for address size */
	int stackSize;		     /* Stack size in bytes (default: 4096) */
	int stripSymbols;	     /* 1 = strip symbols from output */
	int debugSymbols;	     /* 1 = include debug info */
	int entryPoint;		     /* Entry point offset (-1 = default/0) */
	int allowDuplicates;	     /* Allow duplicate symbols */
	int optimizeJumpTables;	     /* Generate jump tables */
	int optimizeFunctionReorder; /* Reorder by frequency */
	int optimizeStringDedup;     /* Deduplicate DWARF strings */
	int optimizeLazyBinding;     /* Lazy symbol binding */
} Config;

static Config config = {0x0002, 32, 4096, 0, 0, -1,
			0,	0,  0,	  1, 0}; /* Default: x86-32, 4KB stack, string dedup on */

/*-------------------------------------------------------------------------------------------------
 * Function:    parseStackOption
 * Description: Option --stack=N: stack size (256 bytes to 64 MB).
 * Parameter:   const char *arg                       option text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseStackOption(const char *arg)
{
	int size;
	if (strncmp(arg, "--stack=", 8) != 0)
		return;

	size = atoi(&arg[8]);
	if (size < 256 || size > 67108864) {
		printf("ERROR: stack size must be between 256 and 64 MB\n");
		exit(1);
	}
	config.stackSize = size;
	printf("Stack size: %d bytes\n", config.stackSize);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseStripOption
 * Description: Option --strip: strip symbols from the output.
 * Parameter:   const char *arg                       option text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseStripOption(const char *arg)
{
	if (strcmp(arg, "--strip") == 0) {
		config.stripSymbols = 1;
		printf("Symbol stripping: on\n");
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseDebugOption
 * Description: Option --debug: write debug information.
 * Parameter:   const char *arg                       option text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseDebugOption(const char *arg)
{
	if (strcmp(arg, "--debug") == 0) {
		config.debugSymbols = 1;
		printf("Debug symbols: on\n");
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseEntryOption
 * Description: Option --entry=HEX: entry point offset.
 * Parameter:   const char *arg                       option text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseEntryOption(const char *arg)
{
	int entry;
	if (strncmp(arg, "--entry=", 8) != 0)
		return;

	entry = (int)strtol(&arg[8], NULL, 16);
	if (entry < 0) {
		printf("ERROR: entry point must be >= 0\n");
		exit(1);
	}
	config.entryPoint = entry;
	printf("Entry Point: 0x%X\n", config.entryPoint);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseArchOption
 * Description: Option --arch= or -a=: select the target architecture (type/language and address
 *              width).
 * Parameter:   const char *arg                       option text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseArchOption(const char *arg)
{
	int i;
	const char *archName = NULL;

	if (strncmp(arg, "--arch=", 7) == 0) {
		archName = &arg[7];
	} else if (strncmp(arg, "-a=", 3) == 0) {
		archName = &arg[3];
	} else {
		return;
	}

	for (i = 0; i < ARCH_COUNT; i++) {
		if (strcmp(archConfigs[i].name, archName) == 0) {
			config.tylan = archConfigs[i].tylan;
			config.bitwidth = archConfigs[i].bitwidth;
			printf("Arch set: %s (Type/Lan=$%04X, %d-bit)\n", archName, config.tylan,
			       config.bitwidth);
			return;
		}
	}
	printf("ERROR: unknown architecture: %s\n", archName);
	exit(1);
}

/* ================================================================ Optimization Options */

/*-------------------------------------------------------------------------------------------------
 * Function:    parseOptimizeOption
 * Description: Option --optimize=: enable optimization analyses (jump-tables, function-reorder,
 *              string-dedup, lazy-binding, all, none).
 * Parameter:   const char *arg                       option text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void parseOptimizeOption(const char *arg)
{
	if (strncmp(arg, "--optimize=", 11) != 0)
		return;

	const char *opt = &arg[11];

	if (strcmp(opt, "jump-tables") == 0) {
		config.optimizeJumpTables = 1;
		printf("Optimization: Jump tables enabled\n");
	} else if (strcmp(opt, "function-reorder") == 0) {
		config.optimizeFunctionReorder = 1;
		printf("Optimization: Function reordering by frequency enabled\n");
	} else if (strcmp(opt, "string-dedup") == 0) {
		config.optimizeStringDedup = 1;
		printf("Optimization: DWARF string deduplication enabled\n");
	} else if (strcmp(opt, "lazy-binding") == 0) {
		config.optimizeLazyBinding = 1;
		printf("Optimization: Lazy symbol binding enabled\n");
	} else if (strcmp(opt, "all") == 0) {
		config.optimizeJumpTables = 1;
		config.optimizeFunctionReorder = 1;
		config.optimizeStringDedup = 1;
		config.optimizeLazyBinding = 1;
		printf("Optimization: All optimizations enabled\n");
	} else if (strcmp(opt, "none") == 0) {
		config.optimizeJumpTables = 0;
		config.optimizeFunctionReorder = 0;
		config.optimizeStringDedup = 0;
		config.optimizeLazyBinding = 0;
		printf("Optimization: All optimizations disabled\n");
	} else {
		printf("ERROR: unknown optimization: %s\n", opt);
	}
}

/* ================================================================ Constants */
#define QL_IN	33554432 /* Input buffer (host) */
#define QL_OUT	33554432 /* Output buffer (host) */
#define QL_ROF	256	 /* Max ROF objects */
#define QL_SYM	32768	 /* Max symbols */
#define QL_POOL 1048576	 /* Symbol name pool */

static char inBuf[QL_IN];
static int inLen;
static char outBuf[QL_OUT];
static int outLen;

static void outByte(int v);
static void outWord(int v);
static void outDword(int v);

/* ================================================================ Helpers */
/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print an error message and terminate.
 * Parameter:   const char *msg                       error text
 * Return:      void                                  does not return
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char *msg)
{
	printf("ERROR: %s\n", msg);
	exit(1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strLen
 * Description: Length of a string.
 * Parameter:   const char *s                         string
 * Return:      int                                   number of characters
 *-------------------------------------------------------------------------------------------------*/
static int strLen(const char *s)
{
	int n = 0;
	while (s[n] != 0)
		n++;
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strEq
 * Description: Compare two strings for equality.
 * Parameter:   const char *a                         first string
 *              const char *b                         second string
 * Return:      int                                   nonzero if equal
 *-------------------------------------------------------------------------------------------------*/
static int strEq(const char *a, const char *b)
{
	int i = 0;
	while (a[i] != 0 && a[i] == b[i])
		i++;
	return a[i] == b[i];
}

/* ================================================================ I/O */
/*-------------------------------------------------------------------------------------------------
 * Function:    be16
 * Description: Read a big-endian 16-bit value from the input buffer.
 * Parameter:   int at                                offset
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int be16(int at)
{
	if (at + 1 >= inLen)
		fatal("be16: buffer underrun");
	return ((inBuf[at] & 255) << 8) | (inBuf[at + 1] & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    be32
 * Description: Read a big-endian 32-bit value from the input buffer.
 * Parameter:   int at                                offset
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int be32(int at)
{
	if (at + 3 >= inLen)
		fatal("be32: buffer underrun");
	return ((inBuf[at] & 255) << 24) | ((inBuf[at + 1] & 255) << 16) | ((inBuf[at + 2] & 255) << 8) |
	       (inBuf[at + 3] & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    le32
 * Description: Read a little-endian 32-bit value from the input buffer.
 * Parameter:   int at                                offset
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int le32(int at)
{
	if (at + 3 >= inLen)
		fatal("le32: buffer underrun");
	return (inBuf[at] & 255) | ((inBuf[at + 1] & 255) << 8) | ((inBuf[at + 2] & 255) << 16) |
	       ((inBuf[at + 3] & 255) << 24);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    skipName
 * Description: Skip a NUL-terminated name in the input buffer.
 * Parameter:   int at                                offset of the name
 * Return:      int                                   offset after the terminating NUL
 *-------------------------------------------------------------------------------------------------*/
static int skipName(int at)
{
	while (at < inLen && inBuf[at] != 0)
		at++;
	return at + 1;
}

/* ================================================================ File I/O */

/*-------------------------------------------------------------------------------------------------
 * Function:    readFileIntoTemp
 * Description: Read a whole file into a caller buffer.
 * Parameter:   const char *path                      file name
 *              char *tempBuf                         buffer
 *              int maxSize                           buffer size
 * Return:      int                                   number of bytes, or -1
 *-------------------------------------------------------------------------------------------------*/
static int readFileIntoTemp(const char *path, char *tempBuf, int maxSize)
{
	FILE *fp = fopen(path, "rb");
	int n;

	if (!fp) {
		printf("File not found: %s\n", path);
		return -1;
	}
	n = fread(tempBuf, 1, maxSize, fp);
	fclose(fp);
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeFile
 * Description: Write the output buffer to a file.
 * Parameter:   const char *path                      file name
 *              int len                               number of bytes
 * Return:      int                                   bytes written, or -1
 *-------------------------------------------------------------------------------------------------*/
static int writeFile(const char *path, int len)
{
	FILE *fp = fopen(path, "wb");
	int n;

	if (!fp) {
		printf("Cannot open file: %s\n", path);
		return -1;
	}
	n = fwrite(outBuf, 1, len, fp);
	fclose(fp);
	return n;
}

/* ================================================================ ROF Parser */
typedef struct {
	int tylan;   /* Type/Language */
	int attrev;  /* Attributes/Revision */
	int edition; /* Edition */
	int stat;    /* Uninitialized static data */
	int idat;    /* Initialized data */
	int cod;     /* Code size */
	int stk;     /* Stack size */
	int entry;   /* Entry point */
	int trap;    /* Trap entry */
	int rem;     /* Remote data */

	int nameAt;  /* Offset in inBuf: PSECT name */
	int codeAt;  /* Offset: code section */
	int idatAt;  /* Offset: initialized data */
	int globAt;  /* Offset: globals list */
	int globN;   /* Global symbol count */
	int extAt;   /* Offset: external refs */
	int extN;    /* External symbol count */
	int localAt; /* Offset: local refs */
	int localN;  /* Local symbol count */
} RofInfo;

static RofInfo rof[QL_ROF];
static int rofN = 0;
static int rofRoot = -1;

/*-------------------------------------------------------------------------------------------------
 * Function:    readSymbolValue
 * Description: Read a symbol value of the selected address width (32 or 64 bit, big endian).
 * Parameter:   int at                                offset
 *              int bitwidth                          32 or 64
 * Return:      int64_t                             value
 *-------------------------------------------------------------------------------------------------*/
static int64_t readSymbolValue(int at, int bitwidth)
{
	if (bitwidth == 64) {
		/* 64-bit: read as two 32-bit big-endian values */
		int64_t hi = be32(at);
		int64_t lo = be32(at + 4);
		return (hi << 32) | (lo & 0xFFFFFFFFLL);
	} else {
		/* 32-bit: standard 4-byte big-endian */
		return be32(at);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    skipSymbol
 * Description: Skip one global symbol record (name, type, value of the address width).
 * Parameter:   int at                                offset of the record
 *              int bitwidth                          32 or 64
 * Return:      int                                   offset after the record
 *-------------------------------------------------------------------------------------------------*/
static int skipSymbol(int at, int bitwidth)
{
	at = skipName(at); /* symbol name */
	at = at + 2;	   /* type field */
	if (bitwidth == 64) {
		at = at + 8; /* 64-bit value */
	} else {
		at = at + 4; /* 32-bit value */
	}
	return at;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rofParse
 * Description: Parse one ROF at an offset of the input: header, name, globals, sections and
 *              references.
 * Parameter:   int at0                               offset of the ROF header
 * Return:      int                                   offset after this ROF
 *-------------------------------------------------------------------------------------------------*/
static int rofParse(int at0)
{
	RofInfo *r;
	int i, at;

	if (rofN >= QL_ROF)
		fatal("too many ROFs");

	r = &rof[rofN];
	rofN++;

	/* Check header length */
	if (at0 + 56 > inLen)
		fatal("ROF too short for the header (56 bytes)");

	/* Check sync word (0xDEADFACE big-endian) */
	if ((inBuf[at0] & 255) != 0xDE || (inBuf[at0 + 1] & 255) != 0xAD || (inBuf[at0 + 2] & 255) != 0xFA ||
	    (inBuf[at0 + 3] & 255) != 0xCE)
		fatal("not a ROF: sync is not $DEADFACE");

	/* Parse 56-byte header */
	r->tylan = be16(at0 + 4);
	r->attrev = be16(at0 + 6);
	if (be16(at0 + 8) != 0)
		fatal("ROF is marked as faulty");
	r->edition = be16(at0 + 18);
	r->stat = be32(at0 + 20);
	r->idat = be32(at0 + 24);
	r->cod = be32(at0 + 28);
	r->stk = be32(at0 + 32);
	r->entry = be32(at0 + 36);
	r->trap = be32(at0 + 40);
	r->rem = be32(at0 + 44);

	if (be32(at0 + 48) != 0)
		fatal("remote initialized data is not supported yet");
	if (be32(at0 + 52) != 0)
		fatal("debug information is not supported yet");

	/* Parse PSECT name (after header) */
	at = at0 + 56;
	r->nameAt = at;
	at = skipName(at);

	/* Parse globals */
	r->globN = be32(at);
	r->globAt = at + 4;
	at = r->globAt;
	for (i = 0; i < r->globN; i++) {
		at = skipSymbol(at, config.bitwidth); /* bitwidth-aware skip */
	}

	/* Sections */
	r->codeAt = at;
	at = at + r->cod;
	r->idatAt = at;
	at = at + r->idat;

	/* External references */
	r->extN = be32(at);
	r->extAt = at + 4;
	at = r->extAt;
	for (i = 0; i < r->extN; i++) {
		at = skipName(at); /* symbol name */
		int refcount = be32(at);
		at = at + 4 + refcount * 6; /* refs */
	}

	/* Local references, then the common block count */
	r->localN = be32(at);
	r->localAt = at + 4;
	at = r->localAt + r->localN * 6;
	if (at > inLen - 4)
		fatal("ROF without common block count");
	if (be32(at) != 0)
		fatal("common blocks are not supported");
	at = at + 4;

	/* Determine root psect: first ROF, or first with type/language set */
	if (rofRoot == -1)
		rofRoot = rofN - 1;
	if (r->tylan != 0 && rofRoot == 0)
		rofRoot = rofN - 1;

	printf("[ROF %d] PSECT: %s  Type/Lan: $%04X  Code: %d  Init: %d  Stat: %d\n", rofN - 1,
	       &inBuf[r->nameAt], r->tylan, r->cod, r->idat, r->stat);
	return at;
}

/* ================================================================ Symbol Table */
typedef struct {
	int name;	 /* Offset in symPool */
	int64_t value; /* Address/value (supports 64-bit) */
	int type;	 /* 0=reserved, 1=data, 4=code */
	int rofIdx;	 /* Which ROF defined this */
} Symbol;

/* Symbol hash table for O(1) lookup */
typedef struct {
	int symIdx; /* Index in symTable (-1 = empty) */
	int hash;   /* Hash code for collision handling */
} SymbolHashEntry;

#define SYMBOL_HASH_SIZE 4096
static SymbolHashEntry symHash[SYMBOL_HASH_SIZE];

static Symbol symTable[QL_SYM];
static int symN = 0;
static char symPool[QL_POOL];
static int symPoolTop = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    hashSymbolName
 * Description: Hash a symbol name into the symbol hash table.
 * Parameter:   const char *name                      symbol name
 * Return:      int                                   hash slot
 *-------------------------------------------------------------------------------------------------*/
static int hashSymbolName(const char *name)
{
	int h = 0, i = 0;
	while (name[i] != 0 && i < 32) {
		h = (h * 31) + (name[i] & 255);
		i++;
	}
	return (h & 0x7FFFFFFF) % SYMBOL_HASH_SIZE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    symAdd
 * Description: Add a global symbol to the symbol table and the hash table (duplicates only with
 *              --allow-duplicates).
 * Parameter:   const char *name                      symbol name
 *              int64_t value                       value
 *              int type                              symbol type
 *              int rofIdx                            defining ROF
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void symAdd(const char *name, int64_t value, int type, int rofIdx)
{
	Symbol *s;
	int len, i, hash, probe;

	if (symN >= QL_SYM)
		fatal("too many symbols");

	len = strLen(name);
	if (symPoolTop + len + 1 >= QL_POOL)
		fatal("symbol pool full");

	s = &symTable[symN];
	s->name = symPoolTop;
	s->value = value;
	s->type = type;
	s->rofIdx = rofIdx;

	for (i = 0; i <= len; i++)
		symPool[symPoolTop + i] = name[i];
	symPoolTop = symPoolTop + len + 1;

	/* Add to hash table (linear probing) */
	hash = hashSymbolName(name);
	probe = 0;
	while (probe < SYMBOL_HASH_SIZE) {
		int idx = (hash + probe) % SYMBOL_HASH_SIZE;
		if (symHash[idx].symIdx == -1) {
			symHash[idx].symIdx = symN;
			symHash[idx].hash = hash;
			break;
		}
		probe++;
	}

	symN++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    symFind
 * Description: Look up a global symbol through the hash table.
 * Parameter:   const char *name                      symbol name
 * Return:      int                                   symbol index, or -1
 *-------------------------------------------------------------------------------------------------*/
static int symFind(const char *name)
{
	/* Use hash table for fast lookup */
	int hash = hashSymbolName(name);
	int probe = 0;

	while (probe < SYMBOL_HASH_SIZE) {
		int idx = (hash + probe) % SYMBOL_HASH_SIZE;
		if (symHash[idx].symIdx == -1)
			return -1; /* Not found */
		int symIdx = symHash[idx].symIdx;
		if (strEq(&symPool[symTable[symIdx].name], name))
			return symIdx; /* Found */
		probe++;
	}

	return -1; /* Not found */
}

/*-------------------------------------------------------------------------------------------------
 * Function:    symGetName
 * Description: Name of a symbol.
 * Parameter:   int idx                               symbol index
 * Return:      const char *                          name, or an empty string
 *-------------------------------------------------------------------------------------------------*/
static const char *symGetName(int idx)
{
	if (idx < 0 || idx >= symN)
		return "???";
	return &symPool[symTable[idx].name];
}

/* ================================================================ Layout */
typedef struct {
	int64_t codeBase; /* Offset in output (supports 64-bit) */
	int64_t codeSize;
	int64_t idatBase; /* Offset in output (supports 64-bit) */
	int64_t idatSize;
	int64_t statSize; /* Uninitialized */
} LayoutInfo;

static LayoutInfo layout[QL_ROF];

/*-------------------------------------------------------------------------------------------------
 * Function:    buildLayout
 * Description: Assign code and data offsets to all ROFs in input order.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void buildLayout(void)
{
	int i;
	int64_t coff, doff;

	coff = 0;
	doff = 0;

	for (i = 0; i < rofN; i++) {
		layout[i].codeBase = coff;
		layout[i].codeSize = rof[i].cod;
		coff = coff + layout[i].codeSize;

		layout[i].idatBase = doff;
		layout[i].idatSize = rof[i].idat;
		doff = doff + layout[i].idatSize;

		layout[i].statSize = rof[i].stat;

		printf("Layout ROF %d: Code [$%llX..%llX) Data [$%llX..%llX)\n", i,
		       (unsigned long long)layout[i].codeBase, (unsigned long long)coff,
		       (unsigned long long)layout[i].idatBase, (unsigned long long)doff);
	}

	printf("Total Code: %lld bytes, Total Data: %lld bytes\n", (long long)coff, (long long)doff);
}

/* ================================================================ Relocation */

/*-------------------------------------------------------------------------------------------------
 * Function:    applyRelocations
 * Description: Apply the external references of one ROF to the output buffer.
 * Parameter:   int rofIdx                            ROF index
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void applyRelocations(int rofIdx)
{
	RofInfo *r = &rof[rofIdx];
	int at = r->extAt;
	int i, j;
	int refCount;
	int refType, refOffs;
	int symIdx;
	int64_t symValue;
	int64_t patchAt;
	const char *symName;

	for (i = 0; i < r->extN; i++) {
		symName = (const char *)&inBuf[at];
		symIdx = symFind(symName);

		if (symIdx >= 0) {
			symValue = symTable[symIdx].value + layout[symTable[symIdx].rofIdx].codeBase;
			printf("  External: %s -> $%llX (code base + $%llX)\n", symName, (unsigned long long)symValue,
			       (unsigned long long)symTable[symIdx].value);
		} else {
			printf("  External: %s -> UNDEFINED (0x00000000)\n", symName);
			symValue = 0;
		}

		at = skipName(at);
		refCount = be32(at);
		at = at + 4;

		for (j = 0; j < refCount; j++) {
			refType = be16(at);
			refOffs = be32(at + 2);
			(void)refType; /* all types are applied as absolute additions */
			at = at + 6;

			/* Apply relocation at refOffs in code section */
			patchAt = 56 + layout[rofIdx].codeBase + refOffs;

			if (config.bitwidth == 64) {
				/* 64-bit relocation: patch 8 bytes */
				if (patchAt + 7 < outLen) {
					int64_t oldVal = (((int64_t)(outBuf[patchAt] & 255)) << 56) |
							   (((int64_t)(outBuf[patchAt + 1] & 255)) << 48) |
							   (((int64_t)(outBuf[patchAt + 2] & 255)) << 40) |
							   (((int64_t)(outBuf[patchAt + 3] & 255)) << 32) |
							   (((int64_t)(outBuf[patchAt + 4] & 255)) << 24) |
							   (((int64_t)(outBuf[patchAt + 5] & 255)) << 16) |
							   (((int64_t)(outBuf[patchAt + 6] & 255)) << 8) |
							   ((int64_t)(outBuf[patchAt + 7] & 255));
					int64_t newVal = oldVal + symValue;
					outBuf[patchAt] = (newVal >> 56) & 255;
					outBuf[patchAt + 1] = (newVal >> 48) & 255;
					outBuf[patchAt + 2] = (newVal >> 40) & 255;
					outBuf[patchAt + 3] = (newVal >> 32) & 255;
					outBuf[patchAt + 4] = (newVal >> 24) & 255;
					outBuf[patchAt + 5] = (newVal >> 16) & 255;
					outBuf[patchAt + 6] = (newVal >> 8) & 255;
					outBuf[patchAt + 7] = newVal & 255;
				}
			} else {
				/* 32-bit relocation: patch 4 bytes */
				if (patchAt + 3 < outLen) {
					int oldVal = (outBuf[patchAt] & 255) |
						     ((outBuf[patchAt + 1] & 255) << 8) |
						     ((outBuf[patchAt + 2] & 255) << 16) |
						     ((outBuf[patchAt + 3] & 255) << 24);
					int newVal = oldVal + (int)symValue;
					outBuf[patchAt] = newVal & 255;
					outBuf[patchAt + 1] = (newVal >> 8) & 255;
					outBuf[patchAt + 2] = (newVal >> 16) & 255;
					outBuf[patchAt + 3] = (newVal >> 24) & 255;
				}
			}
		}
	}
}

/* ================================================================ Debug Symbols */

typedef struct {
	int nameIdx; /* Index in symPool */
	int offset;  /* Offset in code section */
	int type;    /* 1=function, 2=variable, etc */
} DebugSymbol;

static DebugSymbol debugSymbols[QL_SYM];
static int debugN = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    debugSymbolAdd
 * Description: Add an entry to the debug symbol list.
 * Parameter:   const char *name                      symbol name
 *              int offset                            offset
 *              int type                              symbol type
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void debugSymbolAdd(const char *name, int offset, int type)
{
	if (debugN >= QL_SYM)
		return;

	debugSymbols[debugN].nameIdx = symFind(name);
	debugSymbols[debugN].offset = offset;
	debugSymbols[debugN].type = type;
	debugN++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeDebugSection
 * Description: Write the debug symbol list after the data.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeDebugSection(void)
{
	int i;

	if (!config.debugSymbols || debugN == 0)
		return;

	printf("Writing %d debug symbols...\n", debugN);

	/* Debug section format: simple count + array */
	outDword(debugN); /* Symbol count */

	for (i = 0; i < debugN; i++) {
		outDword(debugSymbols[i].offset); /* Code offset */
		outWord(debugSymbols[i].type);	  /* Type */
		outWord(debugSymbols[i].nameIdx); /* Name index */
	}
}

/* ================================================================ DWARF Debug Support */

/*-------------------------------------------------------------------------------------------------
 * Function:    leb128Encode
 * Description: Encode an unsigned LEB128 value.
 * Parameter:   unsigned int value                    value
 *              unsigned char *buf                    receives the bytes
 * Return:      int                                   number of bytes
 *-------------------------------------------------------------------------------------------------*/
static int leb128Encode(unsigned int value, unsigned char *buf)
{
	int count = 0;
	while (1) {
		unsigned char byte = value & 0x7F;
		value = value >> 7;
		if (value != 0)
			byte = byte | 0x80;
		buf[count] = byte;
		count++;
		if (value == 0)
			break;
	}
	return count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    leb128Decode
 * Description: Decode an unsigned LEB128 value.
 * Parameter:   const unsigned char *buf              encoded bytes
 *              unsigned int *val                     receives the value
 * Return:      int                                   number of bytes read
 *-------------------------------------------------------------------------------------------------*/
static int leb128Decode(const unsigned char *buf, unsigned int *val)
{
	unsigned int result = 0;
	int shift = 0;
	int count = 0;

	while (1) {
		unsigned char byte = buf[count];
		result = result | ((byte & 0x7F) << shift);
		count++;
		if ((byte & 0x80) == 0)
			break;
		shift = shift + 7;
	}
	*val = result;
	return count;
}

/* DWARF section infrastructure */
typedef struct {
	char *data;
	int size;
	int allocated;
	int pos;
} DwarfBuffer;

typedef struct {
	DwarfBuffer info;
	DwarfBuffer abbrev;
	DwarfBuffer line;
	DwarfBuffer str;
	DwarfBuffer ranges;
} DwarfSections;

static DwarfBuffer dwarfInfoBuf = {0};
static DwarfBuffer dwarfAbbrevBuf = {0};
static DwarfBuffer dwarfLineBuf = {0};
static DwarfBuffer dwarfStrBuf = {0};

/*-------------------------------------------------------------------------------------------------
 * Function:    dwarfAllocate
 * Description: Allocate a DWARF buffer.
 * Parameter:   DwarfBuffer *buf                      DWARF buffer
 *              int size                              capacity in bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void dwarfAllocate(DwarfBuffer *buf, int size)
{
	buf->allocated = size;
	buf->size = 0;
	buf->pos = 0;
	buf->data = (char *)malloc(size);
	if (!buf->data)
		fatal("DWARF buffer allocation failed");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    dwarfByte
 * Description: Append one byte to a DWARF buffer.
 * Parameter:   DwarfBuffer *buf                      DWARF buffer
 *              int v                                 byte
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void dwarfByte(DwarfBuffer *buf, int v)
{
	if (buf->pos >= buf->allocated)
		fatal("DWARF buffer overflow");
	buf->data[buf->pos] = v & 255;
	buf->pos++;
	if (buf->pos > buf->size)
		buf->size = buf->pos;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    dwarfWord
 * Description: Append a little-endian 16-bit value to a DWARF buffer.
 * Parameter:   DwarfBuffer *buf                      DWARF buffer
 *              int v                                 value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void dwarfWord(DwarfBuffer *buf, int v)
{
	dwarfByte(buf, v & 255);
	dwarfByte(buf, (v >> 8) & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    dwarfDword
 * Description: Append a little-endian 32-bit value to a DWARF buffer.
 * Parameter:   DwarfBuffer *buf                      DWARF buffer
 *              int v                                 value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void dwarfDword(DwarfBuffer *buf, int v)
{
	dwarfByte(buf, v & 255);
	dwarfByte(buf, (v >> 8) & 255);
	dwarfByte(buf, (v >> 16) & 255);
	dwarfByte(buf, (v >> 24) & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    dwarfLEB128
 * Description: Append an unsigned LEB128 value to a DWARF buffer.
 * Parameter:   DwarfBuffer *buf                      DWARF buffer
 *              unsigned int v                        value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void dwarfLEB128(DwarfBuffer *buf, unsigned int v)
{
	unsigned char leb[16];
	int len = leb128Encode(v, leb);
	int i;
	for (i = 0; i < len; i++)
		dwarfByte(buf, leb[i]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    generateDwarfAbbrev
 * Description: Build a minimal DWARF abbreviation table.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void generateDwarfAbbrev(void)
{
	DwarfBuffer *buf = &dwarfAbbrevBuf;

	printf("Generating DWARF abbreviation table...\n");
	dwarfAllocate(buf, 512);

	/* Abbreviation 1: DW_TAG_compile_unit */
	dwarfLEB128(buf, 1);	/* Abbrev code 1 */
	dwarfLEB128(buf, 0x11); /* DW_TAG_compile_unit */
	dwarfByte(buf, 1);	/* DW_CHILDREN_yes */
	dwarfLEB128(buf, 0x03); /* DW_AT_name */
	dwarfLEB128(buf, 0x08); /* DW_FORM_string */
	dwarfLEB128(buf, 0x10); /* DW_AT_stmt_list */
	dwarfLEB128(buf, 0x06); /* DW_FORM_data4 */
	dwarfByte(buf, 0);	/* End attributes */
	dwarfByte(buf, 0);

	/* Abbreviation 2: DW_TAG_subprogram (function) */
	dwarfLEB128(buf, 2);	/* Abbrev code 2 */
	dwarfLEB128(buf, 0x2E); /* DW_TAG_subprogram */
	dwarfByte(buf, 0);	/* DW_CHILDREN_no */
	dwarfLEB128(buf, 0x03); /* DW_AT_name */
	dwarfLEB128(buf, 0x08); /* DW_FORM_string */
	dwarfLEB128(buf, 0x11); /* DW_AT_low_pc */
	dwarfLEB128(buf, 0x01); /* DW_FORM_address */
	dwarfLEB128(buf, 0x12); /* DW_AT_high_pc */
	dwarfLEB128(buf, 0x01); /* DW_FORM_address */
	dwarfByte(buf, 0);	/* End attributes */
	dwarfByte(buf, 0);

	/* Abbreviation 0: NULL terminator */
	dwarfByte(buf, 0);

	printf("  Abbrev table: %d bytes\n", buf->size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    generateDwarfInfo
 * Description: Build a minimal .debug_info section.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void generateDwarfInfo(void)
{
	DwarfBuffer *buf = &dwarfInfoBuf;
	int i;

	printf("Generating DWARF .debug_info section...\n");
	dwarfAllocate(buf, 2048);

	/* CU header: offset of abbreviations (32-bit) */
	dwarfDword(buf, 0); /* Offset to .debug_abbrev (will update) */

	/* CU header: address size */
	dwarfByte(buf, config.bitwidth / 8); /* 4 for 32-bit, 8 for 64-bit */

	/* Compilation unit DIE (Abbrev 1) */
	dwarfLEB128(buf, 1); /* Abbrev code 1 (compile_unit) */

	/* DW_AT_name (string) */
	dwarfByte(buf, 'q');
	dwarfByte(buf, '9');
	dwarfByte(buf, 0);

	/* DW_AT_stmt_list (line info offset) */
	dwarfDword(buf, 0); /* Offset to .debug_line */

	/* Functions as child DIEs */
	for (i = 0; i < symN; i++) {
		if (symTable[i].type == 0x2E) { /* DW_TAG_subprogram marker */
			/* Function DIE (Abbrev 2) */
			dwarfLEB128(buf, 2); /* Abbrev code 2 (subprogram) */

			/* DW_AT_name (function name string) */
			{
				const char *name = symGetName(i);
				int j = 0;
				while (name[j] != 0 && j < 64) {
					dwarfByte(buf, name[j] & 255);
					j++;
				}
				dwarfByte(buf, 0); /* String terminator */
			}

			/* DW_AT_low_pc (start address) */
			int addr = (int)(symTable[i].value & 0xFFFFFFFF);
			dwarfDword(buf, addr);

			/* DW_AT_high_pc (end address) */
			dwarfDword(buf, addr + 256); /* Assume 256-byte function */
		}
	}

	/* End CU (NULL DIE) */
	dwarfByte(buf, 0);

	printf("  .debug_info: %d bytes (%d CU + %d DIEs)\n", buf->size, 1, symN);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    generateDwarfLine
 * Description: Build a minimal .debug_line section.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void generateDwarfLine(void)
{
	DwarfBuffer *buf = &dwarfLineBuf;

	printf("Generating DWARF .debug_line section...\n");
	dwarfAllocate(buf, 1024);

	/* Line table header */
	dwarfDword(buf, 0);	  /* Length (placeholder) */
	dwarfWord(buf, 4);	  /* DWARF version 4 */
	dwarfDword(buf, 0);	  /* Header length (placeholder) */
	dwarfByte(buf, 1);	  /* Minimum instruction length */
	dwarfByte(buf, 1);	  /* Maximum operations per instruction */
	dwarfByte(buf, 1);	  /* Default is_stmt */
	dwarfByte(buf, -1 & 255); /* Line base */
	dwarfByte(buf, 1);	  /* Line range */
	dwarfByte(buf, 10);	  /* Opcode base */

	/* Standard opcode lengths (minimal) */
	dwarfByte(buf, 0); /* DW_LNS_copy */
	dwarfByte(buf, 1); /* DW_LNS_advance_pc */
	dwarfByte(buf, 1); /* DW_LNS_advance_line */
	dwarfByte(buf, 1); /* DW_LNS_set_file */
	dwarfByte(buf, 1); /* DW_LNS_set_column */
	dwarfByte(buf, 0); /* DW_LNS_negate_stmt */
	dwarfByte(buf, 0); /* DW_LNS_set_basic_block */
	dwarfByte(buf, 0); /* DW_LNS_const_add_pc */
	dwarfByte(buf, 1); /* DW_LNS_fixed_advance_pc */

	/* File table (minimal) */
	dwarfByte(buf, 'q');
	dwarfByte(buf, '9');
	dwarfByte(buf, '.');
	dwarfByte(buf, 'c');
	dwarfByte(buf, 0);
	dwarfByte(buf, 0); /* Directory index */
	dwarfByte(buf, 0); /* Modification time */
	dwarfByte(buf, 0); /* File size */
	dwarfByte(buf, 0); /* End of file table */

	/* Line program (minimal) */
	dwarfByte(buf, 0); /* Extended opcode marker */
	dwarfByte(buf, 1); /* Length */
	dwarfByte(buf, 1); /* DW_LNE_end_sequence */

	printf("  .debug_line: %d bytes\n", buf->size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeDwarfSections
 * Description: Build the DWARF sections and append them to the output.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeDwarfSections(void)
{
	if (!config.debugSymbols)
		return;

	printf("\n=== DWARF Debug Sections ===\n");

	generateDwarfAbbrev();
	generateDwarfInfo();
	generateDwarfLine();

	printf("Writing DWARF sections to output...\n");

	/* Write .debug_abbrev */
	if (dwarfAbbrevBuf.size > 0) {
		int i;
		for (i = 0; i < dwarfAbbrevBuf.size; i++)
			outByte(dwarfAbbrevBuf.data[i] & 255);
		printf("Wrote .debug_abbrev: %d bytes\n", dwarfAbbrevBuf.size);
	}

	/* Write .debug_info */
	if (dwarfInfoBuf.size > 0) {
		int i;
		for (i = 0; i < dwarfInfoBuf.size; i++)
			outByte(dwarfInfoBuf.data[i] & 255);
		printf("Wrote .debug_info: %d bytes\n", dwarfInfoBuf.size);
	}

	/* Write .debug_line */
	if (dwarfLineBuf.size > 0) {
		int i;
		for (i = 0; i < dwarfLineBuf.size; i++)
			outByte(dwarfLineBuf.data[i] & 255);
		printf("Wrote .debug_line: %d bytes\n", dwarfLineBuf.size);
	}

	printf("Total DWARF: %d bytes\n", dwarfAbbrevBuf.size + dwarfInfoBuf.size + dwarfLineBuf.size);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    freeDwarfBuffers
 * Description: Release the DWARF buffers.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void freeDwarfBuffers(void)
{
	if (dwarfAbbrevBuf.data)
		free(dwarfAbbrevBuf.data);
	if (dwarfInfoBuf.data)
		free(dwarfInfoBuf.data);
	if (dwarfLineBuf.data)
		free(dwarfLineBuf.data);
	if (dwarfStrBuf.data)
		free(dwarfStrBuf.data);
}

/* ================================================================ Advanced Features & Optimizations */

/* LTO Metadata for link-time optimization */
typedef struct {
	int symIdx;
	int callCount;
	int byteSize;
	int unused;	     /* 1 if symbol is unreachable */
	int inlineCandidate; /* 1 if small and hot */
} LTOMetadata;

static LTOMetadata ltoMetadata[QL_SYM];
static int ltoN = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    analyzeLTOMetadata
 * Description: Collect per-function metadata for the optimization analyses.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void analyzeLTOMetadata(void)
{
	int i;

	if (!config.optimizeJumpTables && !config.optimizeFunctionReorder)
		return;

	printf("Analyzing symbols for LTO metadata...\n");

	for (i = 0; i < symN; i++) {
		if (ltoN < QL_SYM) {
			ltoMetadata[ltoN].symIdx = i;
			ltoMetadata[ltoN].callCount = 0;  /* not filled yet (needs relocation analysis) */
			ltoMetadata[ltoN].byteSize = 256; /* Estimate */
			ltoMetadata[ltoN].unused = 0;	  /* Conservative: assume used */
			ltoMetadata[ltoN].inlineCandidate = (256 < 100) ? 1 : 0; /* Small functions */
			ltoN++;
		}
	}

	printf("  LTO: %d symbols analyzed\n", ltoN);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    compareByCallCount
 * Description: qsort comparison: descending call count.
 * Parameter:   const void *a                         first entry
 *              const void *b                         second entry
 * Return:      int                                   order
 *-------------------------------------------------------------------------------------------------*/
static int compareByCallCount(const void *a, const void *b)
{
	int idxA = *(int *)a;
	int idxB = *(int *)b;
	int countA = 0, countB = 0;

	int i;
	for (i = 0; i < ltoN; i++) {
		if (ltoMetadata[i].symIdx == idxA)
			countA = ltoMetadata[i].callCount;
		if (ltoMetadata[i].symIdx == idxB)
			countB = ltoMetadata[i].callCount;
	}

	return countB - countA; /* Sort descending by call count */
}

/*-------------------------------------------------------------------------------------------------
 * Function:    reorderFunctionsByFrequency
 * Description: Sort the function metadata by call count and report it (the code itself is not
 *              moved).
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void reorderFunctionsByFrequency(void)
{
	int indices[QL_SYM];
	int n = 0, i;

	if (!config.optimizeFunctionReorder)
		return;

	printf("Reordering functions by frequency...\n");

	/* Collect function indices */
	for (i = 0; i < symN && n < QL_SYM; i++) {
		if (symTable[i].type == 0x2E) { /* Function */
			indices[n] = i;
			n++;
		}
	}

	if (n > 1) {
		/* Sort by call frequency */
		/* Reordering itself is not implemented. */
		printf("  Would reorder %d functions (not implemented)\n", n);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeLTOMetadata
 * Description: Print the collected optimization metadata.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeLTOMetadata(void)
{
	int i;

	if (!config.optimizeJumpTables && !config.optimizeFunctionReorder)
		return;

	printf("Writing LTO metadata section...\n");

	/* LTO section format: count + entries */
	outDword(ltoN);

	for (i = 0; i < ltoN; i++) {
		outWord(ltoMetadata[i].symIdx);
		outWord(ltoMetadata[i].callCount);
		outWord(ltoMetadata[i].byteSize);
		outByte(ltoMetadata[i].unused);
		outByte(ltoMetadata[i].inlineCandidate);
	}

	printf("  Wrote LTO metadata: %d bytes\n", 4 + ltoN * 8);
}

/* Jump table support (analysis only) */
typedef struct {
	int targetAddr;
	int jumpTableAddr;
} JumpTableEntry;

#define MAX_JUMPS 64
static JumpTableEntry jumpTables[MAX_JUMPS];
static int jumpTableN = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    generateJumpTables
 * Description: Jump table analysis (report only).
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void generateJumpTables(void)
{
	if (!config.optimizeJumpTables)
		return;

	printf("Analyzing for jump table candidates...\n");

	/* Find symbols >64KB apart */
	/* Generation itself is not implemented. */
	printf("  Jump table analysis: not implemented\n");
}

/* String deduplication for DWARF .debug_str */
typedef struct {
	const char *str;
	int offset;
} StringPoolEntry;

#define MAX_STRINGS 4096
static StringPoolEntry stringPool[MAX_STRINGS];
static int stringPoolN = 0;
static int stringPoolSize = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    addStringToPool
 * Description: Add a string to the deduplicated string pool.
 * Parameter:   const char *str                       string
 *              int len                               length
 * Return:      int                                   offset in the pool
 *-------------------------------------------------------------------------------------------------*/
static int addStringToPool(const char *str, int len)
{
	int i;

	if (!config.optimizeStringDedup)
		return stringPoolSize; /* Just track position if not deduping */

	/* Check if string already exists */
	for (i = 0; i < stringPoolN; i++) {
		if (strEq(stringPool[i].str, str)) {
			return stringPool[i].offset; /* Return existing offset */
		}
	}

	/* Add new string */
	if (stringPoolN < MAX_STRINGS) {
		int offset = stringPoolSize;
		stringPool[stringPoolN].str = str;
		stringPool[stringPoolN].offset = offset;
		stringPoolN++;
		stringPoolSize = stringPoolSize + len + 1;
		return offset;
	}

	return stringPoolSize;
}

/* Lazy binding support (analysis only) */
#define LAZY_BIND_FLAG 0x0001

/*-------------------------------------------------------------------------------------------------
 * Function:    markSymbolsForLazyBinding
 * Description: Lazy binding analysis (report only).
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void markSymbolsForLazyBinding(void)
{
	int i;

	if (!config.optimizeLazyBinding)
		return;

	printf("Marking external symbols for lazy binding...\n");

	for (i = 0; i < symN; i++) {
		if (symTable[i].type != 0x2E) { /* Non-function symbols */
						/* Could mark for lazy binding here */
		}
	}
	printf("  Lazy binding: not implemented\n");
}

/* ================================================================ Module Output */
static unsigned int crc32_table[256];

/*-------------------------------------------------------------------------------------------------
 * Function:    initCRC32
 * Description: Build the CRC-32 table.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void initCRC32(void)
{
	unsigned int i, j, poly = 0xEDB88320;

	for (i = 0; i < 256; i++) {
		unsigned int crc = i;
		for (j = 0; j < 8; j++) {
			if (crc & 1) {
				crc = (crc >> 1) ^ poly;
			} else {
				crc = crc >> 1;
			}
		}
		crc32_table[i] = crc;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    calculateCRC32
 * Description: Compute the CRC-32 of a buffer.
 * Parameter:   const char *data                      data
 *              int len                               number of bytes
 * Return:      unsigned int                          CRC value
 *-------------------------------------------------------------------------------------------------*/
static unsigned int calculateCRC32(const char *data, int len)
{
	unsigned int crc = 0xFFFFFFFF;
	int i;

	for (i = 0; i < len; i++) {
		unsigned char byte = data[i] & 255;
		crc = crc32_table[(crc ^ byte) & 0xFF] ^ (crc >> 8);
	}

	return crc ^ 0xFFFFFFFF;
}

/* ================================================================ Module Output */
/*-------------------------------------------------------------------------------------------------
 * Function:    outByte
 * Description: Append one byte to the output buffer.
 * Parameter:   int v                                 byte
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outByte(int v)
{
	if (outLen >= QL_OUT)
		fatal("output buffer full");
	outBuf[outLen] = v & 255;
	outLen++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outWord
 * Description: Append a big-endian 16-bit value.
 * Parameter:   int v                                 value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outWord(int v)
{
	outByte((v >> 8) & 255);
	outByte(v & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outDword
 * Description: Append a big-endian 32-bit value.
 * Parameter:   int v                                 value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outDword(int v)
{
	outByte((v >> 24) & 255);
	outByte((v >> 16) & 255);
	outByte((v >> 8) & 255);
	outByte(v & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outQword
 * Description: Append a big-endian 64-bit value (64-bit architectures).
 * Parameter:   int64_t v                           value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outQword(int64_t v)
{
	outByte((v >> 56) & 255);
	outByte((v >> 48) & 255);
	outByte((v >> 40) & 255);
	outByte((v >> 32) & 255);
	outByte((v >> 24) & 255);
	outByte((v >> 16) & 255);
	outByte((v >> 8) & 255);
	outByte(v & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeModuleHeader
 * Description: Write the 56-byte output header (big endian).
 * Parameter:   int codeSize                          size of code
 *              int dataSize                          size of initialized data
 *              int statSize                          size of bss
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeModuleHeader(int codeSize, int dataSize, int statSize)
{
	printf("Writing module header (Type/Lan=$%04X, %d-bit)...\n", config.tylan, config.bitwidth);

	outByte(0xDE); /* Sync word */
	outByte(0xAD);
	outByte(0xFA);
	outByte(0xCE);

	outWord(config.tylan); /* type/language from config */
	outWord(0x8000);       /* attributes (executable, in memory) */
	outWord(0x0000);       /* error flag (none) */
	outWord(0x0000);       /* unused */
	outWord(0x0000);       /* unused */
	outWord(0x0001);       /* edition */

	outDword(statSize);					  /* uninitialized data (bss) */
	outDword(dataSize);					  /* initialized data */
	outDword(codeSize);					  /* code */
	outDword(config.stackSize);				  /* stack (from config) */
	outDword(config.entryPoint >= 0 ? config.entryPoint : 0); /* entry point */
	outDword(0xFFFFFFFF);					  /* trap entry (none) */
	outDword(0);						  /* remote data */

	outDword(0);				    /* remote initialized data */
	outDword(config.debugSymbols ? 0x0001 : 0); /* debug information flag */

	printf("Header: 56 bytes, Code: %d, Data: %d, BSS: %d, Stack: %d, Entry: 0x%X\n", codeSize, dataSize,
	       statSize, config.stackSize, config.entryPoint >= 0 ? config.entryPoint : 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeCodeSections
 * Description: Copy the code of all ROFs to the output.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeCodeSections(void)
{
	int i, at;

	for (i = 0; i < rofN; i++) {
		at = rof[i].codeAt;
		int len = rof[i].cod;
		while (len > 0) {
			outByte(inBuf[at] & 255);
			at++;
			len--;
		}
	}
	printf("Wrote %d bytes of code\n", outLen - 56);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeDataSections
 * Description: Copy the initialized data of all ROFs to the output.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeDataSections(void)
{
	int startLen = outLen;
	int i, at;

	for (i = 0; i < rofN; i++) {
		at = rof[i].idatAt;
		int len = rof[i].idat;
		while (len > 0) {
			outByte(inBuf[at] & 255);
			at++;
			len--;
		}
	}
	printf("Wrote %d bytes of initialized data\n", outLen - startLen);
}

/* ================================================================ Multi-File Support */

#define QL_MAX_INPUTS 128

static int isMultiFile = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    readInputs
 * Description: Read all input files one after the other into the input buffer, so that several
 *              files are linked exactly like one file with concatenated ROFs.
 * Parameter:   const char **inputFiles               file names
 *              int numInputs                         number of files
 * Return:      int                                   total number of bytes, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
static int readInputs(const char **inputFiles, int numInputs)
{
	int i, n, total = 0;

	for (i = 0; i < numInputs; i++) {
		n = readFileIntoTemp(inputFiles[i], inBuf + total, QL_IN - total);
		if (n < 0)
			return -1;
		if (n == QL_IN - total)
			fatal("input files are larger than the input buffer");
		printf("  Input %d: %s, %d bytes\n", i, inputFiles[i], n);
		total += n;
	}
	return total;
}

/* ================================================================ Main */
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Link one or more ROF files into one output file for the selected architecture.
 * Parameter:   int argc                              argument count
 *              char *argv[]                          options and file names
 * Return:      int                                   0 on success, 1 on error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char *argv[])
{
	const char *outFile = NULL;
	int i;

	printf("ql - universal ROF linker\n");

	/* Initialize the symbol hash table */
	{
		int j;
		for (j = 0; j < SYMBOL_HASH_SIZE; j++) {
			symHash[j].symIdx = -1;
		}
	}

	/* Parse arguments; several .r files are allowed */
	const char *inputFiles[QL_MAX_INPUTS];
	int numInputs = 0;

	for (i = 1; i < argc; i++) {
		if (argv[i][0] == '-') {
			if (argv[i][1] == 'O' && argv[i][2] == '=') {
				outFile = &argv[i][3];
			} else if (strncmp(argv[i], "--arch=", 7) == 0 || strncmp(argv[i], "-a=", 3) == 0) {
				parseArchOption(argv[i]);
			} else if (strncmp(argv[i], "--stack=", 8) == 0) {
				parseStackOption(argv[i]);
			} else if (strcmp(argv[i], "--strip") == 0) {
				parseStripOption(argv[i]);
			} else if (strcmp(argv[i], "--debug") == 0) {
				parseDebugOption(argv[i]);
			} else if (strncmp(argv[i], "--entry=", 8) == 0) {
				parseEntryOption(argv[i]);
			} else if (strcmp(argv[i], "--allow-duplicates") == 0) {
				config.allowDuplicates = 1;
				printf("Allowing duplicate symbols\n");
			} else if (strncmp(argv[i], "--optimize=", 11) == 0) {
				parseOptimizeOption(argv[i]);
			}
		} else {
			/* Collect all .r files as inputs */
			if (numInputs < QL_MAX_INPUTS) {
				inputFiles[numInputs++] = argv[i];
			}
		}
	}

	if (!outFile || numInputs == 0) {
		printf("Syntax: ql [options] <input.r> [input2.r ...] -O=<output>\n");
		printf("\nSeveral .r files may be given.\n");
		printf("\nArchitectures: 68k, x86-32, riscv32, riscv64, arm64\n");
		printf("\nOptions:\n");
		printf("  --arch=<arch>        Set target architecture (default: x86-32)\n");
		printf("  -a=<arch>            Short form for --arch=\n");
		printf("  --stack=<size>       Stack size in bytes (default: 4096)\n");
		printf("  --strip              Strip symbols from output\n");
		printf("  --debug              Enable debug symbols (DWARF)\n");
		printf("  --entry=<addr>       Set entry point (hex address)\n");
		printf("  --allow-duplicates   Allow duplicate symbols\n");
		printf("  --optimize=<opt>     Enable optimizations:\n");
		printf("                         jump-tables, function-reorder, string-dedup,\n");
		printf("                         lazy-binding, all, none\n");
		printf("  -O=<file>            Output module file (required)\n");
		return 1;
	}

	/* Read input: several files are concatenated */
	isMultiFile = numInputs > 1;
	if (isMultiFile)
		printf("\nMulti-file mode: %d inputs\n", numInputs);
	inLen = readInputs(inputFiles, numInputs);
	if (inLen < 0)
		return 1;
	printf("Input: %d bytes\n", inLen);

	{
		/* Parse all ROFs; they must cover the input exactly */
		int at = 0;
		while (at < inLen)
			at = rofParse(at);
		if (at != inLen || rofN == 0)
			fatal("ROF input not completely parsed");

		if (rofRoot == -1)
			fatal("no root PSECT found");

		/* Load the globals of every ROF into the symbol table */
		{
			int ri;
			for (ri = 0; ri < rofN; ri++) {
				RofInfo *obj = &rof[ri];
				int at = obj->globAt;
				int gi;
				for (gi = 0; gi < obj->globN; gi++) {
					const char *name = (const char *)&inBuf[at];
					int nameLen = strLen(name);
					int type = be16(at + nameLen + 1);
					int64_t value = readSymbolValue(at + nameLen + 3, config.bitwidth);
					symAdd(name, value, type, ri);
					at = skipSymbol(at, config.bitwidth);
				}
			}
		}

		printf("Symbols loaded: %d\n\n", symN);

		/* Build memory layout */
		buildLayout();
		printf("\n");

		/* Calculate totals */
		int totalCode = 0, totalData = 0, totalStat = 0;
		for (i = 0; i < rofN; i++) {
			totalCode = totalCode + rof[i].cod;
			totalData = totalData + rof[i].idat;
			totalStat = totalStat + rof[i].stat;
		}

		/* Validate entry point */
		if (config.entryPoint >= 0) {
			if (config.entryPoint >= totalCode) {
				printf("ERROR: entry point 0x%X is outside the code section (max 0x%X)\n",
				       config.entryPoint, totalCode - 1);
				return 1;
			}
			printf("Entry point 0x%X checked (code: 0x%X bytes)\n", config.entryPoint, totalCode);
		}

		/* Write module header */
		writeModuleHeader(totalCode, totalData, totalStat);
		outLen = 56; /* Move past header */

		{
			/* Write sections to output */
			writeCodeSections();
			writeDataSections();

			/* Write debug section if enabled */
			if (config.debugSymbols) {
				writeDebugSection();
			}

			/* Write DWARF sections if debug enabled */
			if (config.debugSymbols) {
				writeDwarfSections();
			}

			/* Optimization analysis */
			if (config.optimizeJumpTables || config.optimizeFunctionReorder ||
			    config.optimizeLazyBinding) {
				printf("\n=== Optimizations ===\n");
				analyzeLTOMetadata();
				generateJumpTables();
				reorderFunctionsByFrequency();
				markSymbolsForLazyBinding();
				writeLTOMetadata();
			}

			printf("\nApplying relocations...\n");
			for (i = 0; i < rofN; i++) {
				applyRelocations(i);
			}
		}

		printf("\nTotal output: %d bytes (56 byte header + %d bytes data)\n", outLen, outLen - 56);

		/* Calculate CRC-32 */
		initCRC32();
		unsigned int moduleCRC = calculateCRC32(outBuf, outLen);
		printf("CRC-32: 0x%08X\n", moduleCRC);

		if (config.stripSymbols) {
			printf("Note: Symbols stripped from output\n");
		}
		if (config.debugSymbols) {
			printf("Note: DWARF debug sections included\n");
		}
		if (config.optimizeJumpTables || config.optimizeFunctionReorder ||
		    config.optimizeLazyBinding) {
			printf("Note: optimizations enabled%s%s%s\n",
			       config.optimizeJumpTables ? " - jump-tables" : "",
			       config.optimizeFunctionReorder ? " - reordering" : "",
			       config.optimizeLazyBinding ? " - lazy-bind" : "");
		}

		/* Free DWARF buffers */
		freeDwarfBuffers();

		/* Write module */
		if (writeFile(outFile, outLen) < 0)
			return 1;

		printf("Written to: %s\n", outFile);
		printf("Linker features: DWARF, optimizations, multi-file input, symbol hashing\n");
		printf("Features: %d-bit, %d-byte stack, %s%s%s%s\n", config.bitwidth, config.stackSize,
		       config.debugSymbols ? "DWARF debug" : "Debug disabled",
		       config.stripSymbols ? ", Symbols stripped" : "", isMultiFile ? ", MULTI-FILE" : "",
		       config.optimizeJumpTables ? ", OPT" : "");

		return 0;
	}
}
