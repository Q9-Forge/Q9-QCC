/*-------------------------------------------------------------------------------------------------
 * File:        qlarm64.c
 *
 * Description: qlarm64: ARM64 ROF64 linker of the Q9 tool chain. Links one or more ROF64 object
 *              files (.r) and optional concatenated ROF64 libraries (-l <lib.l>) into a standalone
 *              88-byte Q9-OS ARM64 module (.mod) conforming to Q9-OS/kernel/kernel_arm64:
 *              - Portable OS-9 88-byte little-endian header (m_sync=0xff79, rev=2, parity @0x56)
 *              - 24-byte Q9A64ABI execution prefix (0xa647) at m_exec=0x58
 *              - m_idata / m_idref tables with 64-bit code/data pointer fixups
 *              - 16-byte aligned size with complemented CRC-24 trailer (residue 0x800fe3)
 *
 *              Memory architecture: chunked arena for symbol strings and dynamically grown buffers
 *              -- no multi-megabyte static BSS arrays.
 *
 *              Usage: qlarm64 [-o <out.mod>] [-n <name>] [-s <stack>] [-e <entry>]
 *                             [-l <lib.l>] [--stats] <obj1.r> [obj2.r ...]
 * Owner:       afoe / cla
 * Version:     0.12
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial Q9 ARM64 ROF64 linker                                            | agy
 * 26-12-03| 0.11| Compilable by QCC itself: 64-bit values as int64_t with the q9_rof64.h   | ada
 *         |     | helpers; typedef after struct, no offsetof, casts for free/realloc,      |
 *         |     | intermediate pointers for p->a[i].m (KNOWN_BUGS 18, 20, 23, 26, 28, 29)  |
 * 26-12-05| 0.12| Fixed-width types instead of long (CODING_RULES 4): file size int32_t,   | cla
 *         |     | stack size uint32_t                                                      |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "q9_rof64.h"

#define Q9_MOD_SYNC       0xFF79u
#define Q9_MOD_REV        2u
#define Q9_MOD_HDR_SIZE   88u
#define Q9_MOD_EXEC_OFF   88u
#define Q9_MOD_PREFIX_SZ  24u
#define Q9_MOD_CODE_BASE  (Q9_MOD_EXEC_OFF + Q9_MOD_PREFIX_SZ) /* 0x70 */
#define Q9_MOD_ABI_TAG    ((int64_t)0xA647)
#define Q9_CRC_RESIDUE    0x800FE3u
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
} Arena;

static Arena strArena;

static void fatal(const char* msg) {
	fprintf(stderr, "qlarm64: %s\n", msg);
	exit(1);
}

