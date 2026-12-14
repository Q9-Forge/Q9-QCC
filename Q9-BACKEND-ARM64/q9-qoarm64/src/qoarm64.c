/*-------------------------------------------------------------------------------------------------
 * File:        qoarm64.c
 *
 * Description: qoarm64: Streaming AArch64 peephole optimizer of the Q9 tool chain. Reads assembly
 *              produced by qirarm64 and eliminates redundant stack push/pop transfers, dead
 *              push+drop pairs, self-moves, adjacent sp adjustments, and fall-through branches.
 *
 *              Memory architecture: fixed 64-line sliding window (constant ~16 KB RAM regardless
 *              of input file size).
 *
 *              Usage: qoarm64 <input.s> <output.s> [--stats]
 * Owner:       afoe / cla
 * Version:     0.11
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial streaming AArch64 peephole optimizer                             | agy
 * 26-12-05| 0.11| Fixed-width types instead of long (CODING_RULES 4): statistics counters  | cla
 *         |     | int32_t; add-sp immediate limited to four digits                         |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>

#define WIN_CAP  64
#define LINE_CAP 256
/* Most digits of the immediate in "add sp,sp,#<imm>" (12-bit, at most 4095). */
#define ADD_SP_MAX_DIGITS 4

static char win[WIN_CAP][LINE_CAP];
static int winN = 0;

static int32_t statLinesIn = 0;
static int32_t statLinesOut = 0;
static int32_t statPushPopSame = 0;
static int32_t statPushPopMove = 0;
static int32_t statPushDrop = 0;
static int32_t statMovFold = 0;
static int32_t statAddSpMerge = 0;
static int32_t statFallthroughBr = 0;

static void fatal(const char* msg) {
	fprintf(stderr, "qoarm64: %s\n", msg);
	exit(1);
}

static const char* skipWs(const char* s) {
	while (*s == ' ' || *s == '\t') s++;
	return s;
}

static void stripNewline(char* s) {
	size_t n = strlen(s);
	while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) s[--n] = '\0';
}

/* Match: "\tstr\t<reg>,[sp,#-16]!" -> returns reg ("w0" or "x0") */
static int matchPush(const char* line, char* regOut) {
	const char* p = skipWs(line);
	if (strncmp(p, "str", 3) != 0 || (p[3] != '\t' && p[3] != ' ')) return 0;
	p = skipWs(p + 3);
	if ((p[0] == 'w' || p[0] == 'x') && isdigit((unsigned char)p[1])) {
		int i = 0;
		while (p[i] && p[i] != ',' && i < 7) { regOut[i] = p[i]; i++; }
		regOut[i] = '\0';
		if (strcmp(p + i, ",[sp,#-16]!") == 0) return 1;
	}
	return 0;
}

/* Match: "\tldr\t<reg>,[sp]" -> returns reg */
static int matchLoadSp0(const char* line, char* regOut) {
	const char* p = skipWs(line);
	if (strncmp(p, "ldr", 3) != 0 || (p[3] != '\t' && p[3] != ' ')) return 0;
	p = skipWs(p + 3);
	if ((p[0] == 'w' || p[0] == 'x') && isdigit((unsigned char)p[1])) {
		int i = 0;
		while (p[i] && p[i] != ',' && i < 7) { regOut[i] = p[i]; i++; }
		regOut[i] = '\0';
		if (strcmp(p + i, ",[sp]") == 0) return 1;
	}
	return 0;
}

/* Match: "\tadd\tsp,sp,#<imm>" -> returns positive imm */
static int matchAddSp(const char* line, int* immOut) {
	const char* p = skipWs(line);
	char* end;
	int32_t v;
	if (strncmp(p, "add", 3) != 0 || (p[3] != '\t' && p[3] != ' ')) return 0;
	p = skipWs(p + 3);
	if (strncmp(p, "sp,sp,#", 7) != 0) return 0;
	v = (int32_t)strtol(p + 7, &end, 10);
	/* At most four digits: the 12-bit immediate, and no value that a long would cut differently. */
	if (*end != '\0' || end - (p + 7) > ADD_SP_MAX_DIGITS || v <= 0 || v > 4095) return 0;
	*immOut = (int)v;
	return 1;
}

