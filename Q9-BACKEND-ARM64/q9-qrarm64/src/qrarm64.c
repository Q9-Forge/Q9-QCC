/*-------------------------------------------------------------------------------------------------
 * File:        qrarm64.c
 *
 * Description: qrarm64: AArch64 assembler of the Q9 tool chain. Reads AArch64 assembly produced
 *              by qirarm64 (-target=q9) or handwritten startup/syscall code and writes a 64-bit
 *              little-endian ROF64 relocatable object file (.r) for qlarm64.
 *
 *              Memory architecture: two-pass streaming over the assembly file with a chunked
 *              arena for strings and dynamically grown section/symbol/relocation buffers -- no
 *              multi-megabyte static BSS arrays.
 *
 *              Usage: qrarm64 <input.s> <output.r> [-mcpu=<cpu>] [--stats]
 * Owner:       afoe / cla
 * Version:     0.17
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial AArch64 ROF64 assembler with arena memory management             | agy
 * 26-12-03| 0.11| Compilable by QCC itself: 64-bit values as int64_t with the q9_rof64.h   | ada
 *         |     | helpers, own number parser instead of strtoll; typedef after struct, no  |
 *         |     | offsetof, casts for free/realloc (KNOWN_BUGS 18, 20, 23, 26, 28)         |
 * 26-12-05| 0.12| Fixed-width types instead of long (CODING_RULES 4): statistics counters  | cla
 *         |     | int32_t                                                                  |
 * 26-12-05| 0.13| ldrsw; ldr/str/ldur/stur of d registers; stp/ldp of q registers          | cla
 * 26-12-05| 0.14| ldrsb, ldrsh, ldursb, ldursh, sxtb, sxth (signed char and short,         | cla
 *         |     | KNOWN_BUGS 15)                                                           |
 * 26-12-05| 0.15| fcvt between d and s registers; ldr/str/ldur/stur of s registers (float) | cla
 * 26-12-08| 0.16| ucvtf and fcvtzu (unsigned long long conversions)                        | ada
 * 26-12-08| 0.17| .quad/.long sym+N: symbolic datum with an addend                         | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include "q9_rof64.h"

#define LINE_MAX_LEN      1024
#define ARENA_CHUNK_BYTES 32768
#define HASH_BUCKETS      2048

/* ================================================================ Chunked Arena */

/* Struct first, typedef after: QCC cannot yet resolve a self-reference inside
   "typedef struct X { struct X *next; } X;" (KNOWN_BUGS 23). */
struct ArenaChunk {
	struct ArenaChunk* next;
	size_t cap;
	size_t used;
	unsigned char data[1];
};
typedef struct ArenaChunk ArenaChunk;
/* Bytes before the chunk data. sizeof covers ARENA_CHUNK_HEAD plus at most
   the tail padding; QCC has no offsetof yet (KNOWN_BUGS 18). */
#define ARENA_CHUNK_HEAD sizeof(ArenaChunk)

typedef struct {
	ArenaChunk* head;
	ArenaChunk* cur;
	size_t chunkSize;
	size_t allocBytes;
	size_t liveBytes;
} Arena;

static Arena strArena;

static void fatal(const char* msg) {
	fprintf(stderr, "qrarm64: %s\n", msg);
	exit(1);
}

static void fatalLine(int line, const char* msg) {
	fprintf(stderr, "qrarm64: line %d: %s\n", line, msg);
	exit(1);
}

static void arenaInit(Arena* a, size_t chunkSize) {
	a->head = NULL;
	a->cur = NULL;
	a->chunkSize = chunkSize;
	a->allocBytes = 0;
	a->liveBytes = 0;
}

static void* arenaAlloc(Arena* a, size_t n) {
	size_t aligned = (n + 7u) & ~(size_t)7u;
	ArenaChunk* c = a->cur;
	if (aligned == 0) aligned = 8;
	if (c == NULL || c->used + aligned > c->cap) {
		size_t cap = aligned > a->chunkSize ? aligned : a->chunkSize;
		ArenaChunk* fresh = (ArenaChunk*)malloc(ARENA_CHUNK_HEAD + cap);
		if (!fresh) fatal("out of memory in arenaAlloc");
		fresh->next = NULL;
		fresh->cap = cap;
		fresh->used = 0;
		a->allocBytes += ARENA_CHUNK_HEAD + cap;
		if (a->cur != NULL) a->cur->next = fresh;
		else a->head = fresh;
		a->cur = fresh;
		c = fresh;
	}
	{
		void* p = c->data + c->used;
		c->used += aligned;
		a->liveBytes += aligned;
		return p;
	}
}

static char* arenaStrdup(Arena* a, const char* s) {
	size_t len = strlen(s) + 1;
	char* p = (char*)arenaAlloc(a, len);
	memcpy(p, s, len);
	return p;
}

static void arenaFree(Arena* a) {
	ArenaChunk* c = a->head;
	while (c != NULL) {
		ArenaChunk* next = c->next;
		free((char *)c);
		c = next;
	}
	a->head = NULL;
	a->cur = NULL;
}

/* ================================================================ Dynamic Byte Buffer */

typedef struct {
	unsigned char* data;
	size_t len;
	size_t cap;
} ByteBuf;

static void bufInit(ByteBuf* b) {
	b->data = NULL;
	b->len = 0;
	b->cap = 0;
}

static void bufReserve(ByteBuf* b, size_t extra) {
	if (b->len + extra <= b->cap) return;
	{
		size_t newCap = b->cap == 0 ? 4096 : b->cap * 2;
		unsigned char* p;
		while (newCap < b->len + extra) newCap *= 2;
		p = (unsigned char*)realloc((char *)b->data, newCap);
		if (!p) fatal("out of memory growing section buffer");
		b->data = p;
		b->cap = newCap;
	}
}

static void bufPutByte(ByteBuf* b, unsigned int v) {
	bufReserve(b, 1);
	b->data[b->len++] = (unsigned char)(v & 0xFFu);
}

static void bufPutLE16(ByteBuf* b, unsigned int v) {
	bufReserve(b, 2);
	b->data[b->len++] = (unsigned char)(v & 0xFFu);
	b->data[b->len++] = (unsigned char)((v >> 8) & 0xFFu);
}

static void bufPutLE32(ByteBuf* b, uint32_t v) {
	bufReserve(b, 4);
	b->data[b->len++] = (unsigned char)(v & 0xFFu);
	b->data[b->len++] = (unsigned char)((v >> 8) & 0xFFu);
	b->data[b->len++] = (unsigned char)((v >> 16) & 0xFFu);
	b->data[b->len++] = (unsigned char)((v >> 24) & 0xFFu);
}

static void bufPutLE64(ByteBuf* b, int64_t v) {
	bufPutLE32(b, (uint32_t)(v & I64_LOW32));
	bufPutLE32(b, (uint32_t)((v >> 32) & I64_LOW32));
}

static void bufPutZero(ByteBuf* b, size_t n) {
	bufReserve(b, n);
	memset(b->data + b->len, 0, n);
	b->len += n;
}

static void bufFree(ByteBuf* b) {
	free((char *)b->data);
	b->data = NULL;
	b->len = 0;
	b->cap = 0;
}

/* ================================================================ Symbols & Relocations */

typedef struct {
	const char* name;
	uint8_t section;
	uint8_t binding;
	int64_t value;
	uint32_t size;
	uint32_t strOff;
	int hashNext;
} Symbol;

typedef struct {
	uint8_t section;
	uint8_t type;
	uint32_t offset;
	uint32_t symIdx;
	int64_t addend;
} Reloc;

static Symbol* syms = NULL;
static uint32_t symCount = 0;
static uint32_t symCap = 0;
static int symHash[HASH_BUCKETS];

static Reloc* relocs = NULL;
static uint32_t relocCount = 0;
static uint32_t relocCap = 0;

static ByteBuf textBuf;
static ByteBuf dataBuf;
static uint32_t textPos = 0;
static uint32_t dataPos = 0;
static uint32_t bssPos = 0;
static int curSection = ROF64_SEC_TEXT;

/* Module metadata from comments / CLI */
static uint16_t rofCpuId = ROF64_CPU_CORTEX_A72;
static uint16_t rofTyLan = ROF64_DEFAULT_TYLAN;
static uint16_t rofAttRev = ROF64_DEFAULT_ATTREV;
static uint16_t rofEdition = 1;
static uint32_t rofStack = ROF64_DEFAULT_STACK;
static const char* entrySymName = NULL;
static int showStats = 0;
static int32_t totalAsmLines = 0;
static int32_t totalInsns = 0;

static unsigned int hashStr(const char* s) {
	unsigned int h = 5381u;
	while (*s) h = ((h << 5) + h) ^ (unsigned char)(*s++);
	return h & (HASH_BUCKETS - 1);
}

static void initSymTable(void) {
	int i;
	for (i = 0; i < HASH_BUCKETS; i++) symHash[i] = -1;
}

static int findSym(const char* name) {
	int idx = symHash[hashStr(name)];
	while (idx >= 0) {
		if (strcmp(syms[idx].name, name) == 0) return idx;
		idx = syms[idx].hashNext;
	}
	return -1;
}

