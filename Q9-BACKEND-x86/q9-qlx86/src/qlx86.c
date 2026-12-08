/*-------------------------------------------------------------------------------------------------
 * File:        qlx86.c
 *
 * Description: qlx86: x86 linker of the Q9 tool chain. Reads ROF objects of qrx86 and writes a
 *              private prototype output or an x86 module candidate (flat QCC inputs). The
 *              inspection modes decode ROF objects and type-1 ROF libraries. Usage: qlx86
 *              --inspect <input.r> | --inspect-library [--library-symbols] <input.l> | --emit-
 *              prototype <input.r> -O=<file> | --emit-module-candidate [-b=2|4|8|16] <input.r>
 *              -O=<file>. Written in the C subset that QCC translates: no unions, no floating
 *              point, fixed tables.
 * Owner:       afoe / cla
 * Version:     0.32
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-18| 0.10| Initial version                                                          | afoe
 * 26-11-26| 0.20| Inspection modes, module candidate                                       | afoe
 * 26-11-30| 0.30| Migration: English, neutral wording, headers                             | cla
 * 26-12-05| 0.31| Fixed-width types instead of long (CODING_RULES 4): reference-area check | cla
 *         |     | with int64_t, flag counters uint32_t                                     |
 * 26-12-08| 0.32| Dynamic tables: input read whole, output, ROF list, layout, symbols and  | ada
 *         |     | name pool grow on demand (no QL_IN/QL_OUT/QL_ROF/QL_SYM/QL_POOL)         |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

/* ================================================================ Constants */
/* Input, output, ROF list, symbols and the name pool have no fixed limit since 2026-12-08: the
   input is read whole, the tables grow on demand (growTable). Offsets stay int, so 2 GiB is the
   bound. */
#define ROF_PROFILE_QCC	     1
#define ROF_PROFILE_NATIVE16 2
#define ROF_PROFILE_NATIVE92 3

static char *inBuf;
static int inLen;
static char *outBuf;
static int outLen, outCap;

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
 * Function:    growTable
 * Description: Make a table hold at least need elements: the capacity doubles (64 at first) and
 *              the new part is cleared, as a static array would be.
 * Parameter:   void *p                               table, NULL at first
 *              int *cap                              capacity in elements, updated
 *              int need                              number of elements needed
 *              size_t elemSize                       size of one element in bytes
 * Return:      void *                                the (possibly moved) table
 *-------------------------------------------------------------------------------------------------*/