/* Match: "\tmov\t<r1>,<r2>" (register-register) */
static int matchMovReg(const char* line, char* dstOut, char* srcOut) {
	const char* p = skipWs(line);
	int i = 0, j = 0;
	if (strncmp(p, "mov", 3) != 0 || (p[3] != '\t' && p[3] != ' ')) return 0;
	p = skipWs(p + 3);
	while (p[i] && p[i] != ',' && i < 7) { dstOut[i] = p[i]; i++; }
	dstOut[i] = '\0';
	if (p[i] != ',') return 0;
	p += i + 1;
	while (p[j] && !isspace((unsigned char)p[j]) && j < 7) { srcOut[j] = p[j]; j++; }
	srcOut[j] = '\0';
	if (p[j] != '\0' || dstOut[0] == '\0' || srcOut[0] == '\0') return 0;
	if (srcOut[0] == '#') return 0;
	return 1;
}

/* Match: "\tmov\tw0,#<imm>" */
static int matchMovW0Imm(const char* line, char* immOut) {
	const char* p = skipWs(line);
	if (strncmp(p, "mov", 3) != 0 || (p[3] != '\t' && p[3] != ' ')) return 0;
	p = skipWs(p + 3);
	if (strncmp(p, "w0,#", 4) != 0) return 0;
	strncpy(immOut, p + 4, 31);
	immOut[31] = '\0';
	return immOut[0] != '\0';
}

/* Match: "\tb\t<label>" and "<label>:" */
static int matchBranch(const char* line, char* lblOut) {
	const char* p = skipWs(line);
	if (p[0] != 'b' || (p[1] != '\t' && p[1] != ' ')) return 0;
	p = skipWs(p + 1);
	if (*p == '\0') return 0;
	strncpy(lblOut, p, 127);
	lblOut[127] = '\0';
	return 1;
}

static int matchLabel(const char* line, const char* lbl) {
	size_t n = strlen(lbl);
	return strncmp(line, lbl, n) == 0 && line[n] == ':' && line[n + 1] == '\0';
}

/* Remove `count` lines starting at index `idx` from the window. */
static void winRemove(int idx, int count) {
	int i;
	for (i = idx; i + count < winN; i++) {
		strcpy(win[i], win[i + count]);
	}
	winN -= count;
}