static uint32_t getOrAddSym(const char* name) {
	int existing = findSym(name);
	unsigned int b;
	uint32_t idx;
	if (existing >= 0) return (uint32_t)existing;
	if (symCount >= symCap) {
		uint32_t newCap = symCap == 0 ? 128 : symCap * 2;
		Symbol* p = (Symbol*)realloc((char *)syms, (size_t)newCap * sizeof(Symbol));
		if (!p) fatal("out of memory growing syms[]");
		syms = p;
		symCap = newCap;
	}
	idx = symCount++;
	memset(&syms[idx], 0, sizeof(Symbol));
	syms[idx].name = arenaStrdup(&strArena, name);
	syms[idx].section = ROF64_SEC_UNDEF;
	syms[idx].binding = ROF64_BIND_LOCAL;
	b = hashStr(syms[idx].name);
	syms[idx].hashNext = symHash[b];
	symHash[b] = (int)idx;
	return idx;
}

static void addReloc(uint8_t sec, uint8_t type, uint32_t offset, uint32_t symIdx, int64_t addend) {
	if (relocCount >= relocCap) {
		uint32_t newCap = relocCap == 0 ? 128 : relocCap * 2;
		Reloc* p = (Reloc*)realloc((char *)relocs, (size_t)newCap * sizeof(Reloc));
		if (!p) fatal("out of memory growing relocs[]");
		relocs = p;
		relocCap = newCap;
	}
	relocs[relocCount].section = sec;
	relocs[relocCount].type = type;
	relocs[relocCount].offset = offset;
	relocs[relocCount].symIdx = symIdx;
	relocs[relocCount].addend = addend;
	relocCount++;
}

/* ================================================================ Operand Parsing Helpers */

static char* trim(char* s) {
	size_t n;
	while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
	n = strlen(s);
	while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' || s[n - 1] == '\r' || s[n - 1] == '\n')) {
		s[--n] = '\0';
	}
	return s;
}

/* Split comma-separated operands while respecting [...] brackets. */
static int splitOperands(char* s, char* out[], int maxOps) {
	int count = 0;
	int depth = 0;
	char* p = s;
	char* start;
	while (*p == ' ' || *p == '\t') p++;
	if (*p == '\0') return 0;
	start = p;
	while (*p != '\0') {
		if (*p == '[') depth++;
		else if (*p == ']') depth--;
		else if (*p == ',' && depth == 0) {
			*p = '\0';
			if (count < maxOps) out[count++] = trim(start);
			start = p + 1;
		}
		p++;
	}
	if (count < maxOps) out[count++] = trim(start);
	return count;
}

/* Parse general-purpose register: x0..x30, w0..w30, sp, wsp, xzr, wzr, fp, lr.
   Returns register number 0..31, sets *is64 (1 for x/sp/xzr, 0 for w/wsp/wzr) and *isSp.
   Returns -1 on failure. */
