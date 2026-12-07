/*-------------------------------------------------------------------------------------------------
 * File:        qcpp.c
 *
 * Description: C preprocessor of the Q9 tool chain. A self-hostable ISO C89 preprocessor limited
 *              to the language subset that QCC can compile itself; supports the #asm/#endasm
 *              extension and the Q9 directives #defos, #defmodul, #org and #section. Usage: qcpp
 *              [options] <input.c> <output.i>
 * Owner:       afoe / cla
 * Version:     0.24
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-08-30| 0.10| Initial version                                                          | afoe
 * 26-09-02| 0.11| Normalize CR-only line ends of target text files                         | afoe
 * 26-09-11| 0.12| English source header; standard headers instead of local stdio           | afoe
 *         |     | declarations                                                             |
 * 26-09-22| 0.13| Passthrough of #defos and #defmodul                                      | afoe
 * 26-11-29| 0.20| Header layout as in all files, function headers, comments and messages   | cla
 *         |     | in English                                                               |
 * 26-12-05| 0.21| Allocate source text and interned strings in reusable 4 KiB blocks       | luc
 * 26-12-05| 0.22| Use 8 KiB blocks for tokens up to 8192 bytes                         | luc
 * 26-12-07| 0.23| Support C99 variadic macros                                           | lucy
 * 26-12-07| 0.24| -std=c99 (__STDC_VERSION__ 199901L), -std=c89/c90 as -ansi, _Pragma    | ada
 *         |     | operator, placemarkers for empty ## operands, no empty line after a     |
 *         |     | macro at the end of a line                                               |
 *---------+-----+--------------------------------------------------------------------------+------
 */
/* --------------------------------------------------------------- libc ---- */
#include <stdio.h>
#include <stdlib.h>

/* ------------------------------------------------------------ Limits ----- */
/* Array sizes must be literals because QCC's constSize accepts only numbers
   and + - *. The mirror values below carry the same limits for range checks;
   selfCheck() compares both through sizeof so they cannot drift unnoticed. */
#define BLOCK_SIZE 8192
#define BLOCK_SHIFT 13
#define BLOCK_MASK 8191

#define POOL_MAX 4194304
#define POOL_BLOCKS 512
static char *poolBlocks[512];
static int poolTop;

#define SRC_MAX 16777216
#define SRC_BLOCKS 2048
static char *srcBlocks[2048];
static int srcTop;

#define FILE_MAX 512
static int flName[512];
static int flDir[512];
static int flStart[512];
static int flEnd[512];
static int flOnce[512];     /* File has seen "#pragma once". */
static int flN;

#define INC_MAX 64
static int isFile[64];
static int isPos[64];
static int isLine[64];
static int isCd[64];        /* #if depth while including; see main loop. */
static int isDepth;

#define PB_MAX 16384
static int pbKind[16384];
static int pbText[16384];
static int pbLine[16384];
static int pbFile[16384];
static int pbWs[16384];
static int pbN;

#define MAC_MAX 4096
static int macName[4096];
static int macFunc[4096];
static int macVariadic[4096];
static int macNPar[4096];
static int macParAt[4096];
static int macBodyAt[4096];
static int macBodyN[4096];
static int macInUse[4096];
static int macKind[4096];   /* 0 = normal, 1 = __FILE__, 2 = __LINE__ */
static int macN;

#define PAR_MAX 8192
static int parName[8192];
static int parTop;

#define MT_MAX 32768
static int mtKind[32768];
static int mtText[32768];
static int mtWs[32768];
static int mtTop;

#define AG_MAX 16384
static int agKind[16384];
static int agText[16384];
static int agWs[16384];
static int agTop;

/* Replacement storage is a stack (exTop), not a simple array starting at 0:
   substitute() recursively calls itself while prescanning an argument, so a
   shared array starting at 0 would overwrite the outer replacement. */
#define EX_MAX 16384
static int exKind[16384];
static int exText[16384];
static int exWs[16384];
static int exTop;

#define EV_MAX 4096
static int evKind[4096];
static int evText[4096];
static int evN;
static int evI;

#define CD_MAX 64
static int cdActive[64];
static int cdTaken[64];
static int cdElse[64];
static int cdDepth;

#define DIR_MAX 64
static int dirPath[64];
static int dirN;

#define HASH_BUCKETS 8192
static int hashHead[8192];
#define HASH_MAX 32768
static int hashNext[32768];
static int hashText[32768];
static int hashN;

static char lxTmp[8192];
#define LXTMP_MAX 8192

static char outBuf[8192];
static int outN;
static int outTotal;
static FILE *outFp;

/* --------------------------------------------------------- Token kinds ---- */
static int TK_EOF = 0;
static int TK_ID = 1;
static int TK_NUM = 2;
static int TK_STR = 3;
static int TK_CH = 4;
static int TK_PUNCT = 5;
static int TK_OTHER = 6;
static int TK_NL = 7;
static int TK_ENDMAC = 8;
static int TK_ARGEND = 9;
/* Placemarker of an empty ## operand (C99 6.10.3.3); it exists only inside
   substitute() and never reaches the token stream. */
static int TK_PLACE = 10;

/* Current token. */
static int tkKind;
static int tkText;
static int tkLine;
static int tkFile;
static int tkWs;
static int tkFromPB;

/* Lexer state for the current file. */
static int lxFile;
static int lxPos;
static int lxLine;

/* Peek state: rdPeek() returns the logical character and stores the state
   AFTER consumption in pkPos/pkLine; rdTake() commits it. The lexer needs no
   ungetc, and line counting remains correct across continuations. */
static int pkCh;
static int pkPos;
static int pkLine;

/* Options. */
static int optLines;
static int optMin;
static int optAsmStrip;
static int optVerbose;
static int skipping;
static int atBOL;
static int inAsm;

/* Output state. */
static int lastFile;
static int lastLine;
static int lastCh;
static int atOutBOL;

static int textFile;   /* pool index of "__FILE__" etc., set in setupBuiltins */
static int textLine;
static int textDefined;
static int textEndasm;
static int textPragmaOp;    /* "_Pragma" (C99 6.10.9). */

/* =========================================================== Characters === */
/*-------------------------------------------------------------------------------------------------
 * Function:    isSpaceCh
 * Description: Tests whether a byte is one of the supported C whitespace characters.
 * Parameter:   int c                                 Byte value
 * Return:      int                                   Non-zero when c is whitespace
 *-------------------------------------------------------------------------------------------------*/