/* Apply peephole rules repeatedly to the front/body of the window until fixed point. */
static void optimizeWindow(void) {
	int changed;
	do {
		int i;
		changed = 0;
		for (i = 0; i < winN; i++) {
			char r1[8], r2[8], r3[8], imm[32], lbl[128];
			int add1 = 0, add2 = 0;

			/* Rule 1 & 2: push r1 ; ldr r2,[sp] ; add sp,sp,#16 */
			if (i + 2 < winN && matchPush(win[i], r1) &&
			    matchLoadSp0(win[i + 1], r2) && matchAddSp(win[i + 2], &add1) && add1 == 16) {
				if (strcmp(r1, r2) == 0) {
					/* Same register: eliminate all 3 instructions! */
					winRemove(i, 3);
					statPushPopSame++;
					changed = 1;
					break;
				}
				/* Same width (w->w or x->x) or narrowing (x->w): replace with single mov. */
				if (r1[0] == r2[0] || (r1[0] == 'x' && r2[0] == 'w')) {
					char srcReg[8];
					strcpy(srcReg, r1);
					if (r1[0] == 'x' && r2[0] == 'w') srcReg[0] = 'w';
					if (strcmp(r2, srcReg) == 0) {
						winRemove(i, 3);
						statPushPopSame++;
					} else {
						sprintf(win[i], "\tmov\t%s,%s", r2, srcReg);
						winRemove(i + 1, 2);
						statPushPopMove++;
					}
					changed = 1;
					break;
				}
			}

			/* Rule 3: push r1 ; add sp,sp,#16 (push followed immediately by DROP) */
			if (i + 1 < winN && matchPush(win[i], r1) &&
			    matchAddSp(win[i + 1], &add1) && add1 == 16) {
				winRemove(i, 2);
				statPushDrop++;
				changed = 1;
				break;
			}

			/* Rule 4: self-move (mov r, r) */
			if (matchMovReg(win[i], r1, r2) && strcmp(r1, r2) == 0) {
				winRemove(i, 1);
				statMovFold++;
				changed = 1;
				break;
			}

			/* Rule 5: mov w0,#imm ; mov w1,w0 ; ldr w0,[sp] -> mov w1,#imm ; ldr w0,[sp] */
			if (i + 2 < winN && matchMovW0Imm(win[i], imm) &&
			    matchMovReg(win[i + 1], r1, r2) && strcmp(r2, "w0") == 0 && r1[0] == 'w' &&
			    matchLoadSp0(win[i + 2], r3) && (strcmp(r3, "w0") == 0 || strcmp(r3, "x0") == 0)) {
				sprintf(win[i], "\tmov\t%s,#%s", r1, imm);
				winRemove(i + 1, 1);
				statMovFold++;
				changed = 1;
				break;
			}

			/* Rule 6: merge consecutive add sp,sp,#a ; add sp,sp,#b */
			if (i + 1 < winN && matchAddSp(win[i], &add1) && matchAddSp(win[i + 1], &add2) &&
			    add1 + add2 <= 4095) {
				sprintf(win[i], "\tadd\tsp,sp,#%d", add1 + add2);
				winRemove(i + 1, 1);
				statAddSpMerge++;
				changed = 1;
				break;
			}

			/* Rule 7: eliminate branch to immediately following label */
			if (i + 1 < winN && matchBranch(win[i], lbl) && matchLabel(win[i + 1], lbl)) {
				winRemove(i, 1);
				statFallthroughBr++;
				changed = 1;
				break;
			}
		}
	} while (changed);
}

static void flushTop(FILE* out, int keepCount) {
	while (winN > keepCount) {
		fputs(win[0], out);
		fputc('\n', out);
		statLinesOut++;
		winRemove(0, 1);
	}
}

static void printUsage(FILE* out, const char* prog) {
	fprintf(out, "usage: %s <input.s> <output.s> [--stats]\n", prog);
	fprintf(out, "  --stats          print peephole optimization statistics to stderr\n");
	fprintf(out, "  -?, -h, --help   show this help\n");
}

int main(int argc, char* argv[]) {
	FILE* in;
	FILE* out;
	char buf[LINE_CAP];
	int showStats = 0;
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
		if (strcmp(argv[i], "--stats") == 0) showStats = 1;
		else { fprintf(stderr, "qoarm64: unknown option: %s\n", argv[i]); return 2; }
	}

	in = fopen(argv[1], "r");
	if (!in) fatal("cannot open input assembly file");
	out = fopen(argv[2], "w");
	if (!out) fatal("cannot write output assembly file");

	while (fgets(buf, sizeof(buf), in)) {
		stripNewline(buf);
		statLinesIn++;
		if (winN >= WIN_CAP) {
			optimizeWindow();
			flushTop(out, 16);
		}
		strcpy(win[winN++], buf);
	}
	optimizeWindow();
	flushTop(out, 0);

	fclose(in);
	fclose(out);

	if (showStats) {
		int32_t saved = statLinesIn - statLinesOut;
		double pct = statLinesIn > 0 ? (100.0 * (double)saved / (double)statLinesIn) : 0.0;
		fprintf(stderr,
			"qoarm64 stats: in=%d out=%d saved=%d (%.1f%%)\n"
			"  push+pop(same)=%d push+pop(mov)=%d push+drop=%d movFold=%d addSp=%d fallBr=%d\n",
			(int)statLinesIn, (int)statLinesOut, (int)saved, pct,
			(int)statPushPopSame, (int)statPushPopMove, (int)statPushDrop,
			(int)statMovFold, (int)statAddSpMerge, (int)statFallthroughBr);
	}
	return 0;
}
