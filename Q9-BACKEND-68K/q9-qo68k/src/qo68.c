/*-------------------------------------------------------------------------------------------------
 * File:        qo68.c
 *
 * Description: qo68k: 68k peephole optimizer of the Q9 tool chain. Optimizes the generated 68k
 *              assembly after the stack IR lowering while preserving the observable instruction
 *              semantics; the patterns are described below.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-08| 0.10| Initial version                                                          | afoe
 * 26-09-11| 0.20| English source header format                                             | cla
 * 26-11-29| 0.30| Header layout as in all files, function headers, messages in English     | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
/*
 * Operates on generated assembly text, not on IR, as a separate pass between
 * the backend and the assembler. Stack
 * push/pop pairs are meaningful in the abstract IR; they become removable
 * only after the 68k backend lowers them to memory operations such as
 * "move.l X,-(a7)" followed by "move.l (a7)+,Y".
 *
 * FIRST PATTERN: "move.l SRC,-(a7)" immediately followed by
 * "move.l (a7)+,DST" becomes "move.l SRC,DST". This is safe here because
 * the push is immediately followed only by its matching pop.
 *
 * SECOND PATTERN (2026-09-08, selected from qr68's measured output):
 * "move.l SRC,Dn" immediately followed by "tst.l Dn" (the same data
 * register d0-d7). MOVE.L already sets N/Z exactly as TST.L would for the
 * same value; both clear V/C. The TST is therefore redundant. This rule is
 * intentionally limited to data registers: "move.l SRC,An" is assembled as
 * MOVEA, which does not set flags, so a following TST is meaningful.
 *
 * THIRD PATTERN: "move.l SRC,Dn" immediately followed by
 * "move.l Dn,DST" using the same data register becomes "move.l SRC,DST".
 * The register value is not observed between the two instructions. Both
 * operands may use the full addressing modes emitted by this backend,
 * including side effects; the effective address is evaluated exactly once
 * in either form. The rightmost comma separates source and destination
 * because this backend does not emit indexed operands containing commas.
 *
 * FOURTH PATTERN: "move.l Dn,-(a7)" immediately followed by
 * "addq.l #4,a7" (or "lea 4(a7),a7"). The IR DROP opcode emits this exact
 * cleanup after computing and discarding an expression value. Since the
 * pushed value is never read and A7 has no net change, both lines can be
 * removed. The source must not have side effects such as post-increment or
 * pre-decrement; a pure register or immediate value is safe to discard.
 *
 * REFINEMENT of patterns one and three: if SRC and DST are identical, the
 * merged instruction would be a useless self-move. Remove both instructions
 * instead, but only when the first line has no label; otherwise the branch
 * target must be preserved and the harmless self-move remains.
 *
 * FIFTH PATTERN: "move.l #IMM,Dn" with IMM in the range -128..127 becomes
 * "moveq #IMM,Dn". MOVEQ is two bytes instead of six and preserves the same
 * condition-code effect for this immediate source. The rule is limited to
 * data registers and plain decimal constants, so symbols and expressions
 * cannot be misinterpreted.
 *
 * The fifth pattern MUST run last, not in the convergence pass with the
 * other four. phMatchMoveIntoDataReg deliberately looks for the literal
 * "move.l\t" prefix; converting first would hide later fold opportunities.
 * MOVEQ itself cannot create another matching opportunity, so one final pass
 * is sufficient.
 *
 * MULTIPLE PASSES: removing one instruction often exposes the next pattern.
 * For example, "PUSH x / POP d0 / TST d0" first becomes "move.l x,d0" and
 * only then exposes the redundant TST. peepholeRun() therefore repeats the
 * patterns until a pass makes no change. Fold functions must not rely on
 * physical adjacency (phLines[i+1]); removed lines remain in the array and
 * phNextKept() skips them.
 *
 * ARCHITECTURE FOR FUTURE PATTERNS: read original lines without mutation,
 * place replacements in a separate synthesis buffer, and mark removed lines
 * instead of moving them physically. New patterns should be added as further
 * phFold* functions rather than as special cases in an existing matcher.
 *
 * MEMORY SIZES ARE MEASURED: qr68's own -remotedata assembly output, the
 * largest target-run case outside the self-host build, contains 75,273 lines
 * and 1,588,771 bytes. The limits below leave generous headroom. QCC's own
 * self-host build intentionally exceeds them; -peephole is not wired into
 * that path yet and needs a separate memory-budget decision. Overflow calls
 * fatal(), like every other capacity limit in this backend; it never truncates
 * silently.
 *================================================================================*/