static int isSpaceCh(int c)
{
	/* Recognize C whitespace independently of the host locale. */
	if (c == ' ' || c == 9 || c == 11 || c == 12 || c == 13)
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isDigitCh
 * Description: Tests whether a byte is an ASCII decimal digit.
 * Parameter:   int c                                 Byte value
 * Return:      int                                   Non-zero for '0' through '9'
 *-------------------------------------------------------------------------------------------------*/
static int isDigitCh(int c)
{
	/* Preprocessor numbers are ASCII tokens, not locale-dependent. */
	if (c >= '0' && c <= '9')
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isAlphaCh
 * Description: Tests whether a byte can start a QCC identifier.
 * Parameter:   int c                                 Byte value
 * Return:      int                                   Non-zero for ASCII letters and underscore
 *-------------------------------------------------------------------------------------------------*/
static int isAlphaCh(int c)
{
	/* Identifier alphabet of the QCC subset: ASCII letters plus underscore. */
	if (c >= 'a' && c <= 'z')
		return 1;
	if (c >= 'A' && c <= 'Z')
		return 1;
	if (c == '_')
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isAlnumCh
 * Description: Tests whether a byte can continue a QCC identifier.
 * Parameter:   int c                                 Byte value
 * Return:      int                                   Non-zero for identifier letters, digits and underscore
 *-------------------------------------------------------------------------------------------------*/
static int isAlnumCh(int c)
{
	if (isAlphaCh(c) || isDigitCh(c))
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strLen
 * Description: Calculates the length of a NUL-terminated string.
 * Parameter:   const char *s                         Input string
 * Return:      int                                   Number of characters before the terminating NUL
 *-------------------------------------------------------------------------------------------------*/
static int strLen(const char *s)
{
	int n;

	n = 0;
	while (s[n] != 0)
		n++;
	return n;
}

/* ================================================================= Pool === */
static void fatal(const char *msg, const char *detail);

/*-------------------------------------------------------------------------------------------------
 * Function:    poolByte
 * Description: Reads one byte from the virtual interned string pool.
 * Parameter:   int idx                               Virtual pool index
 * Return:      int                                   Byte value
 *-------------------------------------------------------------------------------------------------*/
static int poolByte(int idx)
{
	int block;
	char *data;
	block = idx >> BLOCK_SHIFT;
	data = poolBlocks[block];
	if (data == 0)
		return 0;
	return data[idx & BLOCK_MASK] & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    poolStore
 * Description: Stores one byte in a lazily allocated pool block.
 * Parameter:   int idx                               Virtual pool index
 *              int value                             Byte value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void poolStore(int idx, int value)
{
	int block;
	char *data;
	block = idx >> BLOCK_SHIFT;
	data = poolBlocks[block];
	if (data == 0) {
		data = malloc(BLOCK_SIZE);
		poolBlocks[block] = data;
		if (data == 0)
			fatal("out of memory for string pool", "");
	}
	data[idx & BLOCK_MASK] = value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    poolAt
 * Description: Returns a pointer into the interned string pool.
 * Parameter:   int idx                               Pool index
 * Return:      char *                                Address of the string at idx
 *-------------------------------------------------------------------------------------------------*/
static char *poolAt(int idx)
{
	int block;
	char *data;
	block = idx >> BLOCK_SHIFT;
	data = poolBlocks[block];
	if (data == 0) {
		data = malloc(BLOCK_SIZE);
		poolBlocks[block] = data;
		if (data == 0)
			fatal("out of memory for string pool", "");
	}
	return &data[idx & BLOCK_MASK];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    poolEq
 * Description: Compares an interned pool string with an external string.
 * Parameter:   int idx                               Pool index
 *              const char *s                         External string
 * Return:      int                                   Non-zero when both strings are equal
 *-------------------------------------------------------------------------------------------------*/
static int poolEq(int idx, const char *s)
{
	int i;

	i = 0;
	while (s[i] != 0) {
		if (poolByte(idx + i) != (s[i] & 255))
			return 0;
		i++;
	}
	if (poolByte(idx + i) != 0)
		return 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    internN
 * Description: Interns a byte range in the shared string pool and returns its pool index.
 * Parameter:   const char *s                         Input character range
 *              int n                                 Number of characters, excluding the terminating NUL
 * Return:      int                                   Pool index of the unique string. Terminates the process if a table is full
 *-------------------------------------------------------------------------------------------------*/
static int internN(const char *s, int n)
{
	int h;
	int i;
	int e;
	int idx;
	int same;
	int j;

	h = 0;
	for (i = 0; i < n; i++)
		h = h * 31 + s[i];
	if (h < 0)
		h = -h;
	h = h % 8192;

	e = hashHead[h];
	while (e != 0) {
		idx = hashText[e - 1];
		same = 1;
		for (j = 0; j < n; j++) {
			if (poolByte(idx + j) != (s[j] & 255)) {
				same = 0;
				j = n;
			}
		}
		if (same && poolByte(idx + n) == 0)
			return idx;
		e = hashNext[e - 1];
	}

	if (n + 1 > BLOCK_SIZE)
		fatal("interned string exceeds block size", "");
	if ((poolTop & BLOCK_MASK) + n + 1 > BLOCK_SIZE)
		poolTop = poolTop + BLOCK_SIZE - (poolTop & BLOCK_MASK);
	if (poolTop + n + 1 > POOL_MAX)
		fatal("character pool full (POOL_MAX)", "");
	if (hashN >= HASH_MAX)
		fatal("name table full (HASH_MAX)", "");
	idx = poolTop;
	for (j = 0; j < n; j++)
		poolStore(idx + j, s[j]);
	poolStore(idx + n, 0);
	poolTop = poolTop + n + 1;

	hashText[hashN] = idx;
	hashNext[hashN] = hashHead[h];
	hashHead[h] = hashN + 1;
	hashN++;
	return idx;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    intern
 * Description: Interns a NUL-terminated string in the shared pool.
 * Parameter:   const char *s                         Input string
 * Return:      int                                   Pool index of the string
 *-------------------------------------------------------------------------------------------------*/
static int intern(const char *s)
{
	return internN(s, strLen(s));
}

/* ========================================================== Diagnostics === */
/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Reports a preprocessing error and terminates the process.
 * Parameter:   const char *msg                       Primary and supplementary diagnostic text
 *              const char *detail                    Primary and supplementary diagnostic text
 * Return:      void                                  Does not return
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char *msg, const char *detail)
{
	const char *fn;

	fn = "<no file>";
	if (lxFile >= 0 && lxFile < flN)
		fn = poolAt(flName[lxFile]);
	printf("qcpp: %s:%d: %s%s\n", fn, lxLine, msg, detail);
	exit(1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    warn
 * Description: Reports a non-fatal preprocessing diagnostic.
 * Parameter:   const char *msg                       Primary and supplementary diagnostic text
 *              const char *detail                    Primary and supplementary diagnostic text
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void warn(const char *msg, const char *detail)
{
	const char *fn;

	fn = "<no file>";
	if (lxFile >= 0 && lxFile < flN)
		fn = poolAt(flName[lxFile]);
	printf("qcpp: %s:%d: warning: %s%s\n", fn, lxLine, msg, detail);
}

/* ================================================================ Files === */
/* Directory part of a path without a trailing separator, or "" when absent.
   Supports both "/" (Q9/POSIX) and "\" (Windows paths). */
/*-------------------------------------------------------------------------------------------------
 * Function:    dirOfPath
 * Description: Extracts and interns the directory part of a path.
 * Parameter:   const char *path                      Input path
 * Return:      int                                   Pool index of the directory, or the empty string when absent
 *-------------------------------------------------------------------------------------------------*/
static int dirOfPath(const char *path)
{
	int n;
	int cut;
	int i;

	n = strLen(path);
	cut = -1;
	for (i = 0; i < n; i++) {
		if (path[i] == '/' || path[i] == 92)
			cut = i;
	}
	if (cut < 0)
		return intern("");
	return internN(path, cut);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    srcByte
 * Description: Reads one byte from the virtual source arena.
 * Parameter:   int idx                               Virtual source offset
 * Return:      int                                   Byte value
 *-------------------------------------------------------------------------------------------------*/
static int srcByte(int idx)
{
	int block;
	char *data;
	block = idx >> BLOCK_SHIFT;
	data = srcBlocks[block];
	if (data == 0)
		return 0;
	return data[idx & BLOCK_MASK] & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    srcStore
 * Description: Stores one byte in a lazily allocated source block.
 * Parameter:   int idx                               Virtual source offset
 *              int value                             Byte value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void srcStore(int idx, int value)
{
	int block;
	char *data;
	block = idx >> BLOCK_SHIFT;
	data = srcBlocks[block];
	if (data == 0) {
		data = malloc(BLOCK_SIZE);
		srcBlocks[block] = data;
		if (data == 0)
			fatal("out of memory for source arena", "");
	}
	data[idx & BLOCK_MASK] = value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fileLoad
 * Description: Loads one source file into the shared source arena and registers its include
 *              metadata.
 * Parameter:   const char *path                      Source file path
 * Return:      int                                   The file identifier, or -1 when the file cannot be opened
 *-------------------------------------------------------------------------------------------------*/
static int fileLoad(const char *path)
{
	FILE *fp;
	char chunk[8192];
	int got;
	int want;
	int i;
	int start;
	int id;

	fp = fopen(path, "r");
	if (fp == 0)
		return -1;
	if (flN >= FILE_MAX)
		fatal("too many files (FILE_MAX)", "");

	start = srcTop;
	while (1) {
		if (srcTop >= SRC_MAX)
			fatal("source arena full (SRC_MAX)", "");
		/* Read in 8 KiB chunks instead of requesting the entire remaining
		   arena. A single fread larger than 2 MiB returned zero on Q9/68k;
		   the target C library or RBF driver does not accept that size. */
		want = SRC_MAX - srcTop;
		if (want > BLOCK_SIZE)
			want = BLOCK_SIZE;
		got = fread(chunk, 1, want, fp);
		if (got <= 0)
			got = 0;
		for (i = 0; i < got; i++)
			srcStore(srcTop + i, chunk[i]);
		srcTop = srcTop + got;
		if (got < want)
			break;
	}
	fclose(fp);
	if (optVerbose)
		printf("qcpp: read: %d bytes from %s\n", srcTop - start, path);

	id = flN;
	flName[id] = intern(path);
	flDir[id] = dirOfPath(path);
	flStart[id] = start;
	flEnd[id] = srcTop;
	flOnce[id] = 0;
	flN++;
	return id;
}

/* Was this path already loaded and did it contain "#pragma once"? Comparison
   uses the load path, so the same header through "./x.h" and "x.h" is not
   recognized as identical. Real preprocessors use device and inode data;
   those system calls differ across targets, so paths are compared here. */
/*-------------------------------------------------------------------------------------------------
 * Function:    onceSeen
 * Description: Checks whether a file has already been protected by #pragma once.
 * Parameter:   const char *path                      File path to check
 * Return:      int                                   Non-zero when the file was seen as a once-only include
 *-------------------------------------------------------------------------------------------------*/
static int onceSeen(const char *path)
{
	int name;
	int i;

	name = intern(path);
	for (i = 0; i < flN; i++) {
		if (flName[i] == name && flOnce[i])
			return 1;
	}
	return 0;
}

/* ================================================================ Lexer === */
/* Returns the logical character at the current position: line continuations
   ("\" immediately before the line end) are skipped; the newlines skipped
   this way are counted in pkLine. -1 means end of file.
 *
 * All three newline forms are also normalized to LF so the rest of the lexer
 * only has to handle 10:
 *   LF       Unix / host
 *   CR+LF    DOS / Windows
 *   CR       Q9 -- used by every target text file
 * The CR-only case was found in the emulator on 2026-09-02: qcpp read the
 * complete input (590 bytes) but produced no output. Without LF the whole
 * file was treated as one line, so the first "#define" consumed the rest as
 * its macro body. The host did not expose this target-specific failure. */
/*-------------------------------------------------------------------------------------------------
 * Function:    rdPeek
 * Description: Peeks at the next raw source byte without consuming it.
 * Parameter:   none
 * Return:      int                                   Next byte value, or -1 at end of input
 *-------------------------------------------------------------------------------------------------*/
static int rdPeek(void)
{
	int p;
	int line;
	int end;
	int c;

	p = lxPos;
	line = lxLine;
	end = flEnd[lxFile];

	while (1) {
		if (p >= end) {
			pkCh = -1;
			pkPos = p;
			pkLine = line;
			return -1;
		}
		c = srcByte(p);
		if (c == 92 && p + 1 < end && srcByte(p + 1) == 10) {
			p = p + 2;
			line++;
			continue;
		}
		/* "\" + CR + LF (DOS) and "\" + CR alone (Q9). */
		if (c == 92 && p + 1 < end && srcByte(p + 1) == 13) {
			p = p + 2;
			if (p < end && srcByte(p) == 10)
				p = p + 1;
			line++;
			continue;
		}
		break;
	}

	if (c == 13) {
		/* Report CR and CR+LF as LF; see the lexer comment above. */
		pkCh = 10;
		pkPos = p + 1;
		if (pkPos < end && srcByte(pkPos) == 10)
			pkPos = pkPos + 1;
		pkLine = line + 1;
		return 10;
	}

	pkCh = c;
	pkPos = p + 1;
	pkLine = line;
	if (c == 10)
		pkLine = line + 1;
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rdTake
 * Description: Consumes one raw source byte and updates source position state.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void rdTake(void)
{
	lxPos = pkPos;
	lxLine = pkLine;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    lexAppend
 * Description: Appends one byte to the temporary token buffer.
 * Parameter:   int n                                 Current length
 *              int c                                 Byte to append
 * Return:      int                                   Updated token length
 *-------------------------------------------------------------------------------------------------*/
static int lexAppend(int n, int c)
{
	if (n + 1 >= LXTMP_MAX)
		fatal("token too long (LXTMP_MAX)", "");
	lxTmp[n] = c;
	return n + 1;
}

/* Read one token from the file and update tkKind/tkText/tkLine/tkFile/tkWs. */
/*-------------------------------------------------------------------------------------------------
 * Function:    lexNext
 * Description: Reads the next preprocessing token from the raw input stream.
 * Parameter:   none
 * Return:      void                                  Nothing; updates the current token state
 *-------------------------------------------------------------------------------------------------*/
static void lexNext(void)
{
	int c;
	int c2;
	int n;
	int ws;
	int startLine;
	int closed;

	ws = 0;

	/* Whitespace and comments. A block comment spanning lines counts as
	   whitespace; line counting continues so output remains line-accurate. */
	while (1) {
		c = rdPeek();
		if (c < 0)
			break;
		if (isSpaceCh(c)) {
			rdTake();
			ws = 1;
			continue;
		}
		if (c == '/') {
			rdTake();
			c2 = rdPeek();
			if (c2 == '*') {
				rdTake();
				startLine = lxLine;
				closed = 0;
				while (1) {
					c = rdPeek();
					if (c < 0)
						break;
					rdTake();
					if (c == '*') {
						c2 = rdPeek();
						if (c2 == '/') {
							rdTake();
							closed = 1;
							break;
						}
					}
				}
				if (!closed) {
					lxLine = startLine;
					fatal("block comment not closed", "");
				}
				ws = 1;
				continue;
			}
			if (c2 == '/') {
				/* Line comments are not part of C89, but 22 Referenz-Toolchain files use them;
				   accept them as a documented extension. */
				rdTake();
				while (1) {
					c = rdPeek();
					if (c < 0)
						break;
					if (c == 10)
						break;
					rdTake();
				}
				ws = 1;
				continue;
			}
			/* A real "/"; it was already consumed, so emit it as a token. */
			tkKind = TK_PUNCT;
			if (c2 == '=') {
				rdTake();
				tkText = intern("/=");
			} else {
				tkText = intern("/");
			}
			tkLine = lxLine;
			tkFile = lxFile;
			tkWs = ws;
			return;
		}
		break;
	}

	tkWs = ws;
	tkFile = lxFile;
	tkLine = lxLine;

	c = rdPeek();
	if (c < 0) {
		tkKind = TK_EOF;
		tkText = intern("");
		return;
	}

	if (c == 10) {
		rdTake();
		tkKind = TK_NL;
		tkText = intern("\n");
		return;
	}

	/* Identifier. */
	if (isAlphaCh(c)) {
		n = 0;
		while (1) {
			c = rdPeek();
			if (c < 0 || !isAlnumCh(c))
				break;
			rdTake();
			n = lexAppend(n, c);
		}
		tkKind = TK_ID;
		tkText = internN(lxTmp, n);
		return;
	}

	/* C89 3.1.8 preprocessing number: starts with a digit (or "." followed
	   by a digit) and then consumes letters, digits, dots and exponent signs.
	   This also accepts assembler numbers such as "$0515B007" in #asm blocks. */
	if (isDigitCh(c)) {
		n = 0;
		while (1) {
			c = rdPeek();
			if (c < 0)
				break;
			if (isAlnumCh(c) || c == '.') {
				rdTake();
				n = lexAppend(n, c);
				if (c == 'e' || c == 'E') {
					c2 = rdPeek();
					if (c2 == '+' || c2 == '-') {
						rdTake();
						n = lexAppend(n, c2);
					}
				}
				continue;
			}
			break;
		}
		tkKind = TK_NUM;
		tkText = internN(lxTmp, n);
		return;
	}

	/* String or character constant. */
	if (c == '"' || c == 39) {
		int quote;

		quote = c;
		rdTake();
		n = 0;
		n = lexAppend(n, quote);
		closed = 0;
		while (1) {
			c = rdPeek();
			if (c < 0)
				break;
			if (c == 10)
				break;
			rdTake();
			n = lexAppend(n, c);
			if (c == 92) {
				c2 = rdPeek();
				if (c2 >= 0 && c2 != 10) {
					rdTake();
					n = lexAppend(n, c2);
				}
				continue;
			}
			if (c == quote) {
				closed = 1;
				break;
			}
		}
		if (!closed) {
			/* In skipped code (an inactive #if branch), an unmatched quote
			   must not abort preprocessing because the text may not be C. */
			if (!skipping) {
				if (quote == '"')
					fatal("string literal not closed", "");
				fatal("character constant not closed", "");
			}
			tkKind = TK_OTHER;
			tkText = internN(lxTmp, n);
			return;
		}
		if (quote == '"')
			tkKind = TK_STR;
		else
			tkKind = TK_CH;
		tkText = internN(lxTmp, n);
		return;
	}

	/* Punctuation, longest match first. */
	rdTake();
	n = 0;
	n = lexAppend(n, c);
	c2 = rdPeek();

	if (c == '.' && c2 == '.') {
		int savePos;
		int saveLine;

		/* "..." needs two lookahead characters. Save and restore lexer state
		   instead of rewinding, which fails across skipped line continuations. */
		savePos = lxPos;
		saveLine = lxLine;
		rdTake();
		if (rdPeek() == '.') {
			rdTake();
			tkKind = TK_PUNCT;
			tkText = intern("...");
			return;
		}
		lxPos = savePos;
		lxLine = saveLine;
		tkKind = TK_PUNCT;
		tkText = intern(".");
		return;
	}

	if (c2 >= 0) {
		int two;

		two = 0;
		if (c == '<' && c2 == '<')
			two = 1;
		if (c == '>' && c2 == '>')
			two = 1;
		if (c2 == '=' && (c == '<' || c == '>' || c == '=' || c == '!' ||
				  c == '+' || c == '-' || c == '*' || c == '%' ||
				  c == '&' || c == '|' || c == '^'))
			two = 1;
		if (c == '&' && c2 == '&')
			two = 1;
		if (c == '|' && c2 == '|')
			two = 1;
		if (c == '+' && c2 == '+')
			two = 1;
		if (c == '-' && c2 == '-')
			two = 1;
		if (c == '-' && c2 == '>')
			two = 1;
		if (c == '#' && c2 == '#')
			two = 1;
		if (two) {
			rdTake();
			n = lexAppend(n, c2);
			/* Three-character operators: <<= and >>=. */
			if ((c == '<' && c2 == '<') || (c == '>' && c2 == '>')) {
				if (rdPeek() == '=') {
					rdTake();
					n = lexAppend(n, '=');
				}
			}
			tkKind = TK_PUNCT;
			tkText = internN(lxTmp, n);
			return;
		}
	}

	tkKind = TK_PUNCT;
	tkText = internN(lxTmp, n);
	return;
}

/* ============================================================= Pushback === */
/*-------------------------------------------------------------------------------------------------
 * Function:    pbPush
 * Description: Adds one token to the preprocessing pushback buffer.
 * Parameter:   int kind                              Token fields
 *              int text                              Token fields
 *              int line                              Token fields
 *              int file                              Token fields
 *              int ws                                Token fields
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void pbPush(int kind, int text, int line, int file, int ws)
{
	if (pbN >= PB_MAX)
		fatal("expansion stack full (PB_MAX) -- macro recursion?", "");
	pbKind[pbN] = kind;
	pbText[pbN] = text;
	pbLine[pbN] = line;
	pbFile[pbN] = file;
	pbWs[pbN] = ws;
	pbN++;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    pbPushCur
 * Description: Saves the current token in the pushback buffer.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void pbPushCur(void)
{
	pbPush(tkKind, tkText, tkLine, tkFile, tkWs);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    nextRaw
 * Description: Reads the next token without macro expansion.
 * Parameter:   none
 * Return:      void                                  Nothing; updates the current token
 *-------------------------------------------------------------------------------------------------*/
static void nextRaw(void)
{
	if (pbN > 0) {
		pbN--;
		tkKind = pbKind[pbN];
		tkText = pbText[pbN];
		tkLine = pbLine[pbN];
		tkFile = pbFile[pbN];
		tkWs = pbWs[pbN];
		tkFromPB = 1;
		return;
	}
	tkFromPB = 0;
	lexNext();
}

/* ========================================================== Macro table === */
/*-------------------------------------------------------------------------------------------------
 * Function:    macFind
 * Description: Looks up a macro by its interned name.
 * Parameter:   int name                              Interned macro name
 * Return:      int                                   Macro index, or -1 when not found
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

/*-------------------------------------------------------------------------------------------------
 * Function:    macIsParam
 * Description: Checks whether text names a parameter of a function-like macro.
 * Parameter:   int m                                 Macro index
 *              int text                              Interned token text
 * Return:      int                                   Parameter index, or -1 when not a parameter
 *-------------------------------------------------------------------------------------------------*/
static int macIsParam(int m, int text)
{
	int i;

	for (i = 0; i < macNPar[m]; i++) {
		if (parName[macParAt[m] + i] == text)
			return i;
	}
	return -1;
}

/* ====================================================== Macro expansion ===== */
static int expandOne(void);

/* Build a string from raw tokens (# operator, C89 3.8.3.2). */
/*-------------------------------------------------------------------------------------------------
 * Function:    stringizeArg
 * Description: Converts a macro argument to a C string token.
 * Parameter:   int at                                Argument start
 *              int n                                 Argument length
 * Return:      int                                   Interned string-token text index
 *-------------------------------------------------------------------------------------------------*/
static int stringizeArg(int at, int n)
{
	int i;
	int j;
	int len;
	const char *s;
	int k;
	int kind;

	len = 0;
	len = lexAppend(len, '"');
	for (i = 0; i < n; i++) {
		if (i > 0 && agWs[at + i])
			len = lexAppend(len, ' ');
		s = poolAt(agText[at + i]);
		kind = agKind[at + i];
		k = strLen(s);
		for (j = 0; j < k; j++) {
			/* Quotes and backslashes inside string and character constants
			   must be escaped again. */
			if (kind == TK_STR || kind == TK_CH) {
				if (s[j] == '"' || s[j] == 92)
					len = lexAppend(len, 92);
			}
			len = lexAppend(len, s[j]);
		}
	}
	len = lexAppend(len, '"');
	return internN(lxTmp, len);
}

/* ## concatenation joins two token spellings and lexes the result again. If
   the result is not a SINGLE token, C89 3.8.3.3 leaves it undefined; abort
   instead of silently approximating it. */
/*-------------------------------------------------------------------------------------------------
 * Function:    pasteText
 * Description: Concatenates two token texts for the ## operator.
 * Parameter:   int aText                             Interned token text indices
 *              int bText                             Interned token text indices
 * Return:      int                                   Interned concatenated token text index
 *-------------------------------------------------------------------------------------------------*/
static int pasteText(int aText, int bText)
{
	int n;
	const char *a;
	const char *b;
	int i;
	int k;

	n = 0;
	a = poolAt(aText);
	k = strLen(a);
	for (i = 0; i < k; i++)
		n = lexAppend(n, a[i]);
	b = poolAt(bText);
	k = strLen(b);
	for (i = 0; i < k; i++)
		n = lexAppend(n, b[i]);
	return internN(lxTmp, n);
}

/* All punctuation tokens from C89 3.1.6, so validation below checks the
   actual token rather than only estimating its length. */
static const char *punctList[48];
static int punctN;

/*-------------------------------------------------------------------------------------------------
 * Function:    setupPuncts
 * Description: Initializes the punctuation-token table.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void setupPuncts(void)
{
	punctN = 0;
	punctList[punctN++] = "[";
	punctList[punctN++] = "]";
	punctList[punctN++] = "(";
	punctList[punctN++] = ")";
	punctList[punctN++] = "{";
	punctList[punctN++] = "}";
	punctList[punctN++] = ".";
	punctList[punctN++] = "->";
	punctList[punctN++] = "++";
	punctList[punctN++] = "--";
	punctList[punctN++] = "&";
	punctList[punctN++] = "*";
	punctList[punctN++] = "+";
	punctList[punctN++] = "-";
	punctList[punctN++] = "~";
	punctList[punctN++] = "!";
	punctList[punctN++] = "/";
	punctList[punctN++] = "%";
	punctList[punctN++] = "<<";
	punctList[punctN++] = ">>";
	punctList[punctN++] = "<";
	punctList[punctN++] = ">";
	punctList[punctN++] = "<=";
	punctList[punctN++] = ">=";
	punctList[punctN++] = "==";
	punctList[punctN++] = "!=";
	punctList[punctN++] = "^";
	punctList[punctN++] = "|";
	punctList[punctN++] = "&&";
	punctList[punctN++] = "||";
	punctList[punctN++] = "?";
	punctList[punctN++] = ":";
	punctList[punctN++] = ";";
	punctList[punctN++] = "...";
	punctList[punctN++] = "=";
	punctList[punctN++] = "*=";
	punctList[punctN++] = "/=";
	punctList[punctN++] = "%=";
	punctList[punctN++] = "+=";
	punctList[punctN++] = "-=";
	punctList[punctN++] = "<<=";
	punctList[punctN++] = ">>=";
	punctList[punctN++] = "&=";
	punctList[punctN++] = "^=";
	punctList[punctN++] = "|=";
	punctList[punctN++] = ",";
	punctList[punctN++] = "#";
	punctList[punctN++] = "##";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    pasteCheck
 * Description: Validates the result of token pasting.
 * Parameter:   int text                              Interned pasted token text index
 * Return:      int                                   Non-zero when the result is a valid token
 *-------------------------------------------------------------------------------------------------*/
static int pasteCheck(int text)
{
	const char *s;
	int n;
	int i;

	s = poolAt(text);
	n = strLen(s);
	if (n == 0)
		return 1;

	if (isAlphaCh(s[0] & 255)) {
		for (i = 1; i < n; i++) {
			if (!isAlnumCh(s[i] & 255))
				return 0;
		}
		return 1;
	}
	if (isDigitCh(s[0] & 255)) {
		for (i = 1; i < n; i++) {
			if (!isAlnumCh(s[i] & 255) && s[i] != '.' &&
			    s[i] != '+' && s[i] != '-')
				return 0;
		}
		return 1;
	}
	for (i = 0; i < punctN; i++) {
		if (poolEq(text, punctList[i]))
			return 1;
	}
	return 0;
}

/* Collect raw, unexpanded arguments of a function-like macro. The argument
   count is returned; ranges are stored in argAt[]/argLen[] from the agTop
   value at entry. */
static int argAt[64];
static int argLen[64];

/*-------------------------------------------------------------------------------------------------
 * Function:    collectArgs
 * Description: Collects arguments for the current function-like macro invocation.
 * Parameter:   int m                                 Macro index
 * Return:      int                                   Non-zero on success, zero on malformed input
 *-------------------------------------------------------------------------------------------------*/
static int collectArgs(int m)
{
	int depth;
	int nargs;
	int startTop;
	int pendingWs;
	int expect;
	int actualAt[64];
	int actualLen[64];
	int fixed;
	int vaAt;
	int a;
	int j;

	expect = macNPar[m];
	depth = 0;
	nargs = 0;
	startTop = agTop;
	argAt[0] = agTop;
	argLen[0] = 0;
	pendingWs = 0;

	/* The caller has already consumed the opening parenthesis. */
	while (1) {
		nextRaw();
		if (tkKind == TK_EOF)
			fatal("parenthesis of macro call not closed", "");
		if (tkKind == TK_ENDMAC) {
			macInUse[tkText] = 0;
			continue;
		}
		if (tkKind == TK_NL) {
			pendingWs = 1;
			continue;
		}
		if (tkKind == TK_ARGEND) {
			/* If the closing parenthesis would be beyond the argument limit,
			   abort deliberately: reading past the limit is undefined in C89
			   and would make expansion order unpredictable. */
			fatal("macro call extends beyond the argument boundary", "");
		}
		if (tkKind == TK_PUNCT && poolEq(tkText, "(")) {
			depth++;
		} else if (tkKind == TK_PUNCT && poolEq(tkText, ")")) {
			if (depth == 0) {
				if (nargs > 0 || argLen[0] > 0)
					nargs++;
				break;
			}
			depth--;
		} else if (tkKind == TK_PUNCT && poolEq(tkText, ",") && depth == 0) {
			nargs++;
			if (nargs >= 64)
				fatal("too many macro arguments", "");
			argAt[nargs] = agTop;
			argLen[nargs] = 0;
			pendingWs = 0;
			continue;
		}

		if (agTop >= AG_MAX)
			fatal("argument buffer full (AG_MAX)", "");
		agKind[agTop] = tkKind;
		agText[agTop] = tkText;
		agWs[agTop] = tkWs | pendingWs;
		pendingWs = 0;
		agTop++;
		argLen[nargs] = agTop - argAt[nargs];
	}

	/* With exactly one expected parameter, "F()" is an empty argument. */
	if (nargs == 0 && expect == 1 && !macVariadic[m]) {
		nargs = 1;
		argAt[0] = startTop;
		argLen[0] = 0;
	}
	if (!macVariadic[m] && nargs != expect) {
		if (nargs < expect)
			fatal("too few arguments for macro ", poolAt(macName[m]));
		fatal("too many arguments for macro ", poolAt(macName[m]));
	}
	if (macVariadic[m]) {
		fixed = expect;
		if (nargs < fixed)
			fatal("too few arguments for macro ", poolAt(macName[m]));
		for (a = 0; a < nargs; a++) {
			actualAt[a] = argAt[a];
			actualLen[a] = argLen[a];
		}
		vaAt = agTop;
		for (a = fixed; a < nargs; a++) {
			if (a > fixed) {
				if (agTop >= AG_MAX)
					fatal("argument buffer full (AG_MAX)", "");
				agKind[agTop] = TK_PUNCT;
				agText[agTop] = intern(",");
				agWs[agTop] = 0;
				agTop++;
			}
			for (j = 0; j < actualLen[a]; j++) {
				if (agTop >= AG_MAX)
					fatal("argument buffer full (AG_MAX)", "");
				agKind[agTop] = agKind[actualAt[a] + j];
				agText[agTop] = agText[actualAt[a] + j];
				agWs[agTop] = agWs[actualAt[a] + j];
				agTop++;
			}
		}
		argAt[fixed] = vaAt;
		argLen[fixed] = agTop - vaAt;
		nargs = fixed + 1;
	}
	return nargs;
}

/* Fully expand one argument during the prescan (C89 3.8.3.1). The result is
   appended to argument storage; return its start index and store its length
   in preLen. */
static int preLen;

/* Expansion is protected against direct recursion by locking the active
   macro (C89 3.8.3.4), but argument prescan can still recurse through nested
   calls such as "F(F(F(...)))". Bound the depth explicitly instead of
   allowing a target-dependent C-stack overflow. */
static int expDepth;
#define EXP_DEPTH_MAX 200

/*-------------------------------------------------------------------------------------------------
 * Function:    prescanArg
 * Description: Expands macros in one function-macro argument before substitution.
 * Parameter:   int at                                Argument range
 *              int n                                 Argument range
 *              int line                              Source location
 *              int file                              Source location
 * Return:      int                                   Number of generated tokens
 *-------------------------------------------------------------------------------------------------*/
static int prescanArg(int at, int n, int line, int file)
{
	int i;
	int savePB;
	int outAt;

	expDepth++;
	if (expDepth > EXP_DEPTH_MAX)
		fatal("macro arguments nested too deeply (EXP_DEPTH_MAX)", "");
	savePB = pbN;
	pbPush(TK_ARGEND, intern(""), line, file, 0);
	for (i = n - 1; i >= 0; i--)
		pbPush(agKind[at + i], agText[at + i], line, file, agWs[at + i]);

	outAt = agTop;
	while (1) {
		if (!expandOne())
			continue;
		if (tkKind == TK_ARGEND)
			break;
		if (agTop >= AG_MAX)
			fatal("argument buffer full (AG_MAX, prescan)", "");
		agKind[agTop] = tkKind;
		agText[agTop] = tkText;
		agWs[agTop] = tkWs;
		agTop++;
	}
	if (pbN != savePB)
		fatal("internal error: stack not balanced after prescan", "");
	expDepth--;
	preLen = agTop - outAt;
	return outAt;
}

/* Substitute collected arguments into macro m: walk its body, replace
   parameters, apply # and ##, and push the result back for rescanning. */
/*-------------------------------------------------------------------------------------------------
 * Function:    substitute
 * Description: Substitutes collected arguments into a macro replacement list.
 * Parameter:   int m                                 Macro index
 *              int nargs                             Argument count
 *              int line                              Source location
 *              int file                              Source location
 *              int leadWs                            Leading-whitespace flag
 * Return:      void                                  Nothing; writes replacement tokens to the pushback buffer
 *-------------------------------------------------------------------------------------------------*/
static void substitute(int m, int nargs, int line, int file, int leadWs)
{
	int i;
	int n;
	int bi;
	int bn;
	int p;
	int k;
	int exBase;
	int saveAg;
	int at;
	int cnt;
	int text;
	int kind;
	int ws;
	int pasteNext;
	int myAt[64];
	int myLen[64];

	/* Copy argument ranges immediately: prescanArg() may recursively call
	   collectArgs(), which would overwrite argAt/argLen. */
	for (i = 0; i < nargs; i++) {
		myAt[i] = argAt[i];
		myLen[i] = argLen[i];
	}

	bi = macBodyAt[m];
	bn = macBodyN[m];
	exBase = exTop;
	saveAg = agTop;
	pasteNext = 0;

	for (i = 0; i < bn; i++) {
		kind = mtKind[bi + i];
		text = mtText[bi + i];
		ws = mtWs[bi + i];

		/* # <parameter> */
		if (macFunc[m] && kind == TK_PUNCT && poolEq(text, "#") &&
		    i + 1 < bn) {
			p = macIsParam(m, mtText[bi + i + 1]);
			if (macVariadic[m] && poolEq(mtText[bi + i + 1], "__VA_ARGS__"))
				p = macNPar[m];
			if (p >= 0) {
				if (exTop >= EX_MAX)
					fatal("expansion buffer full (EX_MAX)", "");
				exKind[exTop] = TK_STR;
				exText[exTop] = stringizeArg(myAt[p], myLen[p]);
				exWs[exTop] = ws;
				exTop++;
				i++;
				continue;
			}
		}

		/* <links> ## <rechts> */
		if (kind == TK_PUNCT && poolEq(text, "##") && exTop > exBase &&
		    i + 1 < bn) {
			int rt;
			int rk;
			int last;

			i++;
			rt = mtText[bi + i];
			p = -1;
			if (macFunc[m])
				p = macIsParam(m, rt);
			if (macVariadic[m] && poolEq(rt, "__VA_ARGS__"))
				p = macNPar[m];
			if (p >= 0) {
				if (macVariadic[m] && p == macNPar[m] && exTop > exBase &&
				    exKind[exTop - 1] == TK_PUNCT &&
				    poolEq(exText[exTop - 1], ",")) {
					if (myLen[p] == 0) {
						exTop--;
						continue;
					}
					for (k = 0; k < myLen[p]; k++) {
						if (exTop >= EX_MAX)
							fatal("expansion buffer full (EX_MAX)", "");
						exKind[exTop] = agKind[myAt[p] + k];
						exText[exTop] = agText[myAt[p] + k];
						exWs[exTop] = agWs[myAt[p] + k];
						exTop++;
					}
					continue;
				}
				if (myLen[p] == 0) {
					/* Empty right operand: the left operand stays as it
					   is, a placemarker included (C99 6.10.3.3). */
					continue;
				}
				rt = agText[myAt[p]];
				rk = agKind[myAt[p]];
			} else {
				rk = mtKind[bi + i];
			}
			last = exTop - 1;
			if (exKind[last] == TK_PLACE) {
				/* Placemarker ## token yields the token unchanged. */
				exKind[last] = rk;
				exText[last] = rt;
			} else {
				exText[last] = pasteText(exText[last], rt);
				if (!pasteCheck(exText[last]))
					fatal("## does not yield a single token: ",
					      poolAt(exText[last]));
				exKind[last] = TK_OTHER;
				if (isAlphaCh(poolByte(exText[last])))
					exKind[last] = TK_ID;
				else if (isDigitCh(poolByte(exText[last])))
					exKind[last] = TK_NUM;
			}
			if (p >= 0) {
				/* Append the remaining argument tokens. */
				for (k = 1; k < myLen[p]; k++) {
					if (exTop >= EX_MAX)
						fatal("expansion buffer full (EX_MAX)", "");
					exKind[exTop] = agKind[myAt[p] + k];
					exText[exTop] = agText[myAt[p] + k];
					exWs[exTop] = agWs[myAt[p] + k];
					exTop++;
				}
			}
			continue;
		}

		/* Parameter */
		p = -1;
		if (macFunc[m] && kind == TK_ID)
			p = macIsParam(m, text);
		if (macVariadic[m] && kind == TK_ID && poolEq(text, "__VA_ARGS__"))
			p = macNPar[m];
		if (p >= 0) {
			/* Operand of a following ##: use the raw argument. */
			pasteNext = 0;
			if (i + 1 < bn && mtKind[bi + i + 1] == TK_PUNCT &&
			    poolEq(mtText[bi + i + 1], "##"))
				pasteNext = 1;

			if (pasteNext) {
				at = myAt[p];
				cnt = myLen[p];
				if (cnt == 0) {
					/* Empty left operand of ##: keep a placemarker so
					   that the paste does not reach the token before. */
					if (exTop >= EX_MAX)
						fatal("expansion buffer full (EX_MAX)", "");
					exKind[exTop] = TK_PLACE;
					exText[exTop] = intern("");
					exWs[exTop] = ws;
					exTop++;
					continue;
				}
			} else {
				at = prescanArg(myAt[p], myLen[p], line, file);
				cnt = preLen;
			}
			for (k = 0; k < cnt; k++) {
				if (exTop >= EX_MAX)
					fatal("expansion buffer full (EX_MAX)", "");
				exKind[exTop] = agKind[at + k];
				exText[exTop] = agText[at + k];
				exWs[exTop] = agWs[at + k];
				if (k == 0)
					exWs[exTop] = ws;
				exTop++;
			}
			continue;
		}

		if (exTop >= EX_MAX)
			fatal("expansion buffer full (EX_MAX)", "");
		exKind[exTop] = kind;
		exText[exTop] = text;
		exWs[exTop] = ws;
		exTop++;
	}

	agTop = saveAg;

	/* Drop the placemarkers that remained after all pastes. A dropped
	   marker hands its leading white space to the next token. */
	k = exBase;
	ws = 0;
	for (i = exBase; i < exTop; i++) {
		if (exKind[i] == TK_PLACE) {
			ws = ws | exWs[i];
			continue;
		}
		exKind[k] = exKind[i];
		exText[k] = exText[i];
		exWs[k] = exWs[i] | ws;
		ws = 0;
		k++;
	}
	exTop = k;

	/* Push the end marker first so it is read last. The macro remains locked
	   while its replacement is in the token stream (C89 3.8.3.4). */
	pbPush(TK_ENDMAC, m, line, file, 0);
	for (i = exTop - 1; i >= exBase; i--) {
		n = exWs[i];
		if (i == exBase)
			n = leadWs;
		pbPush(exKind[i], exText[i], line, file, n);
	}
	exTop = exBase;
	macInUse[m] = 1;
}

/* Read one token and expand it. Return zero when expansion consumed the
   invocation and the caller must ask again. */
/*-------------------------------------------------------------------------------------------------
 * Function:    expandOne
 * Description: Expands one currently available macro invocation, if applicable.
 * Parameter:   none
 * Return:      int                                   Non-zero when the current token was left unchanged; zero when expansion consumed the macro invocation
 *-------------------------------------------------------------------------------------------------*/
static int expandOne(void)
{
	int m;
	int save;
	int nlCount;
	int line;
	int file;
	int ws;
	int nargs;
	int saveAg;
	char buf[32];
	int i;
	int v;
	int n;

	nextRaw();
	if (tkKind == TK_ENDMAC) {
		macInUse[tkText] = 0;
		return 0;
	}
	if (tkKind != TK_ID)
		return 1;

	m = macFind(tkText);
	if (m < 0 || macInUse[m])
		return 1;

	line = tkLine;
	file = tkFile;
	ws = tkWs;

	if (macKind[m] == 1) {
		/* __FILE__ */
		n = 0;
		n = lexAppend(n, '"');
		{
			const char *s;
			int k;

			s = poolAt(flName[file]);
			k = strLen(s);
			for (i = 0; i < k; i++) {
				if (s[i] == 92 || s[i] == '"')
					n = lexAppend(n, 92);
				n = lexAppend(n, s[i]);
			}
		}
		n = lexAppend(n, '"');
		pbPush(TK_STR, internN(lxTmp, n), line, file, ws);
		return 0;
	}
	if (macKind[m] == 2) {
		/* __LINE__ */
		v = line;
		n = 0;
		if (v == 0)
			buf[n++] = '0';
		while (v > 0) {
			buf[n++] = '0' + (v % 10);
			v = v / 10;
		}
		for (i = 0; i < n; i++)
			lxTmp[i] = buf[n - 1 - i];
		pbPush(TK_NUM, internN(lxTmp, n), line, file, ws);
		return 0;
	}

	if (!macFunc[m]) {
		substitute(m, 0, line, file, ws);
		return 0;
	}

	/* Function-like macros expand only when followed by "(". Intervening
	   newlines are allowed (C89 3.8.3) and are restored on a non-match. */
	save = pbN;
	nlCount = 0;
	while (1) {
		nextRaw();
		if (tkKind == TK_ENDMAC) {
			macInUse[tkText] = 0;
			continue;
		}
		if (tkKind == TK_NL) {
			nlCount++;
			if (nlCount > 64)
				break;
			continue;
		}
		break;
	}
	if (tkKind == TK_PUNCT && poolEq(tkText, "(")) {
		saveAg = agTop;
		nargs = collectArgs(m);
		substitute(m, nargs, line, file, ws);
		agTop = saveAg;
		return 0;
	}

	/* Not a call: restore the token and newlines; keep the macro name. */
	pbPushCur();
	for (i = 0; i < nlCount; i++)
		pbPush(TK_NL, intern("\n"), line, file, 0);
	if (pbN < save)
		fatal("internal error: stack underflow", "");
	tkKind = TK_ID;
	tkText = macName[m];
	tkLine = line;
	tkFile = file;
	tkWs = ws;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    nextExpanded
 * Description: Reads the next token after recursively applying macro expansion.
 * Parameter:   none
 * Return:      void                                  Nothing; updates the current token
 *-------------------------------------------------------------------------------------------------*/
static void nextExpanded(void)
{
	while (!expandOne())
		;
}

/* ============================================== #if expression evaluation == */
static int evalTernary(void);

/* When parsing without evaluation, the right operand of short-circuited
   &&/|| and the unselected ?: branch must still be traversed syntactically
   but must not calculate; "#if 0 && 1/0" is valid. */
static int evDead;

/* Unsigned state of the last evaluated subexpression. C89 3.8.1 requires
   long/unsigned-long evaluation and the usual arithmetic conversions: one
   unsigned operand makes the operation unsigned. In this 32-bit model int
   and long have the same representation; this flag supplies the meaning. */
static int evUns;

/*-------------------------------------------------------------------------------------------------
 * Function:    arithDiv
 * Description: Performs preprocessor integer division with C89 zero-divisor handling.
 * Parameter:   int a                                 Dividend
 *              int b                                 Divisor
 *              int uns                               Unsigned-arithmetic flag
 * Return:      int                                   Quotient, or reports an error for division by zero
 *-------------------------------------------------------------------------------------------------*/
static int arithDiv(int a, int b, int uns)
{
	unsigned int ua;
	unsigned int ub;

	if (uns) {
		ua = a;
		ub = b;
		return ua / ub;
	}
	return a / b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arithMod
 * Description: Computes the C89 remainder for preprocessor integers.
 * Parameter:   int a                                 Dividend
 *              int b                                 Divisor
 *              int uns                               Unsigned-arithmetic flag
 * Return:      int                                   Remainder, or reports division by zero
 *-------------------------------------------------------------------------------------------------*/
static int arithMod(int a, int b, int uns)
{
	unsigned int ua;
	unsigned int ub;

	if (uns) {
		ua = a;
		ub = b;
		return ua % ub;
	}
	return a % b;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    arithShr
 * Description: Performs a right shift using the selected signedness.
 * Parameter:   int a                                 Value
 *              int b                                 Shift count
 *              int uns                               Unsigned-arithmetic flag
 * Return:      int                                   Shifted integer value
 *-------------------------------------------------------------------------------------------------*/
static int arithShr(int a, int b, int uns)
{
	unsigned int ua;

	if (uns) {
		ua = a;
		return ua >> b;
	}
	return a >> b;
}

/* mode: 0 = "<", 1 = ">", 2 = "<=", 3 = ">=" */
/*-------------------------------------------------------------------------------------------------
 * Function:    arithCmp
 * Description: Compares two preprocessor integers.
 * Parameter:   int a                                 Operands
 *              int b                                 Operands
 *              int uns                               Unsigned-arithmetic flag
 *              int mode                              Comparison
 * Return:      int                                   Integer truth value
 *-------------------------------------------------------------------------------------------------*/
static int arithCmp(int a, int b, int uns, int mode)
{
	unsigned int ua;
	unsigned int ub;

	if (uns) {
		ua = a;
		ub = b;
		if (mode == 0)
			return (ua < ub);
		if (mode == 1)
			return (ua > ub);
		if (mode == 2)
			return (ua <= ub);
		return (ua >= ub);
	}
	if (mode == 0)
		return (a < b);
	if (mode == 1)
		return (a > b);
	if (mode == 2)
		return (a <= b);
	return (a >= b);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evIsPunct
 * Description: Tests whether an expression token is punctuation text.
 * Parameter:   const char *s                         Token text
 * Return:      int                                   Non-zero when s is a punctuation token
 *-------------------------------------------------------------------------------------------------*/
static int evIsPunct(const char *s)
{
	if (evI >= evN)
		return 0;
	if (evKind[evI] != TK_PUNCT)
		return 0;
	return poolEq(evText[evI], s);
}

/* Check the suffix after the digits: u/U makes the constant unsigned;
   l/L has no effect in this 32-bit model. */
/*-------------------------------------------------------------------------------------------------
 * Function:    evSuffixUns
 * Description: Detects an unsigned integer suffix in a numeric token.
 * Parameter:   const char *s                         Token text
 *              int from                              Suffix start
 *              int n                                 Token length
 * Return:      int                                   Non-zero when the suffix denotes unsigned arithmetic
 *-------------------------------------------------------------------------------------------------*/
static int evSuffixUns(const char *s, int from, int n)
{
	int i;

	for (i = from; i < n; i++) {
		if (s[i] == 'u' || s[i] == 'U')
			return 1;
		if (s[i] == 'l' || s[i] == 'L')
			continue;
		fatal("invalid number in #if: ", s);
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evNumValue
 * Description: Parses an interned numeric preprocessing token.
 * Parameter:   int text                              Interned token text index
 * Return:      int                                   Integer token value
 *-------------------------------------------------------------------------------------------------*/
static int evNumValue(int text)
{
	const char *s;
	int n;
	int i;
	unsigned int v;
	int d;
	int uns;

	s = poolAt(text);
	n = strLen(s);
	v = 0;
	uns = 0;

	if (n > 2 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		i = 2;
		while (i < n) {
			d = -1;
			if (s[i] >= '0' && s[i] <= '9')
				d = s[i] - '0';
			if (s[i] >= 'a' && s[i] <= 'f')
				d = s[i] - 'a' + 10;
			if (s[i] >= 'A' && s[i] <= 'F')
				d = s[i] - 'A' + 10;
			if (d < 0)
				break;
			v = v * 16 + d;
			i++;
		}
		uns = evSuffixUns(s, i, n);
	} else if (n > 1 && s[0] == '0') {
		i = 1;
		while (i < n) {
			if (s[i] < '0' || s[i] > '7')
				break;
			v = v * 8 + (s[i] - '0');
			i++;
		}
		uns = evSuffixUns(s, i, n);
	} else {
		i = 0;
		while (i < n) {
			if (!isDigitCh(s[i] & 255))
				break;
			v = v * 10 + (s[i] - '0');
			i++;
		}
		if (i < n && (s[i] == '.' || s[i] == 'e' || s[i] == 'E'))
			fatal("floating point is not allowed in #if: ", s);
		uns = evSuffixUns(s, i, n);
	}

	/* A value outside the signed range is unsigned under C89 3.1.3.2
	   (int -> long -> unsigned long; int and long coincide here). This is
	   why "#if 0xFFFFFFFF > 0" evaluates true. */
	if (v > 2147483647)
		uns = 1;
	evUns = uns;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evCharValue
 * Description: Decodes the value of an interned character constant.
 * Parameter:   int text                              Interned token text index
 * Return:      int                                   Character value, or zero for an invalid token
 *-------------------------------------------------------------------------------------------------*/
static int evCharValue(int text)
{
	const char *s;
	int n;
	int i;
	int v;
	int c;

	s = poolAt(text);
	n = strLen(s);
	v = 0;
	i = 1;                      /* opening quote */
	while (i < n && s[i] != 39) {
		c = s[i] & 255;
		if (c == 92) {
			i++;
			c = s[i] & 255;
			if (c == 'n')
				c = 10;
			else if (c == 't')
				c = 9;
			else if (c == 'r')
				c = 13;
			else if (c == '0')
				c = 0;
			else if (c == 'a')
				c = 7;
			else if (c == 'b')
				c = 8;
			else if (c == 'f')
				c = 12;
			else if (c == 'v')
				c = 11;
			/* Backslash, single quote and double quote remain unchanged. */
		}
		v = (v << 8) | c;
		i++;
	}
	evUns = 0;                    /* Character constants have type int (C89 3.1.3.4). */
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalPrimary
 * Description: Evaluates a primary preprocessing expression.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalPrimary(void)
{
	int v;

	if (evI >= evN)
		fatal("#if: expression ends prematurely", "");
	if (evIsPunct("(")) {
		evI++;
		v = evalTernary();
		if (!evIsPunct(")"))
			fatal("#if: \")\" missing", "");
		evI++;
		return v;
	}
	if (evKind[evI] == TK_NUM) {
		v = evNumValue(evText[evI]);
		evI++;
		return v;
	}
	if (evKind[evI] == TK_CH) {
		v = evCharValue(evText[evI]);
		evI++;
		return v;
	}
	if (evKind[evI] == TK_ID) {
		/* An identifier that survives to this point is not a defined macro;
		   C89 3.8.1 specifies the value zero. */
		evI++;
		evUns = 0;
		return 0;
	}
	if (evKind[evI] == TK_STR)
		fatal("#if: string literals are not allowed here", "");
	fatal("#if: unexpected token ", poolAt(evText[evI]));
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalUnary
 * Description: Evaluates unary operators in a preprocessing expression.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalUnary(void)
{
	int v;

	if (evIsPunct("-")) {
		evI++;
		return -evalUnary();
	}
	if (evIsPunct("+")) {
		evI++;
		return evalUnary();
	}
	if (evIsPunct("!")) {
		evI++;
		v = evalUnary();
		evUns = 0;                    /* The result of ! is int. */
		if (v == 0)
			return 1;
		return 0;
	}
	if (evIsPunct("~")) {
		evI++;
		return ~evalUnary();
	}
	return evalPrimary();
}

	/* From here, binary operators carry signedness: save evUns immediately
	   after every subexpression because the next call overwrites it, and make
	   the result unsigned when either operand was unsigned. */
/*-------------------------------------------------------------------------------------------------
 * Function:    evalMul
 * Description: Evaluates multiplicative operators.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalMul(void)
{
	int v;
	int r;
	int lu;
	int ru;

	v = evalUnary();
	lu = evUns;
	while (1) {
		if (evIsPunct("*")) {
			evI++;
			r = evalUnary();
			ru = evUns;
			lu = lu | ru;
			v = v * r;              /* Same bit pattern for both signedness modes. */
			evUns = lu;
			continue;
		}
		if (evIsPunct("/")) {
			evI++;
			r = evalUnary();
			ru = evUns;
			lu = lu | ru;
			if (r == 0) {
				if (!evDead)
					fatal("#if: division by zero", "");
				v = 0;
				evUns = lu;
				continue;
			}
			v = arithDiv(v, r, lu);
			evUns = lu;
			continue;
		}
		if (evIsPunct("%")) {
			evI++;
			r = evalUnary();
			ru = evUns;
			lu = lu | ru;
			if (r == 0) {
				if (!evDead)
					fatal("#if: remainder of division by zero", "");
				v = 0;
				evUns = lu;
				continue;
			}
			v = arithMod(v, r, lu);
			evUns = lu;
			continue;
		}
		break;
	}
	evUns = lu;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalAdd
 * Description: Evaluates additive operators.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalAdd(void)
{
	int v;
	int lu;

	v = evalMul();
	lu = evUns;
	while (1) {
		if (evIsPunct("+")) {
			evI++;
			v = v + evalMul();
			lu = lu | evUns;
			continue;
		}
		if (evIsPunct("-")) {
			evI++;
			v = v - evalMul();
			lu = lu | evUns;
			continue;
		}
		break;
	}
	evUns = lu;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalShift
 * Description: Evaluates left- and right-shift operators.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalShift(void)
{
	int v;
	int lu;

	/* For shifts only the left operand matters: C89 does not apply the usual
	   arithmetic conversions between the right and left operands. */
	v = evalAdd();
	lu = evUns;
	while (1) {
		if (evIsPunct("<<")) {
			evI++;
			v = v << evalAdd();      /* Same bit pattern for both signedness modes. */
			continue;
		}
		if (evIsPunct(">>")) {
			evI++;
			v = arithShr(v, evalAdd(), lu);
			continue;
		}
		break;
	}
	evUns = lu;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalRel
 * Description: Evaluates relational operators.
 * Parameter:   none
 * Return:      int                                   Integer truth value
 *-------------------------------------------------------------------------------------------------*/
static int evalRel(void)
{
	int v;
	int r;
	int lu;

	v = evalShift();
	lu = evUns;
	while (1) {
		if (evIsPunct("<")) {
			evI++;
			r = evalShift();
			v = arithCmp(v, r, lu | evUns, 0);
			lu = 0;                  /* A comparison result has type int. */
			continue;
		}
		if (evIsPunct(">")) {
			evI++;
			r = evalShift();
			v = arithCmp(v, r, lu | evUns, 1);
			lu = 0;
			continue;
		}
		if (evIsPunct("<=")) {
			evI++;
			r = evalShift();
			v = arithCmp(v, r, lu | evUns, 2);
			lu = 0;
			continue;
		}
		if (evIsPunct(">=")) {
			evI++;
			r = evalShift();
			v = arithCmp(v, r, lu | evUns, 3);
			lu = 0;
			continue;
		}
		break;
	}
	evUns = lu;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalEq
 * Description: Evaluates equality operators.
 * Parameter:   none
 * Return:      int                                   Integer truth value
 *-------------------------------------------------------------------------------------------------*/
static int evalEq(void)
{
	int v;
	int r;

	v = evalRel();
	while (1) {
		if (evIsPunct("==")) {
			evI++;
			r = evalRel();
			v = (v == r);           /* Bit patterns are sufficient for equality. */
			evUns = 0;
			continue;
		}
		if (evIsPunct("!=")) {
			evI++;
			r = evalRel();
			v = (v != r);
			evUns = 0;
			continue;
		}
		break;
	}
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalBAnd
 * Description: Evaluates bitwise AND expressions.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalBAnd(void)
{
	int v;
	int lu;

	v = evalEq();
	lu = evUns;
	while (evIsPunct("&")) {
		evI++;
		v = v & evalEq();
		lu = lu | evUns;
	}
	evUns = lu;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalBXor
 * Description: Evaluates bitwise XOR expressions.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalBXor(void)
{
	int v;
	int lu;

	v = evalBAnd();
	lu = evUns;
	while (evIsPunct("^")) {
		evI++;
		v = v ^ evalBAnd();
		lu = lu | evUns;
	}
	evUns = lu;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalBOr
 * Description: Evaluates bitwise OR expressions.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalBOr(void)
{
	int v;
	int lu;

	v = evalBXor();
	lu = evUns;
	while (evIsPunct("|")) {
		evI++;
		v = v | evalBXor();
		lu = lu | evUns;
	}
	evUns = lu;
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalAnd
 * Description: Evaluates bitwise AND expressions.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalAnd(void)
{
	int v;
	int r;

	v = evalBOr();
	while (evIsPunct("&&")) {
		evI++;
		if (v == 0)
			evDead++;
		r = evalBOr();
		if (v == 0) {
			evDead--;
			r = 0;
		}
		v = (v != 0 && r != 0);
		evUns = 0;
	}
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalOr
 * Description: Evaluates bitwise OR expressions.
 * Parameter:   none
 * Return:      int                                   Integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalOr(void)
{
	int v;
	int r;

	v = evalAnd();
	while (evIsPunct("||")) {
		evI++;
		if (v != 0)
			evDead++;
		r = evalAnd();
		if (v != 0) {
			evDead--;
			r = 0;
		}
		v = (v != 0 || r != 0);
		evUns = 0;
	}
	return v;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    evalTernary
 * Description: Evaluates a conditional preprocessing expression.
 * Parameter:   none
 * Return:      int                                   Selected integer expression value
 *-------------------------------------------------------------------------------------------------*/
static int evalTernary(void)
{
	int c;
	int a;
	int b;

	c = evalOr();
	if (evIsPunct("?")) {
		int au;
		int bu;

		evI++;
		if (c == 0)
			evDead++;
		a = evalTernary();
		au = evUns;
		if (c == 0)
			evDead--;
		if (!evIsPunct(":"))
			fatal("#if: \":\" missing", "");
		evI++;
		if (c != 0)
			evDead++;
		b = evalTernary();
		bu = evUns;
		if (c != 0)
			evDead--;
		/* The conditional operator type is determined from both branches,
		   not only the selected branch. */
		evUns = au | bu;
		if (c != 0)
			return a;
		return b;
	}
	return c;
}

/* =============================================================== Output === */
/*-------------------------------------------------------------------------------------------------
 * Function:    outFlush
 * Description: Writes buffered preprocessor output to the destination stream.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void outFlush(void)
{
	if (outN > 0) {
		if ((int)fwrite(outBuf, 1, outN, outFp) != outN)
			fatal("output could not be written", "");
		outTotal = outTotal + outN;
		outN = 0;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outCh
 * Description: Appends one byte to the output buffer.
 * Parameter:   int c                                 Byte to append
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void outCh(int c)
{
	if (outN >= 8192)
		outFlush();
	outBuf[outN] = c;
	outN++;
	lastCh = c;
	if (c == 10)
		atOutBOL = 1;
	else
		atOutBOL = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outStr
 * Description: Appends a NUL-terminated string to the output buffer.
 * Parameter:   const char *s                         String to append
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void outStr(const char *s)
{
	int i;

	i = 0;
	while (s[i] != 0) {
		outCh(s[i]);
		i++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outNum
 * Description: Appends a decimal integer to the output buffer.
 * Parameter:   int v                                 Integer value
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void outNum(int v)
{
	char buf[32];
	int n;
	int i;

	n = 0;
	if (v == 0)
		buf[n++] = '0';
	if (v < 0) {
		outCh('-');
		v = -v;
	}
	while (v > 0) {
		buf[n++] = '0' + (v % 10);
		v = v / 10;
	}
	for (i = n - 1; i >= 0; i--)
		outCh(buf[i]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    outLineMarker
 * Description: Emits a source line marker for the current output position.
 * Parameter:   int file                              Source file identifier
 *              int line                              Source line number
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void outLineMarker(int file, int line)
{
	const char *s;
	int i;
	int k;

	if (!atOutBOL)
		outCh(10);
	outStr("#line ");
	outNum(line);
	outStr(" \"");
	s = poolAt(flName[file]);
	k = strLen(s);
	for (i = 0; i < k; i++) {
		if (s[i] == 92 || s[i] == '"')
			outCh(92);
		outCh(s[i]);
	}
	outStr("\"\n");
}

/* Emit one token. While the same file is active, skipped lines (directives
   and inactive #if branches) are replaced by the same number of newlines.
   This keeps diagnostics in later stages aligned with the source; -min
   enables compacting them. */
/*-------------------------------------------------------------------------------------------------
 * Function:    outTok
 * Description: Emits the current token and its required source whitespace.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void outTok(void)
{
	int i;
	int gap;
	int c0;
	int needSpace;

	if (tkFile != lastFile) {
		if (optLines)
			outLineMarker(tkFile, tkLine);
		else if (!atOutBOL)
			outCh(10);
		lastFile = tkFile;
		lastLine = tkLine;
	} else if (tkLine > lastLine) {
		gap = tkLine - lastLine;
		if (optMin && gap > 1)
			gap = 1;
		for (i = 0; i < gap; i++)
			outCh(10);
		lastLine = tkLine;
	}

	c0 = poolByte(tkText);
	needSpace = 0;
	if (tkWs)
		needSpace = 1;
	if (!atOutBOL) {
		/* Prevent two tokens from merging into one. Check whether the two
		   boundary characters would start a punctuation token, and also
		   protect slash before '*' or '/'. Adding whitespace between every
		   punctuation token would be simpler but would unnecessarily change
		   output. */
		if (isAlnumCh(lastCh) && isAlnumCh(c0))
			needSpace = 1;
		if (lastCh == '/' && (c0 == '*' || c0 == '/'))
			needSpace = 1;
		if (!isAlnumCh(lastCh) && !isAlnumCh(c0)) {
			int q;
			const char *pc;

			/* Take a pointer first, then index it. This avoids the double
			   indexing of a pointer array that the bootstrap QCC rejects. */
			for (q = 0; q < punctN; q++) {
				pc = punctList[q];
				if (pc[0] == lastCh && pc[1] == c0) {
					needSpace = 1;
					q = punctN;
				}
			}
			if (lastCh == '.' && c0 == '.')
				needSpace = 1;
		}
	} else {
		needSpace = 0;
	}
	if (needSpace)
		outCh(' ');
	outStr(poolAt(tkText));
}

/* ============================================================ Directives == */
/*-------------------------------------------------------------------------------------------------
 * Function:    nextDirTok
 * Description: Reads the next token while parsing a preprocessor directive.
 * Parameter:   none
 * Return:      int                                   Token kind
 *-------------------------------------------------------------------------------------------------*/
static int nextDirTok(void)
{
	nextRaw();
	if (tkKind == TK_NL || tkKind == TK_EOF)
		return 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    skipRestOfLine
 * Description: Discards the remainder of the current directive line.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void skipRestOfLine(void)
{
	while (1) {
		nextRaw();
		if (tkKind == TK_NL || tkKind == TK_EOF)
			return;
	}
}

/* Collect the rest of a line raw (for #error, #pragma and #if). */
static int lineAt;
static int lineN;

/*-------------------------------------------------------------------------------------------------
 * Function:    collectLine
 * Description: Collects the next logical source line for directive processing.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void collectLine(void)
{
	lineAt = agTop;
	lineN = 0;
	while (1) {
		nextRaw();
		if (tkKind == TK_NL || tkKind == TK_EOF)
			break;
		if (agTop >= AG_MAX)
		fatal("line buffer full (AG_MAX)", "");
		agKind[agTop] = tkKind;
		agText[agTop] = tkText;
		agWs[agTop] = tkWs;
		agTop++;
		lineN++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    defineMacro
 * Description: Adds or replaces a macro definition in the macro table.
 * Parameter:   int name                              Macro name
 *              int isFunc                            Function-like flag
 *              int nPar                              Parameter count
 *              int parAt                             Parameter data index
 *              int bodyAt                            Replacement-list index
 *              int bodyN                             Replacement-list length
 *              int kind                              macro kind: normal definition or built-in
 * Return:      void                                  Nothing; reports a full macro table as a fatal error
 *-------------------------------------------------------------------------------------------------*/
static void defineMacro(int name, int isFunc, int nPar, int parAt, int bodyAt,
			int bodyN, int kind)
{
	int m;

	m = macFind(name);
	if (m < 0) {
		if (macN >= MAC_MAX)
			fatal("macro table full (MAC_MAX)", "");
		m = macN;
		macN++;
	}
	macName[m] = name;
	macFunc[m] = isFunc;
	macNPar[m] = nPar;
	macParAt[m] = parAt;
	macBodyAt[m] = bodyAt;
	macBodyN[m] = bodyN;
	macInUse[m] = 0;
	macKind[m] = kind;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doDefine
 * Description: Parses and stores one #define directive.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doDefine(void)
{
	int name;
	int isFunc;
	int nPar;
	int parAt;
	int bodyAt;
	int bodyN;
	int wsBefore;
	int isVariadic;
	int m;

	if (!nextDirTok())
		fatal("#define without name", "");
	if (tkKind != TK_ID)
		fatal("#define: name expected, found ", poolAt(tkText));
	name = tkText;

	isFunc = 0;
	isVariadic = 0;
	nPar = 0;
	parAt = parTop;

	/* "(" immediately after the name makes the macro function-like. With
	   intervening whitespace it is an object-like macro whose body starts
	   with a parenthesis (C89 3.8.3). */
	nextRaw();
	wsBefore = tkWs;
	if (tkKind == TK_PUNCT && poolEq(tkText, "(") && !wsBefore) {
		isFunc = 1;
		while (1) {
			if (!nextDirTok())
				fatal("#define: parameter list not closed", "");
			if (tkKind == TK_PUNCT && poolEq(tkText, ")"))
				break;
			if (tkKind == TK_PUNCT && poolEq(tkText, ",")) {
				if (nPar == 0)
					fatal("#define: comma before the first parameter", "");
				continue;
			}
			if (tkKind == TK_PUNCT && poolEq(tkText, "...")) {
				if (!nextDirTok() || tkKind != TK_PUNCT || !poolEq(tkText, ")"))
					fatal("#define: ... must be the final parameter", "");
				isVariadic = 1;
				break;
			}
			if (tkKind != TK_ID)
				fatal("#define: parameter name expected, found ",
				      poolAt(tkText));
			if (parTop >= PAR_MAX)
				fatal("parameter buffer full (PAR_MAX)", "");
			parName[parTop] = tkText;
			parTop++;
			nPar++;
		}
		nextRaw();
	}

	bodyAt = mtTop;
	bodyN = 0;
	while (tkKind != TK_NL && tkKind != TK_EOF) {
		if (mtTop >= MT_MAX)
			fatal("macro buffer full (MT_MAX)", "");
		mtKind[mtTop] = tkKind;
		mtText[mtTop] = tkText;
		mtWs[mtTop] = tkWs;
		if (bodyN == 0)
			mtWs[mtTop] = 0;
		mtTop++;
		bodyN++;
		nextRaw();
	}

	if (bodyN > 0) {
		if (mtKind[bodyAt] == TK_PUNCT && poolEq(mtText[bodyAt], "##"))
			fatal("#define: body starts with ##", "");
		if (mtKind[bodyAt + bodyN - 1] == TK_PUNCT &&
		    poolEq(mtText[bodyAt + bodyN - 1], "##"))
			fatal("#define: body ends with ##", "");
	}

	m = macFind(name);
	if (m >= 0 && macVariadic[m] != isVariadic)
		fatal("incompatible macro redefinition: ", poolAt(name));
	defineMacro(name, isFunc, nPar, parAt, bodyAt, bodyN, 0);
	macVariadic[macFind(name)] = isVariadic;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doUndef
 * Description: Removes one macro definition from the active macro table.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doUndef(void)
{
	int m;

	if (!nextDirTok())
		fatal("#undef without name", "");
	if (tkKind != TK_ID)
		fatal("#undef: name expected, found ", poolAt(tkText));
	m = macFind(tkText);
	if (m >= 0) {
		/* Disable the entry by assigning a marker that cannot be an identifier.
		   An empty name would be the internal text of TK_EOF/TK_ARGEND and
		   could match accidentally. */
		macName[m] = intern("#undef#");
		macInUse[m] = 0;
	}
	skipRestOfLine();
}

	/* Evaluate a #if/#elif expression. Resolve "defined" before macro
	   expansion; otherwise its operand would be expanded as well. */
/*-------------------------------------------------------------------------------------------------
 * Function:    evalIfLine
 * Description: Evaluates the expression following #if or #elif.
 * Parameter:   none
 * Return:      int                                   Non-zero when the conditional is active
 *-------------------------------------------------------------------------------------------------*/
static int evalIfLine(void)
{
	int i;
	int at;
	int n;
	int m;
	int j;
	int savePB;
	int name;
	int val;

	collectLine();
	at = lineAt;
	n = lineN;
	if (n == 0)
		fatal("#if without expression", "");

	/* Step 1: replace defined X / defined(X) with 1 or 0. */
	evN = 0;
	i = 0;
	while (i < n) {
		if (agKind[at + i] == TK_ID && agText[at + i] == textDefined) {
			j = i + 1;
			name = -1;
			if (j < n && agKind[at + j] == TK_PUNCT &&
			    poolEq(agText[at + j], "(")) {
				j++;
				if (j < n && agKind[at + j] == TK_ID) {
					name = agText[at + j];
					j++;
				}
				if (name < 0 || j >= n ||
				    agKind[at + j] != TK_PUNCT ||
				    !poolEq(agText[at + j], ")"))
					fatal("#if: defined(<name>) expected", "");
				j++;
			} else if (j < n && agKind[at + j] == TK_ID) {
				name = agText[at + j];
				j++;
			} else {
				fatal("#if: defined without name", "");
			}
			m = macFind(name);
			if (evN >= EV_MAX)
				fatal("expression buffer full (EV_MAX)", "");
			evKind[evN] = TK_NUM;
			if (m >= 0)
				evText[evN] = intern("1");
			else
				evText[evN] = intern("0");
			evN++;
			i = j;
			continue;
		}
		if (evN >= EV_MAX)
			fatal("expression buffer full (EV_MAX)", "");
		evKind[evN] = agKind[at + i];
		evText[evN] = agText[at + i];
		evN++;
		i++;
	}

	/* Step 2: expand the remaining tokens. */
	savePB = pbN;
	pbPush(TK_ARGEND, intern(""), lxLine, lxFile, 0);
	for (i = evN - 1; i >= 0; i--)
		pbPush(evKind[i], evText[i], lxLine, lxFile, 0);
	evN = 0;
	while (1) {
		nextExpanded();
		if (tkKind == TK_ARGEND)
			break;
		if (tkKind == TK_NL)
			continue;
		if (evN >= EV_MAX)
			fatal("expression buffer full (EV_MAX)", "");
		evKind[evN] = tkKind;
		evText[evN] = tkText;
		evN++;
	}
	if (pbN != savePB)
		fatal("internal error: stack not balanced after #if", "");

	agTop = lineAt;
	evI = 0;
	evDead = 0;
	evUns = 0;
	val = evalTernary();
	if (evI != evN)
		fatal("#if: extra tokens in expression", "");
	if (val != 0)
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    condPush
 * Description: Pushes one conditional-compilation nesting level.
 * Parameter:   int active                            Whether the new branch is active
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void condPush(int active)
{
	int parent;

	if (cdDepth >= CD_MAX)
		fatal("#if nested too deeply (CD_MAX)", "");
	parent = 1;
	if (cdDepth > 0)
		parent = cdActive[cdDepth - 1];
	cdActive[cdDepth] = (parent && active);
	cdTaken[cdDepth] = cdActive[cdDepth];
	cdElse[cdDepth] = 0;
	cdDepth++;
	skipping = 0;
	if (cdDepth > 0 && !cdActive[cdDepth - 1])
		skipping = 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    condUpdateSkip
 * Description: Recomputes whether the current conditional branch is skipped.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void condUpdateSkip(void)
{
	skipping = 0;
	if (cdDepth > 0 && !cdActive[cdDepth - 1])
		skipping = 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    findInclude
 * Description: Searches configured include directories for a header.
 * Parameter:   const char *name                      Header name
 *              int isAngle                           Angle-include flag
 *              int fromDir                           Parent directory
 * Return:      int                                   File identifier, or -1 when not found
 *-------------------------------------------------------------------------------------------------*/
static int findInclude(const char *name, int isAngle, int fromDir)
{
	int i;
	int n;
	int id;
	const char *d;
	int k;

    /* A rooted include already names its file. Prefixing the including
     * directory (or every -I directory) made all absolute includes fail. */
    if (name[0] == '/') {
        if (onceSeen(name)) return -2;
        return fileLoad(name);
    }

	/* Search "..." first in the including file's directory (C89 3.8.2). */
	if (!isAngle) {
		n = 0;
		d = poolAt(fromDir);
		k = strLen(d);
		if (k > 0) {
			for (i = 0; i < k; i++)
				n = lexAppend(n, d[i]);
			n = lexAppend(n, '/');
		}
		k = strLen(name);
		for (i = 0; i < k; i++)
			n = lexAppend(n, name[i]);
		lxTmp[n] = 0;
		if (onceSeen(lxTmp))
			return -2;
		id = fileLoad(lxTmp);
		if (id >= 0)
			return id;
	}

	for (i = 0; i < dirN; i++) {
		n = 0;
		d = poolAt(dirPath[i]);
		k = strLen(d);
		{
			int j;

			for (j = 0; j < k; j++)
				n = lexAppend(n, d[j]);
		}
		if (k > 0 && d[k - 1] != '/' && d[k - 1] != 92)
			n = lexAppend(n, '/');
		k = strLen(name);
		{
			int j;

			for (j = 0; j < k; j++)
				n = lexAppend(n, name[j]);
		}
		lxTmp[n] = 0;
		if (onceSeen(lxTmp))
			return -2;
		id = fileLoad(lxTmp);
		if (id >= 0)
			return id;
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doInclude
 * Description: Resolves and loads one #include directive.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doInclude(void)
{
	int isAngle;
	int n;
	int id;
	int fromDir;
	char name[512];
	int i;
	int k;
	const char *s;

	fromDir = flDir[lxFile];
	nextRaw();

	isAngle = 0;
	n = 0;

	if (tkKind == TK_STR) {
		s = poolAt(tkText);
		k = strLen(s);
		for (i = 1; i + 1 < k; i++) {
			name[n] = s[i];
			n++;
		}
		name[n] = 0;
		skipRestOfLine();
	} else if (tkKind == TK_PUNCT && poolEq(tkText, "<")) {
		isAngle = 1;
		while (1) {
			nextRaw();
			if (tkKind == TK_NL || tkKind == TK_EOF)
				fatal("#include: \">\" missing", "");
			if (tkKind == TK_PUNCT && poolEq(tkText, ">"))
				break;
			s = poolAt(tkText);
			k = strLen(s);
			if (tkWs && n > 0) {
				name[n] = ' ';
				n++;
			}
			for (i = 0; i < k; i++) {
				if (n >= 500)
					fatal("#include: name too long", "");
				name[n] = s[i];
				n++;
			}
		}
		name[n] = 0;
		skipRestOfLine();
	} else {
		fatal("#include: \"file\" or <file> expected", "");
	}

	if (isDepth >= INC_MAX)
		fatal("#include nested too deeply (INC_MAX)", "");

	id = findInclude(name, isAngle, fromDir);
	if (id == -2)
		return;                       /* Already included with "#pragma once". */
	if (id < 0)
		fatal("#include: file not found: ", name);

	isFile[isDepth] = lxFile;
	isPos[isDepth] = lxPos;
	isLine[isDepth] = lxLine;
	isCd[isDepth] = cdDepth;
	isDepth++;

	lxFile = id;
	lxPos = flStart[id];
	lxLine = 1;
	atBOL = 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    popInclude
 * Description: Restores the previous source file after an include completes.
 * Parameter:   none
 * Return:      int                                   Non-zero when an include level was restored
 *-------------------------------------------------------------------------------------------------*/
static int popInclude(void)
{
	if (isDepth == 0)
		return 0;
	isDepth--;
	lxFile = isFile[isDepth];
	lxPos = isPos[isDepth];
	lxLine = isLine[isDepth];
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doErrorDir
 * Description: Handles #error and #warning directives.
 * Parameter:   int isWarn                            Selects warning instead of fatal error
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doErrorDir(int isWarn)
{
	int i;
	int n;

	collectLine();
	n = 0;
	for (i = 0; i < lineN; i++) {
		const char *s;
		int k;
		int j;

		if (i > 0)
			n = lexAppend(n, ' ');
		s = poolAt(agText[lineAt + i]);
		k = strLen(s);
		for (j = 0; j < k; j++)
			n = lexAppend(n, s[j]);
	}
	lxTmp[n] = 0;
	agTop = lineAt;
	if (isWarn) {
		warn("#warning ", lxTmp);
		return;
	}
	fatal("#error ", lxTmp);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doPragma
 * Description: Handles supported #pragma directives.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doPragma(void)
{
	int i;

	collectLine();

	/* Honor "#pragma once" and do not pass it through, matching cc -E.
	   Without this, a protected header such as Referenz-Toolchain SRC/DEFS/stdcomp.h
	   would be emitted twice when included through two paths. */
	if (lineN == 1 && agKind[lineAt] == TK_ID && poolEq(agText[lineAt], "once")) {
		flOnce[lxFile] = 1;
		agTop = lineAt;
		return;
	}

	/* Pass all other pragmas through unchanged; later stages decide which
	   pragmas they understand (C89 3.8.6). */
	if (!atOutBOL)
		outCh(10);
	outStr("#pragma");
	for (i = 0; i < lineN; i++) {
		/* Preserve source whitespace instead of inserting a fixed space so
		   formatting such as "warning ( disable : 4114)" is retained. */
		if (i == 0 || agWs[lineAt + i])
			outCh(' ');
		outStr(poolAt(agText[lineAt + i]));
	}
	outCh(10);
	lastLine = lxLine;
	lastFile = lxFile;
	agTop = lineAt;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    nextPragmaTok
 * Description: Reads the next expanded token of a _Pragma operator; line ends between its parts
 *              are skipped.
 * Parameter:   none
 * Return:      void                                  Nothing; updates the current token
 *-------------------------------------------------------------------------------------------------*/
static void nextPragmaTok(void)
{
	while (1) {
		nextExpanded();
		if (tkKind != TK_NL)
			return;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doPragmaOp
 * Description: Handles the C99 _Pragma operator (6.10.9) after the _Pragma name has been read:
 *              takes "( string-literal )", removes the string quoting and treats the content
 *              like the rest of a #pragma line. The pragma is emitted on a line of its own.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doPragmaOp(void)
{
	int line;
	int file;
	int i;
	int n;
	int k;
	int st;
	int en;
	int str;
	int cur;
	const char *s;

	line = tkLine;
	file = tkFile;
	nextPragmaTok();
	if (tkKind != TK_PUNCT || !poolEq(tkText, "("))
		fatal("_Pragma requires ( string-literal )", "");
	nextPragmaTok();
	/* The lexer reads the prefix of a wide literal L"..." as a name of its
	   own; the content is the same for the pragma. */
	if (tkKind == TK_ID && poolEq(tkText, "L"))
		nextPragmaTok();
	if (tkKind != TK_STR)
		fatal("_Pragma requires ( string-literal )", "");
	str = tkText;
	nextPragmaTok();
	if (tkKind != TK_PUNCT || !poolEq(tkText, ")"))
		fatal("_Pragma requires ( string-literal )", "");

	/* Reading ")" used lxTmp, so destringize only now. */
	s = poolAt(str);
	k = strLen(s);
	/* Destringize: drop the quotes (and an L prefix should one be part of
	   the token), turn \" into " and
	   \\ into \ (C99 6.10.9). */
	st = 0;
	if (s[0] == 'L')
		st = 1;
	st++;
	en = k - 1;
	n = 0;
	for (i = st; i < en; i++) {
		if (s[i] == 92 && i + 1 < en && (s[i + 1] == '"' || s[i + 1] == 92))
			i++;
		n = lexAppend(n, s[i]);
	}
	lxTmp[n] = 0;

	/* Skip leading and trailing blanks of the content. */
	st = 0;
	while (st < n && (lxTmp[st] == ' ' || lxTmp[st] == 9))
		st++;
	while (n > st && (lxTmp[n - 1] == ' ' || lxTmp[n - 1] == 9))
		n--;
	lxTmp[n] = 0;

	/* "once" behaves as in #pragma once. */
	if (n - st == 4 && lxTmp[st] == 'o' && lxTmp[st + 1] == 'n' &&
	    lxTmp[st + 2] == 'c' && lxTmp[st + 3] == 'e') {
		flOnce[file] = 1;
		return;
	}

	/* Bring the output to the source line of the operator first, as
	   outTok() does, so that the pragma keeps its place in the line count. */
	if (file != lastFile) {
		if (optLines)
			outLineMarker(file, line);
		else if (!atOutBOL)
			outCh(10);
		lastFile = file;
		lastLine = line;
	} else if (line > lastLine) {
		k = line - lastLine;
		if (optMin && k > 1)
			k = 1;
		for (i = 0; i < k; i++)
			outCh(10);
		lastLine = line;
	}
	/* cur counts the source line that the current output line stands for:
	   the pragma takes one line of its own, plus one more when it starts in
	   the middle of a line. */
	cur = lastLine;
	if (!atOutBOL) {
		outCh(10);
		cur++;
	}
	outStr("#pragma");
	if (n > st) {
		outCh(' ');
		outStr(&lxTmp[st]);
	}
	outCh(10);
	lastLine = cur + 1;
	/* With -lines, let the next token emit a fresh marker; the pragma
	   line shifts the following text otherwise. */
	if (optLines)
		lastFile = -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doPassthroughDir
 * Description: Emits a passthrough directive line to output for downstream compiler stages.
 * Parameter:   const char *keyword                   Canonical lowercase directive keyword
 *              const char *errMissing                Error message when line arguments are missing
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doPassthroughDir(const char *keyword, const char *errMissing)
{
	int i;

	collectLine();
	if (lineN < 1)
		fatal(errMissing, "");

	if (!atOutBOL)
		outCh(10);
	outStr(keyword);
	for (i = 0; i < lineN; i++) {
		if (i == 0 || agWs[lineAt + i])
			outCh(' ');
		outStr(poolAt(agText[lineAt + i]));
	}
	outCh(10);
	lastLine = lxLine;
	lastFile = lxFile;
	agTop = lineAt;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doDefOs
 * Description: Handle #defos / #DEFOS by passing the directive through to the output. It must
 *              appear before any #defmodul in the source; the order is checked by the semantic
 *              stage (q9-qcir), not here.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doDefOs(void)
{
	doPassthroughDir("#defos", "#defos: parameter expected");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doDefModul
 * Description: Handle #defmodul / #DEFMODUL by passing the directive through to the output.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doDefModul(void)
{
	doPassthroughDir("#defmodul", "#defmodul: parameter expected");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doOrgDir
 * Description: Handle #org / #ORG by passing the directive through to the output.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doOrgDir(void)
{
	doPassthroughDir("#org", "#org: address expected");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doSectionDir
 * Description: Handle #section / #SECTION by passing the directive through to the output.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void doSectionDir(void)
{
	doPassthroughDir("#section", "#section: section name expected");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    doLineDir
 * Description: Handles a #line directive and updates source location state.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doLineDir(void)
{
	int newLine;
	int id;

	collectLine();
	if (lineN < 1 || agKind[lineAt] != TK_NUM)
		fatal("#line: line number expected", "");
	newLine = evNumValue(agText[lineAt]);

	if (lineN >= 2 && agKind[lineAt + 1] == TK_STR) {
		const char *s;
		int k;
		int i;
		int n;

		s = poolAt(agText[lineAt + 1]);
		k = strLen(s);
		n = 0;
		for (i = 1; i + 1 < k; i++)
			n = lexAppend(n, s[i]);
		lxTmp[n] = 0;
		if (flN >= FILE_MAX)
			fatal("too many files (FILE_MAX)", "");
		/* Add a table entry with the same buffer but a new name so diagnostics
		   and -lines markers use the requested source name. */
		id = flN;
		flName[id] = intern(lxTmp);
		flDir[id] = flDir[lxFile];
		flStart[id] = flStart[lxFile];
		flEnd[id] = flEnd[lxFile];
		flOnce[id] = 0;
		flN++;
		lxFile = id;
	}
	agTop = lineAt;
	lxLine = newLine;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitAsmMarker
 * Description: Emits an assembler block marker when assembler text is preserved.
 * Parameter:   const char *what                      Marker text
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void emitAsmMarker(const char *what)
{
	if (optAsmStrip)
		return;
	if (!atOutBOL)
		outCh(10);
	outStr(what);
	outCh(10);
}

	/* #asm ... #endasm: process the body as ordinary text (expand macros and
	   discard comments), matching xcc -pp. Only #endasm is recognized inside. */
/*-------------------------------------------------------------------------------------------------
 * Function:    doAsm
 * Description: Copies an #asm/#endasm assembler block to the preprocessed output.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void doAsm(void)
{
	int save;

	emitAsmMarker("#asm");
	skipRestOfLine();
	lastLine = lxLine;
	lastFile = lxFile;
	inAsm = 1;

	while (1) {
		nextRaw();
		if (tkKind == TK_EOF)
			fatal("#asm without #endasm", "");
		if (tkKind == TK_NL) {
			atBOL = 1;
			continue;
		}
		if (tkKind == TK_PUNCT && poolEq(tkText, "#") && atBOL &&
		    !tkFromPB) {
			save = pbN;
			nextRaw();
			if (tkKind == TK_ID && (tkText == textEndasm || poolEq(tkText, "ENDASM") || poolEq(tkText, "endasm"))) {
				skipRestOfLine();
				inAsm = 0;
				emitAsmMarker("#endasm");
				lastLine = lxLine;
				lastFile = lxFile;
				return;
			}
			/* Not #endasm: both tokens belong to the body. */
			pbPushCur();
			if (pbN < save)
				fatal("internal error: stack underflow", "");
			tkKind = TK_PUNCT;
			tkText = intern("#");
		}
		atBOL = 0;
		pbPushCur();
		nextExpanded();
		outTok();
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    directive
 * Description: Dispatches the current preprocessor directive.
 * Parameter:   none
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void directive(void)
{
	int name;

	nextRaw();

	if (tkKind == TK_NL || tkKind == TK_EOF)
		return;                       /* empty directive "#" */

	/* "# 42 \"file\"" is the line-marker form emitted by other preprocessors;
	   support it when tools are chained by treating it like #line. */
	if (tkKind == TK_NUM) {
		if (skipping) {
			skipRestOfLine();
			return;
		}
		pbPushCur();
		doLineDir();
		return;
	}

	if (tkKind != TK_ID) {
		if (skipping) {
			skipRestOfLine();
			return;
		}
		fatal("unknown directive: #", poolAt(tkText));
	}
	name = tkText;

	/* Conditional directives also take effect in skipped regions. */
	if (poolEq(name, "if")) {
		if (skipping) {
			condPush(0);
			cdTaken[cdDepth - 1] = 1;   /* never become active again */
			skipRestOfLine();
			return;
		}
		condPush(evalIfLine());
		return;
	}
	if (poolEq(name, "ifdef") || poolEq(name, "ifndef")) {
		int want;
		int m;

		want = 1;
		if (poolEq(name, "ifndef"))
			want = 0;
		if (skipping) {
			condPush(0);
			cdTaken[cdDepth - 1] = 1;
			skipRestOfLine();
			return;
		}
		if (!nextDirTok())
			fatal("#ifdef/#ifndef without name", "");
		if (tkKind != TK_ID)
			fatal("#ifdef/#ifndef: name expected, found ",
			      poolAt(tkText));
		m = macFind(tkText);
		skipRestOfLine();
		if (want)
			condPush(m >= 0);
		else
			condPush(m < 0);
		return;
	}
	if (poolEq(name, "elif")) {
		int parent;

		if (cdDepth == 0)
			fatal("#elif without #if", "");
		if (cdElse[cdDepth - 1])
			fatal("#elif after #else", "");
		parent = 1;
		if (cdDepth > 1)
			parent = cdActive[cdDepth - 2];
		if (!parent || cdTaken[cdDepth - 1]) {
			cdActive[cdDepth - 1] = 0;
			skipRestOfLine();
			condUpdateSkip();
			return;
		}
		/* Evaluate only here: a skipped branch often contains text that is
		   not evaluable as an expression at all. */
		skipping = 0;
		if (evalIfLine()) {
			cdActive[cdDepth - 1] = 1;
			cdTaken[cdDepth - 1] = 1;
		} else {
			cdActive[cdDepth - 1] = 0;
		}
		condUpdateSkip();
		return;
	}
	if (poolEq(name, "else")) {
		int parent;

		if (cdDepth == 0)
			fatal("#else without #if", "");
		if (cdElse[cdDepth - 1])
			fatal("second #else", "");
		cdElse[cdDepth - 1] = 1;
		parent = 1;
		if (cdDepth > 1)
			parent = cdActive[cdDepth - 2];
		if (parent && !cdTaken[cdDepth - 1]) {
			cdActive[cdDepth - 1] = 1;
			cdTaken[cdDepth - 1] = 1;
		} else {
			cdActive[cdDepth - 1] = 0;
		}
		skipRestOfLine();
		condUpdateSkip();
		return;
	}
	if (poolEq(name, "endif")) {
		if (cdDepth == 0)
			fatal("#endif without #if", "");
		cdDepth--;
		skipRestOfLine();
		condUpdateSkip();
		return;
	}

	if (skipping) {
		skipRestOfLine();
		return;
	}

	if (poolEq(name, "define")) {
		doDefine();
		return;
	}
	if (poolEq(name, "undef")) {
		doUndef();
		return;
	}
	if (poolEq(name, "include")) {
		doInclude();
		return;
	}
	if (poolEq(name, "error")) {
		doErrorDir(0);
		return;
	}
	if (poolEq(name, "warning")) {
		doErrorDir(1);
		return;
	}
	if (poolEq(name, "pragma")) {
		doPragma();
		return;
	}
	if (poolEq(name, "line")) {
		doLineDir();
		return;
	}
	if (poolEq(name, "defos") || poolEq(name, "DEFOS")) {
		doDefOs();
		return;
	}
	if (poolEq(name, "defmodul") || poolEq(name, "DEFMODUL")) {
		doDefModul();
		return;
	}
	if (poolEq(name, "org") || poolEq(name, "ORG")) {
		doOrgDir();
		return;
	}
	if (poolEq(name, "section") || poolEq(name, "SECTION")) {
		doSectionDir();
		return;
	}
	if (poolEq(name, "asm") || poolEq(name, "ASM")) {
		doAsm();
		return;
	}
	if (poolEq(name, "endasm") || poolEq(name, "ENDASM"))
		fatal("#endasm without #asm", "");
	if (poolEq(name, "ident") || poolEq(name, "sccs")) {
		/* Identification directives from older Unix compilers have no effect
		   on translation, so deliberately skip them. */
		skipRestOfLine();
		return;
	}

	fatal("unknown directive: #", poolAt(name));
}

/* ================================================================== main == */
/*-------------------------------------------------------------------------------------------------
 * Function:    setupBuiltins
 * Description: Initializes predefined macros and fixed date/time values.
 * Parameter:   int wantAnsi                          Enables __STDC__; 99 also defines
 *                                                    __STDC_VERSION__ as 199901L
 *              int noPredef                          Disables target defaults
 *              int dateText                          Replacement date and time strings
 *              int timeText                          Replacement date and time strings
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void setupBuiltins(int wantAnsi, int noPredef, int dateText, int timeText)
{
	int at;

	textFile = intern("__FILE__");
	textLine = intern("__LINE__");
	textDefined = intern("defined");
	textEndasm = intern("endasm");
	textPragmaOp = intern("_Pragma");

	defineMacro(textFile, 0, 0, 0, 0, 0, 1);
	defineMacro(textLine, 0, 0, 0, 0, 0, 2);

	at = mtTop;
	mtKind[mtTop] = TK_STR;
	mtText[mtTop] = dateText;
	mtWs[mtTop] = 0;
	mtTop++;
	defineMacro(intern("__DATE__"), 0, 0, 0, at, 1, 0);

	at = mtTop;
	mtKind[mtTop] = TK_STR;
	mtText[mtTop] = timeText;
	mtWs[mtTop] = 0;
	mtTop++;
	defineMacro(intern("__TIME__"), 0, 0, 0, at, 1, 0);

	if (!noPredef) {
		/* _OSK and _UCC: compatibility macros that existing target sources
		   test for.
		   _Q9 and _Q9OS: the Q9 tool chain's own identifiers. _Q9 means
		   "compiled with the Q9 tools" (qcpp/QCC), _Q9OS "the target is
		   Q9". Source code that has to build with other compilers too can
		   name the difference through them, because the compatibility
		   macros are set by those compilers as well. */
		at = mtTop;
		mtKind[mtTop] = TK_NUM;
		mtText[mtTop] = intern("1");
		mtWs[mtTop] = 0;
		mtTop++;
		defineMacro(intern("_OSK"), 0, 0, 0, at, 1, 0);
		defineMacro(intern("_UCC"), 0, 0, 0, at, 1, 0);
		defineMacro(intern("_Q9"), 0, 0, 0, at, 1, 0);
		defineMacro(intern("_Q9OS"), 0, 0, 0, at, 1, 0);
	}
	if (wantAnsi) {
		at = mtTop;
		mtKind[mtTop] = TK_NUM;
		mtText[mtTop] = intern("1");
		mtWs[mtTop] = 0;
		mtTop++;
		defineMacro(intern("__STDC__"), 0, 0, 0, at, 1, 0);
	}
	if (wantAnsi == 99) {
		at = mtTop;
		mtKind[mtTop] = TK_NUM;
		mtText[mtTop] = intern("199901L");
		mtWs[mtTop] = 0;
		mtTop++;
		defineMacro(intern("__STDC_VERSION__"), 0, 0, 0, at, 1, 0);
	}
}

/* -D name / -D name=value. */
/*-------------------------------------------------------------------------------------------------
 * Function:    defineFromArg
 * Description: Parses and registers one command-line -D definition.
 * Parameter:   const char *arg                       Definition text without the -D prefix
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void defineFromArg(const char *arg)
{
	int i;
	int n;
	int name;
	int at;
	int bodyN;
	int eq;

	n = strLen(arg);
	eq = -1;
	for (i = 0; i < n; i++) {
		if (arg[i] == '=') {
			eq = i;
			i = n;
		}
	}
	if (eq < 0) {
		name = internN(arg, n);
		at = mtTop;
		if (mtTop >= MT_MAX)
			fatal("macro buffer full (MT_MAX)", "");
		mtKind[mtTop] = TK_NUM;
		mtText[mtTop] = intern("1");
		mtWs[mtTop] = 0;
		mtTop++;
		defineMacro(name, 0, 0, 0, at, 1, 0);
		return;
	}
	name = internN(arg, eq);
	at = mtTop;
	bodyN = 0;
	/* Take the value as one token. Compound values such as "-Dx=a+b" pass
	   through as one piece; this is sufficient for the numeric and identifier
	   values used by this toolchain and avoids a second command-line lex pass. */
	if (eq + 1 < n) {
		if (mtTop >= MT_MAX)
			fatal("macro buffer full (MT_MAX)", "");
		mtKind[mtTop] = TK_OTHER;
		mtText[mtTop] = internN(&arg[eq + 1], n - eq - 1);
		mtWs[mtTop] = 0;
		if (isAlphaCh(arg[eq + 1] & 255))
			mtKind[mtTop] = TK_ID;
		else if (isDigitCh(arg[eq + 1] & 255))
			mtKind[mtTop] = TK_NUM;
		mtTop++;
		bodyN = 1;
	}
	defineMacro(name, 0, 0, 0, at, bodyN, 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    undefFromArg
 * Description: Removes one command-line -U definition.
 * Parameter:   const char *arg                       Macro name without the -U prefix
 * Return:      void                                  Nothing
 *-------------------------------------------------------------------------------------------------*/
static void undefFromArg(const char *arg)
{
	int m;

	m = macFind(intern(arg));
	if (m >= 0)
		macName[m] = intern("#undef#");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    argEq
 * Description: Compares two command-line argument strings.
 * Parameter:   const char *a                         Strings to compare
 *              const char *b                         Strings to compare
 * Return:      int                                   Non-zero when equal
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
 * Description: Checks whether a command-line argument has a given prefix.
 * Parameter:   const char *a                         Argument
 *              const char *pre                       Prefix
 * Return:      int                                   Non-zero when the prefix matches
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
 * Description: Prints command-line usage information and terminates with an error status.
 * Parameter:   none
 * Return:      void                                  Does not return
 *-------------------------------------------------------------------------------------------------*/
static void usage(void)
{
	printf("qcpp -- C preprocessor of the Q9 tool chain\n");
	printf("Usage: qcpp [options] <input.c> <output.i>\n");
	printf("  -D<name>[=<value>] predefine a macro\n");
	printf("  -U<name>           remove a macro\n");
	printf("  -I<directory>      search path for #include\n");
	printf("  -ansi              set __STDC__ to 1 (system headers then provide\n");
	printf("                     prototypes instead of K&R declarations)\n");
	printf("  -std=c89, -std=c90 same as -ansi\n");
	printf("  -std=c99           as -ansi, plus __STDC_VERSION__ 199901L\n");
	printf("  -nopredef          do not predefine the target macros\n");
	printf("  -lines             emit #line markers\n");
	printf("  -min               do not fill skipped lines\n");
	printf("  -asm-strip         omit the #asm/#endasm markers\n");
	printf("  -v                 report the number of bytes read and written\n");
	printf("  -fdate=<text>      value of __DATE__\n");
	printf("  -ftime=<text>      value of __TIME__\n");
	exit(2);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    selfCheck
 * Description: Verifies compile-time table sizes against their runtime invariants.
 * Parameter:   none
 * Return:      void                                  Nothing; terminates on an inconsistent build
 *-------------------------------------------------------------------------------------------------*/
static void selfCheck(void)
{
	/* Array sizes appear as literals in declarations because QCC accepts only
	   numbers in array bounds. Compare them with the runtime limits so the
	   duplicated values cannot drift apart. */
	int slot;

	slot = (int)sizeof(pbKind) / PB_MAX;    /* Size of one int slot */

	if ((int)sizeof(poolBlocks) / (int)sizeof(poolBlocks[0]) != POOL_BLOCKS)
		fatal("internal error: POOL_BLOCKS does not match poolBlocks[]", "");
	if ((int)sizeof(srcBlocks) / (int)sizeof(srcBlocks[0]) != SRC_BLOCKS)
		fatal("internal error: SRC_BLOCKS does not match srcBlocks[]", "");
	if (POOL_BLOCKS * BLOCK_SIZE != POOL_MAX)
		fatal("internal error: POOL_MAX does not match pool blocks", "");
	if (SRC_BLOCKS * BLOCK_SIZE != SRC_MAX)
		fatal("internal error: SRC_MAX does not match source blocks", "");
	if ((int)sizeof(pbKind) != PB_MAX * slot)
		fatal("internal error: PB_MAX does not match pbKind[]", "");
	if ((int)sizeof(mtKind) != MT_MAX * slot)
		fatal("internal error: MT_MAX does not match mtKind[]", "");
	if ((int)sizeof(agKind) != AG_MAX * slot)
		fatal("internal error: AG_MAX does not match agKind[]", "");
	if ((int)sizeof(exKind) != EX_MAX * slot)
		fatal("internal error: EX_MAX does not match exKind[]", "");
	if ((int)sizeof(macName) != MAC_MAX * slot)
		fatal("internal error: MAC_MAX does not match macName[]", "");
	if ((int)sizeof(evKind) != EV_MAX * slot)
		fatal("internal error: EV_MAX does not match evKind[]", "");
	if ((int)sizeof(hashNext) != HASH_MAX * slot)
		fatal("internal error: HASH_MAX does not match hashNext[]", "");
	if ((int)sizeof(hashHead) != HASH_BUCKETS * slot)
		fatal("internal error: HASH_BUCKETS does not match hashHead[]", "");
	if ((int)sizeof(lxTmp) != LXTMP_MAX)
		fatal("internal error: LXTMP_MAX does not match lxTmp[]", "");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Parses command-line options and runs the preprocessing pipeline.
 * Parameter:   int argc                              Command-line argument count and vector
 *              char **argv                           Command-line argument count and vector
 * Return:      int                                   0 on success; a non-zero process status on error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
	int i;
	int k;
	const char *inPath;
	const char *outPath;
	int wantAnsi;
	int noPredef;
	int dateText;
	int timeText;
	int id;

	inPath = 0;
	outPath = 0;
	wantAnsi = 0;
	noPredef = 0;
	optLines = 0;
	optMin = 0;
	optAsmStrip = 0;

	lxFile = -1;
	lxLine = 0;
	selfCheck();
	setupPuncts();

	dateText = intern("\"Jan  1 1970\"");
	timeText = intern("\"00:00:00\"");

	/* Collect options before creating predefined macros so -D can override
	   one of the defaults. */
	for (i = 1; i < argc; i++) {
		char *a;

		a = argv[i];
		k = argStarts(a, "-fdate=");
		if (k > 0) {
			int n;
			int j;

			n = 0;
			n = lexAppend(n, '"');
			j = k;
			while (a[j] != 0) {
				n = lexAppend(n, a[j]);
				j++;
			}
			n = lexAppend(n, '"');
			dateText = internN(lxTmp, n);
			continue;
		}
		k = argStarts(a, "-ftime=");
		if (k > 0) {
			int n;
			int j;

			n = 0;
			n = lexAppend(n, '"');
			j = k;
			while (a[j] != 0) {
				n = lexAppend(n, a[j]);
				j++;
			}
			n = lexAppend(n, '"');
			timeText = internN(lxTmp, n);
			continue;
		}
		if (argEq(a, "-ansi") || argEq(a, "-std=c89") ||
		    argEq(a, "-std=c90")) {
			wantAnsi = 1;
			continue;
		}
		if (argEq(a, "-std=c99")) {
			wantAnsi = 99;
			continue;
		}
		if (argEq(a, "-nopredef")) {
			noPredef = 1;
			continue;
		}
		if (argEq(a, "-v")) {
			optVerbose = 1;
			continue;
		}
	}

	setupBuiltins(wantAnsi, noPredef, dateText, timeText);

	/* Store each argument in a local pointer: the address of the doubly
	   indexed expression "&argv[i][k]" is rejected by QCC, while "&a[k]"
	   on char* is accepted. The local pointer also keeps this loop readable. */
	for (i = 1; i < argc; i++) {
		char *a;

		a = argv[i];
		if (argStarts(a, "-fdate=") > 0)
			continue;
		if (argStarts(a, "-ftime=") > 0)
			continue;
		if (argEq(a, "-ansi") || argEq(a, "-nopredef"))
			continue;
		if (argEq(a, "-std=c89") || argEq(a, "-std=c90") ||
		    argEq(a, "-std=c99"))
			continue;
		if (argEq(a, "-lines")) {
			optLines = 1;
			continue;
		}
		if (argEq(a, "-min")) {
			optMin = 1;
			continue;
		}
		if (argEq(a, "-asm-strip")) {
			optAsmStrip = 1;
			continue;
		}
		if (argEq(a, "-v")) {
			optVerbose = 1;
			continue;
		}
		if (argEq(a, "-h") || argEq(a, "-?"))
			usage();
		k = argStarts(a, "-D");
		if (k > 0 && a[k] != 0) {
			defineFromArg(&a[k]);
			continue;
		}
		k = argStarts(a, "-U");
		if (k > 0 && a[k] != 0) {
			undefFromArg(&a[k]);
			continue;
		}
		k = argStarts(a, "-I");
		if (k > 0 && a[k] != 0) {
			if (dirN >= DIR_MAX)
				fatal("too many -I directories (DIR_MAX)", "");
			dirPath[dirN] = intern(&a[k]);
			dirN++;
			continue;
		}
		if (a[0] == '-' && a[1] != 0) {
			printf("qcpp: unknown option %s\n", a);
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
		printf("qcpp: input not readable: %s\n", inPath);
		exit(1);
	}
	lxFile = id;
	lxPos = flStart[id];
	lxLine = 1;

	outFp = fopen(outPath, "w");
	if (outFp == 0) {
		printf("qcpp: output not writable: %s\n", outPath);
		exit(1);
	}

	lastFile = id;
	lastLine = 1;
	lastCh = 10;
	atOutBOL = 1;
	atBOL = 1;

	/* Emit the first marker here: outTok() emits markers only on file changes,
	   but the input file is current from the start. Setting lastFile to -1
	   would be shorter but would lose line padding before the first token. */
	if (optLines)
		outLineMarker(id, 1);

	while (1) {
		nextRaw();
		if (tkKind == TK_EOF) {
			if (isDepth > 0) {
				/* Compare against the depth at include time, not zero: an
				   #include inside an #if branch is normal, while an #if left
				   open inside the header itself is an error. */
				if (cdDepth != isCd[isDepth - 1])
					fatal("#if not closed in this file", "");
				popInclude();
				atBOL = 1;
				continue;
			}
			break;
		}
		if (tkKind == TK_NL) {
			atBOL = 1;
			continue;
		}
		if (tkKind == TK_PUNCT && poolEq(tkText, "#") && atBOL &&
		    !tkFromPB) {
			directive();
			atBOL = 1;
			continue;
		}
		atBOL = 0;
		if (skipping)
			continue;
		pbPushCur();
		nextExpanded();
		if (tkKind == TK_NL || tkKind == TK_EOF) {
			/* The end marker of a macro at the end of a line was read
			   first; hand the line end back to the loop instead of
			   emitting it as a token, which added an empty line. */
			pbPushCur();
			continue;
		}
		if (tkKind == TK_ID && tkText == textPragmaOp) {
			doPragmaOp();
			continue;
		}
		outTok();
	}

	if (cdDepth != 0)
		fatal("#if not closed (missing #endif)", "");

	if (!atOutBOL)
		outCh(10);
	outFlush();
	fclose(outFp);
	/* Print this message only after writing and closing. The earlier read
	   message appears at the start of the run and is not an end marker; the
	   self-host test waits for this final message before stopping the emulator. */
	if (optVerbose)
		printf("qcpp: written: %d bytes to %s\n", outTotal, outPath);
	return 0;
}