static int parseGpReg(const char* s, int* is64, int* isSp) {
	int num;
	char* end;
	if (isSp) *isSp = 0;
	if (strcmp(s, "sp") == 0) { *is64 = 1; if (isSp) *isSp = 1; return 31; }
	if (strcmp(s, "wsp") == 0) { *is64 = 0; if (isSp) *isSp = 1; return 31; }
	if (strcmp(s, "xzr") == 0) { *is64 = 1; return 31; }
	if (strcmp(s, "wzr") == 0) { *is64 = 0; return 31; }
	if (strcmp(s, "fp") == 0) { *is64 = 1; return 29; }
	if (strcmp(s, "lr") == 0) { *is64 = 1; return 30; }
	if ((s[0] == 'x' || s[0] == 'w') && isdigit((unsigned char)s[1])) {
		num = (int)strtol(s + 1, &end, 10);
		if (*end == '\0' && num >= 0 && num <= 30) {
			*is64 = (s[0] == 'x') ? 1 : 0;
			return num;
		}
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseQReg
 * Description: Parse a 128-bit SIMD register name q0..q31.
 * Parameter:   const char* s                         register text
 * Return:      int                                   register number, -1 if not a q register
 *-------------------------------------------------------------------------------------------------*/
static int parseQReg(const char* s) {
	int num;
	char* end;
	if (s[0] == 'q' && isdigit((unsigned char)s[1])) {
		num = (int)strtol(s + 1, &end, 10);
		if (*end == '\0' && num >= 0 && num <= 31) return num;
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseSReg
 * Description: Parse a 32-bit floating-point register name s0..s31 (float).
 * Parameter:   const char* s                         register text
 * Return:      int                                   register number, -1 if not an s register
 *-------------------------------------------------------------------------------------------------*/
static int parseSReg(const char* s) {
	int num;
	char* end;
	if (s[0] == 's' && isdigit((unsigned char)s[1])) {
		num = (int)strtol(s + 1, &end, 10);
		if (*end == '\0' && num >= 0 && num <= 31) return num;
	}
	return -1;
}

static int parseFpReg(const char* s) {
	int num;
	char* end;
	if (s[0] == 'd' && isdigit((unsigned char)s[1])) {
		num = (int)strtol(s + 1, &end, 10);
		if (*end == '\0' && num >= 0 && num <= 31) return num;
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parseNumber
 * Description: Read a whole token as a number like strtoll(s, &end, 0): optional sign, then
 *              0x hexadecimal, a leading 0 octal, otherwise decimal. QCC's library has no strtoll.
 * Parameter:   const char* s                         token
 *              int64_t* valOut                       value (two's complement on overflow)
 * Return:      int                                   1 if the whole token is a number, else 0
 *-------------------------------------------------------------------------------------------------*/
#define NUM_BASE_OCT   8
#define NUM_BASE_DEC   10
#define NUM_BASE_HEX   16
#define NUM_DIGIT_A    10                 /* value of the hex digit a/A */
static int parseNumber(const char* s, int64_t* valOut) {
	int64_t v = 0;
	int negative = 0;
	int base = NUM_BASE_DEC;
	int digits = 0;
	int d;
	if (*s == '-' || *s == '+') { negative = *s == '-'; s++; }
	if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { base = NUM_BASE_HEX; s += 2; }
	else if (s[0] == '0') base = NUM_BASE_OCT;
	for (; *s != '\0'; s++) {
		if (*s >= '0' && *s <= '9') d = *s - '0';
		else if (*s >= 'a' && *s <= 'f') d = *s - 'a' + NUM_DIGIT_A;
		else if (*s >= 'A' && *s <= 'F') d = *s - 'A' + NUM_DIGIT_A;
		else return 0;
		if (d >= base) return 0;
		v = v * base + d;
		digits++;
	}
	if (digits == 0) return 0;
	*valOut = negative ? -v : v;
	return 1;
}

static int parseImm(const char* s, int64_t* valOut) {
	if (s[0] == '#') s++;
	if (s[0] == '\'' && s[1] != '\0' && s[2] == '\'' && s[3] == '\0') {
		*valOut = (unsigned char)s[1];
		return 1;
	}
	if (s[0] == '\0') return 0;
	return parseNumber(s, valOut);
}

static int parseCond(const char* s) {
	if (strcmp(s, "eq") == 0) return 0;
	if (strcmp(s, "ne") == 0) return 1;
	if (strcmp(s, "cs") == 0 || strcmp(s, "hs") == 0) return 2;
	if (strcmp(s, "cc") == 0 || strcmp(s, "lo") == 0) return 3;
	if (strcmp(s, "mi") == 0) return 4;
	if (strcmp(s, "pl") == 0) return 5;
	if (strcmp(s, "vs") == 0) return 6;
	if (strcmp(s, "vc") == 0) return 7;
	if (strcmp(s, "hi") == 0) return 8;
	if (strcmp(s, "ls") == 0) return 9;
	if (strcmp(s, "ge") == 0) return 10;
	if (strcmp(s, "lt") == 0) return 11;
	if (strcmp(s, "gt") == 0) return 12;
	if (strcmp(s, "le") == 0) return 13;
	if (strcmp(s, "al") == 0) return 14;
	return -1;
}

static int parseExtend(const char* s) {
	if (strcmp(s, "uxtb") == 0) return 0;
	if (strcmp(s, "uxth") == 0) return 1;
	if (strcmp(s, "uxtw") == 0) return 2;
	if (strcmp(s, "uxtx") == 0) return 3;
	if (strcmp(s, "sxtb") == 0) return 4;
	if (strcmp(s, "sxth") == 0) return 5;
	if (strcmp(s, "sxtw") == 0) return 6;
	if (strcmp(s, "sxtx") == 0) return 7;
	return -1;
}

/* ================================================================ Section Cursor & Alignment */

static uint32_t curPos(void) {
	if (curSection == ROF64_SEC_TEXT) return textPos;
	if (curSection == ROF64_SEC_DATA) return dataPos;
	return bssPos;
}

static void advanceAlign(int pass, unsigned int alignBytes) {
	uint32_t pos = curPos();
	uint32_t rem = pos % alignBytes;
	uint32_t pad = rem == 0 ? 0 : (alignBytes - rem);
	if (pad == 0) return;
	if (curSection == ROF64_SEC_TEXT) {
		if (pass == 2) {
			while (pad >= 4) { bufPutLE32(&textBuf, 0xD503201Fu); pad -= 4; }
			while (pad > 0) { bufPutByte(&textBuf, 0); pad--; }
		}
		textPos += (alignBytes - rem);
	} else if (curSection == ROF64_SEC_DATA) {
		if (pass == 2) bufPutZero(&dataBuf, pad);
		dataPos += pad;
	} else {
		bssPos += pad;
	}
}

static void emitInsn32(int pass, uint32_t word) {
	if (curSection != ROF64_SEC_TEXT) fatal("instruction emitted outside .text");
	if (pass == 2) {
		bufPutLE32(&textBuf, word);
		totalInsns++;
	}
	textPos += 4;
}

/* ================================================================ AArch64 Instruction Encoder */

/* Encode logical bitmask immediate of form (1<<k)-1 (used for AND #255, #65535, etc.). */
static int encodeContigMask(int64_t val, int is64, uint32_t* nOut, uint32_t* immrOut, uint32_t* immsOut) {
	int64_t mask = is64 ? I64_ALL : I64_LOW32;
	int k = 0;
	int64_t v = val & mask;
	if (v == 0 || v == mask) return 0;
	while ((v & 1) != 0) { k++; v = I64_SHR1(v); }
	if (v != 0) return 0;
	*nOut = (uint32_t)(is64 ? 1 : 0);
	*immrOut = 0;
	*immsOut = (uint32_t)(k - 1);
	return 1;
}

/* Parse memory addressing mode: [xn], [xn, #imm], [xn, #imm]!, [xn, xm]
   If postIndexOut != NULL, also handles post-index when ops[n-1] is separate imm. */
typedef struct {
	int baseReg;
	int hasImm;
	int64_t imm;
	int hasIdxReg;
	int idxReg;
	int preIndex;
} MemOp;

static int parseMemOp(char* s, MemOp* m) {
	char* rb;
	char* inner;
	char* parts[3];
	int n, is64, isSp;
	memset(m, 0, sizeof(MemOp));
	if (s[0] != '[') return 0;
	rb = strchr(s, ']');
	if (!rb) return 0;
	if (rb[1] == '!' && rb[2] == '\0') m->preIndex = 1;
	else if (rb[1] != '\0') return 0;
	*rb = '\0';
	inner = s + 1;
	n = splitOperands(inner, parts, 3);
	if (n < 1 || n > 2) return 0;
	m->baseReg = parseGpReg(parts[0], &is64, &isSp);
	if (m->baseReg < 0 || !is64) return 0;
	if (n == 2) {
		int idx64, idxSp;
		int r = parseGpReg(parts[1], &idx64, &idxSp);
		if (r >= 0) {
			m->hasIdxReg = 1;
			m->idxReg = r;
		} else if (parseImm(parts[1], &m->imm)) {
			m->hasImm = 1;
		} else {
			return 0;
		}
	}
	return 1;
}

static void encodeBranchSym(int pass, int line, uint32_t baseOp, int isCond19, const char* symName) {
	uint32_t symIdx = getOrAddSym(symName);
	if (pass == 1) {
		emitInsn32(pass, 0);
		return;
	}
	if (syms[symIdx].section == ROF64_SEC_TEXT) {
		int64_t diff = (int64_t)syms[symIdx].value - (int64_t)textPos;
		int64_t woff = diff / 4;
		if ((diff & 3) != 0) fatalLine(line, "unaligned branch target");
		if (isCond19) {
			if (woff < -(1 << 18) || woff >= (1 << 18)) fatalLine(line, "conditional branch out of 19-bit range");
			emitInsn32(pass, baseOp | (((uint32_t)woff & 0x7FFFFu) << 5));
		} else {
			if (woff < -(1 << 25) || woff >= (1 << 25)) fatalLine(line, "branch out of 26-bit range");
			emitInsn32(pass, baseOp | ((uint32_t)woff & 0x3FFFFFFu));
		}
	} else {
		addReloc(ROF64_SEC_TEXT, isCond19 ? R_Q9A64_CONDBR19 : R_Q9A64_CALL26, textPos, symIdx, 0);
		emitInsn32(pass, baseOp);
	}
}

static void assembleInsn(int pass, int line, const char* mnem, char* ops[], int nops) {
	int r0, r1, r2, r3, s0, s1, s2, s3, sp0, sp1, sp2;
	int64_t imm;
	char msg[256];

	/* --- No-operand / System --- */
	if (strcmp(mnem, "nop") == 0) {
		emitInsn32(pass, 0xD503201Fu);
		return;
	}
	if (strcmp(mnem, "eret") == 0) { emitInsn32(pass, 0xD69F03E0u); return; }
	if (strcmp(mnem, "wfe") == 0)  { emitInsn32(pass, 0xD503205Fu); return; }
	if (strcmp(mnem, "wfi") == 0)  { emitInsn32(pass, 0xD503207Fu); return; }
	if (strcmp(mnem, "isb") == 0)  { emitInsn32(pass, 0xD5033FDFu); return; }
	if (strcmp(mnem, "dsb") == 0)  { emitInsn32(pass, 0xD5033F9Fu); return; }
	if (strcmp(mnem, "dmb") == 0)  { emitInsn32(pass, 0xD5033FBFu); return; }
	if (strcmp(mnem, "ret") == 0) {
		int rn = 30;
		if (nops == 1) {
			rn = parseGpReg(ops[0], &s0, &sp0);
			if (rn < 0 || !s0) fatalLine(line, "invalid ret register");
		}
		emitInsn32(pass, 0xD65F0000u | ((uint32_t)rn << 5));
		return;
	}
	if (strcmp(mnem, "svc") == 0 && nops == 1 && parseImm(ops[0], &imm)) {
		emitInsn32(pass, 0xD4000001u | (((uint32_t)imm & 0xFFFFu) << 5));
		return;
	}
	if (strcmp(mnem, "brk") == 0 && nops == 1 && parseImm(ops[0], &imm)) {
		emitInsn32(pass, 0xD4200000u | (((uint32_t)imm & 0xFFFFu) << 5));
		return;
	}

	/* --- Branches --- */
	if (strcmp(mnem, "b") == 0 && nops == 1) {
		encodeBranchSym(pass, line, 0x14000000u, 0, ops[0]);
		return;
	}
	if (strcmp(mnem, "bl") == 0 && nops == 1) {
		encodeBranchSym(pass, line, 0x94000000u, 0, ops[0]);
		return;
	}
	if (strncmp(mnem, "b.", 2) == 0 && nops == 1) {
		int cc = parseCond(mnem + 2);
		if (cc < 0) fatalLine(line, "unknown branch condition");
		encodeBranchSym(pass, line, 0x54000000u | (uint32_t)cc, 1, ops[0]);
		return;
	}
	if ((strcmp(mnem, "cbz") == 0 || strcmp(mnem, "cbnz") == 0) && nops == 2) {
		uint32_t isNz = strcmp(mnem, "cbnz") == 0 ? 1u : 0u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || sp0) fatalLine(line, "invalid cbz/cbnz register");
		encodeBranchSym(pass, line, ((uint32_t)s0 << 31) | 0x34000000u | (isNz << 24) | (uint32_t)r0, 1, ops[1]);
		return;
	}
	if ((strcmp(mnem, "blr") == 0 || strcmp(mnem, "br") == 0) && nops == 1) {
		uint32_t base = strcmp(mnem, "blr") == 0 ? 0xD63F0000u : 0xD61F0000u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || !s0 || sp0) fatalLine(line, "invalid br/blr register");
		emitInsn32(pass, base | ((uint32_t)r0 << 5));
		return;
	}

	/* --- ADRP / ADR --- */
	if (strcmp(mnem, "adrp") == 0 && nops == 2) {
		uint32_t symIdx;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || !s0 || sp0) fatalLine(line, "invalid adrp register");
		symIdx = getOrAddSym(ops[1]);
		if (pass == 2) addReloc(ROF64_SEC_TEXT, R_Q9A64_ADR_PREL_PG_HI21, textPos, symIdx, 0);
		emitInsn32(pass, 0x90000000u | (uint32_t)r0);
		return;
	}
	if (strcmp(mnem, "adr") == 0 && nops == 2) {
		uint32_t symIdx;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || !s0 || sp0) fatalLine(line, "invalid adr register");
		symIdx = getOrAddSym(ops[1]);
		if (pass == 1) {
			emitInsn32(pass, 0);
			return;
		}
		if (syms[symIdx].section == ROF64_SEC_TEXT) {
			int64_t diff = (int64_t)syms[symIdx].value - (int64_t)textPos;
			uint32_t immlo = (uint32_t)diff & 3u;
			uint32_t immhi = ((uint32_t)diff >> 2) & 0x7FFFFu;
			if (diff < -(1 << 20) || diff >= (1 << 20)) fatalLine(line, "adr target out of +-1MiB range");
			emitInsn32(pass, 0x10000000u | (immlo << 29) | (immhi << 5) | (uint32_t)r0);
		} else {
			fatalLine(line, "adr requires local .text target");
		}
		return;
	}

	/* --- MOV / MOVZ / MOVK / MOVN / MVN --- */
	if (strcmp(mnem, "mov") == 0 && nops == 2) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0) fatalLine(line, "invalid mov destination");
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r1 >= 0) {
			if (s0 != s1) fatalLine(line, "mov register width mismatch");
			if (sp0 || sp1) {
				/* ADD rd, rn, #0 */
				emitInsn32(pass, ((uint32_t)s0 << 31) | 0x11000000u | ((uint32_t)r1 << 5) | (uint32_t)r0);
			} else {
				/* ORR rd, zr, rm */
				emitInsn32(pass, ((uint32_t)s0 << 31) | 0x2A0003E0u | ((uint32_t)r1 << 16) | (uint32_t)r0);
			}
			return;
		}
		if (parseImm(ops[1], &imm)) {
			int64_t uv = s0 ? imm : (imm & I64_LOW32);
			int64_t inv = s0 ? ~uv : (~uv & I64_LOW32);
			if ((uv & ~I64_LOW16) == 0) {
				emitInsn32(pass, ((uint32_t)s0 << 31) | 0x52800000u | ((uint32_t)(uv & 0xFFFFu) << 5) | (uint32_t)r0);
				return;
			}
			if ((uv & ~I64_MID16) == 0) {
				emitInsn32(pass, ((uint32_t)s0 << 31) | 0x52A00000u | ((uint32_t)((uv >> 16) & 0xFFFFu) << 5) | (uint32_t)r0);
				return;
			}
			if ((inv & ~I64_LOW16) == 0) {
				emitInsn32(pass, ((uint32_t)s0 << 31) | 0x12800000u | ((uint32_t)(inv & 0xFFFFu) << 5) | (uint32_t)r0);
				return;
			}
			if ((inv & ~I64_MID16) == 0) {
				emitInsn32(pass, ((uint32_t)s0 << 31) | 0x12A00000u | ((uint32_t)((inv >> 16) & 0xFFFFu) << 5) | (uint32_t)r0);
				return;
			}
			fatalLine(line, "mov immediate does not fit single movz/movn");
		}
		fatalLine(line, "invalid mov operand");
	}
	if ((strcmp(mnem, "movz") == 0 || strcmp(mnem, "movk") == 0 || strcmp(mnem, "movn") == 0) && (nops == 2 || nops == 3)) {
		uint32_t opc = strcmp(mnem, "movz") == 0 ? 0x52800000u : strcmp(mnem, "movk") == 0 ? 0x72800000u : 0x12800000u;
		uint32_t hw = 0;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || sp0 || !parseImm(ops[1], &imm)) fatalLine(line, "invalid movz/movk/movn");
		if (nops == 3) {
			int64_t sh = 0;
			if (strncmp(ops[2], "lsl", 3) != 0 || !parseImm(trim(ops[2] + 3), &sh) || (sh % 16) != 0)
				fatalLine(line, "invalid movz/movk shift");
			hw = (uint32_t)(sh / 16);
		}
		emitInsn32(pass, ((uint32_t)s0 << 31) | opc | (hw << 21) | (((uint32_t)imm & 0xFFFFu) << 5) | (uint32_t)r0);
		return;
	}
	if (strcmp(mnem, "mvn") == 0 && nops == 2) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 != s1 || sp0 || sp1) fatalLine(line, "invalid mvn");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x2A2003E0u | ((uint32_t)r1 << 16) | (uint32_t)r0);
		return;
	}

	/* --- ADD / SUB / ADDS / SUBS --- */
	if ((strcmp(mnem, "add") == 0 || strcmp(mnem, "sub") == 0 ||
	     strcmp(mnem, "adds") == 0 || strcmp(mnem, "subs") == 0) && (nops == 3 || nops == 4)) {
		uint32_t isSub = (mnem[0] == 's') ? 1u : 0u;
		uint32_t setFlags = (mnem[3] == 's') ? 1u : 0u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 != s1) fatalLine(line, "invalid add/sub registers");
		/* :lo12:sym relocation */
		if (nops == 3 && strncmp(ops[2], ":lo12:", 6) == 0) {
			uint32_t symIdx = getOrAddSym(ops[2] + 6);
			uint8_t rtype = (r1 == 28 && !sp1) ? R_Q9A64_X28_LO12 : R_Q9A64_ADD_ABS_LO12_NC;
			if (pass == 2) addReloc(ROF64_SEC_TEXT, rtype, textPos, symIdx, 0);
			emitInsn32(pass, ((uint32_t)s0 << 31) | (isSub << 30) | (setFlags << 29) | 0x11000000u | ((uint32_t)r1 << 5) | (uint32_t)r0);
			return;
		}
		/* Immediate form */
		if (nops == 3 && parseImm(ops[2], &imm)) {
			uint32_t sh = 0;
			if (imm < 0) { isSub ^= 1u; imm = -imm; }
			if (imm > 4095) {
				if ((imm & 0xFFF) == 0 && (imm >> 12) <= 4095) { sh = 1; imm >>= 12; }
				else fatalLine(line, "add/sub immediate out of 12-bit range");
			}
			emitInsn32(pass, ((uint32_t)s0 << 31) | (isSub << 30) | (setFlags << 29) | 0x11000000u | (sh << 22) | ((uint32_t)imm << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
			return;
		}
		/* Register form (plain or extended, e.g., add x9, x9, w1, sxtw #2) */
		r2 = parseGpReg(ops[2], &s2, &sp2);
		if (r2 < 0 || sp2) fatalLine(line, "invalid add/sub 3rd operand");
		if (nops == 4) {
			char extWord[16];
			int64_t shAmt = 0;
			int ext;
			char* spc = strpbrk(ops[3], " \t");
			if (spc) {
				size_t elen = (size_t)(spc - ops[3]);
				if (elen >= sizeof(extWord)) fatalLine(line, "invalid extend specifier");
				memcpy(extWord, ops[3], elen);
				extWord[elen] = '\0';
				if (!parseImm(trim(spc + 1), &shAmt) || shAmt < 0 || shAmt > 4)
					fatalLine(line, "invalid extend shift amount");
			} else {
				strncpy(extWord, ops[3], sizeof(extWord) - 1);
				extWord[sizeof(extWord) - 1] = '\0';
			}
			ext = parseExtend(extWord);
			if (ext < 0) fatalLine(line, "unknown extend specifier");
			emitInsn32(pass, ((uint32_t)s0 << 31) | (isSub << 30) | (setFlags << 29) | 0x0B200000u |
				((uint32_t)r2 << 16) | ((uint32_t)ext << 13) | ((uint32_t)shAmt << 10) |
				((uint32_t)r1 << 5) | (uint32_t)r0);
			return;
		}
		if (sp0 || sp1) {
			/* Extended register form with UXTX (option=3) when SP is involved. */
			emitInsn32(pass, ((uint32_t)s0 << 31) | (isSub << 30) | (setFlags << 29) | 0x0B206000u |
				((uint32_t)r2 << 16) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		} else {
			emitInsn32(pass, ((uint32_t)s0 << 31) | (isSub << 30) | (setFlags << 29) | 0x0B000000u |
				((uint32_t)r2 << 16) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		}
		return;
	}

	/* --- CMP / NEG --- */
	if (strcmp(mnem, "cmp") == 0 && nops == 2) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0) fatalLine(line, "invalid cmp register");
		if (parseImm(ops[1], &imm)) {
			if (imm < 0 || imm > 4095) fatalLine(line, "cmp immediate out of range");
			emitInsn32(pass, ((uint32_t)s0 << 31) | 0x7100001Fu | ((uint32_t)imm << 10) | ((uint32_t)r0 << 5));
			return;
		}
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r1 < 0 || s0 != s1 || sp1) fatalLine(line, "invalid cmp 2nd operand");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x6B00001Fu | ((uint32_t)r1 << 16) | ((uint32_t)r0 << 5));
		return;
	}
	if (strcmp(mnem, "neg") == 0 && nops == 2) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 != s1 || sp0 || sp1) fatalLine(line, "invalid neg");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x4B0003E0u | ((uint32_t)r1 << 16) | (uint32_t)r0);
		return;
	}

	/* --- MUL / MADD / MSUB / SDIV / UDIV --- */
	if (strcmp(mnem, "mul") == 0 && nops == 3) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		r2 = parseGpReg(ops[2], &s2, &sp2);
		if (r0 < 0 || r1 < 0 || r2 < 0 || s0 != s1 || s0 != s2) fatalLine(line, "invalid mul");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x1B007C00u | ((uint32_t)r2 << 16) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}
	if ((strcmp(mnem, "madd") == 0 || strcmp(mnem, "msub") == 0) && nops == 4) {
		uint32_t isSub = strcmp(mnem, "msub") == 0 ? 0x8000u : 0u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		r2 = parseGpReg(ops[2], &s2, &sp2);
		r3 = parseGpReg(ops[3], &s3, NULL);
		if (r0 < 0 || r1 < 0 || r2 < 0 || r3 < 0 || s0 != s1 || s0 != s2 || s0 != s3) fatalLine(line, "invalid madd/msub");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x1B000000u | isSub | ((uint32_t)r2 << 16) | ((uint32_t)r3 << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}
	if ((strcmp(mnem, "sdiv") == 0 || strcmp(mnem, "udiv") == 0) && nops == 3) {
		uint32_t isSigned = strcmp(mnem, "sdiv") == 0 ? 1u : 0u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		r2 = parseGpReg(ops[2], &s2, &sp2);
		if (r0 < 0 || r1 < 0 || r2 < 0 || s0 != s1 || s0 != s2) fatalLine(line, "invalid sdiv/udiv");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x1AC00800u | ((uint32_t)r2 << 16) | (isSigned << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}

	/* --- AND / ORR / EOR --- */
	if ((strcmp(mnem, "and") == 0 || strcmp(mnem, "orr") == 0 || strcmp(mnem, "eor") == 0) && nops == 3) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 != s1) fatalLine(line, "invalid bitwise op");
		if (strcmp(mnem, "and") == 0 && parseImm(ops[2], &imm)) {
			uint32_t N, immr, imms;
			if (!encodeContigMask(imm, s0, &N, &immr, &imms))
				fatalLine(line, "unsupported and immediate bitmask");
			emitInsn32(pass, ((uint32_t)s0 << 31) | 0x12000000u | (N << 22) | (immr << 16) | (imms << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
			return;
		}
		r2 = parseGpReg(ops[2], &s2, &sp2);
		if (r2 < 0 || s0 != s2) fatalLine(line, "invalid bitwise 3rd operand");
		{
			uint32_t base = strcmp(mnem, "and") == 0 ? 0x0A000000u : strcmp(mnem, "orr") == 0 ? 0x2A000000u : 0x4A000000u;
			emitInsn32(pass, ((uint32_t)s0 << 31) | base | ((uint32_t)r2 << 16) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		}
		return;
	}

	/* --- Variable Shifts (lslv/lsrv/asrv) & Immediate Shifts (asr/lsr/lsl) --- */
	if ((strcmp(mnem, "lslv") == 0 || strcmp(mnem, "lsrv") == 0 || strcmp(mnem, "asrv") == 0) && nops == 3) {
		uint32_t op2 = strcmp(mnem, "lslv") == 0 ? 0u : strcmp(mnem, "lsrv") == 0 ? 1u : 2u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		r2 = parseGpReg(ops[2], &s2, &sp2);
		if (r0 < 0 || r1 < 0 || r2 < 0 || s0 != s1 || s0 != s2) fatalLine(line, "invalid shift register");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x1AC02000u | ((uint32_t)r2 << 16) | (op2 << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}
	if ((strcmp(mnem, "asr") == 0 || strcmp(mnem, "lsr") == 0 || strcmp(mnem, "lsl") == 0) && nops == 3 && parseImm(ops[2], &imm)) {
		uint32_t W, immr, imms, base;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 != s1) fatalLine(line, "invalid shift immediate");
		W = s0 ? 64u : 32u;
		if (imm < 0 || imm >= (int64_t)W) fatalLine(line, "shift immediate out of range");
		if (strcmp(mnem, "lsl") == 0) {
			base = 0x53000000u;
			immr = (W - (uint32_t)imm) & (W - 1u);
			imms = W - 1u - (uint32_t)imm;
		} else {
			base = strcmp(mnem, "asr") == 0 ? 0x13000000u : 0x53000000u;
			immr = (uint32_t)imm;
			imms = W - 1u;
		}
		emitInsn32(pass, ((uint32_t)s0 << 31) | ((uint32_t)s0 << 22) | base | (immr << 16) | (imms << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}

	/* --- Bitfields & Extends & Byte-Swap --- */
	if ((strcmp(mnem, "ubfx") == 0 || strcmp(mnem, "sbfx") == 0 || strcmp(mnem, "bfi") == 0) && nops == 4) {
		int64_t lsb, width;
		uint32_t W, immr, imms, base;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 != s1 || !parseImm(ops[2], &lsb) || !parseImm(ops[3], &width))
			fatalLine(line, "invalid bitfield instruction");
		W = s0 ? 64u : 32u;
		if (strcmp(mnem, "bfi") == 0) {
			base = 0x33000000u;
			immr = (W - (uint32_t)lsb) & (W - 1u);
			imms = (uint32_t)(width - 1);
		} else {
			base = strcmp(mnem, "sbfx") == 0 ? 0x13000000u : 0x53000000u;
			immr = (uint32_t)lsb;
			imms = (uint32_t)(lsb + width - 1);
		}
		emitInsn32(pass, ((uint32_t)s0 << 31) | ((uint32_t)s0 << 22) | base | (immr << 16) | (imms << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}
	if ((strcmp(mnem, "sxtb") == 0 || strcmp(mnem, "sxth") == 0) && nops == 2) {
		/* SBFM Wd, Wn, #0, #7/#15 (32-bit form) */
		uint32_t imms = strcmp(mnem, "sxtb") == 0 ? 7u : 15u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 || s1) fatalLine(line, "invalid sxtb/sxth (W registers only)");
		emitInsn32(pass, 0x13000000u | (imms << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}
	if ((strcmp(mnem, "uxtb") == 0 || strcmp(mnem, "uxth") == 0) && nops == 2) {
		uint32_t imms = strcmp(mnem, "uxtb") == 0 ? 7u : 15u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0) fatalLine(line, "invalid uxtb/uxth");
		emitInsn32(pass, 0x53000000u | (imms << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}
	if ((strcmp(mnem, "sxtw") == 0 || strcmp(mnem, "uxtw") == 0) && nops == 2) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || !s0 || s1) fatalLine(line, "invalid sxtw/uxtw");
		if (strcmp(mnem, "sxtw") == 0) {
			emitInsn32(pass, 0x93407C00u | ((uint32_t)r1 << 5) | (uint32_t)r0);
		} else {
			emitInsn32(pass, 0x53007C00u | ((uint32_t)r1 << 5) | (uint32_t)r0);
		}
		return;
	}
	if ((strcmp(mnem, "rev") == 0 || strcmp(mnem, "rev16") == 0) && nops == 2) {
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || s0 != s1) fatalLine(line, "invalid rev/rev16");
		if (strcmp(mnem, "rev16") == 0) {
			emitInsn32(pass, ((uint32_t)s0 << 31) | 0x5AC00400u | ((uint32_t)r1 << 5) | (uint32_t)r0);
		} else {
			emitInsn32(pass, ((uint32_t)s0 << 31) | 0x5AC00800u | ((uint32_t)s0 << 10) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		}
		return;
	}

	/* --- CSET / CSEL --- */
	if (strcmp(mnem, "cset") == 0 && nops == 2) {
		int cc = parseCond(ops[1]);
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || sp0 || cc < 0) fatalLine(line, "invalid cset");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x1A9F07E0u | (((uint32_t)cc ^ 1u) << 12) | (uint32_t)r0);
		return;
	}
	if (strcmp(mnem, "csel") == 0 && nops == 4) {
		int cc = parseCond(ops[3]);
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		r2 = parseGpReg(ops[2], &s2, &sp2);
		if (r0 < 0 || r1 < 0 || r2 < 0 || sp0 || sp1 || sp2 || s0 != s1 || s0 != s2 || cc < 0)
			fatalLine(line, "invalid csel");
		emitInsn32(pass, ((uint32_t)s0 << 31) | 0x1A800000u |
			((uint32_t)r2 << 16) | ((uint32_t)cc << 12) | ((uint32_t)r1 << 5) | (uint32_t)r0);
		return;
	}

	/* --- Load / Store (ldr/str/ldrb/strb/ldrh/strh/ldur/stur/ldurb/sturb/ldurh/sturh) --- */
	if (strcmp(mnem, "ldr") == 0 || strcmp(mnem, "str") == 0 ||
	    strcmp(mnem, "ldrb") == 0 || strcmp(mnem, "strb") == 0 ||
	    strcmp(mnem, "ldrh") == 0 || strcmp(mnem, "strh") == 0 ||
	    strcmp(mnem, "ldur") == 0 || strcmp(mnem, "stur") == 0 ||
	    strcmp(mnem, "ldurb") == 0 || strcmp(mnem, "sturb") == 0 ||
	    strcmp(mnem, "ldurh") == 0 || strcmp(mnem, "sturh") == 0 ||
	    strcmp(mnem, "ldrsb") == 0 || strcmp(mnem, "ldrsh") == 0 ||
	    strcmp(mnem, "ldursb") == 0 || strcmp(mnem, "ldursh") == 0) {
		MemOp m;
		int isLoad = (mnem[0] == 'l');
		int isUnscaled = (mnem[2] == 'u');
		int len = (int)strlen(mnem);
		uint32_t size;
		uint32_t opc = isLoad ? 1u : 0u;
		uint32_t vbit = 0;   /* bit 26: SIMD&FP register (d0..d31, 64 bits) */
		/* ldrsb/ldrsh/ldursb/ldursh: sign-extending byte/halfword load, opc 11 into a W
		   register, opc 10 into an X register. */
		int isSignedLoad = len >= 2 && mnem[len - 2] == 's' && (mnem[len - 1] == 'b' || mnem[len - 1] == 'h');
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 && parseFpReg(ops[0]) >= 0 && mnem[len - 1] == 'r') { r0 = parseFpReg(ops[0]); sp0 = 0; s0 = 1; vbit = 1u << 26; }
		/* s0..s31: 32-bit floating-point load/store (float) */
		if (r0 < 0 && parseSReg(ops[0]) >= 0 && mnem[len - 1] == 'r') { r0 = parseSReg(ops[0]); sp0 = 0; s0 = 0; vbit = 1u << 26; }
		if (r0 < 0 || sp0) fatalLine(line, "invalid load/store target register");
		if (mnem[len - 1] == 'b') size = 0;
		else if (mnem[len - 1] == 'h') size = 1;
		else size = s0 ? 3u : 2u;
		if (isSignedLoad) opc = s0 ? 2u : 3u;

		if (nops == 3 && parseMemOp(ops[1], &m) && !m.hasImm && !m.hasIdxReg && !m.preIndex && parseImm(ops[2], &imm)) {
			/* Post-index: [xn], #simm9 */
			if (imm < -256 || imm > 255) fatalLine(line, "post-index offset out of 9-bit range");
			emitInsn32(pass, vbit | (size << 30) | 0x38000400u | (opc << 22) | (((uint32_t)imm & 0x1FFu) << 12) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
			return;
		}
		if (nops != 2 || !parseMemOp(ops[1], &m)) fatalLine(line, "invalid load/store memory operand");
		if (m.hasIdxReg) {
			emitInsn32(pass, vbit | (size << 30) | 0x38206800u | (opc << 22) | ((uint32_t)m.idxReg << 16) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
			return;
		}
		if (m.preIndex) {
			if (m.imm < -256 || m.imm > 255) fatalLine(line, "pre-index offset out of 9-bit range");
			emitInsn32(pass, vbit | (size << 30) | 0x38000C00u | (opc << 22) | (((uint32_t)m.imm & 0x1FFu) << 12) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
			return;
		}
		if (isUnscaled || (m.hasImm && m.imm < 0)) {
			if (m.imm < -256 || m.imm > 255) fatalLine(line, "unscaled offset out of [-256..255]");
			emitInsn32(pass, vbit | (size << 30) | 0x38000000u | (opc << 22) | (((uint32_t)m.imm & 0x1FFu) << 12) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
			return;
		}
		{
			uint32_t scale = 1u << size;
			uint32_t scaled;
			if ((m.imm % (int64_t)scale) != 0) fatalLine(line, "unaligned unsigned load/store offset");
			scaled = (uint32_t)(m.imm / (int64_t)scale);
			if (scaled > 4095u) fatalLine(line, "unsigned load/store offset out of range");
			emitInsn32(pass, vbit | (size << 30) | 0x39000000u | (opc << 22) | (scaled << 10) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
			return;
		}
	}

	/* --- LDRSW (32-bit load, sign-extended to 64 bits) --- */
	if (strcmp(mnem, "ldrsw") == 0 && nops == 2) {
		MemOp m;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || !s0 || sp0 || !parseMemOp(ops[1], &m) || m.hasIdxReg || m.preIndex) fatalLine(line, "invalid ldrsw");
		if (m.imm < 0) {
			if (m.imm < -256) fatalLine(line, "ldrsw offset out of range");
			emitInsn32(pass, 0xB8800000u | (((uint32_t)m.imm & 0x1FFu) << 12) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
		} else {
			if ((m.imm % 4) != 0 || m.imm / 4 > 4095) fatalLine(line, "ldrsw offset out of range");
			emitInsn32(pass, 0xB9800000u | ((uint32_t)(m.imm / 4) << 10) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
		}
		return;
	}

	/* --- STP / LDP of q registers (128 bits, signed offset) --- */
	if ((strcmp(mnem, "stp") == 0 || strcmp(mnem, "ldp") == 0) && nops == 3 && parseQReg(ops[0]) >= 0) {
		MemOp m;
		uint32_t L = strcmp(mnem, "ldp") == 0 ? 1u : 0u;
		int q0 = parseQReg(ops[0]), q1 = parseQReg(ops[1]);
		if (q1 < 0 || !parseMemOp(ops[2], &m) || m.preIndex || m.hasIdxReg) fatalLine(line, "invalid q-register stp/ldp");
		if ((m.imm % 16) != 0 || m.imm < -1024 || m.imm > 1008) fatalLine(line, "q-register stp/ldp offset out of range");
		emitInsn32(pass, 0xAD000000u | (L << 22) | (((uint32_t)(m.imm / 16) & 0x7Fu) << 15) | ((uint32_t)q1 << 10) | ((uint32_t)m.baseReg << 5) | (uint32_t)q0);
		return;
	}

	/* --- STP / LDP (64-bit) --- */
	if ((strcmp(mnem, "stp") == 0 || strcmp(mnem, "ldp") == 0) && (nops == 3 || nops == 4)) {
		MemOp m;
		uint32_t L = strcmp(mnem, "ldp") == 0 ? 1u : 0u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (r0 < 0 || r1 < 0 || !s0 || !s1) fatalLine(line, "invalid stp/ldp registers");
		if (nops == 4 && parseMemOp(ops[2], &m) && !m.hasImm && !m.preIndex && parseImm(ops[3], &imm)) {
			if ((imm % 8) != 0 || imm < -512 || imm > 504) fatalLine(line, "ldp/stp post-index out of range");
			emitInsn32(pass, 0xA8800000u | (L << 22) | (((uint32_t)(imm / 8) & 0x7Fu) << 15) | ((uint32_t)r1 << 10) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
			return;
		}
		if (nops == 3 && parseMemOp(ops[2], &m)) {
			uint32_t base = m.preIndex ? 0xA9800000u : 0xA9000000u;
			if ((m.imm % 8) != 0 || m.imm < -512 || m.imm > 504) fatalLine(line, "ldp/stp offset out of range");
			emitInsn32(pass, base | (L << 22) | (((uint32_t)(m.imm / 8) & 0x7Fu) << 15) | ((uint32_t)r1 << 10) | ((uint32_t)m.baseReg << 5) | (uint32_t)r0);
			return;
		}
		fatalLine(line, "invalid stp/ldp operand");
	}

	/* --- Floating-Point (double d0..d31) --- */
	if (strcmp(mnem, "fmov") == 0 && nops == 2) {
		int d0 = parseFpReg(ops[0]);
		int d1 = parseFpReg(ops[1]);
		if (d0 >= 0 && d1 >= 0) {
			emitInsn32(pass, 0x1E604000u | ((uint32_t)d1 << 5) | (uint32_t)d0);
			return;
		}
		if (d0 >= 0) {
			r1 = parseGpReg(ops[1], &s1, &sp1);
			if (r1 >= 0 && s1) { emitInsn32(pass, 0x9E670000u | ((uint32_t)r1 << 5) | (uint32_t)d0); return; }
		}
		if (d1 >= 0) {
			r0 = parseGpReg(ops[0], &s0, &sp0);
			if (r0 >= 0 && s0) { emitInsn32(pass, 0x9E660000u | ((uint32_t)d1 << 5) | (uint32_t)r0); return; }
		}
		fatalLine(line, "invalid fmov");
	}
	if ((strcmp(mnem, "fadd") == 0 || strcmp(mnem, "fsub") == 0 || strcmp(mnem, "fmul") == 0 || strcmp(mnem, "fdiv") == 0) && nops == 3) {
		int d0 = parseFpReg(ops[0]), d1 = parseFpReg(ops[1]), d2 = parseFpReg(ops[2]);
		uint32_t base = strcmp(mnem, "fadd") == 0 ? 0x1E602800u : strcmp(mnem, "fsub") == 0 ? 0x1E603800u :
		                strcmp(mnem, "fmul") == 0 ? 0x1E600800u : 0x1E601800u;
		if (d0 < 0 || d1 < 0 || d2 < 0) fatalLine(line, "invalid fp arithmetic");
		emitInsn32(pass, base | ((uint32_t)d2 << 16) | ((uint32_t)d1 << 5) | (uint32_t)d0);
		return;
	}
	if (strcmp(mnem, "fneg") == 0 && nops == 2) {
		int d0 = parseFpReg(ops[0]), d1 = parseFpReg(ops[1]);
		if (d0 < 0 || d1 < 0) fatalLine(line, "invalid fneg");
		emitInsn32(pass, 0x1E614000u | ((uint32_t)d1 << 5) | (uint32_t)d0);
		return;
	}
	if (strcmp(mnem, "fcmp") == 0 && nops == 2) {
		int d0 = parseFpReg(ops[0]), d1 = parseFpReg(ops[1]);
		if (d0 < 0 || d1 < 0) fatalLine(line, "invalid fcmp");
		emitInsn32(pass, 0x1E602000u | ((uint32_t)d1 << 16) | ((uint32_t)d0 << 5));
		return;
	}
	if (strcmp(mnem, "fcvt") == 0 && nops == 2) {
		/* fcvt Dd,Sn (float -> double) and fcvt Sd,Dn (double -> float) */
		int dd = parseFpReg(ops[0]), sn = parseSReg(ops[1]);
		int sd = parseSReg(ops[0]), dn = parseFpReg(ops[1]);
		if (dd >= 0 && sn >= 0) { emitInsn32(pass, 0x1E22C000u | ((uint32_t)sn << 5) | (uint32_t)dd); return; }
		if (sd >= 0 && dn >= 0) { emitInsn32(pass, 0x1E624000u | ((uint32_t)dn << 5) | (uint32_t)sd); return; }
		fatalLine(line, "invalid fcvt");
	}
	if ((strcmp(mnem, "scvtf") == 0 || strcmp(mnem, "ucvtf") == 0) && nops == 2) {
		/* ucvtf (unsigned source) differs from scvtf in opcode bit 16. */
		int d0 = parseFpReg(ops[0]);
		uint32_t base = strcmp(mnem, "ucvtf") == 0 ? 0x1E630000u : 0x1E620000u;
		r1 = parseGpReg(ops[1], &s1, &sp1);
		if (d0 < 0 || r1 < 0) fatalLine(line, "invalid scvtf/ucvtf");
		emitInsn32(pass, ((uint32_t)s1 << 31) | base | ((uint32_t)r1 << 5) | (uint32_t)d0);
		return;
	}
	if ((strcmp(mnem, "fcvtzs") == 0 || strcmp(mnem, "fcvtzu") == 0) && nops == 2) {
		/* fcvtzu (unsigned result) differs from fcvtzs in opcode bit 16. */
		int d1 = parseFpReg(ops[1]);
		uint32_t base = strcmp(mnem, "fcvtzu") == 0 ? 0x1E790000u : 0x1E780000u;
		r0 = parseGpReg(ops[0], &s0, &sp0);
		if (r0 < 0 || d1 < 0) fatalLine(line, "invalid fcvtzs/fcvtzu");
		emitInsn32(pass, ((uint32_t)s0 << 31) | base | ((uint32_t)d1 << 5) | (uint32_t)r0);
		return;
	}

	sprintf(msg, "unsupported instruction '%s'", mnem);
	fatalLine(line, msg);
}

/* ================================================================ Assembly Pass Runner */

static void parseCommentMeta(const char* comment) {
	const char* p = comment;
	while (*p == ' ' || *p == '\t') p++;
	if (strncmp(p, "MODHEADER ", 10) == 0) {
		char tmp[256];
		char* tok;
		strncpy(tmp, p + 10, sizeof(tmp) - 1);
		tmp[sizeof(tmp) - 1] = '\0';
		tok = strtok(tmp, " \t\r\n");
		while (tok) {
			if (strncmp(tok, "edition=", 8) == 0) rofEdition = (uint16_t)strtol(tok + 8, NULL, 0);
			else if (strncmp(tok, "stack=", 6) == 0) rofStack = (uint32_t)strtoul(tok + 6, NULL, 0);
			else if (strncmp(tok, "attr=", 5) == 0) rofAttRev = (uint16_t)(strtoul(tok + 5, NULL, 0) << 8);
			tok = strtok(NULL, " \t\r\n");
		}
	} else if (strncmp(p, "ENTRY ", 6) == 0) {
		char tmp[128];
		char* tok;
		strncpy(tmp, p + 6, sizeof(tmp) - 1);
		tmp[sizeof(tmp) - 1] = '\0';
		tok = strtok(tmp, " \t\r\n");
		if (tok) entrySymName = arenaStrdup(&strArena, tok);
	}
}

static void runPass(const char* path, int pass) {
	FILE* fp = fopen(path, "r");
	char raw[LINE_MAX_LEN];
	int line = 0;

	if (!fp) fatal("cannot open input assembly file");

	textPos = 0;
	dataPos = 0;
	bssPos = 0;
	curSection = ROF64_SEC_TEXT;

	while (fgets(raw, sizeof(raw), fp)) {
		char* p;
		char* cmt;
		char* colon;
		char* spc;
		char* mnem;
		char* rest;
		char* ops[6];
		int nops;

		line++;
		if (pass == 1) totalAsmLines++;

		/* Handle // or ; comments (keep MODHEADER/ENTRY metadata in pass 1). */
		cmt = strstr(raw, "//");
		if (cmt) {
			if (pass == 1) parseCommentMeta(cmt + 2);
			*cmt = '\0';
		}
		cmt = strchr(raw, ';');
		if (cmt) *cmt = '\0';

		p = trim(raw);
		if (*p == '\0') continue;

		/* Label definition (symbol:) */
		colon = strchr(p, ':');
		if (colon && (colon == p || strchr(p, ' ') == NULL || colon < strchr(p, ' ')) &&
		    (strchr(p, '\t') == NULL || colon < strchr(p, '\t'))) {
			/* Avoid mis-detecting :lo12: as a label. */
			if (colon > p && strncmp(colon, ":lo12:", 6) != 0) {
				*colon = '\0';
				{
					char* lbl = trim(p);
					uint32_t sidx = getOrAddSym(lbl);
					if (pass == 1) {
						syms[sidx].section = (uint8_t)curSection;
						syms[sidx].value = (int64_t)curPos();
					}
				}
				p = trim(colon + 1);
				if (*p == '\0') continue;
			}
		}

		/* Split mnemonic / directive and operands */
		spc = strpbrk(p, " \t");
		if (spc) {
			*spc = '\0';
			mnem = p;
			rest = trim(spc + 1);
		} else {
			mnem = p;
			rest = p + strlen(p);
		}

		/* Directives */
		if (mnem[0] == '.') {
			if (strcmp(mnem, ".text") == 0) { curSection = ROF64_SEC_TEXT; continue; }
			if (strcmp(mnem, ".data") == 0) { curSection = ROF64_SEC_DATA; continue; }
			if (strcmp(mnem, ".bss") == 0) { curSection = ROF64_SEC_BSS; continue; }
			if (strcmp(mnem, ".section") == 0) {
				if (strncmp(rest, ".text", 5) == 0) curSection = ROF64_SEC_TEXT;
				else if (strncmp(rest, ".bss", 4) == 0) curSection = ROF64_SEC_BSS;
				else curSection = ROF64_SEC_DATA;
				continue;
			}
			if (strcmp(mnem, ".arch") == 0 || strcmp(mnem, ".cpu") == 0 || strcmp(mnem, ".type") == 0) { continue; }
			if (strcmp(mnem, ".balign") == 0) {
				int64_t ab = 0;
				if (!parseImm(rest, &ab) || ab <= 0 || ab > 4096) fatalLine(line, "invalid .balign");
				advanceAlign(pass, (unsigned int)ab);
				continue;
			}
			if (strcmp(mnem, ".asciz") == 0 || strcmp(mnem, ".ascii") == 0 || strcmp(mnem, ".string") == 0) {
				int addNul = (strcmp(mnem, ".ascii") != 0);
				char* q = rest;
				if (*q != '"') fatalLine(line, "expected string literal");
				q++;
				while (*q && *q != '"') {
					unsigned int ch = (unsigned char)*q++;
					if (ch == '\\' && *q) {
						char esc = *q++;
						if (esc == 'n') ch = 10;
						else if (esc == 'r') ch = 13;
						else if (esc == 't') ch = 9;
						else if (esc == '0') ch = 0;
						else ch = (unsigned char)esc;
					}
					if (pass == 2) bufPutByte(curSection == ROF64_SEC_TEXT ? &textBuf : &dataBuf, ch);
					if (curSection == ROF64_SEC_TEXT) textPos++; else dataPos++;
				}
				if (addNul) {
					if (pass == 2) bufPutByte(curSection == ROF64_SEC_TEXT ? &textBuf : &dataBuf, 0);
					if (curSection == ROF64_SEC_TEXT) textPos++; else dataPos++;
				}
				continue;
			}
			if (strcmp(mnem, ".globl") == 0 || strcmp(mnem, ".global") == 0) {
				if (pass == 1 && *rest != '\0') {
					uint32_t sidx = getOrAddSym(rest);
					syms[sidx].binding = ROF64_BIND_GLOBAL;
				}
				continue;
			}
			if (strcmp(mnem, ".p2align") == 0 || strcmp(mnem, ".align") == 0) {
				int64_t p2 = 0;
				if (!parseImm(rest, &p2) || p2 < 0 || p2 > 12) fatalLine(line, "invalid .p2align");
				advanceAlign(pass, 1u << (unsigned int)p2);
				continue;
			}
			if (strcmp(mnem, ".zero") == 0 || strcmp(mnem, ".space") == 0) {
				int64_t n = 0;
				if (!parseImm(rest, &n) || n < 0) fatalLine(line, "invalid .zero/.space");
				if (curSection == ROF64_SEC_DATA) {
					if (pass == 2) bufPutZero(&dataBuf, (size_t)n);
					dataPos += (uint32_t)n;
				} else if (curSection == ROF64_SEC_BSS) {
					bssPos += (uint32_t)n;
				} else {
					fatalLine(line, ".zero/.space not allowed in .text");
				}
				continue;
			}
			if (strcmp(mnem, ".byte") == 0 || strcmp(mnem, ".short") == 0 || strcmp(mnem, ".hword") == 0 ||
			    strcmp(mnem, ".long") == 0 || strcmp(mnem, ".word") == 0 || strcmp(mnem, ".quad") == 0) {
				int width = strcmp(mnem, ".byte") == 0 ? 1 :
				            (strcmp(mnem, ".short") == 0 || strcmp(mnem, ".hword") == 0) ? 2 :
				            (strcmp(mnem, ".long") == 0 || strcmp(mnem, ".word") == 0) ? 4 : 8;
				int64_t v = 0;
				if (curSection != ROF64_SEC_DATA && curSection != ROF64_SEC_TEXT)
					fatalLine(line, "data directive in .bss");
				if (parseImm(rest, &v)) {
					if (pass == 2) {
						ByteBuf* dst = (curSection == ROF64_SEC_TEXT) ? &textBuf : &dataBuf;
						if (width == 1) bufPutByte(dst, (unsigned int)v);
						else if (width == 2) bufPutLE16(dst, (unsigned int)v);
						else if (width == 4) bufPutLE32(dst, (uint32_t)v);
						else bufPutLE64(dst, v);
					}
				} else {
					/* Symbolic relocation (.quad sym or .long sym), optionally with an addend
					   "sym+N" / "sym-N" (address constant "&t[2]" of an initializer). */
					uint32_t sidx;
					int64_t addend = 0;
					char symText[256];
					int si = 0;
					while (rest[si] != 0 && si < 255 && (si == 0 || (rest[si] != '+' && rest[si] != '-'))) {
						symText[si] = rest[si];
						si++;
					}
					symText[si] = 0;
					while (si > 0 && (symText[si - 1] == ' ' || symText[si - 1] == '\t')) symText[--si] = 0;
					if (rest[si] == '+' || rest[si] == '-') {
						const char* at = rest + si;
						while (*at == '+' || *at == '-') at++;
						if (!parseImm(at, &addend)) fatalLine(line, "bad addend of a symbolic datum");
						if (rest[si] == '-') addend = -addend;
					}
					sidx = getOrAddSym(symText);
					if (width != 8 && width != 4) fatalLine(line, "symbolic datum must be .long or .quad");
					if (pass == 2) {
						ByteBuf* dst = (curSection == ROF64_SEC_TEXT) ? &textBuf : &dataBuf;
						addReloc((uint8_t)curSection, width == 8 ? R_Q9A64_ABS64 : R_Q9A64_ABS32, curPos(), sidx, addend);
						if (width == 8) bufPutLE64(dst, 0);
						else bufPutLE32(dst, 0);
					}
				}
				if (curSection == ROF64_SEC_TEXT) textPos += (uint32_t)width;
				else dataPos += (uint32_t)width;
				continue;
			}
			fatalLine(line, "unknown directive");
		}

		/* Instruction */
		nops = splitOperands(rest, ops, 6);
		assembleInsn(pass, line, mnem, ops, nops);
	}
	fclose(fp);
}

/* ================================================================ ROF64 Writer */

static void writeROF64(const char* outPath) {
	ByteBuf strtab;
	ByteBuf hdr;
	uint32_t i;
	uint32_t entryOff = ROF64_NO_ENTRY;
	FILE* fp;

	bufInit(&strtab);
	bufPutByte(&strtab, 0); /* offset 0 = empty string */
	for (i = 0; i < symCount; i++) {
		size_t len = strlen(syms[i].name) + 1;
		syms[i].strOff = (uint32_t)strtab.len;
		bufReserve(&strtab, len);
		memcpy(strtab.data + strtab.len, syms[i].name, len);
		strtab.len += len;
	}

	/* Locate entry point if present */
	if (entrySymName != NULL) {
		int idx = findSym(entrySymName);
		if (idx < 0) {
			char tcName[128];
			sprintf(tcName, "tc_%s", entrySymName);
			idx = findSym(tcName);
		}
		if (idx >= 0 && syms[idx].section == ROF64_SEC_TEXT) {
			entryOff = (uint32_t)syms[idx].value;
		}
	} else {
		int idx = findSym("_start");
		if (idx < 0) idx = findSym("main");
		if (idx < 0) idx = findSym("tc_main");
		if (idx >= 0 && syms[idx].section == ROF64_SEC_TEXT) {
			entryOff = (uint32_t)syms[idx].value;
		}
	}

	bufInit(&hdr);
	bufPutLE32(&hdr, ROF64_MAGIC);
	bufPutLE16(&hdr, ROF64_VERSION);
	bufPutLE16(&hdr, ROF64_ARCH_ARM64);
	bufPutLE16(&hdr, rofCpuId);
	bufPutLE16(&hdr, rofTyLan);
	bufPutLE16(&hdr, rofAttRev);
	bufPutLE16(&hdr, rofEdition);
	bufPutLE32(&hdr, (uint32_t)textBuf.len);
	bufPutLE32(&hdr, (uint32_t)dataBuf.len);
	bufPutLE32(&hdr, bssPos);
	bufPutLE32(&hdr, rofStack);
	bufPutLE32(&hdr, entryOff);
	bufPutLE32(&hdr, symCount);
	bufPutLE32(&hdr, relocCount);
	bufPutLE32(&hdr, (uint32_t)strtab.len);
	bufPutZero(&hdr, 16); /* reserved -> total 64 bytes */

	fp = fopen(outPath, "wb");
	if (!fp) fatal("cannot write output ROF64 file");

	if (fwrite(hdr.data, 1, hdr.len, fp) != hdr.len) fatal("write error (header)");
	if (textBuf.len > 0 && fwrite(textBuf.data, 1, textBuf.len, fp) != textBuf.len) fatal("write error (text)");
	if (dataBuf.len > 0 && fwrite(dataBuf.data, 1, dataBuf.len, fp) != dataBuf.len) fatal("write error (data)");

	for (i = 0; i < symCount; i++) {
		ByteBuf sb;
		bufInit(&sb);
		bufPutLE32(&sb, syms[i].strOff);
		bufPutByte(&sb, syms[i].section);
		bufPutByte(&sb, syms[i].binding);
		bufPutLE16(&sb, 0);
		bufPutLE64(&sb, syms[i].value);
		bufPutLE32(&sb, syms[i].size);
		if (fwrite(sb.data, 1, sb.len, fp) != sb.len) fatal("write error (sym)");
		bufFree(&sb);
	}

	for (i = 0; i < relocCount; i++) {
		ByteBuf rb;
		bufInit(&rb);
		bufPutByte(&rb, relocs[i].section);
		bufPutByte(&rb, relocs[i].type);
		bufPutLE16(&rb, 0);
		bufPutLE32(&rb, relocs[i].offset);
		bufPutLE32(&rb, relocs[i].symIdx);
		bufPutLE64(&rb, relocs[i].addend);
		if (fwrite(rb.data, 1, rb.len, fp) != rb.len) fatal("write error (reloc)");
		bufFree(&rb);
	}

	if (fwrite(strtab.data, 1, strtab.len, fp) != strtab.len) fatal("write error (strtab)");
	fclose(fp);

	bufFree(&hdr);
	bufFree(&strtab);
}

/* ================================================================ CLI */

static int parseCpuId(const char* name) {
	if (strcmp(name, "cortex-a72") == 0) return ROF64_CPU_CORTEX_A72;
	if (strcmp(name, "apple-silicon") == 0) return ROF64_CPU_APPLE_SILICON;
	if (strcmp(name, "apple-m1") == 0) return ROF64_CPU_APPLE_M1;
	if (strcmp(name, "apple-m2") == 0) return ROF64_CPU_APPLE_M2;
	if (strcmp(name, "apple-m3") == 0) return ROF64_CPU_APPLE_M3;
	if (strcmp(name, "apple-m4") == 0) return ROF64_CPU_APPLE_M4;
	if (strcmp(name, "apple-m5") == 0) return ROF64_CPU_APPLE_M5;
	if (strcmp(name, "apple-m6") == 0) return ROF64_CPU_APPLE_M6;
	return -1;
}

static void printUsage(FILE* out, const char* prog) {
	fprintf(out, "usage: %s <input.s> <output.r> [-mcpu=<cpu>] [--stats]\n", prog);
	fprintf(out, "  -mcpu=<cpu>      target CPU profile (cortex-a72, apple-silicon, apple-m1..m6)\n");
	fprintf(out, "  --cpu=<cpu>      alias for -mcpu=<cpu>\n");
	fprintf(out, "  --stats          print assembly and memory statistics to stderr\n");
	fprintf(out, "  -?, -h, --help   show this help\n");
}

int main(int argc, char* argv[]) {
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
		if (strcmp(argv[i], "--stats") == 0) {
			showStats = 1;
		} else if (strncmp(argv[i], "-mcpu=", 6) == 0 || strncmp(argv[i], "--cpu=", 6) == 0) {
			int id = parseCpuId(argv[i] + 6);
			if (id < 0) { fprintf(stderr, "qrarm64: unknown CPU profile: %s\n", argv[i] + 6); return 2; }
			rofCpuId = (uint16_t)id;
		} else {
			fprintf(stderr, "qrarm64: unknown option: %s\n", argv[i]);
			return 2;
		}
	}

	arenaInit(&strArena, ARENA_CHUNK_BYTES);
	initSymTable();
	bufInit(&textBuf);
	bufInit(&dataBuf);

	runPass(argv[1], 1);
	runPass(argv[1], 2);
	writeROF64(argv[2]);

	if (showStats) {
		size_t symBytes = (size_t)symCap * sizeof(Symbol);
		size_t relBytes = (size_t)relocCap * sizeof(Reloc);
		size_t totalHeap = strArena.allocBytes + textBuf.cap + dataBuf.cap + symBytes + relBytes;
		fprintf(stderr,
			"qrarm64 stats: lines=%d insns=%d text=%zu B data=%zu B bss=%u B syms=%u relocs=%u\n"
			"  strArena=%zu B  textBuf=%zu B  dataBuf=%zu B  tables=%zu B  total_heap=%zu B (%.1f KB)\n",
			(int)totalAsmLines, (int)totalInsns, textBuf.len, dataBuf.len, bssPos, symCount, relocCount,
			strArena.allocBytes, textBuf.cap, dataBuf.cap, symBytes + relBytes,
			totalHeap, (double)totalHeap / 1024.0);
	}

	bufFree(&textBuf);
	bufFree(&dataBuf);
	arenaFree(&strArena);
	free((char *)syms);
	free((char *)relocs);
	return 0;
}