#define PH_READ_BYTES 8192
#define PH_SYNTH_BLOCK_BYTES 65536

static char* phText;
static int phTextUsed;
static int phTextCapacity;
static const char** phLines;
static unsigned char* phRemoved;
static int phLineCount = 0;

static char* phSynth;
static int phSynthUsed = 0;
static int phSynthCapacity = 0;
/* Numeric form avoids the QCC frontend's current restriction on character
 * constants inside initialized global arrays. */
static char phEol[2] = { 10, 0 };
static int phEolLength = 1;

/* Keep the input buffer as the only allocation while reading, then allocate
 * the line tables. Synthesized lines use stable blocks: a realloc that moves
 * a block would invalidate line pointers already stored in phLines. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phEnsureText
 * Description: Make sure the text buffer has room for extra more bytes; grows it when needed.
 * Parameter:   int extra                             additional bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void phEnsureText(int extra) {
	int needed, capacity;
	char* grown;
	if (extra > 2147483647 - phTextUsed - 1)
		fatal("peephole: Eingabedatei ist zu gross");
	needed = phTextUsed + extra + 1;
	if (needed <= phTextCapacity) return;
	capacity = phTextCapacity;
	if (capacity == 0) capacity = PH_READ_BYTES;
	while (capacity < needed) {
		if (capacity > 1073741823) { capacity = needed; break; }
		capacity *= 2;
	}
	grown = realloc(phText, capacity);
	if (grown == 0) fatal("peephole: not enough memory for the assembly text");
	phText = grown;
	phTextCapacity = capacity;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phEnsureSynth
 * Description: Make sure the current synthesis block has room for extra more bytes; starts a new
 *              stable block when needed, so that stored line pointers stay valid.
 * Parameter:   int extra                             additional bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void phEnsureSynth(int extra) {
	int capacity;
	char* grown;
	if (extra > 2147483647 - 1)
		fatal("peephole: Synthesetext ist zu gross");
	if (phSynth != 0 && phSynthUsed <= 2147483647 - extra - 1 &&
	    phSynthUsed + extra + 1 <= phSynthCapacity) return;
	capacity = PH_SYNTH_BLOCK_BYTES;
	while (capacity < extra + 1) {
		if (capacity > 1073741823) { capacity = extra + 1; break; }
		capacity *= 2;
	}
	/* Allocate a fresh block instead of moving an old one; old blocks remain
	 * reachable through phLines and are reclaimed when this process exits. */
	grown = realloc(0, capacity);
	if (grown == 0) fatal("peephole: not enough memory for the synthesis text");
	phSynth = grown;
	phSynthUsed = 0;
	phSynthCapacity = capacity;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phLoad
 * Description: Read the assembler text into memory and split it into lines; CR, LF and CRLF line
 *              endings are recognized and the input convention is remembered for the output.
 * Parameter:   const char* path                      assembler file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void phLoad(const char* path) {
	FILE* fp;
	char chunk[PH_READ_BYTES];
	int got, i, lines, paired;
	fp = fopen(path, "r");
	if (!fp) fatal("peephole: cannot read the assembly file");
	for (;;) {
		got = (int)fread(chunk, 1, sizeof chunk, fp);
		if (got <= 0) break;
		phEnsureText(got);
		memcpy(phText + phTextUsed, chunk, got);
		phTextUsed += got;
	}
	phEnsureText(0);
	fclose(fp);
	phText[phTextUsed] = 0;
	/* Q9 text files commonly use CR-only endings; host files may use LF or
	 * CRLF. Remember the input convention and split all three correctly. */
	phEol[0] = '\n';
	phEol[1] = 0;
	phEolLength = 1;
	for (i = 0; i < phTextUsed; i++) {
		if (phText[i] == '\r' || phText[i] == '\n') {
			phEol[0] = phText[i];
			phEolLength = 1;
			if (phText[i] == '\r' && i + 1 < phTextUsed && phText[i + 1] == '\n') {
				phEol[1] = '\n';
				phEolLength = 2;
			}
			break;
		}
	}
	lines = 1;
	for (i = 0; i < phTextUsed; i++) {
		if (phText[i] != '\r' && phText[i] != '\n') continue;
		paired = phText[i] == '\r' && i + 1 < phTextUsed && phText[i + 1] == '\n';
		if (paired) i++;
		if (i + 1 < phTextUsed) lines++;
	}
	if (lines > 2147483647 / (int)sizeof(char*) ||
	    lines > 2147483647 / (int)sizeof(unsigned char))
		fatal("peephole: too many assembly lines");
	phLines = (const char**)realloc(0, lines * (int)sizeof(char*));
	phRemoved = (unsigned char*)realloc(0, lines * (int)sizeof(unsigned char));
	if (phLines == 0 || phRemoved == 0)
		fatal("peephole: not enough memory for the line table");
	phLineCount = 0;
	phLines[phLineCount++] = phText;
	for (i = 0; i < phTextUsed; i++) {
		if (phText[i] != '\r' && phText[i] != '\n') continue;
		paired = phText[i] == '\r' && i + 1 < phTextUsed && phText[i + 1] == '\n';
		phText[i] = 0;
		if (paired) { phText[i + 1] = 0; i++; }
		if (i + 1 < phTextUsed)
			phLines[phLineCount++] = &phText[i + 1];
	}
	for (i = 0; i < phLineCount; i++) phRemoved[i] = 0;
}