static void *growTable(void *p, int *cap, int need, size_t elemSize)
{
	int n;
	char *q;

	if (need <= *cap)
		return p;
	n = *cap > 0 ? *cap * 2 : 64;
	while (n < need) {
		if (n > 0x3FFFFFFF)
			fatal("table larger than 2 GiB");
		n = n * 2;
	}
	q = (char *)realloc(p, (size_t)n * elemSize);
	if (!q)
		fatal("out of memory");
	memset(q + (size_t)*cap * elemSize, 0, (size_t)(n - *cap) * elemSize);
	*cap = n;
	return q;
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
	if (at < 0 || at > inLen - 2)
		fatal("be16: buffer underrun");
	return ((inBuf[at] & 255) << 8) | (inBuf[at + 1] & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    be32
 * Description: Read a big-endian 32-bit value from the input buffer; $FFFFFFFF reads as -1, other
 *              values above 2 GiB are refused.
 * Parameter:   int at                                offset
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int be32(int at)
{
	if (at < 0 || at > inLen - 4)
		fatal("be32: buffer underrun");
	if ((inBuf[at] & 255) == 0xFF && (inBuf[at + 1] & 255) == 0xFF && (inBuf[at + 2] & 255) == 0xFF &&
	    (inBuf[at + 3] & 255) == 0xFF)
		return -1;
	if ((inBuf[at] & 255) >= 0x80)
		fatal("32-bit value is larger than 2 GiB");
	return ((inBuf[at] & 255) << 24) | ((inBuf[at + 1] & 255) << 16) | ((inBuf[at + 2] & 255) << 8) |
	       (inBuf[at + 3] & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    le16
 * Description: Read a little-endian 16-bit value from the input buffer.
 * Parameter:   int at                                offset
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int le16(int at)
{
	if (at < 0 || at + 1 >= inLen)
		fatal("le16: buffer underrun");
	return (inBuf[at] & 255) | ((inBuf[at + 1] & 255) << 8);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    le32
 * Description: Read a little-endian 32-bit value from the input buffer; $FFFFFFFF reads as -1,
 *              other values above 2 GiB are refused.
 * Parameter:   int at                                offset
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int le32(int at)
{
	if (at < 0 || at > inLen - 4)
		fatal("le32: buffer underrun");
	if ((inBuf[at] & 255) == 0xFF && (inBuf[at + 1] & 255) == 0xFF && (inBuf[at + 2] & 255) == 0xFF &&
	    (inBuf[at + 3] & 255) == 0xFF)
		return -1;
	if ((inBuf[at + 3] & 255) >= 0x80)
		fatal("32-bit value is larger than 2 GiB");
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
	if (at < 0 || at >= inLen)
		fatal("name outside the ROF file");
	while (at < inLen && inBuf[at] != 0)
		at++;
	if (at >= inLen)
		fatal("name not terminated in the ROF file");
	return at + 1;
}

/* ================================================================ File I/O */
/*-------------------------------------------------------------------------------------------------
 * Function:    readFile
 * Description: Read a whole file into the input buffer.
 * Parameter:   const char *path                      file name
 * Return:      int                                   number of bytes, or -1
 *-------------------------------------------------------------------------------------------------*/
static int readFile(const char *path)
{
	FILE *fp = fopen(path, "rb");
	long size = 0;
	int n;

	if (!fp) {
		printf("File not found: %s\n", path);
		return -1;
	}
	if (fseek(fp, 0, SEEK_END) != 0 || (size = ftell(fp)) < 0 || fseek(fp, 0, SEEK_SET) != 0) {
		fclose(fp);
		fatal("cannot determine the size of the input file");
	}
	if (size > 0x7FFFFFFE) {
		fclose(fp);
		fatal("input file is larger than 2 GiB");
	}
	free(inBuf);
	inBuf = (char *)malloc((size_t)size + 1);
	if (!inBuf) {
		fclose(fp);
		fatal("out of memory");
	}
	n = (int)fread(inBuf, 1, (size_t)size, fp);
	fclose(fp);
	if (n != (int)size)
		fatal("cannot read the input file");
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
	int tylan;	  /* Type/Language */
	int attrev;	  /* Attributes/Revision */
	int edition;	  /* Edition */
	int stat;	  /* Uninitialized static data */
	int idat;	  /* Initialized data */
	int cod;	  /* Code size */
	int stk;	  /* Stack size */
	int entry;	  /* Entry point */
	int trap;	  /* Trap entry */
	int rem;	  /* Remote data */
	int remIdat;	  /* Remote initialized data */
	int debug;	  /* Debug information */
	int profile;	  /* On-disk format profile */
	int codeInfo;	  /* Edition 9.2 Code Information word */
	int headerExpand; /* Edition 9.2 Header Expansion word */

	int nameAt;  /* Offset in inBuf: PSECT name */
	int codeAt;  /* Offset: code section */
	int idatAt;  /* Offset: initialized data */
	int globAt;  /* Offset: globals list */
	int globN;   /* Global symbol count */
	int extAt;   /* Offset: external refs */
	int extN;    /* External symbol count */
	int extRefN; /* Total external reference records */
	int localAt; /* Offset: local refs */
	int localN;  /* Local symbol count */
	int endAt;   /* Offset after this PSECT in the input stream */
} RofInfo;

typedef struct {
	int codeBase; /* Offset in output */
	int codeSize; /* PSECT code size including alignment padding */
	int idatBase; /* Offset in output */
	int idatSize; /* PSECT initialized-data size including padding */
	int statBase; /* Offset in the implicit BSS area */
	int statSize; /* Uninitialized size including padding */
} LayoutInfo;

static LayoutInfo *layout;      /* one entry per rof[] entry, grown in rofParse */
static int layoutCap;

static RofInfo *rof;
static int rofN = 0, rofCap;
static int rofRoot = -1;

/*-------------------------------------------------------------------------------------------------
 * Function:    readCount
 * Description: Read a table count in the encoding of a ROF profile.
 * Parameter:   int at                                offset
 *              int profile                           ROF_PROFILE_*
 * Return:      int                                   count
 *-------------------------------------------------------------------------------------------------*/
static int readCount(int at, int profile)
{
	if (profile == ROF_PROFILE_QCC)
		return be32(at);
	if (profile == ROF_PROFILE_NATIVE16)
		return le16(at);
	return le32(at);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    countWidth
 * Description: Width of a table count in a ROF profile.
 * Parameter:   int profile                           ROF_PROFILE_*
 * Return:      int                                   2 or 4
 *-------------------------------------------------------------------------------------------------*/
static int countWidth(int profile)
{
	return profile == ROF_PROFILE_NATIVE16 ? 2 : 4;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    readSize
 * Description: Read a size field in the encoding of a ROF profile.
 * Parameter:   int at                                offset
 *              int profile                           ROF_PROFILE_*
 * Return:      int                                   size
 *-------------------------------------------------------------------------------------------------*/
static int readSize(int at, int profile)
{
	if (profile == ROF_PROFILE_QCC)
		return be32(at);
	return le32(at);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rofParse
 * Description: Parse one ROF (PSECT) at an offset of the input: header, name, globals, sections,
 *              external and local references; checks all bounds and records the result in rof[].
 * Parameter:   int at0                               offset of the ROF header
 * Return:      int                                   offset after this ROF
 *-------------------------------------------------------------------------------------------------*/
static int rofParse(int at0)
{
	RofInfo *r;
	int i, at, width, refCount, tailAt;

	rof = (RofInfo *)growTable(rof, &rofCap, rofN + 1, sizeof(RofInfo));
	layout = (LayoutInfo *)growTable(layout, &layoutCap, rofN + 1, sizeof(LayoutInfo));

	r = &rof[rofN];
	rofN++;

	if (at0 < 0 || at0 > inLen - 56)
		fatal("ROF too short for the header (56 bytes)");

	/* Check sync word (0xDEADFACE big-endian) */
	if ((inBuf[at0] & 255) != 0xDE || (inBuf[at0 + 1] & 255) != 0xAD || (inBuf[at0 + 2] & 255) != 0xFA ||
	    (inBuf[at0 + 3] & 255) != 0xCE)
		fatal("not a ROF: sync is not $DEADFACE");

	/* QCC files carry the big-endian series marker 999; native files carry the little-endian
	   series 9 (16-bit counts) or $E9 (edition 9.2 layout). */
	if (be16(at0 + 10) == 999)
		r->profile = ROF_PROFILE_QCC;
	else if (le16(at0 + 10) == 9)
		r->profile = ROF_PROFILE_NATIVE16;
	else if (le16(at0 + 10) == 0x00E9)
		r->profile = ROF_PROFILE_NATIVE92;
	else
		fatal("unsupported ROF series / unknown format");
	if (r->profile == ROF_PROFILE_NATIVE92 && at0 > inLen - 60)
		fatal("ROF 9.2 header truncated");
	width = countWidth(r->profile);

	/* The native x86 profile stores sizes and edition little endian; type/language and
	   attribute/revision stay big-endian words. */
	r->tylan = be16(at0 + 4);
	r->attrev = be16(at0 + 6);
	if (be16(at0 + 8) != 0)
		fatal("ROF is marked as faulty");
	r->edition = r->profile == ROF_PROFILE_QCC ? be16(at0 + 18) : le16(at0 + 18);
	r->stat = readSize(at0 + 20, r->profile);
	r->idat = readSize(at0 + 24, r->profile);
	r->cod = readSize(at0 + 28, r->profile);
	r->stk = readSize(at0 + 32, r->profile);
	r->entry = readSize(at0 + 36, r->profile);
	r->trap = readSize(at0 + 40, r->profile);
	r->rem = readSize(at0 + 44, r->profile);
	r->remIdat = readSize(at0 + 48, r->profile);
	r->debug = readSize(at0 + 52, r->profile);

	/* Edition 9.2 files add a code information and a header expansion word. */
	r->codeInfo = 0;
	r->headerExpand = 0;
	at = at0 + 56;
	if (r->profile == ROF_PROFILE_NATIVE92) {
		r->codeInfo = le16(at0 + 56);
		r->headerExpand = le16(at0 + 58);
		at = at0 + 60;
	}

	/* Parse PSECT name (after fixed header) */
	r->nameAt = at;
	at = skipName(at);

	/* Parse globals */
	r->globN = readCount(at, r->profile);
	r->globAt = at + width;
	at = r->globAt;
	if (r->globN < 0 || r->globN > inLen - at)
		fatal("impossible number of global symbols");
	for (i = 0; i < r->globN; i++) {
		if (at >= inLen)
			fatal("global symbol table truncated");
		at = skipName(at); /* symbol name */
		if (at > inLen - 6)
			fatal("global symbol truncated");
		at = at + 6; /* type (2) + value (4) */
	}

	/* Sections */
	r->codeAt = at;
	if (r->cod < 0 || r->cod > inLen - at)
		fatal("code section outside the file");
	at = at + r->cod;
	r->idatAt = at;
	if (r->idat < 0 || r->idat > inLen - at)
		fatal("data section outside the file");
	at = at + r->idat;
	if (r->remIdat < 0 || r->debug < 0 || r->remIdat > inLen - at || r->debug > inLen - at - r->remIdat)
		fatal("additional sections outside the file");
	at = at + r->remIdat + r->debug;
	if (at < r->idatAt || at > inLen)
		fatal("ROF sections outside the file");

	/* External references */
	r->extN = readCount(at, r->profile);
	r->extAt = at + width;
	at = r->extAt;
	r->extRefN = 0;
	if (r->extN < 0 || r->extN > inLen - at)
		fatal("impossible number of external symbols");
	for (i = 0; i < r->extN; i++) {
		at = skipName(at); /* symbol name */
		refCount = readCount(at, r->profile);
		at = at + width;
		if (refCount < 0 || at > inLen || refCount > (inLen - at) / 6)
			fatal("external relocation table truncated");
		if (r->extRefN > 2147483647 - refCount)
			fatal("too many external relocations");
		r->extRefN += refCount;
		at = at + refCount * 6;
	}

	/* Local references */
	r->localN = readCount(at, r->profile);
	r->localAt = at + width;
	if (r->localN < 0 || r->localAt > inLen || r->localN > (inLen - r->localAt) / 6)
		fatal("local relocation table truncated");
	tailAt = r->localAt + r->localN * 6;

	if (r->profile != ROF_PROFILE_QCC) {
		/* Native files end with a 16-byte zero trailer after the local reference table. */
		if (tailAt + 16 > inLen)
			fatal("native ROF without a complete 16-byte trailer");
		for (i = 0; i < 16; i++) {
			if (inBuf[tailAt + i] != 0)
				fatal("unknown content in the native ROF trailer");
		}
		r->endAt = tailAt + 16;
	} else {
		int commonN;
		if (tailAt > inLen - 4)
			fatal("QCC ROF without common block count");
		commonN = be32(tailAt);
		if (commonN != 0)
			fatal("QCC ROF with unsupported common blocks");
		tailAt += 4;
		r->endAt = tailAt;
	}

	/* Determine root psect: first ROF, or first with type/language set */
	if (rofRoot == -1)
		rofRoot = rofN - 1;
	if (r->tylan != 0 && rofRoot == 0)
		rofRoot = rofN - 1;

	printf("[ROF %d] PSECT: %s  Type/Lan: $%04X  Code: %d  Init: %d  Stat: %d  ", rofN - 1,
	       &inBuf[r->nameAt], r->tylan, r->cod, r->idat, r->stat);
	printf("Globals: %d  External: %d names/%d refs  Local refs: %d\n", r->globN, r->extN, r->extRefN,
	       r->localN);
	if (r->profile == ROF_PROFILE_NATIVE92)
		printf("  Code Information: $%04X  Header Expansion: $%04X\n", r->codeInfo, r->headerExpand);
	return r->endAt;
}

/* ================================================================ Symbol Table */
typedef struct {
	int name;   /* Offset in symPool */
	int value;  /* Address/value */
	int type;   /* 0=reserved, 1=data, 4=code */
	int rofIdx; /* Which ROF defined this */
} Symbol;

static Symbol *symTable;
static int symN = 0, symCap;
static char *symPool;
static int symPoolTop = 0, symPoolCap;

/*-------------------------------------------------------------------------------------------------
 * Function:    symAdd
 * Description: Add a global symbol to the symbol table.
 * Parameter:   const char *name                      symbol name
 *              int value                             offset in its section
 *              int type                              1 data, 2 bss, 4 code
 *              int rofIdx                            defining ROF
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void symAdd(const char *name, int value, int type, int rofIdx)
{
	Symbol *s;
	int len, i;

	symTable = (Symbol *)growTable(symTable, &symCap, symN + 1, sizeof(Symbol));
	len = strLen(name);
	symPool = (char *)growTable(symPool, &symPoolCap, symPoolTop + len + 1, 1);

	s = &symTable[symN];
	s->name = symPoolTop;
	s->value = value;
	s->type = type;
	s->rofIdx = rofIdx;

	for (i = 0; i <= len; i++)
		symPool[symPoolTop + i] = name[i];
	symPoolTop = symPoolTop + len + 1;
	symN++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    symFind
 * Description: Look up a global symbol (latest definition first).
 * Parameter:   const char *name                      symbol name
 * Return:      int                                   symbol index, or -1
 *-------------------------------------------------------------------------------------------------*/
static int symFind(const char *name)
{
	int i;
	for (i = symN - 1; i >= 0; i--) {
		if (strEq(&symPool[symTable[i].name], name))
			return i;
	}
	return -1;
}

/* ================================================================ Layout */

/*-------------------------------------------------------------------------------------------------
 * Function:    alignAreaSize
 * Description: Round an area size up to the alignment.
 * Parameter:   int size                              size
 *              int alignment                         power of two
 * Return:      int                                   aligned size
 *-------------------------------------------------------------------------------------------------*/
static int alignAreaSize(int size, int alignment)
{
	if (size < 0 || size > 0x7FFFFFFF - (alignment - 1))
		fatal("PSECT area size is invalid or too large");
	return (size + alignment - 1) & ~(alignment - 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    addLayoutSize
 * Description: Add two sizes with overflow check.
 * Parameter:   int total                             running total
 *              int size                              size to add
 * Return:      int                                   new total
 *-------------------------------------------------------------------------------------------------*/
static int addLayoutSize(int total, int size)
{
	if (size < 0 || total > 0x7FFFFFFF - size)
		fatal("total size of the PSECT layout is too large");
	return total + size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    buildLayout
 * Description: Assign code, data and bss offsets to all ROFs in input order.
 * Parameter:   int alignment                         area alignment
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void buildLayout(int alignment)
{
	int i, coff, doff, boff;

	coff = 0;
	doff = 0;
	boff = 0;

	for (i = 0; i < rofN; i++) {
		layout[i].codeBase = coff;
		layout[i].codeSize = alignAreaSize(rof[i].cod, alignment);
		coff = addLayoutSize(coff, layout[i].codeSize);

		layout[i].idatBase = doff;
		layout[i].idatSize = alignAreaSize(rof[i].idat, alignment);
		doff = addLayoutSize(doff, layout[i].idatSize);

		layout[i].statSize = alignAreaSize(rof[i].stat, alignment);
		layout[i].statBase = boff;
		boff = addLayoutSize(boff, layout[i].statSize);

		printf("Layout ROF %d: Code [$%X..%X) Init [$%X..%X) Stat %d\n", i, layout[i].codeBase, coff,
		       layout[i].idatBase, doff, layout[i].statSize);
	}

	{
		int totalStat = 0;
		for (i = 0; i < rofN; i++)
			totalStat = addLayoutSize(totalStat, layout[i].statSize);
		printf("Total Stat: %d bytes\n", totalStat);
	}
	printf("Total Code: %d bytes, Total Data: %d bytes\n", coff, doff);
}

/* ================================================================ Relocation */

static void patchLeDword(int at, int value);

/*-------------------------------------------------------------------------------------------------
 * Function:    applyRelocations
 * Description: Apply the external and local references of one ROF to the output buffer (private
 *              QCC profile: PC-relative, EDX-relative and absolute 32-bit fields).
 * Parameter:   int rofIdx                            ROF index
 *              int totalCode                         size of all code
 *              int totalData                         size of all initialized data
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void applyRelocations(int rofIdx, int totalCode, int totalData)
{
	RofInfo *r = &rof[rofIdx];
	int at = r->extAt;
	int i, j, refCount, symIdx, symValue, type, site, outSite, sourceBase;
	const char *symName;

	for (i = 0; i < r->extN; i++) {
		symName = (const char *)&inBuf[at];
		symIdx = symFind(symName);
		if (symIdx < 0 && strncmp(symName, "__offset_", 9) == 0)
			symIdx = symFind(symName + 9);

		if (symIdx < 0) {
			fprintf(stderr, "ERROR: external symbol '%s' is not defined\n", symName);
			exit(1);
		}

		at = skipName(at);
		refCount = be32(at);
		at = at + 4;
		for (j = 0; j < refCount; j++, at += 6) {
			type = be16(at);
			site = be32(at + 2);
			if (symTable[symIdx].type == 4)
				symValue = layout[symTable[symIdx].rofIdx].codeBase + symTable[symIdx].value;
			else if (symTable[symIdx].type == 1)
				symValue = totalCode + layout[symTable[symIdx].rofIdx].idatBase +
					   symTable[symIdx].value;
			else if (symTable[symIdx].type == 2)
				symValue = totalCode + totalData + layout[symTable[symIdx].rofIdx].statBase +
					   symTable[symIdx].value;
			else
				fatal("external reference to an unknown symbol type is not supported");

			if (type == 0x00B8) {
				if (symTable[symIdx].type != 4 || site < 0 || site > r->cod - 4)
					fatal("invalid external PC-relative code reference");
				sourceBase = layout[rofIdx].codeBase;
				outSite = 56 + sourceBase + site;
				patchLeDword(outSite, symValue - (sourceBase + site + 4));
			} else if (type == 0x00B9) {
				if ((symTable[symIdx].type != 1 && symTable[symIdx].type != 2 &&
				     symTable[symIdx].type != 4) ||
				    site < 3 || site > r->cod - 4)
					fatal("invalid external EDX/PIC data reference");
				outSite = 56 + layout[rofIdx].codeBase + site;
				patchLeDword(outSite, symValue - (layout[rofIdx].codeBase + site - 3));
			} else if (type == 0x0038 || type == 0x0018) {
				if (type == 0x0038) {
					if (site < 0 || site > r->cod - 4)
						fatal("external code reference outside the section");
					outSite = 56 + layout[rofIdx].codeBase + site;
				} else {
					if (site < 0 || site > r->idat - 4)
						fatal("external data reference outside the section");
					outSite = 56 + totalCode + layout[rofIdx].idatBase + site;
				}
				patchLeDword(outSite, symValue);
			} else {
				fatal("external relocation type is not supported in the QCC profile");
			}
			printf("  External: %s type=$%04X site=$%X -> $%X\n", symName, type, site, symValue);
		}
	}

	/* Local references rebase section-relative values across PSECTs. */
	at = r->localAt;
	for (i = 0; i < r->localN; i++, at += 6) {
		int targetType = be16(at);
		int site = be32(at + 2);
		int targetValue;
		int inCode = (targetType & 0x20) != 0;
		int sectionBase = 0, sectionSize = 0, relative = 0;
		int sourceBase;
		if (inCode) {
			if (site < 0 || site > r->cod - 4)
				fatal("local code relocation site outside the section");
			sourceBase = 56 + layout[rofIdx].codeBase + site;
		} else {
			if (site < 0 || site > r->idat - 4)
				fatal("local data relocation site outside the section");
			sourceBase = 56 + totalCode + layout[rofIdx].idatBase + site;
		}
		targetValue = (outBuf[sourceBase] & 255) | ((outBuf[sourceBase + 1] & 255) << 8) |
			      ((outBuf[sourceBase + 2] & 255) << 16) | ((outBuf[sourceBase + 3] & 255) << 24);
		if (targetType == 0x003C || targetType == 0x001C || targetType == 0x00BC) {
			sectionBase = layout[rofIdx].codeBase;
			sectionSize = r->cod;
			relative = (targetType & 0x80) != 0;
		} else if (targetType == 0x0039 || targetType == 0x0019 || targetType == 0x00B9) {
			sectionBase = totalCode + layout[rofIdx].idatBase;
			sectionSize = r->idat;
			relative = (targetType & 0x80) != 0;
		} else if (targetType == 0x003A || targetType == 0x001A || targetType == 0x00BA) {
			sectionBase = totalCode + totalData + layout[rofIdx].statBase;
			sectionSize = r->stat;
			relative = (targetType & 0x80) != 0;
		} else {
			fatal("local PIC or unknown relocation type is not supported");
		}
		if (relative) {
			if (!inCode || site < 3)
				fatal("local PIC relocation has an invalid code site");
			targetValue -= 7; /* QRX86 stores the original local value plus its call/pop bias. */
			if (targetValue < 0 || targetValue > sectionSize)
				fatal("local PIC relocation target outside its section");
			patchLeDword(sourceBase,
				     sectionBase + targetValue - (layout[rofIdx].codeBase + site - 3));
		} else {
			if (targetValue < 0 || targetValue > sectionSize)
				fatal("local relocation target outside its section");
			patchLeDword(sourceBase, sectionBase + targetValue);
		}
	}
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
	outBuf = (char *)growTable(outBuf, &outCap, outLen + 1, 1);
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
 * Function:    outLeWord
 * Description: Append a little-endian 16-bit value.
 * Parameter:   int v                                 value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outLeWord(int v)
{
	outByte(v & 255);
	outByte((v >> 8) & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outLeDword
 * Description: Append a little-endian 32-bit value.
 * Parameter:   int v                                 value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void outLeDword(int v)
{
	outByte(v & 255);
	outByte((v >> 8) & 255);
	outByte((v >> 16) & 255);
	outByte((v >> 24) & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    patchLeWord
 * Description: Overwrite a little-endian 16-bit value in the output buffer.
 * Parameter:   int at                                offset
 *              int value                             value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void patchLeWord(int at, int value)
{
	if (at < 0 || at > outLen - 2)
		fatal("header patch outside the output");
	outBuf[at] = value & 255;
	outBuf[at + 1] = (value >> 8) & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    patchLeDword
 * Description: Overwrite a little-endian 32-bit value in the output buffer.
 * Parameter:   int at                                offset
 *              int value                             value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void patchLeDword(int at, int value)
{
	if (at < 0 || at > outLen - 4)
		fatal("header patch outside the output");
	outBuf[at] = value & 255;
	outBuf[at + 1] = (value >> 8) & 255;
	outBuf[at + 2] = (value >> 16) & 255;
	outBuf[at + 3] = (value >> 24) & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    moduleHeaderParity
 * Description: Compute the header parity word of the x86 module header (inverted XOR of the
 *              header words).
 * Parameter:   none
 * Return:      int                                   parity word
 *-------------------------------------------------------------------------------------------------*/
static int moduleHeaderParity(void)
{
	int at, parity;

	parity = 0;
	for (at = 0; at < 0x56; at += 2)
		parity ^= (outBuf[at] & 255) | ((outBuf[at + 1] & 255) << 8);
	return (~parity) & 0xFFFF;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    moduleCrc
 * Description: Compute the 24-bit module CRC over the output buffer.
 * Parameter:   int len                               number of bytes
 * Return:      int                                   CRC value
 *-------------------------------------------------------------------------------------------------*/
static int moduleCrc(int len)
{
	int crc, i, bit;

	crc = 0xFFFFFF;
	for (i = 0; i < len; i++) {
		crc ^= (outBuf[i] & 255) << 16;
		for (bit = 0; bit < 8; bit++) {
			if (crc & 0x800000)
				crc = ((crc << 1) ^ 0x800063) & 0xFFFFFF;
			else
				crc = (crc << 1) & 0xFFFFFF;
		}
	}
	return crc ^ 0xFFFFFF;
}

static void writeCodeSections(void);
static void writeDataSections(void);

/*-------------------------------------------------------------------------------------------------
 * Function:    writeModuleCandidate
 * Description: Write an x86 module: header, name, code, data descriptor, empty reference lists,
 *              parity and CRC. Only for flat QCC inputs without symbols or references.
 * Parameter:   const char *name                      module name
 *              int codeSize                          size of code
 *              int dataSize                          size of initialized data
 *              int statSize                          size of bss
 *              int stackSize                         stack size
 *              int entry                             entry offset in code
 *              int trap                              trap entry offset, or -1
 *              int typeLanguage                      type/language word
 *              int attrRevision                      attributes/revision word
 *              int edition                           edition
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeModuleCandidate(const char *name, int codeSize, int dataSize, int statSize, int stackSize,
				 int entry, int trap, int typeLanguage, int attrRevision, int edition)
{
	int nameAt, codeAt, idataAt, idrefAt, parity, crc, i;
	int moduleType, dataBias, totalDataMemory;

	if (dataSize < 0 || statSize < 0 || dataSize > 0x7FFFFFFF - statSize)
		fatal("total size of the module data area is too large");
	totalDataMemory = dataSize + statSize;

	moduleType = (typeLanguage >> 8) & 255;
	dataBias = 0x80;
	if (moduleType == 4 || moduleType == 12 || moduleType == 13 || moduleType == 14 || moduleType == 15)
		dataBias = 0;

	outLeWord(0x4AFC); /* x86 module sync */
	outLeWord(2);	   /* system revision */
	outLeDword(0);	   /* total size, patched below */
	outLeDword(1);	   /* owner: group 0, user 1 */
	outLeDword(0x58);  /* module name offset */
	outLeWord(0x0555); /* owner/group/world read and execute */
	outLeWord(typeLanguage);
	outLeWord(attrRevision);
	outLeWord(edition);
	outLeDword(0); /* hardware requirements */
	outLeDword(0); /* shared data offset */
	outLeDword(0); /* symbol table offset */
	outLeDword(0); /* execution entry, patched below */
	outLeDword(0); /* no exception entry unless ROF supplies one */
	outLeDword(totalDataMemory);
	outLeDword(stackSize);
	outLeDword(0);	      /* initialized-data descriptor offset */
	outLeDword(0);	      /* relocation-list offset */
	outLeDword(0);	      /* init routine */
	outLeDword(0);	      /* termination routine */
	outLeDword(dataBias); /* target-specific symbol-bias convention */
	outLeDword(0);	      /* code bias */
	outLeWord(0);	      /* ident */
	for (i = 0; i < 8; i++)
		outByte(0); /* reserved */
	outLeWord(0);	    /* header parity */
	if (outLen != 0x58)
		fatal("internal x86 module header has the wrong size");

	nameAt = outLen;
	for (i = 0; name[i] != 0; i++)
		outByte(name[i]);
	outByte(0);
	while (outLen & 7)
		outByte(0);
	codeAt = outLen;
	if (entry < 0 || entry >= codeSize)
		fatal("entry point outside the code area");
	if (trap != -1 && (trap < 0 || trap >= codeSize))
		fatal("trap entry outside the code area");
	writeCodeSections();
	while (outLen & 3)
		outByte(0);
	idataAt = outLen;
	outLeDword(statSize); /* zero-fill range */
	outLeDword(dataSize); /* initialized-data range */
	writeDataSections();
	idrefAt = outLen;
	outLeWord(0); /* first list: high word */
	outLeWord(0); /* first list: terminating count */
	outLeWord(0); /* second list: high word */
	outLeWord(0); /* second list: terminating count */
	if ((outLen + 3) & 1)
		outByte(0);

	patchLeDword(0x04, outLen + 3);
	patchLeDword(0x0C, nameAt);
	patchLeDword(0x24, codeAt + entry);
	if (trap != -1)
		patchLeDword(0x28, codeAt + trap);
	patchLeDword(0x2C, totalDataMemory);
	patchLeDword(0x30, stackSize);
	patchLeDword(0x34, idataAt);
	patchLeDword(0x38, idrefAt);
	parity = moduleHeaderParity();
	patchLeWord(0x56, parity);
	crc = moduleCrc(outLen);
	outByte(crc >> 16);
	outByte(crc >> 8);
	outByte(crc);
	printf("x86 module candidate: header=88 code@%d idata@%d idref@%d size=%d\n", codeAt, idataAt,
	       idrefAt, outLen);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseAlignmentOption
 * Description: Parse the -b=N alignment option.
 * Parameter:   const char *arg                       option text
 * Return:      int                                   2, 4, 8 or 16
 *-------------------------------------------------------------------------------------------------*/
static int parseAlignmentOption(const char *arg)
{
	if (strEq(arg, "-b=2"))
		return 2;
	if (strEq(arg, "-b=4"))
		return 4;
	if (strEq(arg, "-b=8"))
		return 8;
	if (strEq(arg, "-b=16"))
		return 16;
	fatal("-b must be 2, 4, 8 or 16");
	return 2;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writePrototypeHeader
 * Description: Write the 56-byte header of the private prototype output (not a loadable module).
 * Parameter:   int codeSize                          size of code
 *              int dataSize                          size of initialized data
 *              int statSize                          size of bss
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writePrototypeHeader(int codeSize, int dataSize, int statSize)
{
	printf("Writing private QCC prototype header (not a loadable module)...\n");

	outByte(0xDE); /* Sync word */
	outByte(0xAD);
	outByte(0xFA);
	outByte(0xCE);

	outWord(0x0000); /* type/language (0 = user program) */
	outWord(0x8000); /* attributes (executable, in memory) */
	outWord(0x0000); /* error flag (none) */
	outWord(0x0000); /* unused */
	outWord(0x0000); /* unused */
	outWord(0x0001); /* edition */

	outDword(statSize);   /* uninitialized data (bss) */
	outDword(dataSize);   /* initialized data */
	outDword(codeSize);   /* code */
	outDword(4096);	      /* stack (4 KB) */
	outDword(0);	      /* entry point (set by the loader) */
	outDword(0xFFFFFFFF); /* trap entry (none) */
	outDword(0);	      /* remote data */

	outDword(0); /* remote initialized data */
	outDword(0); /* debug information */

	printf("Header: 56 bytes, Code: %d, Data: %d, BSS: %d\n", codeSize, dataSize, statSize);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    validateLibraryReferenceData
 * Description: Library inspection: check reference records against the areas of their PSECT and
 *              count them by flags.
 * Parameter:   int psect                             offset of the PSECT index entry
 *              int dataAt                            offset of the records
 *              int count                             number of records
 *              uint32_t *flagCounts                  counters per flag value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void validateLibraryReferenceData(int psect, int dataAt, int count, uint32_t *flagCounts)
{
	int i;

	for (i = 0; i < count; i++) {
		int at = dataAt + i * 6;
		int flags = le16(at);
		int offset = le32(at + 2);
		int widthCode = (flags >> 3) & 3;
		int64_t width, limit;

		if (widthCode == 1)
			width = 1;
		else if (widthCode == 2)
			width = 2;
		else if (widthCode == 3)
			width = 4;
		else
			fatal("ROF library reference has an invalid field width");
		if (flags & 0x20)
			limit = (int64_t)le32(psect + 18);
		else if (flags & 0x200)
			limit = (int64_t)le32(psect + 10) + (int64_t)le32(psect + 14);
		else
			limit = (int64_t)le32(psect + 2) + (int64_t)le32(psect + 6);
		if (offset < 0 || (int64_t)offset > limit || width > limit - offset)
			fatal("ROF-Bibliotheksreferenz liegt ausserhalb ihres PSECT-Bereichs");
		flagCounts[flags]++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    inspectLibraryLocalReferences
 * Description: Library inspection: check the local reference table of a PSECT (count, then six
 *              bytes per record).
 * Parameter:   int psect                             offset of the PSECT index entry
 *              int localAt                           offset of the table
 *              int countSize                         width of the count (2 or 4)
 *              int strictBounds                      nonzero: fail on records outside the PSECT
 *              uint32_t *flagCounts                  counters per flag value
 *              int *outOfArea                        counts records outside the PSECT
 * Return:      int                                   number of records
 *-------------------------------------------------------------------------------------------------*/
static int inspectLibraryLocalReferences(int psect, int localAt, int countSize, int strictBounds,
					 uint32_t *flagCounts, int *outOfArea)
{
	int count, i, recordsAt;

	if (localAt < 0 || localAt > inLen - countSize)
		fatal("local reference table outside the library file");
	count = countSize == 2 ? le16(localAt) : le32(localAt);
	if (count < 0 || count > (inLen - localAt - countSize) / 6)
		fatal("local reference table incomplete or too large");
	recordsAt = localAt + countSize;
	for (i = 0; i < count; i++) {
		int at = recordsAt + i * 6;
		int flags = le16(at);
		int offset = le32(at + 2);
		int widthCode = (flags >> 3) & 3;
		int64_t width, limit;

		if (widthCode == 1)
			width = 1;
		else if (widthCode == 2)
			width = 2;
		else if (widthCode == 3)
			width = 4;
		else
			fatal("ROF local reference has an invalid field width");
		if (flags & 0x20)
			limit = (int64_t)le32(psect + 18);
		else if (flags & 0x200)
			limit = (int64_t)le32(psect + 10) + (int64_t)le32(psect + 14);
		else
			limit = (int64_t)le32(psect + 2) + (int64_t)le32(psect + 6);
		if (offset < 0 || (int64_t)offset > limit || width > limit - offset) {
			(*outOfArea)++;
			if (strictBounds)
				fatal("ROF-Local-Referenz liegt ausserhalb ihres PSECT-Bereichs");
		}
		flagCounts[flags]++;
	}
	return count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    inspectLibrary
 * Description: Library inspection: decode and check the index of a type-1 ROF library (header,
 *              hash table, global definitions, PSECT index, reference lists) and print a summary.
 * Parameter:   int listSymbols                       nonzero: list the global definitions
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void inspectLibrary(int listSymbols)
{
	enum { LIB_GLOBAL_ENTRY_SIZE = 22 };
	static uint32_t flagCounts[65536];
	static uint32_t localFlagCounts[65536];
	static const char *sectionNames[] = {
	    "global-definition hash", "global definitions", "strings", "psects",
	    "internal references",    "external references"};
	int sizes[6];
	int offsets[6];
	int at, i, end, headerSize, psectEntrySize, refEntrySize;
	int psectCodeAt, psectLocalAt, psectInternalHead, psectExternalHead;
	int psectNameAt, psectGlobalHead, refCountSize, refAtOffset, refNextOffset;
	int refTargetOffset, nameLen, psectN, globalN, internalN, externalN, hashN;
	int refMax, localOutOfArea, localSites, hashMismatches;
	int *globalBucket;
	unsigned char *seenReference;
	unsigned int ident;
	int format, edition, nameOffset;

	if (inLen < 42)
		fatal("library too short for the type-1 header");
	memset(flagCounts, 0, sizeof(flagCounts));
	memset(localFlagCounts, 0, sizeof(localFlagCounts));
	hashMismatches = 0;
	localOutOfArea = 0;
	localSites = 0;

	ident = ((unsigned int)(inBuf[0] & 255) << 24) | ((unsigned int)(inBuf[1] & 255) << 16) |
		((unsigned int)(inBuf[2] & 255) << 8) | (unsigned int)(inBuf[3] & 255);
	format = le16(4);
	edition = le16(12);
	nameOffset = le32(14);
	for (i = 0; i < 6; i++)
		sizes[i] = le32(18 + i * 4);

	if (format != 1 && format != 0xff01)
		fatal("only ROF library format type 1 and its $FF01 variant are recognized");
	headerSize = format == 1 ? 42 : 46;
	psectEntrySize = format == 1 ? 62 : 66;
	refEntrySize = format == 1 ? 14 : 16;
	psectCodeAt = format == 1 ? 30 : 34;
	psectLocalAt = format == 1 ? 34 : 38;
	psectInternalHead = format == 1 ? 46 : 50;
	psectExternalHead = format == 1 ? 50 : 54;
	psectNameAt = format == 1 ? 54 : 58;
	psectGlobalHead = format == 1 ? 58 : 62;
	refCountSize = format == 1 ? 2 : 4;
	refAtOffset = refCountSize;
	refNextOffset = refCountSize + 4;
	refTargetOffset = refCountSize + 8;
	if ((sizes[0] & 3) != 0)
		fatal("library hash table size is not a multiple of four");
	for (i = 0; i < 6; i++) {
		if (sizes[i] < 0)
			fatal("library section is larger than 2 GiB");
	}
	if (nameOffset < 0 || nameOffset >= sizes[2])
		fatal("library name outside the string table");
	if (sizes[1] % LIB_GLOBAL_ENTRY_SIZE != 0 || sizes[3] % psectEntrySize != 0 ||
	    sizes[4] % refEntrySize != 0 || sizes[5] % refEntrySize != 0)
		fatal("type-1 library index has incomplete table entries");
	hashN = sizes[0] / 4;
	globalN = sizes[1] / LIB_GLOBAL_ENTRY_SIZE;
	psectN = sizes[3] / psectEntrySize;
	internalN = sizes[4] / refEntrySize;
	externalN = sizes[5] / refEntrySize;

	at = headerSize;
	for (i = 0; i < 6; i++) {
		offsets[i] = at;
		if (sizes[i] > inLen - at)
			fatal("type-1 library header points outside the file");
		at += sizes[i];
	}
	end = at;
	nameLen = 0;
	while (nameOffset + nameLen < sizes[2] && inBuf[offsets[2] + nameOffset + nameLen] != 0)
		nameLen++;
	if (nameLen == 0)
		fatal("library name is empty or not terminated");
	if (nameOffset + nameLen >= sizes[2])
		fatal("library name ends outside the string table");

	printf("ROF library: format $%04X, edition %d, identifier $%08X\n", format, edition, ident);
	printf("File: %d bytes, fixed index header: %d bytes\n", inLen, headerSize);
	if (headerSize == 46)
		printf("Header expansion: $%08X\n", (unsigned int)le32(42));
	printf("Library name: %.*s\n", nameLen, &inBuf[offsets[2] + nameOffset]);
	for (i = 0; i < 6; i++)
		printf("  %-26s offset %d size %d\n", sectionNames[i], offsets[i], sizes[i]);
	printf("  ROF payload / remaining sections offset %d size %d\n", end, inLen - end);
	printf("PSECT index: %d record(s), %d bytes each\n", psectN, psectEntrySize);
	for (i = 0; i < psectN; i++) {
		int p = offsets[3] + i * psectEntrySize;
		int rofType = le16(p);
		int stat = le32(p + 2);
		int idat = le32(p + 6);
		int remoteStat = le32(p + 10);
		int remoteIdat = le32(p + 14);
		int code = le32(p + 18);
		int debug = le32(p + 22);
		int stack = le32(p + 26);
		int psectField1 = format == 0xff01 ? le16(p + 30) : -1;
		int psectField2 = format == 0xff01 ? le16(p + 32) : -1;
		int codeAt = le32(p + psectCodeAt);
		int localAt = le32(p + psectLocalAt);
		int internalHead = le32(p + psectInternalHead);
		int externalHead = le32(p + psectExternalHead);
		int psectName = le32(p + psectNameAt);
		int globalHead = le32(p + psectGlobalHead);
		int psectNameLen = 0;
		int localN;
		int payloadSize;

		if (stat < 0 || idat < 0 || remoteStat < 0 || remoteIdat < 0 || code < 0 || debug < 0 ||
		    stack < 0)
			fatal("PSECT size is larger than 2 GiB");
		if (psectName < 0 || psectName >= sizes[2])
			fatal("PSECT name outside the string table");
		while (psectName + psectNameLen < sizes[2] &&
		       inBuf[offsets[2] + psectName + psectNameLen] != 0)
			psectNameLen++;
		if (psectNameLen == 0 || psectName + psectNameLen >= sizes[2])
			fatal("PSECT name is empty or not terminated");
		if (codeAt < 0 || localAt < 0 || localAt > inLen)
			fatal("invalid code or local reference offset in the PSECT");
		payloadSize = code;
		if (idat > 0x7fffffff - payloadSize || remoteIdat > 0x7fffffff - payloadSize - idat ||
		    debug > 0x7fffffff - payloadSize - idat - remoteIdat)
			fatal("PSECT payload size is larger than 2 GiB");
		payloadSize += idat + remoteIdat + debug;
		if (payloadSize > 0 && (codeAt > inLen || payloadSize > inLen - codeAt))
			fatal("PSECT payload outside the library file");
		if ((internalHead != -1 && internalHead >= internalN) ||
		    (externalHead != -1 && externalHead >= externalN) ||
		    (globalHead != -1 && globalHead >= globalN))
			fatal("PSECT list head outside the library tables");
		localN = inspectLibraryLocalReferences(p, localAt, refCountSize, format != 1, localFlagCounts,
						       &localOutOfArea);
		if (localN > 0x7fffffff - localSites)
			fatal("too many ROF local references in one library");
		localSites += localN;

		printf("  [%d] ROF $%04X %-24.*s stat=%d init=%d rstat=%d rinit=%d "
		       "code=%d debug=%d stack=%d",
		       i, rofType, psectNameLen, &inBuf[offsets[2] + psectName], stat, idat, remoteStat,
		       remoteIdat, code, debug, stack);
		if (format == 0xff01)
			printf(" field1=$%04X field2=$%04X", psectField1, psectField2);
		printf(" code@%d localrefs@%d\n", codeAt, localAt);
	}
	if (listSymbols)
		printf("Global definitions: %d record(s), 22 bytes each\n", globalN);
	globalBucket = (int *)calloc(globalN > 0 ? globalN : 1, sizeof(int));
	if (!globalBucket)
		fatal("no memory for the library hash check");
	for (i = 0; i < globalN; i++) {
		int g = offsets[1] + i * LIB_GLOBAL_ENTRY_SIZE;
		int type = le16(g);
		int value = le32(g + 2);
		int symbolName = le32(g + 6);
		int nextHash = le32(g + 10);
		int nextPsect = le32(g + 14);
		int psectIndex = le32(g + 18);
		int symbolNameLen = 0;

		if (symbolName < 0 || symbolName >= sizes[2])
			fatal("global symbol name outside the string table");
		while (symbolName + symbolNameLen < sizes[2] &&
		       inBuf[offsets[2] + symbolName + symbolNameLen] != 0)
			symbolNameLen++;
		if (symbolNameLen == 0 || symbolName + symbolNameLen >= sizes[2])
			fatal("global symbol name is empty or not terminated");
		if ((nextHash != -1 && nextHash >= globalN) || (nextPsect != -1 && nextPsect >= globalN) ||
		    (psectIndex != -1 && psectIndex >= psectN))
			fatal("global symbol reference outside the library tables");
		if (listSymbols)
			printf("  [%d] type=$%04X value=$%08X psect=%d %-.*s\n", i, type, (unsigned int)value,
			       psectIndex, symbolNameLen, &inBuf[offsets[2] + symbolName]);
	}
	for (i = 0; i < hashN; i++) {
		int symbol = le32(offsets[0] + i * 4);

		while (symbol != -1) {
			int next;

			if (symbol < 0 || symbol >= globalN || globalBucket[symbol] != 0)
				fatal("invalid or cyclic library hash chain");
			globalBucket[symbol] = i + 1;
			next = le32(offsets[1] + symbol * LIB_GLOBAL_ENTRY_SIZE + 10);
			symbol = next;
		}
	}
	for (i = 0; i < globalN; i++) {
		if (globalBucket[i] == 0)
			fatal("global definition missing from the hash table");
	}
	if (hashN == 378) {
		for (i = 0; i < globalN; i++) {
			int g = offsets[1] + i * LIB_GLOBAL_ENTRY_SIZE;
			int symbolName = le32(g + 6);
			int symbolNameLen = 0;
			unsigned int hash = 0;

			while (symbolName + symbolNameLen < sizes[2] &&
			       inBuf[offsets[2] + symbolName + symbolNameLen] != 0) {
				hash = (hash + (inBuf[offsets[2] + symbolName + symbolNameLen] & 255)) % 377;
				symbolNameLen++;
			}
			if (symbolNameLen == 0 || symbolName + symbolNameLen >= sizes[2])
				fatal("global symbol name ends outside the hash check");
			if ((int)hash != globalBucket[i] - 1)
				hashMismatches++;
		}
	}
	free(globalBucket);
	for (i = 0; i < internalN; i++) {
		int r = offsets[4] + i * refEntrySize;
		int refCount = refCountSize == 2 ? le16(r) : le32(r);
		int refAt = le32(r + refAtOffset);
		int next = le32(r + refNextOffset);
		int symbol = le32(r + refTargetOffset);

		if (refCount < 0 || (next != -1 && next >= internalN) || (symbol != -1 && symbol >= globalN))
			fatal("internal library reference outside the index");
		if (refCount > 0 && (refAt < 0 || refAt > inLen || refCount > (inLen - refAt) / 6))
			fatal("internal reference data outside the library file");
	}
	for (i = 0; i < externalN; i++) {
		int r = offsets[5] + i * refEntrySize;
		int refCount = refCountSize == 2 ? le16(r) : le32(r);
		int refAt = le32(r + refAtOffset);
		int next = le32(r + refNextOffset);
		int symbolName = le32(r + refTargetOffset);
		int symbolNameLen = 0;

		if (refCount < 0 || (next != -1 && next >= externalN))
			fatal("external library reference chain outside the index");
		if (refCount > 0 && (refAt < 0 || refAt > inLen || refCount > (inLen - refAt) / 6))
			fatal("external reference data outside the library file");
		if (symbolName < 0 || symbolName >= sizes[2])
			fatal("external symbol name outside the string table");
		while (symbolName + symbolNameLen < sizes[2] &&
		       inBuf[offsets[2] + symbolName + symbolNameLen] != 0)
			symbolNameLen++;
		if (symbolNameLen == 0 || symbolName + symbolNameLen >= sizes[2])
			fatal("external symbol name is empty or not terminated");
	}
	refMax = internalN > externalN ? internalN : externalN;
	seenReference = (unsigned char *)calloc(refMax > 0 ? refMax : 1, 1);
	if (!seenReference)
		fatal("no memory for the library reference check");
	for (i = 0; i < psectN; i++) {
		int p = offsets[3] + i * psectEntrySize;
		int ref = le32(p + psectInternalHead);

		while (ref != -1) {
			int record;

			if (ref < 0 || ref >= internalN || seenReference[ref])
				fatal("invalid or cyclic internal PSECT reference list");
			seenReference[ref] = 1;
			record = offsets[4] + ref * refEntrySize;
			validateLibraryReferenceData(p, le32(record + refAtOffset),
						     refCountSize == 2 ? le16(record) : le32(record),
						     flagCounts);
			ref = le32(record + refNextOffset);
		}
	}
	for (i = 0; i < internalN; i++) {
		if (!seenReference[i])
			fatal("internal reference entry belongs to no PSECT");
	}
	memset(seenReference, 0, refMax > 0 ? refMax : 1);
	for (i = 0; i < psectN; i++) {
		int p = offsets[3] + i * psectEntrySize;
		int ref = le32(p + psectExternalHead);

		while (ref != -1) {
			int record;

			if (ref < 0 || ref >= externalN || seenReference[ref])
				fatal("invalid or cyclic external PSECT reference list");
			seenReference[ref] = 1;
			record = offsets[5] + ref * refEntrySize;
			validateLibraryReferenceData(p, le32(record + refAtOffset),
						     refCountSize == 2 ? le16(record) : le32(record),
						     flagCounts);
			ref = le32(record + refNextOffset);
		}
	}
	for (i = 0; i < externalN; i++) {
		if (!seenReference[i])
			fatal("external reference entry belongs to no PSECT");
	}
	free(seenReference);
	printf(
	    "Library index: %d hash slots, %d definitions, %d internal and %d external reference entries\n",
	    hashN, globalN, internalN, externalN);
	if (hashN == 378 && hashMismatches == 0)
		printf("Global-name hash: byte sum modulo 377 matches all %d definitions\n", globalN);
	else if (hashN == 378)
		printf("Global-name hash candidate (byte sum modulo 377): %d/%d definitions match\n",
		       globalN - hashMismatches, globalN);
	else
		printf("Global-name hash: not checked (the rule is known for 378-slot tables only)\n");
	printf("Reference sites by flags:");
	for (i = 0; i < 65536; i++) {
		if (flagCounts[i] != 0)
			printf(" $%04X=%u", i, (unsigned)flagCounts[i]);
	}
	printf("\n");
	printf("Local reference sites: %d", localSites);
	for (i = 0; i < 65536; i++) {
		if (localFlagCounts[i] != 0)
			printf(" $%04X=%lu", i, localFlagCounts[i]);
	}
	printf("\n");
	if (localOutOfArea != 0)
		printf("Legacy local-reference locations beyond decoded PSECT sections: %d\n",
		       localOutOfArea);
	printf("Note: reference sites were decoded; complete ROF objects were not reconstructed.\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeCodeSections
 * Description: Copy the code of all ROFs to the output, padded to the layout size.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeCodeSections(void)
{
	int i, at, startLen, len;

	startLen = outLen;

	for (i = 0; i < rofN; i++) {
		at = rof[i].codeAt;
		len = rof[i].cod;
		while (len > 0) {
			outByte(inBuf[at] & 255);
			at++;
			len--;
		}
		len = layout[i].codeSize - rof[i].cod;
		while (len > 0) {
			outByte(0);
			len--;
		}
	}
	printf("Wrote %d bytes of code\n", outLen - startLen);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    writeDataSections
 * Description: Copy the initialized data of all ROFs to the output, padded to the layout size.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void writeDataSections(void)
{
	int startLen = outLen;
	int i, at, len;

	for (i = 0; i < rofN; i++) {
		at = rof[i].idatAt;
		len = rof[i].idat;
		while (len > 0) {
			outByte(inBuf[at] & 255);
			at++;
			len--;
		}
		len = layout[i].idatSize - rof[i].idat;
		while (len > 0) {
			outByte(0);
			len--;
		}
	}
	printf("Wrote %d bytes of initialized data\n", outLen - startLen);
}
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Read a ROF file and inspect it, inspect a library, or write a prototype output or
 *              an x86 module candidate.
 * Parameter:   int argc                              argument count
 *              char *argv[]                          options and file names
 * Return:      int                                   0 on success, 1 on error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char *argv[])
{
	const char *inFile = NULL;
	const char *outFile = NULL;
	char moduleName[256];
	int i, inspect = 0, inspectLib = 0, listLibSymbols = 0;
	int prototypeOutput = 0, moduleOutput = 0, nextAt, profile;
	int linkAlignment = 2, alignmentSet = 0;

	printf("qlx86 ROF reader / linker prototype\n");

	/* Parse arguments */
	for (i = 1; i < argc; i++) {
		if (strEq(argv[i], "--inspect"))
			inspect = 1;
		else if (strEq(argv[i], "--inspect-library"))
			inspectLib = 1;
		else if (strEq(argv[i], "--library-symbols"))
			listLibSymbols = 1;
		else if (strEq(argv[i], "--emit-prototype"))
			prototypeOutput = 1;
		else if (strEq(argv[i], "--emit-module-candidate"))
			moduleOutput = 1;
		else if (argv[i][0] == '-' && argv[i][1] == 'b' && argv[i][2] == '=') {
			linkAlignment = parseAlignmentOption(argv[i]);
			alignmentSet = 1;
		} else if (argv[i][0] == '-' && argv[i][1] == 'O' && argv[i][2] == '=')
			outFile = &argv[i][3];
		else if (!inFile)
			inFile = argv[i];
		else
			fatal("more than one input file given");
	}

	if (!inFile ||
	    (inspect && (inspectLib || listLibSymbols || outFile || prototypeOutput || moduleOutput)) ||
	    (inspectLib && (inspect || outFile || prototypeOutput || moduleOutput)) ||
	    (listLibSymbols && !inspectLib) || ((prototypeOutput || moduleOutput) && !outFile) ||
	    (prototypeOutput && moduleOutput) || (alignmentSet && !moduleOutput)) {
		printf(
		    "Syntax: qlx86 --inspect <input.r> | --inspect-library [--library-symbols] <input.l> |\n"
		    "        qlx86 --emit-prototype <input.r> -O=<file> |\n"
		    "        qlx86 --emit-module-candidate [-b=2|4|8|16] <input.r> -O=<file>\n");
		return 1;
	}

	/* Read input */
	inLen = readFile(inFile);
	if (inLen < 0)
		return 1;

	printf("Input: %d bytes\n", inLen);

	if (inspectLib) {
		inspectLibrary(listLibSymbols);
		return 0;
	}

	/* A ROF file may contain concatenated PSECTs. Require exact coverage. */
	profile = -1;
	nextAt = 0;
	while (nextAt < inLen) {
		nextAt = rofParse(nextAt);
		if (profile == -1)
			profile = rof[rofN - 1].profile;
		else if (profile != rof[rofN - 1].profile)
			fatal("mixed ROF profiles in one input file");
	}
	if (nextAt != inLen || rofN == 0)
		fatal("ROF file not completely parsed");

	if (inspect) {
		printf("Inspect: %d PSECT(s), profile: %s\n", rofN,
		       profile == ROF_PROFILE_QCC	 ? "QCC prototype"
		       : profile == ROF_PROFILE_NATIVE16 ? "native profile with 16-bit counts"
							 : "native ROF edition 9.2 (series $E9)");
		return 0;
	}
	if (!prototypeOutput && !moduleOutput)
		fatal("module output requires an explicit output option");
	if (profile != ROF_PROFILE_QCC)
		fatal("native ROF detected; linking and relocation of this profile are not "
		      "implemented yet");

	if (rofRoot == -1)
		fatal("no root PSECT found");

	if (moduleOutput) {
		/* Module candidates accept only flat QCC inputs without references; linking of native
		   ROF input is not implemented. */
		for (i = 0; i < rofN; i++) {
			if (rof[i].globN != 0 || rof[i].extRefN != 0 || rof[i].localN != 0 ||
			    rof[i].rem != 0 || rof[i].remIdat != 0 || rof[i].debug != 0)
				fatal("module candidate allows no symbols, references, remote data or "
				      "debug data");
		}
		if (rof[rofRoot].entry < 0)
			fatal("module candidate needs an entry point");
		if (rof[rofRoot].entry >= rof[rofRoot].cod)
			fatal("entry point outside the code of the root PSECT");
		if (rof[rofRoot].trap != -1 &&
		    (rof[rofRoot].trap < 0 || rof[rofRoot].trap >= rof[rofRoot].cod))
			fatal("trap entry outside the code of the root PSECT");
	}

	/* Load globals from every PSECT. */
	{
		int ri;
		for (ri = 0; ri < rofN; ri++) {
			RofInfo *obj = &rof[ri];
			int at = obj->globAt;
			int gi;
			for (gi = 0; gi < obj->globN; gi++) {
				const char *name = (const char *)&inBuf[at];
				int type = profile == ROF_PROFILE_QCC ? be16(at + strLen(name) + 1)
								      : le16(at + strLen(name) + 1);
				int value = readSize(at + strLen(name) + 3, profile);
				if (symFind(name) >= 0)
					fatal("duplicate global definition in the QCC input");
				symAdd(name, value, type, ri);
				at = skipName(at) + 6;
			}
		}
	}

	printf("Symbols loaded: %d\n\n", symN);

	/* Build memory layout */
	buildLayout(moduleOutput ? linkAlignment : 1);
	printf("\n");

	/* Calculate totals */
	int totalCode = 0, totalData = 0, totalStat = 0;
	for (i = 0; i < rofN; i++) {
		totalCode = addLayoutSize(totalCode, layout[i].codeSize);
		totalData = addLayoutSize(totalData, layout[i].idatSize);
		totalStat = addLayoutSize(totalStat, layout[i].statSize);
	}

	if (moduleOutput) {
		int stackSize = 0;
		const char *base = inFile;
		const char *p = inFile;
		int n = 0, entry;

		while (*p != 0) {
			if (*p == '/' || *p == '\\')
				base = p + 1;
			p++;
		}
		while (base[n] != 0 && base[n] != '.' && n < 255) {
			moduleName[n] = base[n];
			n++;
		}
		moduleName[n] = 0;
		if (n == 0)
			fatal("module name from the input path is empty");
		for (i = 0; i < rofN; i++) {
			if (rof[i].stk < 0 || rof[i].stk > 0x7FFFFFFF - stackSize)
				fatal("stack size of the PSECTs is invalid or too large");
			stackSize = stackSize + rof[i].stk;
		}
		if ((totalData & 3) != 0)
			fatal("module candidate needs initialized data aligned to four bytes");
		entry = layout[rofRoot].codeBase + rof[rofRoot].entry;
		if (rof[rofRoot].trap != -1 && layout[rofRoot].codeBase > 0x7FFFFFFF - rof[rofRoot].trap)
			fatal("trap entry is too large");
		writeModuleCandidate(moduleName, totalCode, totalData, totalStat, stackSize, entry,
				     rof[rofRoot].trap == -1 ? -1
							     : layout[rofRoot].codeBase + rof[rofRoot].trap,
				     rof[rofRoot].tylan, rof[rofRoot].attrev, rof[rofRoot].edition);
		printf("\nModule candidate: %d bytes including CRC\n", outLen);
	} else {
		writePrototypeHeader(totalCode, totalData, totalStat);
		outLen = 56;
		writeCodeSections();
		writeDataSections();
		printf("\nApplying relocations...\n");
		for (i = 0; i < rofN; i++)
			applyRelocations(i, totalCode, totalData);
		printf("\nPrototype output: %d bytes\n", outLen);
	}

	/* Write module */
	if (writeFile(outFile, outLen) < 0)
		return 1;

	printf("Written to: %s\n", outFile);
	if (moduleOutput)
		printf("Candidate file written; verify it on the target system before use\n");
	else
		printf("Prototype file written; not a loadable module\n");

	return 0;
}