static void arenaInit(Arena* a, size_t chunkSize) {
	a->head = NULL;
	a->cur = NULL;
	a->chunkSize = chunkSize;
	a->allocBytes = 0;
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

/* ================================================================ Little-Endian Helpers & ByteBuf */

static uint16_t rdLE16(const unsigned char* p) {
	return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rdLE32(const unsigned char* p) {
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int64_t rdLE64(const unsigned char* p) {
	return U32_TO_I64(rdLE32(p)) | (U32_TO_I64(rdLE32(p + 4)) << 32);
}

static void wrLE16(unsigned char* p, uint16_t v) {
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)((v >> 8) & 0xFFu);
}

static void wrLE32(unsigned char* p, uint32_t v) {
	p[0] = (unsigned char)(v & 0xFFu);
	p[1] = (unsigned char)((v >> 8) & 0xFFu);
	p[2] = (unsigned char)((v >> 16) & 0xFFu);
	p[3] = (unsigned char)((v >> 24) & 0xFFu);
}

static void wrLE64(unsigned char* p, int64_t v) {
	wrLE32(p, (uint32_t)(v & I64_LOW32));
	wrLE32(p + 4, (uint32_t)((v >> 32) & I64_LOW32));
}

typedef struct {
	unsigned char* data;
	size_t len;
	size_t cap;
} ByteBuf;

static void bufInit(ByteBuf* b) { b->data = NULL; b->len = 0; b->cap = 0; }

static void bufReserve(ByteBuf* b, size_t extra) {
	if (b->len + extra <= b->cap) return;
	{
		size_t newCap = b->cap == 0 ? 4096 : b->cap * 2;
		unsigned char* p;
		while (newCap < b->len + extra) newCap *= 2;
		p = (unsigned char*)realloc((char *)b->data, newCap);
		if (!p) fatal("out of memory growing buffer");
		b->data = p;
		b->cap = newCap;
	}
}

static void bufAppend(ByteBuf* b, const void* src, size_t n) {
	if (n == 0) return;
	bufReserve(b, n);
	memcpy(b->data + b->len, src, n);
	b->len += n;
}

static void bufAppendZero(ByteBuf* b, size_t n) {
	if (n == 0) return;
	bufReserve(b, n);
	memset(b->data + b->len, 0, n);
	b->len += n;
}

static void bufPutLE16(ByteBuf* b, uint16_t v) {
	unsigned char t[2];
	wrLE16(t, v);
	bufAppend(b, t, 2);
}

static void bufPutLE32(ByteBuf* b, uint32_t v) {
	unsigned char t[4];
	wrLE32(t, v);
	bufAppend(b, t, 4);
}

static void bufPutLE64(ByteBuf* b, int64_t v) {
	unsigned char t[8];
	wrLE64(t, v);
	bufAppend(b, t, 8);
}

static void bufFree(ByteBuf* b) { free((char *)b->data); b->data = NULL; b->len = 0; b->cap = 0; }

/* ================================================================ Loaded ROF64 Objects & Global Symbols */

typedef struct {
	const char* name;
	uint8_t section;
	uint8_t binding;
	int64_t value;
	uint32_t size;
} ObjSym;

typedef struct {
	uint8_t section;
	uint8_t type;
	uint32_t offset;
	uint32_t symIdx;
	int64_t addend;
} ObjReloc;

typedef struct {
	uint16_t cpuId;
	uint16_t tyLan;
	uint16_t attRev;
	uint16_t edition;
	uint32_t codeSize;
	uint32_t dataSize;
	uint32_t bssSize;
	uint32_t stackSize;
	uint32_t entryOff;
	unsigned char* code;
	unsigned char* data;
	ObjSym* syms;
	uint32_t symCount;
	ObjReloc* relocs;
	uint32_t relocCount;
	/* Assigned during layout: */
	uint32_t textBase; /* file offset in final module (>= 0x70) */
	uint32_t dataBase; /* byte offset in private data (from x28) */
	uint32_t bssBase;  /* byte offset in private data (from x28, after all .data) */
	int selected;
} RofObj;

typedef struct {
	const char* name;
	uint8_t section;
	int objIdx;
	int64_t finalAddr; /* TEXT: file offset in module; DATA/BSS: x28-relative offset */
	int hashNext;
} GlobalSym;

static RofObj* objs = NULL;
static int objCount = 0;
static int objCap = 0;

static GlobalSym* gsyms = NULL;
static int gsymCount = 0;
static int gsymCap = 0;
static int gsymHash[HASH_BUCKETS];

static unsigned int hashStr(const char* s) {
	unsigned int h = 5381u;
	while (*s) h = ((h << 5) + h) ^ (unsigned char)(*s++);
	return h & (HASH_BUCKETS - 1);
}

static void initGsymTable(void) {
	int i;
	for (i = 0; i < HASH_BUCKETS; i++) gsymHash[i] = -1;
}

static int findGsym(const char* name) {
	int idx = gsymHash[hashStr(name)];
	while (idx >= 0) {
		if (strcmp(gsyms[idx].name, name) == 0) return idx;
		idx = gsyms[idx].hashNext;
	}
	return -1;
}

static void registerGsym(const char* name, uint8_t sec, int objIdx) {
	int existing = findGsym(name);
	unsigned int b;
	int idx;
	if (existing >= 0) {
		char msg[256];
		sprintf(msg, "duplicate global symbol: %s", name);
		fatal(msg);
	}
	if (gsymCount >= gsymCap) {
		int newCap = gsymCap == 0 ? 128 : gsymCap * 2;
		GlobalSym* p = (GlobalSym*)realloc((char *)gsyms, (size_t)newCap * sizeof(GlobalSym));
		if (!p) fatal("out of memory growing gsyms[]");
		gsyms = p;
		gsymCap = newCap;
	}
	idx = gsymCount++;
	gsyms[idx].name = arenaStrdup(&strArena, name);
	gsyms[idx].section = sec;
	gsyms[idx].objIdx = objIdx;
	gsyms[idx].finalAddr = 0;
	b = hashStr(gsyms[idx].name);
	gsyms[idx].hashNext = gsymHash[b];
	gsymHash[b] = idx;
}

/* ================================================================ ROF64 Loader */

static int parseRofAt(const unsigned char* buf, size_t bufLen, size_t* posIO, int mandatory) {
	size_t pos = *posIO;
	RofObj* o;
	uint32_t magic, symN, relN, strSz;
	uint16_t ver, arch;
	size_t need;
	uint32_t i;
	const unsigned char* strtab;

	if (pos + ROF64_HEADER_SIZE > bufLen) fatal("truncated ROF64 header");
	magic = rdLE32(buf + pos);
	if (magic != ROF64_MAGIC) fatal("invalid ROF64 magic (expected ROF6)");
	ver = rdLE16(buf + pos + 4);
	arch = rdLE16(buf + pos + 6);
	if (ver != ROF64_VERSION || arch != ROF64_ARCH_ARM64) fatal("unsupported ROF64 version/arch");

	if (objCount >= objCap) {
		int newCap = objCap == 0 ? 16 : objCap * 2;
		RofObj* p = (RofObj*)realloc((char *)objs, (size_t)newCap * sizeof(RofObj));
		if (!p) fatal("out of memory growing objs[]");
		objs = p;
		objCap = newCap;
	}
	o = &objs[objCount++];
	memset(o, 0, sizeof(RofObj));
	o->cpuId = rdLE16(buf + pos + 8);
	o->tyLan = rdLE16(buf + pos + 10);
	o->attRev = rdLE16(buf + pos + 12);
	o->edition = rdLE16(buf + pos + 14);
	o->codeSize = rdLE32(buf + pos + 16);
	o->dataSize = rdLE32(buf + pos + 20);
	o->bssSize = rdLE32(buf + pos + 24);
	o->stackSize = rdLE32(buf + pos + 28);
	o->entryOff = rdLE32(buf + pos + 32);
	symN = rdLE32(buf + pos + 36);
	relN = rdLE32(buf + pos + 40);
	strSz = rdLE32(buf + pos + 44);
	o->symCount = symN;
	o->relocCount = relN;
	o->selected = mandatory ? 1 : 0;

	pos += ROF64_HEADER_SIZE;
	need = (size_t)o->codeSize + (size_t)o->dataSize +
	       (size_t)symN * ROF64_SYM_SIZE + (size_t)relN * ROF64_RELOC_SIZE + (size_t)strSz;
	if (pos + need > bufLen) fatal("truncated ROF64 body");

	if (o->codeSize > 0) {
		o->code = (unsigned char*)malloc(o->codeSize);
		if (!o->code) fatal("out of memory copying code");
		memcpy(o->code, buf + pos, o->codeSize);
		pos += o->codeSize;
	}
	if (o->dataSize > 0) {
		o->data = (unsigned char*)malloc(o->dataSize);
		if (!o->data) fatal("out of memory copying data");
		memcpy(o->data, buf + pos, o->dataSize);
		pos += o->dataSize;
	}

	strtab = buf + pos + (size_t)symN * ROF64_SYM_SIZE + (size_t)relN * ROF64_RELOC_SIZE;

	if (symN > 0) {
		o->syms = (ObjSym*)malloc((size_t)symN * sizeof(ObjSym));
		if (!o->syms) fatal("out of memory copying syms");
		for (i = 0; i < symN; i++) {
			uint32_t nameOff = rdLE32(buf + pos);
			ObjSym* sym = o->syms + i;   /* QCC: no "o->syms[i].x =" yet (KNOWN_BUGS 29) */
			if (nameOff >= strSz) fatal("symbol name offset out of strtab");
			sym->name = arenaStrdup(&strArena, (const char*)(strtab + nameOff));
			sym->section = buf[pos + 4];
			sym->binding = buf[pos + 5];
			sym->value = rdLE64(buf + pos + 8);
			sym->size = rdLE32(buf + pos + 16);
			pos += ROF64_SYM_SIZE;
		}
	}

	if (relN > 0) {
		o->relocs = (ObjReloc*)malloc((size_t)relN * sizeof(ObjReloc));
		if (!o->relocs) fatal("out of memory copying relocs");
		for (i = 0; i < relN; i++) {
			ObjReloc* rel = o->relocs + i;   /* KNOWN_BUGS 29 */
			rel->section = buf[pos];
			rel->type = buf[pos + 1];
			rel->offset = rdLE32(buf + pos + 4);
			rel->symIdx = rdLE32(buf + pos + 8);
			rel->addend = rdLE64(buf + pos + 12);
			pos += ROF64_RELOC_SIZE;
		}
	}

	pos += strSz;
	*posIO = pos;
	return objCount - 1;
}

static void loadRofFile(const char* path, int isLib) {
	FILE* fp = fopen(path, "rb");
	int32_t fsz;
	unsigned char* raw;
	size_t pos = 0;

	if (!fp) {
		char msg[300];
		sprintf(msg, "cannot open input file: %s", path);
		fatal(msg);
	}
	fseek(fp, 0, SEEK_END);
	fsz = (int32_t)ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (fsz <= 0) fatal("empty ROF64 file");
	raw = (unsigned char*)malloc((size_t)fsz);
	if (!raw) fatal("out of memory reading ROF64 file");
	if (fread(raw, 1, (size_t)fsz, fp) != (size_t)fsz) fatal("read error");
	fclose(fp);

	while (pos < (size_t)fsz) {
		parseRofAt(raw, (size_t)fsz, &pos, !isLib);
	}
	free((char *)raw);
}

/* ================================================================ Library Resolution */

static void resolveLibraries(void) {
	int oi, changed;
	uint32_t si;

	/* Register globals of all mandatory objects first. */
	for (oi = 0; oi < objCount; oi++) {
		if (!objs[oi].selected) continue;
		for (si = 0; si < objs[oi].symCount; si++) {
			ObjSym* s = objs[oi].syms + si;   /* KNOWN_BUGS 29 */
			if (s->binding == ROF64_BIND_GLOBAL && s->section != ROF64_SEC_UNDEF) {
				registerGsym(s->name, s->section, oi);
			}
		}
	}

	/* Pull in library objects on demand until fixed point. */
	do {
		changed = 0;
		for (oi = 0; oi < objCount; oi++) {
			if (!objs[oi].selected) continue;
			for (si = 0; si < objs[oi].symCount; si++) {
				ObjSym* s = objs[oi].syms + si;   /* KNOWN_BUGS 29 */
				if (s->section != ROF64_SEC_UNDEF) continue;
				if (findGsym(s->name) >= 0) continue;
				/* Search unselected library objects for a global definition. */
				{
					int li;
					for (li = 0; li < objCount; li++) {
						uint32_t lsi;
						if (objs[li].selected) continue;
						for (lsi = 0; lsi < objs[li].symCount; lsi++) {
							ObjSym* ls = objs[li].syms + lsi;   /* KNOWN_BUGS 29 */
							if (ls->binding == ROF64_BIND_GLOBAL &&
							    ls->section != ROF64_SEC_UNDEF &&
							    strcmp(ls->name, s->name) == 0) {
								objs[li].selected = 1;
								{
									uint32_t k;
									for (k = 0; k < objs[li].symCount; k++) {
										ObjSym* ks = objs[li].syms + k;   /* KNOWN_BUGS 29 */
										if (ks->binding == ROF64_BIND_GLOBAL && ks->section != ROF64_SEC_UNDEF) {
											registerGsym(ks->name, ks->section, li);
										}
									}
								}
								changed = 1;
								break;
							}
						}
						if (changed) break;
					}
				}
			}
		}
	} while (changed);
}

/* ================================================================ OS-9 CRC-24 & idref Tables */

static uint32_t crc24(const unsigned char* data, size_t len) {
	uint32_t acc = 0xFFFFFFu;
	size_t i;
	for (i = 0; i < len; i++) {
		int bit;
		acc ^= ((uint32_t)data[i]) << 16;
		for (bit = 0; bit < 8; bit++) {
			acc = ((acc << 1) ^ ((acc & 0x800000u) ? 0x800063u : 0u)) & 0xFFFFFFu;
		}
	}
	return acc;
}

static int cmpU32(const void* a, const void* b) {
	uint32_t x = *(const uint32_t*)a;
	uint32_t y = *(const uint32_t*)b;
	return (x < y) ? -1 : (x > y) ? 1 : 0;
}

static void appendRefList(ByteBuf* out, uint32_t* offsets, size_t count) {
	size_t i = 0;
	if (count > 1) qsort(offsets, count, sizeof(uint32_t), cmpU32);
	while (i < count) {
		uint16_t high = (uint16_t)(offsets[i] >> 16);
		size_t j = i;
		size_t chunk;
		while (j < count && (uint16_t)(offsets[j] >> 16) == high && (j - i) < 65535u) j++;
		chunk = j - i;
		bufPutLE16(out, high);
		bufPutLE16(out, (uint16_t)chunk);
		while (i < j) {
			bufPutLE16(out, (uint16_t)(offsets[i] & 0xFFFFu));
			i++;
		}
	}
	bufPutLE32(out, 0); /* terminator */
}

/* ================================================================ Link & Emit Q9 ARM64 Module */

static int resolveSymTarget(int oi, uint32_t symIdx, uint8_t* targetSecOut, int64_t* targetAddrOut) {
	ObjSym* s;
	if (symIdx >= objs[oi].symCount) fatal("relocation symbol index out of range");
	s = objs[oi].syms + symIdx;   /* KNOWN_BUGS 29 */
	if (s->section != ROF64_SEC_UNDEF) {
		*targetSecOut = s->section;
		if (s->section == ROF64_SEC_TEXT) *targetAddrOut = U32_TO_I64(objs[oi].textBase) + s->value;
		else if (s->section == ROF64_SEC_DATA) *targetAddrOut = U32_TO_I64(objs[oi].dataBase) + s->value;
		else *targetAddrOut = U32_TO_I64(objs[oi].bssBase) + s->value;
		return 1;
	}
	{
		int gi = findGsym(s->name);
		if (gi < 0) {
			char msg[256];
			sprintf(msg, "undefined symbol: %s", s->name);
			fatal(msg);
		}
		*targetSecOut = gsyms[gi].section;
		*targetAddrOut = gsyms[gi].finalAddr;
		return 1;
	}
}

static void linkAndEmit(const char* outPath, const char* modName, const char* entryOverride,
                        uint32_t stackOverride, int showStats) {
	ByteBuf mod;
	ByteBuf dataAll;
	uint32_t* codeRefs = NULL;
	size_t codeRefN = 0, codeRefCap = 0;
	uint32_t* dataRefs = NULL;
	size_t dataRefN = 0, dataRefCap = 0;
	uint32_t curText = Q9_MOD_CODE_BASE;
	uint32_t curData = 0;
	uint32_t curBss = 0;
	uint32_t totalDataSize = 0;
	uint32_t entryAddr = Q9_MOD_CODE_BASE;
	uint32_t nameOff, idataOff, idrefOff;
	uint16_t tyLan = ROF64_DEFAULT_TYLAN;
	uint16_t attRev = ROF64_DEFAULT_ATTREV;
	uint16_t edition = 1;
	uint32_t stackSize = ROF64_DEFAULT_STACK;
	int oi, gi;
	uint32_t ri;
	int foundEntry = 0;

	/* 1. Layout sections of selected objects */
	for (oi = 0; oi < objCount; oi++) {
		RofObj* o = &objs[oi];
		if (!o->selected) continue;
		if (oi == 0) {
			if (o->tyLan) tyLan = o->tyLan;
			if (o->attRev) attRev = o->attRev;
			if (o->edition) edition = o->edition;
			if (o->stackSize > stackSize) stackSize = o->stackSize;
		}
		curText = (curText + 3u) & ~3u;
		o->textBase = curText;
		curText += o->codeSize;

		curData = (curData + 7u) & ~7u;
		o->dataBase = curData;
		curData += o->dataSize;
	}
	curBss = (curData + 7u) & ~7u;
	for (oi = 0; oi < objCount; oi++) {
		RofObj* o = &objs[oi];
		if (!o->selected) continue;
		curBss = (curBss + 7u) & ~7u;
		o->bssBase = curBss;
		curBss += o->bssSize;
	}
	totalDataSize = (curBss + 15u) & ~15u;
	if (stackOverride > 0) stackSize = stackOverride;

	/* 2. Finalize global symbol addresses */
	for (gi = 0; gi < gsymCount; gi++) {
		RofObj* o = objs + gsyms[gi].objIdx;   /* KNOWN_BUGS 29 */
		uint32_t si;
		for (si = 0; si < o->symCount; si++) {
			ObjSym* os = o->syms + si;   /* QCC: no "o->syms[si].x" yet (KNOWN_BUGS 29) */
			if (strcmp(os->name, gsyms[gi].name) == 0 && os->section != ROF64_SEC_UNDEF) {
				if (os->section == ROF64_SEC_TEXT)
					gsyms[gi].finalAddr = U32_TO_I64(o->textBase) + os->value;
				else if (os->section == ROF64_SEC_DATA)
					gsyms[gi].finalAddr = U32_TO_I64(o->dataBase) + os->value;
				else
					gsyms[gi].finalAddr = U32_TO_I64(o->bssBase) + os->value;
				break;
			}
		}
	}

	/* 3. Determine entry point */
	if (entryOverride != NULL) {
		int egi = findGsym(entryOverride);
		if (egi < 0) fatal("specified entry symbol not found");
		entryAddr = (uint32_t)gsyms[egi].finalAddr;
		foundEntry = 1;
	} else {
		int egi = findGsym("_start");
		if (egi < 0) egi = findGsym("main");
		if (egi < 0) egi = findGsym("tc_main");
		if (egi >= 0 && gsyms[egi].section == ROF64_SEC_TEXT) {
			entryAddr = (uint32_t)gsyms[egi].finalAddr;
			foundEntry = 1;
		} else if (objCount > 0 && objs[0].entryOff != ROF64_NO_ENTRY) {
			entryAddr = objs[0].textBase + objs[0].entryOff;
			foundEntry = 1;
		}
	}
	if (!foundEntry) entryAddr = Q9_MOD_CODE_BASE;

	/* 4. Build initial module buffer: 88-byte header + 24-byte Q9A64ABI prefix + merged .text */
	bufInit(&mod);
	bufAppendZero(&mod, Q9_MOD_HDR_SIZE);

	/* 24-byte Q9A64ABI prefix at 0x58:
	   0x58: b <entryAddr>  (default +24 = 0x14000006 when entryAddr == 0x70)
	   0x5C: 0x00000000
	   0x60: "Q9A64ABI"
	   0x68: uint64_t 0xa647 */
	{
		int32_t diff = (int32_t)entryAddr - (int32_t)Q9_MOD_EXEC_OFF;
		uint32_t brInsn = 0x14000000u | (((uint32_t)(diff / 4)) & 0x3FFFFFFu);
		bufPutLE32(&mod, brInsn);
		bufPutLE32(&mod, 0);
		bufAppend(&mod, "Q9A64ABI", 8);
		bufPutLE64(&mod, Q9_MOD_ABI_TAG);
	}

	bufInit(&dataAll);
	for (oi = 0; oi < objCount; oi++) {
		RofObj* o = &objs[oi];
		if (!o->selected) continue;
		if (mod.len < o->textBase) bufAppendZero(&mod, o->textBase - mod.len);
		bufAppend(&mod, o->code, o->codeSize);

		if (dataAll.len < o->dataBase) bufAppendZero(&dataAll, o->dataBase - dataAll.len);
		bufAppend(&dataAll, o->data, o->dataSize);
	}

	/* 5. Apply relocations */
	for (oi = 0; oi < objCount; oi++) {
		RofObj* o = &objs[oi];
		if (!o->selected) continue;
		for (ri = 0; ri < o->relocCount; ri++) {
			ObjReloc* r = o->relocs + ri;   /* KNOWN_BUGS 29 */
			uint8_t tsec = 0;
			int64_t taddr = 0;
			resolveSymTarget(oi, r->symIdx, &tsec, &taddr);
			taddr = taddr + r->addend;

			if (r->section == ROF64_SEC_TEXT) {
				uint32_t place = o->textBase + r->offset;
				uint32_t insn = rdLE32(mod.data + place);
				if (r->type == R_Q9A64_CALL26) {
					int64_t diff = taddr - U32_TO_I64(place);
					insn = (insn & 0xFC000000u) | (((uint32_t)(diff / 4)) & 0x3FFFFFFu);
					wrLE32(mod.data + place, insn);
				} else if (r->type == R_Q9A64_CONDBR19) {
					int64_t diff = taddr - U32_TO_I64(place);
					insn = (insn & 0xFF00001Fu) | ((((uint32_t)(diff / 4)) & 0x7FFFFu) << 5);
					wrLE32(mod.data + place, insn);
				} else if (r->type == R_Q9A64_ADR_PREL_PG_HI21) {
					if (tsec == ROF64_SEC_DATA || tsec == ROF64_SEC_BSS) {
						/* Convert ADRP to x28-relative ADD Xd, X28, #page, LSL #12 per Q9 ARM64 ABI. */
						uint32_t rd = insn & 31u;
						uint32_t page = (uint32_t)(taddr >> 12) & 0xFFFu;
						wrLE32(mod.data + place, 0x91400000u | (page << 10) | (28u << 5) | rd);
					} else {
						int64_t pgDiff = (taddr & I64_PAGE_MASK) - U32_TO_I64(place & ~4095u);
						int64_t imm = pgDiff >> 12;
						uint32_t immlo = (uint32_t)imm & 3u;
						uint32_t immhi = ((uint32_t)imm >> 2) & 0x7FFFFu;
						insn = (insn & 0x9F00001Fu) | (immlo << 29) | (immhi << 5);
						wrLE32(mod.data + place, insn);
					}
				} else if (r->type == R_Q9A64_ADD_ABS_LO12_NC || r->type == R_Q9A64_X28_LO12) {
					uint32_t lo12 = (uint32_t)(taddr & 0xFFFu);
					insn = (insn & 0xFFC003FFu) | (lo12 << 10);
					wrLE32(mod.data + place, insn);
				} else {
					fatal("unsupported .text relocation type");
				}
			} else if (r->section == ROF64_SEC_DATA) {
				uint32_t doff = o->dataBase + r->offset;
				if (r->type == R_Q9A64_ABS64) {
					wrLE64(dataAll.data + doff, taddr);
					if (tsec == ROF64_SEC_TEXT) {
						if (codeRefN >= codeRefCap) {
							size_t nc = codeRefCap == 0 ? 64 : codeRefCap * 2;
							codeRefs = (uint32_t*)realloc((char *)codeRefs, nc * sizeof(uint32_t));
							if (!codeRefs) fatal("out of memory growing codeRefs");
							codeRefCap = nc;
						}
						codeRefs[codeRefN++] = doff;
					} else {
						if (dataRefN >= dataRefCap) {
							size_t nc = dataRefCap == 0 ? 64 : dataRefCap * 2;
							dataRefs = (uint32_t*)realloc((char *)dataRefs, nc * sizeof(uint32_t));
							if (!dataRefs) fatal("out of memory growing dataRefs");
							dataRefCap = nc;
						}
						dataRefs[dataRefN++] = doff;
					}
				} else if (r->type == R_Q9A64_ABS32) {
					wrLE32(dataAll.data + doff, (uint32_t)taddr);
				} else {
					fatal("unsupported .data relocation type");
				}
			}
		}
	}

	/* 6. Append module name (4-byte aligned) */
	if (mod.len & 3u) bufAppendZero(&mod, 4u - (mod.len & 3u));
	nameOff = (uint32_t)mod.len;
	bufAppend(&mod, modName, strlen(modName) + 1);
	if (mod.len & 3u) bufAppendZero(&mod, 4u - (mod.len & 3u));

	/* 7. Append m_idata table (pad dataAll to 4-byte multiple so count == idrefOff - idataOff - 8
	   and idrefOff stays aligned as required by Q9-OS kernel_arm64/process_data.h). */
	if (dataAll.len & 3u) bufAppendZero(&dataAll, 4u - (dataAll.len & 3u));
	if (dataAll.len > totalDataSize) totalDataSize = ((uint32_t)dataAll.len + 15u) & ~15u;
	idataOff = (uint32_t)mod.len;
	bufPutLE32(&mod, 0);
	bufPutLE32(&mod, (uint32_t)dataAll.len);
	bufAppend(&mod, dataAll.data, dataAll.len);

	/* 8. Append m_idref table (code_refs list + data_refs list) */
	idrefOff = (uint32_t)mod.len;
	appendRefList(&mod, codeRefs, codeRefN);
	appendRefList(&mod, dataRefs, dataRefN);

	/* 9. Pad to 16-byte alignment including the 4-byte CRC trailer */
	{
		size_t pad = (16u - ((mod.len + 4u) & 15u)) & 15u;
		bufAppendZero(&mod, pad + 4u);
	}

	/* 10. Fill 88-byte Portable OS-9 Header */
	wrLE16(mod.data + 0x00, Q9_MOD_SYNC);
	wrLE16(mod.data + 0x02, Q9_MOD_REV);
	wrLE32(mod.data + 0x04, (uint32_t)mod.len);
	wrLE32(mod.data + 0x0C, nameOff);
	wrLE16(mod.data + 0x10, 0x0555u);
	wrLE16(mod.data + 0x12, tyLan);
	wrLE16(mod.data + 0x14, attRev);
	wrLE16(mod.data + 0x16, edition);
	wrLE32(mod.data + 0x24, Q9_MOD_EXEC_OFF);
	wrLE32(mod.data + 0x2C, totalDataSize);
	wrLE32(mod.data + 0x30, stackSize);
	wrLE32(mod.data + 0x34, idataOff);
	wrLE32(mod.data + 0x38, idrefOff);

	/* 11. Seal header parity at 0x56 */
	{
		uint16_t parity = 0xFFFFu;
		size_t off;
		wrLE16(mod.data + 0x56, 0);
		for (off = 0; off < Q9_MOD_HDR_SIZE; off += 2) {
			parity ^= rdLE16(mod.data + off);
		}
		wrLE16(mod.data + 0x56, parity);
	}

	/* 12. Seal CRC-24 trailer (zero byte + 3 big-endian complemented CRC bytes) */
	{
		uint32_t csum;
		mod.data[mod.len - 4] = 0;
		csum = crc24(mod.data, mod.len - 3) ^ 0xFFFFFFu;
		mod.data[mod.len - 3] = (unsigned char)((csum >> 16) & 0xFFu);
		mod.data[mod.len - 2] = (unsigned char)((csum >> 8) & 0xFFu);
		mod.data[mod.len - 1] = (unsigned char)(csum & 0xFFu);
		if (crc24(mod.data, mod.len) != Q9_CRC_RESIDUE) fatal("internal CRC-24 self-check failed");
	}

	/* 13. Write output module */
	{
		FILE* fp = fopen(outPath, "wb");
		if (!fp) fatal("cannot write output module file");
		if (fwrite(mod.data, 1, mod.len, fp) != mod.len) fatal("write error");
		fclose(fp);
	}

	if (showStats) {
		fprintf(stderr,
			"qlarm64 stats: module=%s size=%zu B (text=%u B idata=%zu B total_data=%u B stack=%u B)\n"
			"  objs=%d gsyms=%d code_refs=%zu data_refs=%zu arena=%zu B\n",
			modName, mod.len, curText - Q9_MOD_CODE_BASE, dataAll.len, totalDataSize, stackSize,
			objCount, gsymCount, codeRefN, dataRefN, strArena.allocBytes);
	}

	free((char *)codeRefs);
	free((char *)dataRefs);
	bufFree(&dataAll);
	bufFree(&mod);
}

/* ================================================================ CLI */

static void printUsage(FILE* out, const char* prog) {
	fprintf(out, "usage: %s [-o <out.mod>] [-n <name>] [-s <stack>] [-e <entry>] [-l <lib.l>] [--stats] <obj.r> ...\n", prog);
	fprintf(out, "  -o <out.mod>     output Q9-ARM64 module path (default: a.mod)\n");
	fprintf(out, "  -n <name>        module name (default: derived from output path)\n");
	fprintf(out, "  -s <stack>       stack size in bytes (supports K/M suffix)\n");
	fprintf(out, "  -e <entry>       override entry point symbol\n");
	fprintf(out, "  -l <lib.l>       link ROF64 archive/library\n");
	fprintf(out, "  --stats          print link statistics to stderr\n");
	fprintf(out, "  -?, -h, --help   show this help\n");
}

int main(int argc, char* argv[]) {
	const char* outPath = "a.mod";
	const char* modName = NULL;
	char derivedName[128];
	const char* entryOverride = NULL;
	uint32_t stackOverride = 0;
	int showStats = 0;
	int i, inputs = 0;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-?") == 0 || strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
			printUsage(stdout, argv[0]);
			return 0;
		}
	}

	if (argc < 2) {
		printUsage(stderr, argv[0]);
		return 2;
	}

	arenaInit(&strArena, ARENA_CHUNK_BYTES);
	initGsymTable();

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-o") == 0 && i + 1 < argc) {
			outPath = argv[++i];
		} else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
			modName = argv[++i];
		} else if (strcmp(argv[i], "-e") == 0 && i + 1 < argc) {
			entryOverride = argv[++i];
		} else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc) {
			char *end = NULL;
			uint32_t v = (uint32_t)strtoul(argv[++i], &end, 0);
			if (end != NULL && (*end == 'K' || *end == 'k')) v *= 1024u;
			else if (end != NULL && (*end == 'M' || *end == 'm')) v *= 1024u * 1024u;
			stackOverride = v;
		} else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) {
			loadRofFile(argv[++i], 1);
		} else if (strcmp(argv[i], "--stats") == 0) {
			showStats = 1;
		} else if (argv[i][0] == '-') {
			fprintf(stderr, "qlarm64: unknown option: %s\n", argv[i]);
			return 2;
		} else {
			loadRofFile(argv[i], 0);
			inputs++;
		}
	}

	if (inputs == 0) fatal("no input ROF64 object files");

	if (modName == NULL) {
		const char* base = strrchr(outPath, '/');
		const char* dot;
		size_t n;
		base = base ? (base + 1) : outPath;
		dot = strrchr(base, '.');
		n = (dot != NULL && dot > base) ? (size_t)(dot - base) : strlen(base);
		if (n == 0) { strcpy(derivedName, "prog"); }
		else {
			if (n >= sizeof(derivedName)) n = sizeof(derivedName) - 1;
			memcpy(derivedName, base, n);
			derivedName[n] = '\0';
		}
		modName = derivedName;
	}

	resolveLibraries();
	linkAndEmit(outPath, modName, entryOverride, stackOverride, showStats);

	for (i = 0; i < objCount; i++) {
		free((char *)objs[i].code);
		free((char *)objs[i].data);
		free((char *)objs[i].syms);
		free((char *)objs[i].relocs);
	}
	free((char *)objs);
	free((char *)gsyms);
	arenaFree(&strArena);
	return 0;
}