/* Return the next line after i that has not been removed, or -1. Folding can
 * leave the logical next line at an index other than i+1. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phNextKept
 * Description: Return the next line after i that has not been removed.
 * Parameter:   int i                                 line index
 * Return:      int                                   line index, phLineCount if none
 *-------------------------------------------------------------------------------------------------*/
static int phNextKept(int i) {
	int j = i + 1;
	while (j < phLineCount && phRemoved[j]) j++;
	return j < phLineCount ? j : -1;
}

/* Recognize "move.l SRC,-(a7)", optionally preceded by a "label:\t" prefix
 * on the same line. This function only reads the line; a failed match must
 * not modify the original text. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchPush
 * Description: Recognize "move.l SRC,-(a7)" with an optional label and return label and source.
 * Parameter:   const char* line                      assembler line
 *              const char** labelStart               receives the label start
 *              int* labelLen                         receives the label length
 *              const char** srcStart                 receives the source operand start
 *              int* srcLen                           receives the source operand length
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchPush(const char* line, const char** labelStart, int* labelLen,
                        const char** srcStart, int* srcLen) {
	const char* p;
	const char* colon = strchr(line, ':');
	*labelLen = 0;
	if (colon != 0 && colon[1] == '\t') {
		*labelStart = line;
		*labelLen = (int)(colon - line);
		p = colon + 2;
	} else {
		if (line[0] != '\t') return 0;
		p = line + 1;
	}
	if (strncmp(p, "move.l\t", 7) != 0) return 0;
	p += 7;
	{
		const char* comma = strrchr(p, ',');
		if (comma == 0 || strcmp(comma, ",-(a7)") != 0) return 0;
		*srcStart = p;
		*srcLen = (int)(comma - p);
	}
	return 1;
}

/* Recognize "move.l (a7)+,DST". A label is not accepted here because it may
 * be a branch target and this optimizer does not yet retarget branches. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchPop
 * Description: Recognize "move.l (a7)+,DST" and return the destination.
 * Parameter:   const char* line                      assembler line
 *              const char** dstStart                 receives the destination operand start
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchPop(const char* line, const char** dstStart) {
	if (line[0] != '\t') return 0;
	if (strncmp(line + 1, "move.l\t(a7)+,", 13) != 0) return 0;
	*dstStart = line + 1 + 13;
	return 1;
}

/* Compare a length-limited source string with a null-terminated destination
 * string. Used by the SRC==DST refinement of patterns one and three. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phSameText
 * Description: Compare a length-limited text with a NUL-terminated one for equality.
 * Parameter:   const char* a                         first text
 *              int aLen                              length of a
 *              const char* b                         NUL-terminated text
 * Return:      int                                   1 if equal
 *-------------------------------------------------------------------------------------------------*/
static int phSameText(const char* a, int aLen, const char* b) {
	return (int)strlen(b) == aLen && strncmp(a, b, aLen) == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phEmitFused
 * Description: Build the fused replacement line "move.l SRC,DST" (with the original label) in the
 *              synthesis buffer.
 * Parameter:   const char* labelStart                label start
 *              int labelLen                          label length
 *              const char* srcStart                  source operand start
 *              int srcLen                            source operand length
 *              const char* dst                       destination operand
 * Return:      const char*                           new line
 *-------------------------------------------------------------------------------------------------*/
static const char* phEmitFused(const char* labelStart, int labelLen,
                                const char* srcStart, int srcLen, const char* dst) {
	char* p;
	int n, need;
	need = (labelLen > 0 ? labelLen + 2 : 0) + 8 + srcLen + 1 + (int)strlen(dst);
	phEnsureSynth(need);
	p = phSynth + phSynthUsed;
	if (labelLen > 0)
		n = sprintf(p, "%.*s:\tmove.l\t%.*s,%s", labelLen, labelStart, srcLen, srcStart, dst);
	else
		n = sprintf(p, "\tmove.l\t%.*s,%s", srcLen, srcStart, dst);
	phSynthUsed += n + 1;
	return p;
}

/* Fold a push immediately followed by its matching pop. Check the pop first
 * without side effects; only then is detailed push matching worthwhile. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phFoldPushPop
 * Description: Pattern 1: a push immediately followed by its matching pop becomes a single move
 *              (or disappears if source and destination are equal).
 * Parameter:   none
 * Return:      int                                   number of folded pairs
 *-------------------------------------------------------------------------------------------------*/
static int phFoldPushPop(void) {
	int i, folded = 0;
	for (i = 0; i < phLineCount; i++) {
		/* Keep pointer declarations separate. The current QCC bootstrap rejects
		 * multiple declarators in one statement without a diagnostic. */
		const char* labelStart;
		const char* srcStart;
		const char* dst;
		int labelLen, srcLen;
		int j;
		if (phRemoved[i]) continue;
		j = phNextKept(i);
		if (j < 0) continue;
		if (!phMatchPop(phLines[j], &dst)) continue;
		if (!phMatchPush(phLines[i], &labelStart, &labelLen, &srcStart, &srcLen)) continue;
		if (labelLen == 0 && phSameText(srcStart, srcLen, dst)) {
			/* SRC==DST: push and pop cancel completely; no replacement is needed. */
			phRemoved[i] = 1;
			phRemoved[j] = 1;
			folded++;
			continue;
		}
		phLines[i] = phEmitFused(labelStart, labelLen, srcStart, srcLen, dst);
		phRemoved[j] = 1;
		folded++;
	}
	return folded;
}

/* Recognize "move.l SRC,Dn" for d0-d7, optionally with a label prefix.
 * Return both the source (for pattern three) and the destination register
 * (for pattern two), avoiding two nearly identical matchers. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchMoveIntoDataReg
 * Description: Recognize a move into a data register and return label, source and register.
 * Parameter:   const char* line                      assembler line
 *              const char** labelStart               receives the label start
 *              int* labelLen                         receives the label length
 *              const char** srcStart                 receives the source operand start
 *              int* srcLen                           receives the source operand length
 *              const char** regStart                 receives the register start
 *              int* regLen
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchMoveIntoDataReg(const char* line, const char** labelStart, int* labelLen,
                                   const char** srcStart, int* srcLen,
                                   const char** regStart, int* regLen) {
	const char* p;
	const char* comma;
	const char* colon = strchr(line, ':');
	*labelLen = 0;
	if (colon != 0 && colon[1] == '\t') {
		*labelStart = line;
		*labelLen = (int)(colon - line);
		p = colon + 2;
	} else {
		if (line[0] != '\t') return 0;
		p = line + 1;
	}
	if (strncmp(p, "move.l\t", 7) != 0) return 0;
	p += 7;
	comma = strrchr(p, ',');
	if (comma == 0) return 0;
	if (comma[1] != 'd' || comma[2] < '0' || comma[2] > '7' || comma[3] != '\0') return 0;
	*srcStart = p;
	*srcLen = (int)(comma - p);
	*regStart = comma + 1;
	*regLen = 2;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchTst
 * Description: Recognize "tst.l Dn" on the given register.
 * Parameter:   const char* line                      assembler line
 *              const char* regStart                  register name
 *              int regLen                            register name length
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchTst(const char* line, const char* regStart, int regLen) {
	if (line[0] != '\t') return 0;
	if (strncmp(line + 1, "tst.l\t", 6) != 0) return 0;
	if ((int)strlen(line + 7) != regLen) return 0;
	return strncmp(line + 7, regStart, regLen) == 0;
}

/* No replacement is needed: keep the MOVE line unchanged and remove only the
 * redundant TST. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phFoldMoveTst
 * Description: Pattern 2: a tst.l directly after a move into the same data register is redundant
 *              (the move already sets the flags) and is removed.
 * Parameter:   none
 * Return:      int                                   number of removed lines
 *-------------------------------------------------------------------------------------------------*/
static int phFoldMoveTst(void) {
	int i, folded = 0;
	for (i = 0; i < phLineCount; i++) {
		/* Keep pointer declarations separate; see phFoldPushPop above. */
		const char* labelStart;
		const char* srcStart;
		const char* regStart;
		int labelLen, srcLen, regLen, j;
		if (phRemoved[i]) continue;
		if (!phMatchMoveIntoDataReg(phLines[i], &labelStart, &labelLen, &srcStart, &srcLen, &regStart, &regLen)) continue;
		j = phNextKept(i);
		if (j < 0) continue;
		if (!phMatchTst(phLines[j], regStart, regLen)) continue;
		phRemoved[j] = 1;
		folded++;
	}
	return folded;
}

/* Match the third pattern's "move.l Dn,DST" using the register filled by the
 * preceding phMatchMoveIntoDataReg line. Labels are rejected because they
 * may be branch targets. DST extends to the end of the line and can therefore
 * be passed directly to phEmitFused. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchMoveFromDataReg
 * Description: Recognize a move from the given data register and return its destination.
 * Parameter:   const char* line                      assembler line
 *              const char* regStart                  register name
 *              int regLen                            register name length
 *              const char** dstStart                 receives the destination operand start
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchMoveFromDataReg(const char* line, const char* regStart, int regLen,
                                   const char** dstStart) {
	const char* p;
	if (line[0] != '\t') return 0;
	if (strncmp(line + 1, "move.l\t", 7) != 0) return 0;
	p = line + 8;
	if (strncmp(p, regStart, regLen) != 0) return 0;
	if (p[regLen] != ',') return 0;
	*dstStart = p + regLen + 1;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phFoldLoadThenMove
 * Description: Pattern 3: load into a data register followed by a move of that register elsewhere
 *              becomes a direct move where this is safe.
 * Parameter:   none
 * Return:      int                                   number of folded pairs
 *-------------------------------------------------------------------------------------------------*/
static int phFoldLoadThenMove(void) {
	int i, folded = 0;
	for (i = 0; i < phLineCount; i++) {
		/* Keep pointer declarations separate; see phFoldPushPop above. */
		const char* labelStart;
		const char* srcStart;
		const char* regStart;
		const char* dstStart;
		int labelLen, srcLen, regLen, j;
		if (phRemoved[i]) continue;
		if (!phMatchMoveIntoDataReg(phLines[i], &labelStart, &labelLen, &srcStart, &srcLen, &regStart, &regLen)) continue;
		j = phNextKept(i);
		if (j < 0) continue;
		if (!phMatchMoveFromDataReg(phLines[j], regStart, regLen, &dstStart)) continue;
		if (labelLen == 0 && phSameText(srcStart, srcLen, dstStart)) {
			/* SRC==DST; see the refinement described at the top of this file. */
			phRemoved[i] = 1;
			phRemoved[j] = 1;
			folded++;
			continue;
		}
		phLines[i] = phEmitFused(labelStart, labelLen, srcStart, srcLen, dstStart);
		phRemoved[j] = 1;
		folded++;
	}
	return folded;
}

/* Match the fourth pattern: "move.l SRC,-(a7)" with no parentheses in SRC
 * and no label. This is only an existence check; the line is removed without
 * replacement and no source-value recovery is needed. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchDroppablePush
 * Description: Recognize a side-effect-free push without a label ("move.l SRC,-(a7)" without
 *              parentheses in SRC).
 * Parameter:   const char* line                      assembler line
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchDroppablePush(const char* line) {
	const char* p;
	const char* comma;
	int i, n;
	if (line[0] != '\t') return 0;
	if (strncmp(line + 1, "move.l\t", 7) != 0) return 0;
	p = line + 8;
	comma = strrchr(p, ',');
	if (comma == 0 || strcmp(comma, ",-(a7)") != 0) return 0;
	n = (int)(comma - p);
	for (i = 0; i < n; i++) if (p[i] == '(') return 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchSingleSlotDrop
 * Description: Recognize the removal of exactly one stack slot (addq.l #4,a7).
 * Parameter:   const char* line                      assembler line
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchSingleSlotDrop(const char* line) {
	if (line[0] != '\t') return 0;
	if (strcmp(line + 1, "addq.l\t#4,a7") == 0) return 1;
	if (strcmp(line + 1, "lea\t4(a7),a7") == 0) return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phFoldDropPush
 * Description: Pattern 4: a side-effect-free push immediately dropped again is removed together
 *              with the drop.
 * Parameter:   none
 * Return:      int                                   number of removed pairs
 *-------------------------------------------------------------------------------------------------*/
static int phFoldDropPush(void) {
	int i, folded = 0;
	for (i = 0; i < phLineCount; i++) {
		int j;
		if (phRemoved[i]) continue;
		if (!phMatchDroppablePush(phLines[i])) continue;
		j = phNextKept(i);
		if (j < 0) continue;
		if (!phMatchSingleSlotDrop(phLines[j])) continue;
		phRemoved[i] = 1;
		phRemoved[j] = 1;
		folded++;
	}
	return folded;
}

/* Parse s[0..len) as a decimal integer with an optional leading "-". Reject
 * every non-digit and stop as soon as the value is outside MOVEQ's range,
 * avoiding overflow in v. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phParseSmallImm
 * Description: Parse a small immediate (#n) that fits into moveq.
 * Parameter:   const char* s                         operand text
 *              int len                               operand length
 *              int* value                            receives the value
 * Return:      int                                   1 if it is a moveq-compatible immediate
 *-------------------------------------------------------------------------------------------------*/
static int phParseSmallImm(const char* s, int len, int* value) {
	int i;
	int neg;
	int v;
	i = 0;
	neg = 0;
	if (len == 0) return 0;
	if (s[0] == '-') { neg = 1; i = 1; }
	if (i >= len) return 0;
	v = 0;
	for (; i < len; i++) {
		if (s[i] < '0' || s[i] > '9') return 0;
		v = v * 10 + (s[i] - '0');
		if (v > 128) return 0;
	}
	if (neg) v = -v;
	if (v < -128 || v > 127) return 0;
	*value = v;
	return 1;
}

/* Match the fifth pattern: "move.l #IMM,Dn" with IMM in MOVEQ's range,
 * optionally preceded by a label. The label is preserved because this rule
 * replaces only the mnemonic text and does not remove the line. */
/*-------------------------------------------------------------------------------------------------
 * Function:    phMatchMoveqCandidate
 * Description: Recognize "move.l #n,Dn" with a small n and return label, value and register.
 * Parameter:   const char* line                      assembler line
 *              const char** labelStart               receives the label start
 *              int* labelLen                         receives the label length
 *              int* value                            receives the value
 *              char* reg                             receives the register name
 * Return:      int                                   1 if the line matches
 *-------------------------------------------------------------------------------------------------*/
static int phMatchMoveqCandidate(const char* line, const char** labelStart, int* labelLen,
                                   int* value, char* reg) {
	const char* p;
	const char* comma;
	const char* colon = strchr(line, ':');
	*labelLen = 0;
	if (colon != 0 && colon[1] == '\t') {
		*labelStart = line;
		*labelLen = (int)(colon - line);
		p = colon + 2;
	} else {
		if (line[0] != '\t') return 0;
		p = line + 1;
	}
	if (strncmp(p, "move.l\t#", 8) != 0) return 0;
	p += 8;
	comma = strchr(p, ',');
	if (comma == 0) return 0;
	if (comma[1] != 'd' || comma[2] < '0' || comma[2] > '7' || comma[3] != '\0') return 0;
	if (!phParseSmallImm(p, (int)(comma - p), value)) return 0;
	*reg = comma[2];
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phFoldMoveq
 * Description: Pattern 5: "move.l #n,Dn" with a small n becomes the shorter moveq.
 * Parameter:   none
 * Return:      int                                   number of replaced lines
 *-------------------------------------------------------------------------------------------------*/
static int phFoldMoveq(void) {
	int i, folded = 0;
	for (i = 0; i < phLineCount; i++) {
		/* Keep pointer declarations separate; see phFoldPushPop above. */
		const char* labelStart;
		int labelLen, value;
		char reg;
		char* p;
		char replacement[128];
		int n;
		if (phRemoved[i]) continue;
		if (!phMatchMoveqCandidate(phLines[i], &labelStart, &labelLen, &value, &reg)) continue;
		if (labelLen > 0)
			n = sprintf(replacement, "%.*s:\tmoveq\t#%d,d%c", labelLen, labelStart, value, reg);
		else
			n = sprintf(replacement, "\tmoveq\t#%d,d%c", value, reg);
		phEnsureSynth(n);
		p = phSynth + phSynthUsed;
		strcpy(p, replacement);
		phSynthUsed += n + 1;
		phLines[i] = p;
		folded++;
	}
	return folded;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    phWrite
 * Description: Write all remaining lines to the output file.
 * Parameter:   const char* path                      output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void phWrite(const char* path) {
	FILE* fp;
	int i;
	fp = fopen(path, "w");
	if (!fp) fatal("peephole: cannot rewrite the output file");
	for (i = 0; i < phLineCount; i++) {
		if (phRemoved[i]) continue;
		fputs(phLines[i], fp);
		fputc(phEol[0], fp);
		if (phEolLength == 2) fputc(phEol[1], fp);
	}
	if (ferror(fp)) fatal("peephole: write error");
	fclose(fp);
}

/* srcPath is the temporary file written by emitIR() for -peephole; dstPath is
 * the actual output file. dstPath must be created here exactly once because
 * creating an existing file fails on the Q9 (I$Create). srcPath remains as a
 * .tmp file, consistent with the other intermediate .i/.ir files. */
/*-------------------------------------------------------------------------------------------------
 * Function:    peepholeRun
 * Description: Read the assembly, apply all safe local rewrites repeatedly until nothing changes
 *              and write the optimized assembly.
 * Parameter:   const char* srcPath                   input file
 *              const char* dstPath                   output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void peepholeRun(const char* srcPath, const char* dstPath) {
	int total, roundTotal, kept, i, rounds, moveqCount;
	phLoad(srcPath);
	total = 0;
	rounds = 0;
	do {
		roundTotal = phFoldPushPop();
		roundTotal += phFoldMoveTst();
		roundTotal += phFoldLoadThenMove();
		roundTotal += phFoldDropPush();
		total += roundTotal;
		rounds++;
	} while (roundTotal > 0);
	/* Run MOVEQ only after convergence; otherwise it would hide the literal
	 * "move.l\t" trigger used by patterns two and three. */
	moveqCount = phFoldMoveq();
	total += moveqCount;
	kept = 0;
	for (i = 0; i < phLineCount; i++) if (!phRemoved[i]) kept++;
	phWrite(dstPath);
	fprintf(stderr, "qcc_backend: peephole: %d optimizations in %d passes (%d of %d lines, %d of them MOVEQ)\n",
		total, rounds, kept, phLineCount, moveqCount);
}
/*
 * qo68.c -- Q9 68k peephole optimizer implementation
 *
 * Purpose:
 *   Optimize the assembler stream emitted for the Motorola 68000 family.
 *
 * Edition history:
 *   2026-09-12  Added the English source header.
 */
