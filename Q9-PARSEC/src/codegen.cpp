//-------------------------------------------------------------------------------------------------
// File:        codegen.cpp
//
// Description: AST construction and code generation of the EBNF translator. parsec.cpp builds the
//              AST during normal parsing; table generation is unchanged. The AST yields two
//              structurally equivalent backtracking recursive-descent parsers: <base>_p.c (host-
//              testable C) and <base>.s68 (68k assembly, the primary target). Alternatives,
//              options and repetitions save and restore the input position on failure, so the
//              generated code has no committed boundary of the flat table.
// Owner:       afoe / cla
// Version:     1.82
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-07-19| 1.00| Initial version: AST stack API, C backend, 68k backend                   | CF
// 26-07-19| 1.10| AST validation: nullable repetitions and name collisions                 | CF
// 26-07-19| 1.20| LEXER mode: ws()/idch() helpers in C and 68k, TOKEN closure, word-       | CF
//         |     | boundary check for word-like literals                                    |
// 26-07-19| 1.30| COMMENT BLOCK (object-language block comments) in C and 68k              | CF
// 26-07-19| 1.40| Native psect output format: [CODEGEN] block (M68K NATIVE, M68K PSECT)    | CF
// 26-07-19| 1.50| COMMENT BLOCK NESTED: nested block comments in C and 68k                 | CF
// 26-11-29| 1.60| Header layout as in all files, function headers, comments and generated  | cla
//         |     | texts in English                                                         |
//         |     | Generated C parsers carry the Q9-Forge repository line                   |
// 26-12-01| 1.70| CHECK AFTER <rule> CALL <name>: semantic check at parse time            | ada
// 26-12-04| 1.80| C parsers with actions report a syntax error on stderr: file and line of | ada
//         |     | the furthest point reached (#line markers honoured) and the text there  |
// 26-12-05| 1.81| Buffered output of generated parsers with int32_t/uint32_t instead of    | cla
//         |     | long (CODING_RULES 4); %l is skipped                                     |
// 26-12-08| 1.82| Input of any size: the buffer grows instead of cutting the input at      | ada
//         |     | 512 KB without a message                                                 |
//---------+-----+--------------------------------------------------------------------------+------
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>
#include "msvc_compat.h"
#include "codegen.h"

#define AST_MAX_NODES	8192
/* 2026-09-16: raised from 256 to 512. MAX_RULES in parsec.cpp had long been
   512 while AST_MAX_RULES here was still 256, so a grammar with 254 rules was
   two rules away from an unknown wall, and exceeding it only reported "no AST
   available" without naming the limit. Both numbers belong together and must
   grow together. */
#define AST_MAX_RULES	512
#define AST_TEXT_LEN	40
#define AST_STACK_MAX	256
#define SYNTAX_EXCERPT_MAX	40	// characters of input quoted in a syntax error message
#define GEN_NAME_LEN	64

enum AstKind { AST_SEQ, AST_ALT, AST_OPT, AST_REP, AST_TS, AST_RNG, AST_NTS };

typedef struct {
	int kind;
	char text[AST_TEXT_LEN + 1];	// TS: literal text (raw, without quotes); NTS: rule name
	char lo, hi;					// AST_RNG only
	int firstChild;					// -1 = none; children as first-child/next-sibling chain
	int nextSib;
} AstNode;

typedef struct {
	char name[AST_TEXT_LEN + 1];
	int root;
} AstRule;

static AstNode nodes[AST_MAX_NODES];
static int nodeCnt = 0;
static AstRule rules[AST_MAX_RULES];
static int ruleCnt = 0;
static int astStack[AST_STACK_MAX];
static int astDepth = 0;
static int astOverflow = 0;

//------------------------------------------------------------------------------------------------
// AST construction
//------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
// Function:    astReset
// Description: Discard all AST nodes, rules and stack entries before a new grammar is parsed.
// Parameter:   none
// Return:      void
//-------------------------------------------------------------------------------------------------
void astReset() {
	nodeCnt = 0;
	ruleCnt = 0;
	astDepth = 0;
	astOverflow = 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    astMark
// Description: Return the current AST stack depth; used as the start mark of a group.
// Parameter:   none
// Return:      int                                   stack depth
//-------------------------------------------------------------------------------------------------
int astMark() {
	return astDepth;
}

//-------------------------------------------------------------------------------------------------
// Function:    newNode
// Description: Allocate a new AST node. When AST_MAX_NODES is exhausted the last node is reused
//              as a sink and code generation is later refused.
// Parameter:   int kind                              node kind (AstKind)
// Return:      int                                   node index
//-------------------------------------------------------------------------------------------------
static int newNode(int kind) {
	AstNode* n;
	if (nodeCnt >= AST_MAX_NODES) {
		if (!astOverflow) printf("CODEGEN: AST_MAX_NODES (%d) exhausted -- raise the limit in codegen.cpp.\n", AST_MAX_NODES);
		astOverflow = 1;
		return AST_MAX_NODES - 1;		// the last node becomes a sink; code generation is refused
	}
	n = &nodes[nodeCnt];
	n->kind = kind;
	n->text[0] = '\0';
	n->lo = n->hi = 0;
	n->firstChild = -1;
	n->nextSib = -1;
	return nodeCnt++;
}

//-------------------------------------------------------------------------------------------------
// Function:    pushNode
// Description: Push a node index onto the AST construction stack; an overflow marks the AST as
//              unusable.
// Parameter:   int id                                node index
// Return:      void
//-------------------------------------------------------------------------------------------------
static void pushNode(int id) {
	if (astDepth < AST_STACK_MAX) {
		astStack[astDepth++] = id;
	}
	else {
		if (!astOverflow) printf("CODEGEN: AST_STACK_MAX (%d) exhausted -- raise the limit in codegen.cpp.\n", AST_STACK_MAX);
		astOverflow = 1;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    astPushTS
// Description: Push a terminal-symbol node with its raw literal text.
// Parameter:   const char* text                      literal text without quotes
// Return:      void
//-------------------------------------------------------------------------------------------------
void astPushTS(const char* text) {
	int id = newNode(AST_TS);
	strncpy_s(nodes[id].text, sizeof(nodes[id].text), text, AST_TEXT_LEN);
	pushNode(id);
}

//-------------------------------------------------------------------------------------------------
// Function:    astPushRNG
// Description: Push a character-range node "lo"~"hi".
// Parameter:   char lo                               first character
//              char hi                               last character
// Return:      void
//-------------------------------------------------------------------------------------------------
void astPushRNG(char lo, char hi) {
	int id = newNode(AST_RNG);
	nodes[id].lo = lo;
	nodes[id].hi = hi;
	pushNode(id);
}

//-------------------------------------------------------------------------------------------------
// Function:    astPushNTS
// Description: Push a non-terminal reference node.
// Parameter:   const char* name                      rule name
// Return:      void
//-------------------------------------------------------------------------------------------------
void astPushNTS(const char* name) {
	int id = newNode(AST_NTS);
	strncpy_s(nodes[id].text, sizeof(nodes[id].text), name, AST_TEXT_LEN);
	pushNode(id);
}

//-------------------------------------------------------------------------------------------------
// Function:    groupAs
// Description: Group Stack[mark..] into one node of the given kind. A range with a single node
//              stays unchanged to avoid unary groups; an empty range becomes an empty sequence
//              (epsilon), as needed for rules such as "empty = .".
// Parameter:   int kind                              AST_SEQ or AST_ALT
//              int mark                              start mark from astMark()
// Return:      void
//-------------------------------------------------------------------------------------------------
static void groupAs(int kind, int mark) {
	int id, i, prev;

	if (mark < 0 || mark > astDepth) return;		// error recovery: do not damage anything
	if (astDepth - mark == 1) return;
	if (astDepth - mark == 0) kind = AST_SEQ;		// empty range = epsilon, always as SEQ
	id = newNode(kind);
	prev = -1;
	for (i = mark; i < astDepth; i++) {
		if (prev < 0) {
			nodes[id].firstChild = astStack[i];
		}
		else {
			nodes[prev].nextSib = astStack[i];
		}
		prev = astStack[i];
	}
	astDepth = mark;
	pushNode(id);
}

//-------------------------------------------------------------------------------------------------
// Function:    astGroupSeq
// Description: Group Stack[mark..] into a sequence node.
// Parameter:   int mark                              start mark from astMark()
// Return:      void
//-------------------------------------------------------------------------------------------------
void astGroupSeq(int mark) {
	groupAs(AST_SEQ, mark);
}

//-------------------------------------------------------------------------------------------------
// Function:    astGroupAlt
// Description: Group Stack[mark..] into an alternative node.
// Parameter:   int mark                              start mark from astMark()
// Return:      void
//-------------------------------------------------------------------------------------------------
void astGroupAlt(int mark) {
	groupAs(AST_ALT, mark);
}

//-------------------------------------------------------------------------------------------------
// Function:    wrapAs
// Description: Wrap the top stack node into a new node of the given kind.
// Parameter:   int kind                              AST_OPT or AST_REP
// Return:      void
//-------------------------------------------------------------------------------------------------
static void wrapAs(int kind) {
	int id;
	if (astDepth < 1) return;						// error recovery
	id = newNode(kind);
	nodes[id].firstChild = astStack[astDepth - 1];
	astStack[astDepth - 1] = id;
}

//-------------------------------------------------------------------------------------------------
// Function:    astWrapOpt
// Description: Wrap the top stack node into an option [ ... ].
// Parameter:   none
// Return:      void
//-------------------------------------------------------------------------------------------------
void astWrapOpt() {
	wrapAs(AST_OPT);
}

//-------------------------------------------------------------------------------------------------
// Function:    astWrapRep
// Description: Wrap the top stack node into a repetition { ... }.
// Parameter:   none
// Return:      void
//-------------------------------------------------------------------------------------------------
void astWrapRep() {
	wrapAs(AST_REP);
}

//-------------------------------------------------------------------------------------------------
// Function:    astFinishRule
// Description: Close the current rule: the remaining stack becomes its root (an empty stack an
//              empty sequence) and the stack is reset for the next rule.
// Parameter:   const char* name                      rule name
// Return:      void
//-------------------------------------------------------------------------------------------------
void astFinishRule(const char* name) {
	if (ruleCnt >= AST_MAX_RULES) {
		if (!astOverflow) printf("CODEGEN: AST_MAX_RULES (%d) exhausted at rule '%s' -- raise the limit in codegen.cpp.\n", AST_MAX_RULES, name);
		astOverflow = 1;
		return;
	}
	strncpy_s(rules[ruleCnt].name, sizeof(rules[ruleCnt].name), name, AST_TEXT_LEN);
	if (astDepth >= 1) {
		rules[ruleCnt].root = astStack[--astDepth];
	}
	else {
		rules[ruleCnt].root = newNode(AST_SEQ);		// empty rule (epsilon)
	}
	ruleCnt++;
	astDepth = 0;		// rule boundary: discard leftovers of an error recovery
}

//------------------------------------------------------------------------------------------------
// helpers shared by both backends
//------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
// Function:    sanitizeName
// Description: Make a rule name usable as C and assembler identifier: '$' becomes '_'.
//              validateAstForCodegen() checks for collisions before emission.
// Parameter:   const char* in                        rule name
//              char* out                             receives the identifier (GEN_NAME_LEN bytes)
// Return:      void
//-------------------------------------------------------------------------------------------------
static void sanitizeName(const char* in, char* out) {
	int i = 0;
	while (in[i] != '\0' && i < GEN_NAME_LEN - 1) {
		out[i] = (in[i] == '$') ? '_' : in[i];
		i++;
	}
	out[i] = '\0';
}

static int labelCnt = 0;

//-------------------------------------------------------------------------------------------------
// Function:    newLabel
// Description: Return a new unique label number for generated code.
// Parameter:   none
// Return:      int                                   label number
//-------------------------------------------------------------------------------------------------
static int newLabel() {
	return labelCnt++;
}

//------------------------------------------------------------------------------------------------
// LEXER configuration (scannerless; see PARSEC_ARCHITECTURE.md section 4)
//------------------------------------------------------------------------------------------------
// Design: no separate token buffer, but three small rules directly in the
// generated parser (only when a [LEXER] block is configured):
//  1. Before each terminal (TS/RNG) and each call to a lexical rule from
//     syntactic context calls ws(), which skips WHITESPACE characters and
//     object-language line comments.
//  2. Inside lexical rules (the transitive closure of TOKEN roots), nothing is
//     skipped; token characters must be adjacent.
//  3. Word-like literals ("MODULE", "IF", ...) get a word-boundary check in
//     syntactic context: no identifier character may follow the literal.
//     A KEYWORDS list is unnecessary; ordered-choice backtracking resolves
//     keyword versus identifier.
#define LEX_MAX_ROOTS	32
#define LEX_WS_MAX		32
#define LEX_LC_MAX		8
#define LEX_MARKERS_MAX	4		// Multiple simultaneous comment markers, e.g. "#" and "//".

static int lexActive = 0;
static char lexWs[LEX_WS_MAX + 1];
static int lexWsLen = 0;
static char lexLineComment[LEX_MARKERS_MAX][LEX_LC_MAX + 1];
static int lexLineCommentLen[LEX_MARKERS_MAX];
static int lexLineCommentCnt = 0;
static char lexBlockOn[LEX_MARKERS_MAX][LEX_LC_MAX + 1];		// block comment start, e.g. "(*"
static int lexBlockOnLen[LEX_MARKERS_MAX];
static char lexBlockOff[LEX_MARKERS_MAX][LEX_LC_MAX + 1];		// block comment end, e.g. "*)"
static int lexBlockOffLen[LEX_MARKERS_MAX];
static int lexBlockNested[LEX_MARKERS_MAX];	// 1 = this marker nests (Oberon/Modula-2)
static int lexBlockCnt = 0;
static char lexRoots[LEX_MAX_ROOTS][AST_TEXT_LEN + 1];
static int lexRootCnt = 0;
static int ruleIsLexical[AST_MAX_RULES];

//-------------------------------------------------------------------------------------------------
// Function:    lexAnyBlockNested
// Description: Check whether any configured block comment is NESTED.
// Parameter:   none
// Return:      int                                   1 if at least one block comment nests
//-------------------------------------------------------------------------------------------------
static int lexAnyBlockNested(void) {
	int j;
	for (j = 0; j < lexBlockCnt; j++) {
		if (lexBlockNested[j]) return 1;
	}
	return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    ruleIndexByName
// Description: Find a rule of the AST by name.
// Parameter:   const char* name                      rule name
// Return:      int                                   rule index, -1 if unknown
//-------------------------------------------------------------------------------------------------
static int ruleIndexByName(const char* name) {
	int r;
	for (r = 0; r < ruleCnt; r++) {
		if (strcmp(rules[r].name, name) == 0) return r;
	}
	return -1;
}

//-------------------------------------------------------------------------------------------------
// Function:    lexUnquoteAt
// Description: Extract the "..." string starting at or after start and decode the escapes \t \r
//              \n \\ \".
// Parameter:   const char* start                     text to scan
//              char* out                             receives the decoded string
//              int outMax                            size of out
//              const char** nextOut                  receives the position after the closing quote
// Return:      int                                   string length, -1 if there is no complete string
//-------------------------------------------------------------------------------------------------
static int lexUnquoteAt(const char* start, char* out, int outMax, const char** nextOut) {
	const char* q1 = strchr(start, '"');
	const char* q2;
	int n = 0;

	if (q1 == NULL) return -1;
	q2 = q1 + 1;
	while (*q2 && !(*q2 == '"' && q2[-1] != '\\')) q2++;
	if (*q2 != '"') return -1;
	if (nextOut) *nextOut = q2 + 1;
	q1++;
	while (q1 < q2 && n < outMax - 1) {
		if (*q1 == '\\' && q1 + 1 < q2) {
			q1++;
			switch (*q1) {
			case 't': out[n++] = '\t'; break;
			case 'r': out[n++] = '\r'; break;
			case 'n': out[n++] = '\n'; break;
			default:  out[n++] = *q1;  break;		// \\ and \" and all other escapes: as written
			}
		}
		else {
			out[n++] = *q1;
		}
		q1++;
	}
	out[n] = '\0';
	return n;
}

//-------------------------------------------------------------------------------------------------
// Function:    lexUnquote
// Description: Extract the content between the first and last '"' of a configuration line and
//              decode the usual escapes.
// Parameter:   const char* line                      configuration line
//              char* out                             receives the decoded string
//              int outMax                            size of out
// Return:      int                                   string length, -1 if there is no string
//-------------------------------------------------------------------------------------------------
static int lexUnquote(const char* line, char* out, int outMax) {
	const char* q1 = strchr(line, '"');
	const char* q2 = strrchr(line, '"');
	int n = 0;

	if (q1 == NULL || q2 == NULL || q2 <= q1) return -1;
	q1++;
	while (q1 < q2 && n < outMax - 1) {
		if (*q1 == '\\' && q1 + 1 < q2) {
			q1++;
			switch (*q1) {
			case 't': out[n++] = '\t'; break;
			case 'r': out[n++] = '\r'; break;
			case 'n': out[n++] = '\n'; break;
			default:  out[n++] = *q1;  break;		// \\ and \" and everything else: as written
			}
		}
		else {
			out[n++] = *q1;
		}
		q1++;
	}
	out[n] = '\0';
	return n;
}

//-------------------------------------------------------------------------------------------------
// Function:    lexParseConfig
// Description: Parse the [LEXER] block: WHITESPACE, TOKEN rules, COMMENT LINE and COMMENT BLOCK
//              markers (optionally NESTED). Unknown lines are reported and ignored.
// Parameter:   const char* buf                       raw block content, NULL or empty for defaults
// Return:      int                                   1 if the configuration is usable, 0 on errors
//-------------------------------------------------------------------------------------------------
int lexParseConfig(const char* buf) {
	char line[256];
	int li, ok = 1;

	lexActive = 0;
	lexWsLen = 0;
	lexWs[0] = '\0';
	lexLineCommentCnt = 0;
	lexBlockCnt = 0;
	lexRootCnt = 0;

	if (buf == NULL || buf[0] == '\0') {
		return 1;			// no lexer configured -- character-based code generation
	}
	while (*buf) {
		li = 0;
		while (*buf && *buf != '\n' && li < (int)sizeof(line) - 1) {
			line[li++] = *buf++;
		}
		line[li] = '\0';
		if (*buf == '\n') buf++;

		if (line[0] == '#' || line[0] == '\0') continue;
		if (strncmp(line, "WHITESPACE", 10) == 0) {
			lexWsLen = lexUnquote(line, lexWs, LEX_WS_MAX + 1);
			if (lexWsLen < 0) {
				printf("LEXER: WHITESPACE line without \"...\" -- ignored.\n");
				lexWsLen = 0;
			}
			lexActive = 1;
		}
		else if (strncmp(line, "COMMENT LINE", 12) == 0) {
			// Multiple COMMENT LINE rows are allowed, e.g. "#" and "//" together.
			if (lexLineCommentCnt >= LEX_MARKERS_MAX) {
				printf("LEXER: too many COMMENT LINE markers (max %d) -- ignored: %s\n",
					LEX_MARKERS_MAX, line);
			}
			else {
				int n = lexUnquote(line, lexLineComment[lexLineCommentCnt], LEX_LC_MAX + 1);
				if (n < 0) {
					printf("LEXER: COMMENT LINE line without \"...\" -- ignored.\n");
				}
				else {
					lexLineCommentLen[lexLineCommentCnt] = n;
					lexLineCommentCnt++;
					lexActive = 1;
				}
			}
		}
		else if (strncmp(line, "COMMENT BLOCK", 13) == 0) {
			// Two strings: opening and closing markers, e.g. COMMENT BLOCK = "(*" "*)".
			// Optional NESTED enables nested comments. Multiple COMMENT BLOCK rows are allowed.
			if (lexBlockCnt >= LEX_MARKERS_MAX) {
				printf("LEXER: too many COMMENT BLOCK markers (max %d) -- ignored: %s\n",
					LEX_MARKERS_MAX, line);
			}
			else {
				const char* rest = NULL;
				const char* nst = strstr(line, "NESTED");
				const char* q0 = strchr(line, '"');
				int onLen = lexUnquoteAt(line, lexBlockOn[lexBlockCnt], LEX_LC_MAX + 1, &rest);
				int offLen = (onLen > 0 && rest != NULL)
					? lexUnquoteAt(rest, lexBlockOff[lexBlockCnt], LEX_LC_MAX + 1, NULL) : -1;
				if (onLen <= 0 || offLen <= 0) {
					printf("LEXER: COMMENT BLOCK needs TWO \"...\" strings (start end) -- ignored.\n");
				}
				else {
					lexBlockOnLen[lexBlockCnt] = onLen;
					lexBlockOffLen[lexBlockCnt] = offLen;
					lexBlockNested[lexBlockCnt] = (nst != NULL && q0 != NULL && nst < q0);
					lexBlockCnt++;
					lexActive = 1;
				}
			}
		}
		else if (strncmp(line, "TOKEN", 5) == 0) {
			// Accept "TOKEN <rule>" and "TOKEN <TYPE> = <rule>"; the final word
			// on the line is authoritative and names the rule.
			const char* pWord = line + strlen(line);
			while (pWord > line && (pWord[-1] == ' ' || pWord[-1] == '\t')) pWord--;
			{
				const char* end = pWord;
				while (pWord > line && pWord[-1] != ' ' && pWord[-1] != '\t' && pWord[-1] != '=') pWord--;
				if (end > pWord && lexRootCnt < LEX_MAX_ROOTS) {
					int n = (int)(end - pWord);
					if (n > AST_TEXT_LEN) n = AST_TEXT_LEN;
					memcpy(lexRoots[lexRootCnt], pWord, n);
					lexRoots[lexRootCnt][n] = '\0';
					lexRootCnt++;
					lexActive = 1;
				}
			}
		}
		else {
			printf("LEXER: unknown configuration line ignored: %s\n", line);
		}
	}

	// default white space when TOKEN/COMMENT are configured but WHITESPACE is missing
	if (lexActive && lexWsLen == 0) {
		strcpy_s(lexWs, sizeof(lexWs), " \t\r\n");
		lexWsLen = 4;
	}
	return ok;
}

//-------------------------------------------------------------------------------------------------
// Function:    markLexicalNode
// Description: Mark all rules reachable from a node through NTS references as lexical; lexical
//              rules are the transitive closure of the TOKEN roots.
// Parameter:   int id                                node index
// Return:      void
//-------------------------------------------------------------------------------------------------
static void markLexicalNode(int id) {
	AstNode* n = &nodes[id];
	int child, idx;

	if (n->kind == AST_NTS) {
		idx = ruleIndexByName(n->text);
		if (idx >= 0 && !ruleIsLexical[idx]) {
			ruleIsLexical[idx] = 1;
			markLexicalNode(rules[idx].root);
		}
	}
	for (child = n->firstChild; child >= 0; child = nodes[child].nextSib) {
		markLexicalNode(child);
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    computeLexicalSet
// Description: Compute the set of lexical rules from the TOKEN roots and check that every TOKEN
//              rule exists.
// Parameter:   none
// Return:      int                                   1 on success, 0 if a TOKEN rule is unknown
//-------------------------------------------------------------------------------------------------
static int computeLexicalSet() {
	int r, idx, ok = 1;

	for (r = 0; r < ruleCnt; r++) ruleIsLexical[r] = 0;
	if (!lexActive) return 1;
	for (r = 0; r < lexRootCnt; r++) {
		idx = ruleIndexByName(lexRoots[r]);
		if (idx < 0) {
			printf("LEXER: TOKEN rule '%s' does not exist in the grammar.\n", lexRoots[r]);
			ok = 0;
			continue;
		}
		if (!ruleIsLexical[idx]) {
			ruleIsLexical[idx] = 1;
			markLexicalNode(rules[idx].root);
		}
	}
	return ok;
}

//------------------------------------------------------------------------------------------------
// CODEGEN configuration ([CODEGEN] block of the workfile)
//------------------------------------------------------------------------------------------------
static int cgenNative = 0;
static char cgenPsect[GEN_NAME_LEN];
static char cgenStart[GEN_NAME_LEN];

//-------------------------------------------------------------------------------------------------
// Function:    cgenWantNative
// Description: Report whether the [CODEGEN] block requested the native psect output (M68K
//              NATIVE).
// Parameter:   none
// Return:      int                                   1 if requested
//-------------------------------------------------------------------------------------------------
int cgenWantNative() {
	return cgenNative;
}

//-------------------------------------------------------------------------------------------------
// Function:    cgenStartRule
// Description: Return the start rule configured with START in the [CODEGEN] block.
// Parameter:   none
// Return:      const char*                           rule name, empty for the first rule
//-------------------------------------------------------------------------------------------------
const char* cgenStartRule() {
	return cgenStart;
}

//-------------------------------------------------------------------------------------------------
// Function:    cgenParseConfig
// Description: Parse the [CODEGEN] block: M68K NATIVE, M68K PSECT = name and START rule. Unknown
//              lines are reported and ignored.
// Parameter:   const char* buf                       raw block content, NULL or empty for defaults
// Return:      int                                   1 if the configuration is usable
//-------------------------------------------------------------------------------------------------
int cgenParseConfig(const char* buf) {
	char line[256];
	int li;

	cgenNative = 0;
	cgenPsect[0] = '\0';
	cgenStart[0] = '\0';

	if (buf == NULL || buf[0] == '\0') {
		return 1;
	}
	while (*buf) {
		li = 0;
		while (*buf && *buf != '\n' && li < (int)sizeof(line) - 1) {
			line[li++] = *buf++;
		}
		line[li] = '\0';
		if (*buf == '\n') buf++;

		if (line[0] == '#' || line[0] == '\0') continue;
		if (strncmp(line, "M68K PSECT", 10) == 0) {
			// The final word on the line is the psect name.
			const char* pEnd = line + strlen(line);
			while (pEnd > line && (pEnd[-1] == ' ' || pEnd[-1] == '\t')) pEnd--;
			{
				const char* pStart = pEnd;
				while (pStart > line && pStart[-1] != ' ' && pStart[-1] != '\t' && pStart[-1] != '=') pStart--;
				if (pEnd > pStart) {
					int n = (int)(pEnd - pStart);
					if (n > GEN_NAME_LEN - 1) n = GEN_NAME_LEN - 1;
					memcpy(cgenPsect, pStart, n);
					cgenPsect[n] = '\0';
				}
			}
		}
		else if (strncmp(line, "M68K NATIVE", 11) == 0) {
			cgenNative = 1;
		}
		else if (strncmp(line, "START", 5) == 0) {
			// The final word on the line is the start-rule name.
			const char* pEnd = line + strlen(line);
			while (pEnd > line && (pEnd[-1] == ' ' || pEnd[-1] == '\t')) pEnd--;
			{
				const char* pStart = pEnd;
				while (pStart > line && pStart[-1] != ' ' && pStart[-1] != '\t' && pStart[-1] != '=') pStart--;
				if (pEnd > pStart) {
					int n = (int)(pEnd - pStart);
					if (n > GEN_NAME_LEN - 1) n = GEN_NAME_LEN - 1;
					memcpy(cgenStart, pStart, n);
					cgenStart[n] = '\0';
				}
			}
		}
		else {
			printf("CODEGEN: unknown configuration line ignored: %s\n", line);
		}
	}
	return 1;
}

//------------------------------------------------------------------------------------------------
// ACTIONS configuration (in the workfile's [USER-CODE] block; see PARSEC_ARCHITECTURE.md section 5).
//------------------------------------------------------------------------------------------------
// Line formats:
//   ACTION AFTER <rule> CALL <name>     call <name> after <rule> succeeds in both backends
//   ROUTINE C <name> ... END             raw C function copied before generated p_<rule>
//   ROUTINE M68K <name> ... END          raw 68k subroutine appended to generated .s68
//                                        call as "bsr <name>" with a0 = end of recognized
//                                        text (like C backend "end"); a0 MUST be preserved.
//                                        d0/d1/d2 are free. The rule start is not provided
//                                        in a separate register; see PARSEC_ARCHITECTURE.md section 5.
// Actions are an interface to user code, not grammar. Errors here (unknown
// rule or missing routine) produce warnings and remove the affected action;
// code generation continues.
//
// Neither the number of ROUTINE blocks nor the length of one routine is known
// in advance, so both grow by realloc doubling instead of fixed arrays. This
// stays small on an 8/16-MB Q9 target without limiting large host projects.
#define ACTION_ROUTINE_INITIAL_CAP  8

static char ruleActionCall[AST_MAX_RULES][GEN_NAME_LEN];
// CHECK AFTER <rule> CALL <name> (2026-12-01): a semantic check that runs at
// PARSE time, right after the rule has matched structurally, unlike an ACTION
// (logged and replayed after the whole parse). "int name(const char* start,
// const char* end)" returns 0 to reject the match; the rule then fails like any
// other failed rule (position and action log restored), and the ordered choice
// tries the next alternative. A check must not change semantic state: it may
// run for a match that backtracking discards later.
static char ruleCheckCall[AST_MAX_RULES][GEN_NAME_LEN];

typedef struct {
	char name[GEN_NAME_LEN];
	char* text;		// malloc'd, exactly strlen(text)+1 bytes
} ActionRoutine;

static ActionRoutine* routinesC = NULL;
static int routinesCCnt = 0;
static int routinesCCap = 0;
static ActionRoutine* routines68k = NULL;
static int routines68kCnt = 0;
static int routines68kCap = 0;

//-------------------------------------------------------------------------------------------------
// Function:    freeRoutines
// Description: Free the texts of an action routine table.
// Parameter:   ActionRoutine* arr                    routine table
//              int cnt                               number of entries
// Return:      void
//-------------------------------------------------------------------------------------------------
static void freeRoutines(ActionRoutine* arr, int cnt) {
	int i;
	for (i = 0; i < cnt; i++) free(arr[i].text);
}

//-------------------------------------------------------------------------------------------------
// Function:    pushRoutine
// Description: Append a routine (name and text) to a growable table, doubling its capacity when
//              needed.
// Parameter:   ActionRoutine** arr                   table, may be reallocated
//              int* cnt                              number of entries
//              int* cap                              capacity
//              const char* name                      routine name
//              const char* text                      routine text
//              int textLen                           text length
// Return:      void
//-------------------------------------------------------------------------------------------------
static void pushRoutine(ActionRoutine** arr, int* cnt, int* cap, const char* name, const char* text, int textLen) {
	ActionRoutine* slot;
	if (*cnt >= *cap) {
		int newCap = *cap > 0 ? *cap * 2 : ACTION_ROUTINE_INITIAL_CAP;
		*arr = (ActionRoutine*)realloc(*arr, newCap * sizeof(ActionRoutine));
		*cap = newCap;
	}
	slot = &(*arr)[*cnt];
	strcpy_s(slot->name, sizeof(slot->name), name);
	slot->text = (char*)malloc(textLen + 1);
	memcpy(slot->text, text, textLen);
	slot->text[textLen] = '\0';
	(*cnt)++;
}

//-------------------------------------------------------------------------------------------------
// Function:    routineTextC
// Description: Look up the C text of an action routine.
// Parameter:   const char* name                      routine name
// Return:      const char*                           routine text or NULL
//-------------------------------------------------------------------------------------------------
static const char* routineTextC(const char* name) {
	int i;
	for (i = 0; i < routinesCCnt; i++) {
		if (strcmp(routinesC[i].name, name) == 0) return routinesC[i].text;
	}
	return NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:    routineText68k
// Description: Look up the 68k text of an action routine.
// Parameter:   const char* name                      routine name
// Return:      const char*                           routine text or NULL
//-------------------------------------------------------------------------------------------------
static const char* routineText68k(const char* name) {
	int i;
	for (i = 0; i < routines68kCnt; i++) {
		if (strcmp(routines68k[i].name, name) == 0) return routines68k[i].text;
	}
	return NULL;
}

//-------------------------------------------------------------------------------------------------
// Function:    lastWord
// Description: Copy the last blank-separated word of a line.
// Parameter:   const char* line                      input line
//              char* out                             receives the word
//              int outMax                            size of out
// Return:      void
//-------------------------------------------------------------------------------------------------
static void lastWord(const char* line, char* out, int outMax) {
	const char* pEnd = line + strlen(line);
	const char* pStart;
	int n;
	while (pEnd > line && (pEnd[-1] == ' ' || pEnd[-1] == '\t')) pEnd--;
	pStart = pEnd;
	while (pStart > line && pStart[-1] != ' ' && pStart[-1] != '\t') pStart--;
	n = (int)(pEnd - pStart);
	if (n > outMax - 1) n = outMax - 1;
	memcpy(out, pStart, n);
	out[n] = '\0';
}

// Growing buffers remain allocated after the function call; their capacity is
// reused on the next call instead of being allocated again.
static char* lineBuf = NULL;
static int lineBufCap = 0;
static char* collectBuf = NULL;
static int collectBufCap = 0;

//-------------------------------------------------------------------------------------------------
// Function:    growBuf
// Description: Grow a heap buffer by doubling until it holds the needed size.
// Parameter:   char** buf                            buffer, may be reallocated
//              int* cap                              capacity
//              int needed                            required size
// Return:      void
//-------------------------------------------------------------------------------------------------
static void growBuf(char** buf, int* cap, int needed) {
	int newCap;
	if (needed <= *cap) return;
	newCap = *cap > 0 ? *cap : 256;
	while (newCap < needed) newCap *= 2;
	*buf = (char*)realloc(*buf, newCap);
	*cap = newCap;
}

//-------------------------------------------------------------------------------------------------
// Function:    actionsParseConfig
// Description: Parse the action part of the [USER-CODE] block: ACTION AFTER <rule> CALL <name>
//              and the ROUTINE C / ROUTINE M68K bodies up to END. Reports actions without any
//              routine.
// Parameter:   const char* buf                       raw block content
// Return:      int                                   1 if the configuration is usable
//-------------------------------------------------------------------------------------------------
int actionsParseConfig(const char* buf) {
	int r;
	int collecting = 0;			// 0=nothing, 1=ROUTINE C, 2=ROUTINE M68K
	char collectName[GEN_NAME_LEN];
	int collectLen;

	for (r = 0; r < AST_MAX_RULES; r++) ruleActionCall[r][0] = '\0';
	for (r = 0; r < AST_MAX_RULES; r++) ruleCheckCall[r][0] = '\0';
	freeRoutines(routinesC, routinesCCnt);
	routinesCCnt = 0;
	freeRoutines(routines68k, routines68kCnt);
	routines68kCnt = 0;

	if (buf == NULL || buf[0] == '\0') {
		return 1;
	}
	while (*buf) {
		const char* nl = strchr(buf, '\n');
		int lineLen = nl ? (int)(nl - buf) : (int)strlen(buf);
		growBuf(&lineBuf, &lineBufCap, lineLen + 1);
		memcpy(lineBuf, buf, lineLen);
		lineBuf[lineLen] = '\0';
		buf += lineLen;
		if (*buf == '\n') buf++;
		{
		const char* line = lineBuf;

		if (collecting) {
			if (strcmp(line, "END") == 0) {
				if (collecting == 1) {
					pushRoutine(&routinesC, &routinesCCnt, &routinesCCap, collectName, collectBuf, collectLen);
				}
				else if (collecting == 2) {
					pushRoutine(&routines68k, &routines68kCnt, &routines68kCap, collectName, collectBuf, collectLen);
				}
				collecting = 0;
				continue;
			}
			{
				int ln = (int)strlen(line);
				growBuf(&collectBuf, &collectBufCap, collectLen + ln + 2);
				memcpy(collectBuf + collectLen, line, ln);
				collectLen += ln;
				collectBuf[collectLen++] = '\n';
			}
			continue;
		}

		if (line[0] == '#' || line[0] == '\0') continue;
		if (strncmp(line, "ACTION AFTER", 12) == 0 || strncmp(line, "CHECK AFTER", 11) == 0) {
			char ruleName[AST_TEXT_LEN + 1];
			char callName[GEN_NAME_LEN];
			const char* callPos = strstr(line, "CALL");
			int isCheck = line[1] == 'H';
			int idx;
			if (callPos == NULL) {
				printf("ACTIONS: '%s AFTER ... CALL <name>' expected, ignored: %s\n", isCheck ? "CHECK" : "ACTION", line);
				continue;
			}
			{
				const char* p = line + (isCheck ? 11 : 12);
				while (*p == ' ' || *p == '\t') p++;
				int n = 0;
				while (p < callPos && p[n] != ' ' && p[n] != '\t' && n < AST_TEXT_LEN) n++;
				memcpy(ruleName, p, n);
				ruleName[n] = '\0';
			}
			lastWord(line, callName, GEN_NAME_LEN);
			idx = ruleIndexByName(ruleName);
			if (idx < 0) {
				printf("ACTIONS: unknown rule '%s' -- %s ignored.\n", ruleName, isCheck ? "CHECK" : "ACTION");
				continue;
			}
			if (isCheck) strcpy_s(ruleCheckCall[idx], sizeof(ruleCheckCall[idx]), callName);
			else strcpy_s(ruleActionCall[idx], sizeof(ruleActionCall[idx]), callName);
		}
		else if (strncmp(line, "ROUTINE C", 9) == 0) {
			lastWord(line, collectName, GEN_NAME_LEN);
			collecting = 1;
			collectLen = 0;
		}
		else if (strncmp(line, "ROUTINE M68K", 12) == 0) {
			lastWord(line, collectName, GEN_NAME_LEN);
			collecting = 2;
			collectLen = 0;
		}
		else {
			printf("ACTIONS: unknown configuration line ignored: %s\n", line);
		}
		}
	}
	// Every ACTION needs at least one of the two routines or it has no effect.
	// This is allowed while only one backend is being developed, but a clear
	// warning is preferable to silently dropping it.
	for (r = 0; r < AST_MAX_RULES; r++) {
		if (ruleActionCall[r][0] == '\0') continue;
		if (routineTextC(ruleActionCall[r]) == NULL && routineText68k(ruleActionCall[r]) == NULL) {
			printf("ACTIONS: action '%s' has neither ROUTINE C nor ROUTINE M68K -- it is never called.\n",
				ruleActionCall[r]);
		}
	}
	for (r = 0; r < AST_MAX_RULES; r++) {
		if (ruleCheckCall[r][0] == '\0') continue;
		if (routineTextC(ruleCheckCall[r]) == NULL && routineText68k(ruleCheckCall[r]) == NULL) {
			printf("ACTIONS: check '%s' has neither ROUTINE C nor ROUTINE M68K -- it is never called.\n",
				ruleCheckCall[r]);
		}
	}
	return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    isWordLiteral
// Description: Check whether a literal is word-like (starts like an identifier and contains only
//              identifier characters); such literals get a word-boundary check in syntactic
//              context.
// Parameter:   const char* s                         literal text
// Return:      int                                   1 for a word-like literal
//-------------------------------------------------------------------------------------------------
static int isWordLiteral(const char* s) {
	int i;
	if (!(isalpha((unsigned char)s[0]) || s[0] == '_' || s[0] == '$')) return 0;
	for (i = 0; s[i]; i++) {
		if (!(isalnum((unsigned char)s[i]) || s[i] == '_' || s[i] == '$')) return 0;
	}
	return 1;
}

//------------------------------------------------------------------------------------------------
// AST validation before emission
//------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
// Function:    nodeNullable
// Description: Decide whether a node can succeed without consuming input. A repetition may only
//              be generated as a simple greedy loop when its body consumes at least one
//              character; otherwise both backends would loop forever. NTS references use the rule
//              results of the fixed-point analysis.
// Parameter:   int id                                node index
//              const int* ruleNullable               nullable flag per rule
// Return:      int                                   1 if the node is nullable
//-------------------------------------------------------------------------------------------------
static int nodeNullable(int id, const int* ruleNullable) {
	AstNode* n = &nodes[id];
	int child;

	switch (n->kind) {
	case AST_SEQ:
		for (child = n->firstChild; child >= 0; child = nodes[child].nextSib) {
			if (!nodeNullable(child, ruleNullable)) return 0;
		}
		return 1;
	case AST_ALT:
		for (child = n->firstChild; child >= 0; child = nodes[child].nextSib) {
			if (nodeNullable(child, ruleNullable)) return 1;
		}
		return 0;
	case AST_OPT:
	case AST_REP:
		return 1;
	case AST_TS:
		return n->text[0] == '\0';
	case AST_RNG:
		return 0;
	case AST_NTS:
		for (child = 0; child < ruleCnt; child++) {
			if (strcmp(rules[child].name, n->text) == 0) return ruleNullable[child];
		}
		return 0; // undefined rules are already reported by parsec.cpp
	}
	return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    validateRepeatProgress
// Description: Reject repetitions whose body is nullable, recursively for a subtree.
// Parameter:   int id                                node index
//              const int* ruleNullable               nullable flag per rule
// Return:      int                                   1 if all repetitions make progress
//-------------------------------------------------------------------------------------------------
static int validateRepeatProgress(int id, const int* ruleNullable) {
	AstNode* n = &nodes[id];
	int child;
	if (n->kind == AST_REP && nodeNullable(n->firstChild, ruleNullable)) {
		printf("CODEGEN: repetition has an empty body -- endless loop prevented.\n");
		return 0;
	}
	for (child = n->firstChild; child >= 0; child = nodes[child].nextSib) {
		if (!validateRepeatProgress(child, ruleNullable)) return 0;
	}
	return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    validateAstForCodegen
// Description: Validate the AST before code generation: an AST must exist, the nullable fixed
//              point is computed, repetitions must make progress and sanitized rule names must
//              not collide.
// Parameter:   none
// Return:      int                                   1 if code generation may proceed
//-------------------------------------------------------------------------------------------------
static int validateAstForCodegen() {
	int ruleNullable[AST_MAX_RULES] = { 0 };
	int changed, r, s;
	char a[GEN_NAME_LEN], b[GEN_NAME_LEN];

	if (ruleCnt == 0 || astOverflow) {
		printf("CODEGEN: no AST available (empty or overflow).\n");
		return 0;
	}

	// Nullability of mutually recursive rules requires a small fixed point.
	do {
		changed = 0;
		for (r = 0; r < ruleCnt; r++) {
			if (!ruleNullable[r] && nodeNullable(rules[r].root, ruleNullable)) {
				ruleNullable[r] = 1;
				changed = 1;
			}
		}
	} while (changed);

	for (r = 0; r < ruleCnt; r++) {
		if (!validateRepeatProgress(rules[r].root, ruleNullable)) {
			printf("         affected: rule '%s'.\n", rules[r].name);
			return 0;
		}
	}

	// Normalize '$' to '_' for both backends. Otherwise a collision could create
	// duplicate C functions or 68k labels and is therefore a hard error.
	for (r = 0; r < ruleCnt; r++) {
		sanitizeName(rules[r].name, a);
		for (s = r + 1; s < ruleCnt; s++) {
			sanitizeName(rules[s].name, b);
			if (strcmp(a, b) == 0) {
				printf("CODEGEN: rules '%s' and '%s' collide as '%s'.\n",
					rules[r].name, rules[s].name, a);
				return 0;
			}
		}
	}
	return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    charComment
// Description: Build a printable representation of a character for generated comments.
// Parameter:   char c                                character
//              char* out                             receives the text
//              int outMax                            size of out
// Return:      void
//-------------------------------------------------------------------------------------------------
static void charComment(char c, char* out, int outMax) {
	if (isprint((unsigned char)c)) {
		snprintf(out, outMax, "'%c'", c);
	}
	else {
		snprintf(out, outMax, "0x%02X", (unsigned char)c);
	}
}

//------------------------------------------------------------------------------------------------
// C backend: semantic counterpart, testable on the host.
//------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
// Function:    emitCString
// Description: Write a C string literal with the necessary escapes. The generated C parser
//              consists of one p_<name>() function per rule returning 1/0; on failure the input
//              pointer p is restored through save points at rule, choice, option and repetition
//              boundaries. main() reads argv[1], prints OK/SEMERR/FAIL and returns 0/1/1.
// Parameter:   FILE* fp                              output file
//              const char* s                         string
// Return:      void
//-------------------------------------------------------------------------------------------------
static void emitCString(FILE* fp, const char* s) {
	fputc('"', fp);
	while (*s) {
		if (*s == '\\' || *s == '"') {
			fputc('\\', fp);
			fputc(*s, fp);
		}
		else if (isprint((unsigned char)*s)) {
			fputc(*s, fp);
		}
		else {
			fprintf(fp, "\\x%02x", (unsigned char)*s);
		}
		s++;
	}
	fputc('"', fp);
}

//-------------------------------------------------------------------------------------------------
// Function:    emitLongerLiteralRejectC
// Description: With the lexer active, apply the longest-match rule to an operator literal in C:
//              fail when a longer literal of the grammar starts at the same position (otherwise
//              "a && &b" could be read as "a & &b").
// Parameter:   FILE* fp                              output file
//              const char* text                      literal text
//              int failLabel                         label to jump to on failure
// Return:      void
//-------------------------------------------------------------------------------------------------
static void emitLongerLiteralRejectC(FILE* fp, const char* text, int failLabel) {
	int i, j; size_t len = strlen(text);
	if (!lexActive || isWordLiteral(text)) return;
	for (i = 0; i < nodeCnt; i++) {
		const char* longer;
		if (nodes[i].kind != AST_TS) continue;
		longer = nodes[i].text;
		if (strlen(longer) <= len || strncmp(longer, text, len) != 0) continue;
		for (j = 0; j < i; j++) if (nodes[j].kind == AST_TS && strcmp(nodes[j].text, longer) == 0) break;
		if (j < i) continue;
		fprintf(fp, "\tif (strncmp(p, "); emitCString(fp, longer);
		fprintf(fp, ", %d) == 0) goto L%d;\t/* Longest-Match */\n", (int)strlen(longer), failLabel);
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    genNodeC
// Description: Generate the C code of one AST node.
// Parameter:   FILE* fp                              output file
//              int id                                node index
//              int failLabel                         label to jump to on failure
//              int lexical                           1 inside a lexical rule (no white-space skipping)
// Return:      void
//-------------------------------------------------------------------------------------------------
static void genNodeC(FILE* fp, int id, int failLabel, int lexical) {
	AstNode* n = &nodes[id];
	int child, l1, l2, lok;

	switch (n->kind) {
	case AST_TS: {
		size_t len = strlen(n->text);
		if (lexActive && !lexical) {
			fprintf(fp, "\tws();\n");
		}
		fprintf(fp, "\tif (strncmp(p, ");
		emitCString(fp, n->text);
		fprintf(fp, ", %d) != 0) goto L%d;\n", (int)len, failLabel);
		if (lexActive && !lexical) emitLongerLiteralRejectC(fp, n->text, failLabel);
		if (lexActive && !lexical && isWordLiteral(n->text)) {
			// Word boundary: "MODULEX" must not be accepted as "MODULE" plus a suffix.
			fprintf(fp, "\tif (idch((unsigned char)p[%d])) goto L%d;\n", (int)len, failLabel);
		}
		fprintf(fp, "\tp += %d;\n", (int)len);
		break;
	}
	case AST_RNG:
		if (lexActive && !lexical) {
			fprintf(fp, "\tws();\n");
		}
		fprintf(fp, "\tif ((unsigned char)*p < 0x%02X || (unsigned char)*p > 0x%02X) goto L%d;\n",
			(unsigned char)n->lo, (unsigned char)n->hi, failLabel);
		fprintf(fp, "\tp++;\n");
		break;
	case AST_NTS: {
		char cName[GEN_NAME_LEN];
		int idx = ruleIndexByName(n->text);
		sanitizeName(n->text, cName);
		// Before entering a TOKEN (lexical rule) from syntactic context, skip
		// whitespace; syntactic subrules handle this themselves.
		if (lexActive && !lexical && idx >= 0 && ruleIsLexical[idx]) {
			fprintf(fp, "\tws();\n");
		}
		fprintf(fp, "\tif (!p_%s()) goto L%d;\n", cName, failLabel);
		break;
	}
	case AST_SEQ:
		for (child = n->firstChild; child >= 0; child = nodes[child].nextSib) {
			genNodeC(fp, child, failLabel, lexical);
		}
		break;
	case AST_ALT: {
		lok = newLabel();
		fprintf(fp, "\tsv[sp] = p; svLog[sp] = actionLogLen; sp++;\n");
		child = n->firstChild;
		while (child >= 0) {
			l1 = newLabel();
			genNodeC(fp, child, l1, lexical);
			fprintf(fp, "\tgoto L%d;\n", lok);
			if (nodes[child].nextSib >= 0) {
				// Try the next alternative: restore both the position and action log
				// to the state before this rejected alternative.
				fprintf(fp, "L%d:\tp = sv[sp-1]; actionLogLen = svLog[sp-1];\n", l1);
			}
			else {
				// Last alternative failed; the choice fails.
				fprintf(fp, "L%d:\tsp--; p = sv[sp]; actionLogLen = svLog[sp]; goto L%d;\n",
					l1, failLabel);
			}
			child = nodes[child].nextSib;
		}
		fprintf(fp, "L%d:\tsp--;\n", lok);
		break;
	}
	case AST_OPT:
		l1 = newLabel();
		l2 = newLabel();
		fprintf(fp, "\tsv[sp] = p; svLog[sp] = actionLogLen; sp++;\n");
		genNodeC(fp, n->firstChild, l1, lexical);
		fprintf(fp, "\tsp--; goto L%d;\n", l2);
		fprintf(fp, "L%d:\tsp--; p = sv[sp]; actionLogLen = svLog[sp];\n", l1);
		fprintf(fp, "L%d:\t;\n", l2);
		break;
	case AST_REP:
		l1 = newLabel();
		l2 = newLabel();
		fprintf(fp, "L%d:\tsv[sp] = p; svLog[sp] = actionLogLen; sp++;\n", l1);
		genNodeC(fp, n->firstChild, l2, lexical);
		fprintf(fp, "\tsp--; goto L%d;\n", l1);
		fprintf(fp, "L%d:\tsp--; p = sv[sp]; actionLogLen = svLog[sp];\n", l2);
		break;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    genParserC
// Description: Generate the complete C parser <base>_p.c: helpers, action routines, one function
//              per rule and main(). With actions, every successful rule records the furthest
//              input position; on FAIL main() reports that position on stderr.
// Parameter:   const char* path                      output file
// Return:      int                                   1 on success
//-------------------------------------------------------------------------------------------------
int genParserC(const char* path) {
	FILE* fp;
	int r, fail;
	char cName[GEN_NAME_LEN];

	if (!validateAstForCodegen()) {
		printf("         %s is not written.\n", path);
		return 0;
	}
	if (!computeLexicalSet()) {
		printf("         %s is not written.\n", path);
		return 0;
	}
	if (fopen_s(&fp, path, "w") != 0) {
		printf("CODEGEN: cannot write '%s'\n", path);
		return 0;
	}
	labelCnt = 0;

	fprintf(fp, "/* Generated by parsec -- do NOT edit by hand.\n");
	fprintf(fp, " * Backtracking parser (recursive descent, ordered choice).\n");
	fprintf(fp, " * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.\n");
	fprintf(fp, " * Usage: %s \"<input>\"  -> prints OK/SEMERR/FAIL, exit 0/1/1.\n", "parser");
	if (lexActive) {
		fprintf(fp, " * LEXER active: white space and comments between symbols are skipped,\n");
		fprintf(fp, " * lexical rules (TOKEN closure) match adjacent characters.\n");
	}
	fprintf(fp, " * Start rule: %s\n */\n", rules[0].name);
	fprintf(fp, "#include <stdio.h>\n#include <string.h>\n");
	/* Bug found and fixed (2026-09-01): main() allocates the input buffer with
	   realloc(), but the declaration was emitted only when ACTIONS were present.
	   Grammars without ACTIONS therefore generated invalid C on modern clang.
	   Do not include stdlib.h: the generated parser is also compiled by the
	   headerless 68k QCC path, so the explicit extern declaration is intentional. */
	fprintf(fp, "extern char* realloc(char*, int);\n");
	fprintf(fp, "#ifdef QCC_BUFFERED_OUTPUT\n#include <stdarg.h>\n#include <stdint.h>\n");
	fprintf(fp, "static char qccOutputBuffer[8192]; static int qccOutputUsed = 0;\n");
	fprintf(fp, "static void qccOutputFlush(void) { if (qccOutputUsed) { fwrite(qccOutputBuffer, 1, qccOutputUsed, stdout); qccOutputUsed = 0; } }\n");
	fprintf(fp, "static void qccOutputChar(int c) { if (qccOutputUsed == 8192) qccOutputFlush(); qccOutputBuffer[qccOutputUsed++] = (char)c; }\n");
	fprintf(fp, "static void qccOutputString(const char* s) { while (*s) qccOutputChar(*s++); }\n");
	fprintf(fp, "static void qccOutputLong(int32_t v) { uint32_t u; char digits[16]; int n = 0; if (v < 0) { qccOutputChar('-'); u = (uint32_t)(-(v + 1)); u++; } else u = (uint32_t)v; do { digits[n++] = (char)('0' + (u %% 10)); u /= 10; } while (u); while (n) qccOutputChar(digits[--n]); }\n");
	fprintf(fp, "static void qccOutputULong(uint32_t u) { char digits[16]; int n = 0; do { digits[n++] = (char)('0' + (u %% 10)); u /= 10; } while (u); while (n) qccOutputChar(digits[--n]); }\n");
	fprintf(fp, "static int qccPrintf(const char* fmt, ...) { va_list ap; va_start(ap, fmt); while (*fmt) { if (*fmt != '%%') { qccOutputChar(*fmt++); continue; } fmt++; if (*fmt == 'l') fmt++; if (*fmt == 's') qccOutputString(va_arg(ap, const char*)); else if (*fmt == 'c') qccOutputChar(va_arg(ap, int)); else if (*fmt == 'd') qccOutputLong((int32_t)va_arg(ap, int)); else if (*fmt == 'u') qccOutputULong((uint32_t)va_arg(ap, unsigned int)); else if (*fmt == '%%') qccOutputChar('%%'); if (*fmt) fmt++; } va_end(ap); return 0; }\n");
	/* The no-op branch is "(void)0" without outer parentheses. QCC's statement
	   grammar accepts only voidCastStmt = "(" "void" ")" expr ";"; valid C
	   such as "((void)0);" is rejected. All QCC_OUTPUT_FLUSH() call sites are
	   standalone block statements, so the outer parentheses add nothing. This
	   keeps the generated parser readable by QCC without post-processing; see
	   Q9-QCC/q9-cpp/tools/bootstrap.sh. */
	/* 2026-09-27: redirect putchar as well -- action code (for example the CALLEXT
	   width list in qcc.lextab) wrote past the buffer with putchar, so those
	   characters appeared before the buffered rest. */
	fprintf(fp, "#define printf qccPrintf\n#undef putchar\n#define putchar(c) qccOutputChar(c)\n#define QCC_OUTPUT_FLUSH() qccOutputFlush()\n#else\n#define QCC_OUTPUT_FLUSH() (void)0\n#endif\n\n");
	fprintf(fp, "static const char* p;\n");
	/* Anchor for user-code position diagnostics (2026-09-01): p advances during
	   parsing while the input start remains fixed. Actions can derive line and
	   column from both; without this anchor diagnostics have no location. */
	fprintf(fp, "static const char* parserInputStart;\n");
	/* Span of the action currently being replayed. Helpers without their own
	   span can use it for diagnostics; p already points at input end then. */
	fprintf(fp, "static const char* parserActionAt;\n");
	fprintf(fp, "static int actionLogLen = 0;\t/* see the ACTION routines below */\n");
	if (routinesCCnt > 0) {
		// 2026-08-11: count ACTION routine errors. Without this, a generated
		// parser reported semantic errors on stderr but returned 0 and printed
		// "OK", allowing a build chain to consume incorrect code. Declare it
		// only when actions exist so action-free grammars remain byte-identical.
		fprintf(fp, "static int actionErrors = 0;\t/* incremented by ACTION routines; != 0 => exit status 1 */\n");
		/* 2026-12-04: a bare "FAIL" gave no hint where the input was rejected.
		   Every successful rule now records how far it got; on FAIL the parser
		   reports that position. Like actionErrors, only grammars with actions
		   get it, so action-free grammars stay byte-identical. */
		fprintf(fp, "static const char* parserFarthest;\t/* furthest end of a successful rule */\n");
	}
	fprintf(fp, "\n");
	if (lexActive) {
		fprintf(fp, "static int idch(int c) {\n");
		fprintf(fp, "\treturn (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z')\n");
		fprintf(fp, "\t    || (c >= 'a' && c <= 'z') || c == '_' || c == '$';\n}\n\n");
		fprintf(fp, "static const char wsSet[] = ");
		emitCString(fp, lexWs);
		fprintf(fp, ";\n");
		fprintf(fp, "static void ws(void) {\n\tfor (;;) {\n");
		/* Accept qcpp -lines markers; sourceLocAt() reads their locations during replay. */
		fprintf(fp, R"Q9SRC(		if (strncmp(p, "#line ", 6) == 0) { while (*p && *p != '\n') p++; if (*p) p++; continue; }
)Q9SRC");
		fprintf(fp, "\t\tif (*p && strchr(wsSet, *p)) { p++; continue; }\n");
		for (r = 0; r < lexLineCommentCnt; r++) {
			fprintf(fp, "\t\tif (strncmp(p, ");
			emitCString(fp, lexLineComment[r]);
			fprintf(fp, ", %d) == 0) { while (*p && *p != '\\n') p++; continue; }\n", lexLineCommentLen[r]);
		}
		for (r = 0; r < lexBlockCnt; r++) {
			if (lexBlockNested[r]) {
				// Nested (Oberon/Modula-2): track depth and check the closing sequence
				// before the opening sequence, which matters for overlaps such as "(*"/"*)".
				// An unterminated comment runs to end of input.
				fprintf(fp, "\t\tif (strncmp(p, ");
				emitCString(fp, lexBlockOn[r]);
				fprintf(fp, ", %d) == 0) {\n", lexBlockOnLen[r]);
				fprintf(fp, "\t\t\tint depth = 1; p += %d;\n", lexBlockOnLen[r]);
				fprintf(fp, "\t\t\twhile (*p && depth > 0) {\n");
				fprintf(fp, "\t\t\t\tif (strncmp(p, ");
				emitCString(fp, lexBlockOff[r]);
				fprintf(fp, ", %d) == 0) { depth--; p += %d; }\n", lexBlockOffLen[r], lexBlockOffLen[r]);
				fprintf(fp, "\t\t\t\telse if (strncmp(p, ");
				emitCString(fp, lexBlockOn[r]);
				fprintf(fp, ", %d) == 0) { depth++; p += %d; }\n", lexBlockOnLen[r], lexBlockOnLen[r]);
				fprintf(fp, "\t\t\t\telse p++;\n");
				fprintf(fp, "\t\t\t}\n\t\t\tcontinue;\n\t\t}\n");
			}
			else {
				// Not nested; an unterminated comment runs to end of input.
				fprintf(fp, "\t\tif (strncmp(p, ");
				emitCString(fp, lexBlockOn[r]);
				fprintf(fp, ", %d) == 0) { p += %d; while (*p && strncmp(p, ",
					lexBlockOnLen[r], lexBlockOnLen[r]);
				emitCString(fp, lexBlockOff[r]);
				fprintf(fp, ", %d) != 0) p++; if (*p) p += %d; continue; }\n",
					lexBlockOffLen[r], lexBlockOffLen[r]);
			}
		}
		fprintf(fp, "\t\treturn;\n\t}\n}\n\n");
	}
	if (routinesCCnt > 0) {
		// Actions are not executed immediately after rule success. They are logged
		// by actionLogPush and replayed only after complete success. Backtracking
		// may later reject an apparently successful rule; svLog[] therefore rolls
		// actionLogLen back alongside the position stack at alternative, option,
		// repetition and whole-rule failure boundaries. See PARSEC_ARCHITECTURE.md section 5.3.
		/* 2026-07-25: ACTION_LOG_MAX used to be 4096; excess actions were silently
		   discarded, producing an apparently successful but incomplete parse. This
		   was found with larger QCC programs and fixed using the same growth pattern
		   other previously silent buffer limits (parsec.cpp USER_CODE_LEN and the
		   68k backend MAX_ARRAY_LEN): increase the limit generously and fail loudly
		   instead of discarding data silently. */
		/* Host-side generated parsers need room for the full Tiny-C source;
		   the compact self-hosted variant uses a smaller limit in
		   src-qcc/codegen.tc. */
		fprintf(fp, "extern void exit(int);\n");
		/* realloc is declared at the top now; omit it here to avoid duplicating
		   the declaration in generated C. */
		/* Function pointers in a dynamically allocated record are not reliable
		   on the self-hosted 68k path.  Keep a stable routine ID instead and
		   dispatch directly after parsing has completed. */
		fprintf(fp, "typedef struct { int id; const char* start; const char* end; } ActionLogEntry;\n");
		fprintf(fp, R"Q9SRC(static int sourceLocAt(const char* at, int* lineOut, char* fileOut, int fileCap) { const char* q = parserInputStart; int line = 1, marked = 0; fileOut[0] = 0; while (q < at && *q) { if ((q == parserInputStart || q[-1] == '\n') && strncmp(q, "#line ", 6) == 0) { int n = 0; q += 6; while (*q == ' ' || *q == '\t') q++; while (*q >= '0' && *q <= '9') { if (n < 214748364) n = n * 10 + (*q - '0'); q++; } while (*q == ' ' || *q == '\t') q++; if (*q == '"') { int k = 0; q++; while (*q && *q != '"' && *q != '\n') { char c = *q++; if (c == '\\' && *q) c = *q++; if (k + 1 < fileCap) fileOut[k++] = c; } fileOut[k] = 0; if (*q == '"') q++; marked = 1; } while (*q && *q != '\n') q++; if (*q) q++; if (n > 0) line = n; continue; } if (*q++ == '\n') line++; } *lineOut = line; return marked; }
)Q9SRC");
		/* Syntax error report: the furthest point any rule reached, after
		   whitespace and comments, is where the input stopped matching. */
		fprintf(fp, "#define SYNTAX_EXCERPT_MAX %d\n", SYNTAX_EXCERPT_MAX);
		fprintf(fp, "static void syntaxErrorReport(const char* name) {\n");
		fprintf(fp, "\tint line, k; char file[512];\n");
		fprintf(fp, "\tp = parserFarthest;\n");
		if (lexActive) fprintf(fp, "\tws();\n");
		fprintf(fp, R"Q9SRC(	if (sourceLocAt(p, &line, file, sizeof(file))) fprintf(stderr, "%%s:%%d: syntax error", file, line);
	else fprintf(stderr, "%%s:%%d: syntax error", name, line);
	if (*p == '\0') { fprintf(stderr, " at end of input\n"); return; }
	fprintf(stderr, " near '");
	for (k = 0; k < SYNTAX_EXCERPT_MAX && p[k] != '\0' && p[k] != '\n'; k++) fprintf(stderr, "%%c", p[k]);
	fprintf(stderr, "'\n");
}
)Q9SRC");
		fprintf(fp, "static ActionLogEntry* actionLog;\nstatic int actionLogCap;\n");
		fprintf(fp, "static void actionLogDispatch(int id, const char* start, const char* end);\n");
		fprintf(fp, "static void actionLogPush(int id, const char* start, const char* end) {\n");
		fprintf(fp, "\tif (actionLogLen == actionLogCap) { int n = actionLogCap ? actionLogCap * 2 : 1024; ActionLogEntry* q = (ActionLogEntry*)realloc((char*)actionLog, n * sizeof(ActionLogEntry)); if (!q) { fprintf(stderr, \"qcc: out of memory for the action log\\n\"); exit(1); } actionLog = q; actionLogCap = n; }\n");
		fprintf(fp, "\tactionLog[actionLogLen].id = id;\n");
		fprintf(fp, "\tactionLog[actionLogLen].start = start;\n");
		fprintf(fp, "\tactionLog[actionLogLen].end = end;\n");
		fprintf(fp, "\tactionLogLen++;\n}\n");
		fprintf(fp, "static void actionLogReplay(void) {\n");
		fprintf(fp, R"Q9SRC(	int i, line, j; char file[512]; int marked;
	for (i = 0; i < actionLogLen; i++) { marked = sourceLocAt(actionLog[i].start, &line, file, sizeof(file)); if (marked) { printf(";@Q9SRC %%d ", line); for (j = 0; file[j]; j++) printf("%%02x", (unsigned char)file[j]); printf("\n"); } actionLogDispatch(actionLog[i].id, actionLog[i].start, actionLog[i].end); }
}

)Q9SRC");
		fprintf(fp, "/* ACTION routines from [USER-CODE] (copied verbatim) */\n");
		for (r = 0; r < routinesCCnt; r++) {
			fprintf(fp, "%s\n", routinesC[r].text);
		}
		fprintf(fp, "static void actionLogDispatch(int id, const char* start, const char* end) {\n\tparserActionAt = start;\n");
		for (r = 0; r < ruleCnt; r++)
			if (ruleActionCall[r][0] != '\0' && routineTextC(ruleActionCall[r]) != NULL)
				fprintf(fp, "\tif (id == %d) { %s(start, end); return; }\n", r, ruleActionCall[r]);
		fprintf(fp, "\tactionErrors++;\n}\n\n");
	}
	for (r = 0; r < ruleCnt; r++) {
		sanitizeName(rules[r].name, cName);
		fprintf(fp, "static int p_%s(void);\n", cName);
	}
	fprintf(fp, "\n");
	for (r = 0; r < ruleCnt; r++) {
		sanitizeName(rules[r].name, cName);
		fail = newLabel();
		fprintf(fp, "/* %s%s */\n", rules[r].name, ruleIsLexical[r] ? " (lexical)" : "");
		fprintf(fp, "static int p_%s(void) {\n", cName);
		fprintf(fp, "\tconst char* sv[64]; int svLog[64]; int sp;\n");
		fprintf(fp, "\tconst char* entry; int entryLog;\n");
		if (lexActive && !ruleIsLexical[r]) {
			// Capture entry only AFTER optional leading ws(); otherwise whitespace or
			// comments would be included in the action's start/end span. ws() is
			// idempotent, so this extra call is semantically a no-op but fixes spans.
			fprintf(fp, "\tws();\n");
		}
		fprintf(fp, "\tsp = 0; entry = p; entryLog = actionLogLen;\n");
		fprintf(fp, "\t(void)sv; (void)svLog; (void)sp; (void)entryLog;\n");
		genNodeC(fp, rules[r].root, fail, ruleIsLexical[r]);
		if (ruleCheckCall[r][0] != '\0' && routineTextC(ruleCheckCall[r]) != NULL) {
			fprintf(fp, "\tif (!%s(entry, p)) goto L%d;\t/* CHECK AFTER %s */\n",
				ruleCheckCall[r], fail, rules[r].name);
		}
		if (ruleActionCall[r][0] != '\0' && routineTextC(ruleActionCall[r]) != NULL) {
			fprintf(fp, "\tactionLogPush(%d, entry, p);\t/* ACTION AFTER %s */\n",
				r, rules[r].name);
		}
		if (routinesCCnt > 0) fprintf(fp, "\tif (p > parserFarthest) parserFarthest = p;\n");
		fprintf(fp, "\treturn 1;\n");
		fprintf(fp, "L%d:\tp = entry; actionLogLen = entryLog;\n", fail);
		fprintf(fp, "\treturn 0;\n}\n\n");
	}
	sanitizeName(rules[0].name, cName);
	/* The input buffer starts at 512 KB and doubles while the file is not read completely
	   (2026-12-08). A fixed 512 KB cut the input without a message: the self-translation of
	   qcir (588 KB after preprocessing) ended with "syntax error at end of input" in the
	   middle of the file. */
	fprintf(fp, "#define INPUT_FILE_CHUNK 524288\n");
	fprintf(fp, "static char* inputFileBuf;\n\n");
	/* `char**` avoids the parameter-array spelling in the self-hosting
	   frontend; it has the same ABI as `char* argv[]`. */
	fprintf(fp, "int main(int argc, char** argv) {\n");
	fprintf(fp, "\tFILE* inputFile; size_t inputLen; size_t inputCap; size_t inputGot; char* inputGrow;\n");
	fprintf(fp, "\tif (argc < 2) { fprintf(stderr, \"usage: %%s <input>\\n\", argv[0]); return 2; }\n");
	/* `*argv[1]` is equivalent to argv[1][0], but keeps the generated
	   bootstrap driver within QCC's single-level pointer-index subset. */
	fprintf(fp, "\tif (*argv[1] == '@') {\n");
	fprintf(fp, "\t\tinputFile = fopen(argv[1] + 1, ");
	fputc(34, fp);
	fprintf(fp, "r");
	fputc(34, fp);
	fprintf(fp, ");\n");
	fprintf(fp, "\t\tif (!inputFile) { fprintf(stderr, ");
	fputc(34, fp);
	fprintf(fp, "can't open %%s\\n");
	fputc(34, fp);
	fprintf(fp, ", argv[1] + 1); return 2; }\n");
	fprintf(fp, "\t\tinputCap = INPUT_FILE_CHUNK;\n");
	fprintf(fp, "\t\tinputFileBuf = realloc(0, inputCap);\n");
	fprintf(fp, "\t\tif (!inputFileBuf) { fclose(inputFile); fprintf(stderr, \"out of memory\\n\"); return 2; }\n");
	fprintf(fp, "\t\tinputLen = 0;\n");
	fprintf(fp, "\t\tfor (;;) {\n");
	fprintf(fp, "\t\t\tinputGot = fread(inputFileBuf + inputLen, 1, inputCap - 1 - inputLen, inputFile);\n");
	fprintf(fp, "\t\t\tinputLen = inputLen + inputGot;\n");
	fprintf(fp, "\t\t\tif (inputLen < inputCap - 1) break;\n");
	fprintf(fp, "\t\t\tinputGrow = realloc(inputFileBuf, inputCap * 2);\n");
	fprintf(fp, "\t\t\tif (!inputGrow) { fclose(inputFile); fprintf(stderr, \"out of memory\\n\"); return 2; }\n");
	fprintf(fp, "\t\t\tinputFileBuf = inputGrow; inputCap = inputCap * 2;\n");
	fprintf(fp, "\t\t}\n");
	fprintf(fp, "\t\tfclose(inputFile); inputFileBuf[inputLen] = '\\0'; p = inputFileBuf;\n");
	fprintf(fp, "\t} else p = argv[1];\n");
	/* Both branches above set p; one assignment here covers both file and
	   command-line input cases. */
	fprintf(fp, "\tparserInputStart = p;\n");
	if (routinesCCnt > 0) fprintf(fp, "\tparserFarthest = p;\n");
	// Replay actions only AFTER complete input success; only then can no logged
	// action belong to a rejected backtracking path. An action error makes the
	// run fail even when the grammar recognized the complete input.
	//
	// The result marker is SEMERR, not FAIL. FAIL means grammar rejection and
	// is prefix-stable for bootstrap measurements; semantic errors in a prefix
	// are normal because later definitions may be absent. Keep the three cases
	// distinct: OK / SEMERR / FAIL, with return values 0 / 1 / 1.
	//
	// The marker is deliberately SEMERR rather than SEMFAIL: the latter contains
	// "FAIL", which confused substring-based callers such as bootstrap_survey.py.
	// The three result markers are now pairwise substring-distinct.
	const char* afterParse = routinesCCnt > 0
		? " actionLogReplay(); if (actionErrors != 0) { printf(\"SEMERR\\n\"); QCC_OUTPUT_FLUSH(); return 1; }"
		: "";
	if (lexActive) {
		fprintf(fp, "\tif (p_%s()) { ws(); if (*p == '\\0') {%s printf(\"OK\\n\"); QCC_OUTPUT_FLUSH(); return 0; } }\n",
			cName, afterParse);
	}
	else {
		fprintf(fp, "\tif (p_%s() && *p == '\\0') {%s printf(\"OK\\n\"); QCC_OUTPUT_FLUSH(); return 0; }\n",
			cName, afterParse);
	}
	if (routinesCCnt > 0)
		fprintf(fp, "\tif (*argv[1] == '@') syntaxErrorReport(argv[1] + 1); else syntaxErrorReport(\"input\");\n");
	fprintf(fp, "\tprintf(\"FAIL\\n\"); QCC_OUTPUT_FLUSH();\n\treturn 1;\n}\n");
	fclose(fp);
	return 1;
}

//------------------------------------------------------------------------------------------------
// 68k backend (Motorola syntax, vasm-compatible; no assembler directives needed)
//------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
// Function:    emitConsume68k
// Description: Emit the 68k code that consumes len characters (a0 += len). Literal comparisons
//              use offsets and consume a terminal in one step; the NUL at the end of input makes
//              every comparison fail naturally.
// Parameter:   FILE* fp                              output file
//              int len                               number of characters
// Return:      void
//-------------------------------------------------------------------------------------------------
static void emitConsume68k(FILE* fp, int len) {
	if (len == 0) {
		return;			// Empty literal "" always matches and consumes nothing.
	}
	if (len <= 8) {
		fprintf(fp, "\taddq.l\t#%d,a0\n", len);
	}
	else {
		fprintf(fp, "\tlea\t%d(a0),a0\n", len);
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    emitLongerLiteralReject68k
// Description: 68k counterpart of emitLongerLiteralRejectC: fail when a longer operator literal
//              matches at the same position.
// Parameter:   FILE* fp                              output file
//              const char* text                      literal text
//              int failLabel                         label to jump to on failure
// Return:      void
//-------------------------------------------------------------------------------------------------
static void emitLongerLiteralReject68k(FILE* fp, const char* text, int failLabel) {
	int i, j, k, skip; size_t len = strlen(text);
	char cc[16];
	if (!lexActive || isWordLiteral(text)) return;
	for (i = 0; i < nodeCnt; i++) {
		const char* longer;
		if (nodes[i].kind != AST_TS) continue;
		longer = nodes[i].text;
		if (strlen(longer) <= len || strncmp(longer, text, len) != 0) continue;
		for (j = 0; j < i; j++) if (nodes[j].kind == AST_TS && strcmp(nodes[j].text, longer) == 0) break;
		if (j < i) continue;
		skip = newLabel();
		for (k = (int)len; longer[k]; k++) {
			charComment(longer[k], cc, sizeof(cc));
			fprintf(fp, "\tcmpi.b\t#$%02X,%d(a0)\t; Longest-Match %s\n", (unsigned char)longer[k], k, cc);
			fprintf(fp, "\tbne\tL%d\n", skip);
		}
		fprintf(fp, "\tbra\tL%d\t; reject shorter operator token\nL%d:\n", failLabel, skip);
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    genNode68k
// Description: Generate the 68k code of one AST node. d0.b returns 1 for success and 0 for
//              failure (a0 unchanged on failure); d1 is a scratch register; save points use the
//              stack.
// Parameter:   FILE* fp                              output file
//              int id                                node index
//              int failLabel                         label to jump to on failure
//              int lexical                           1 inside a lexical rule
// Return:      void
//-------------------------------------------------------------------------------------------------
static void genNode68k(FILE* fp, int id, int failLabel, int lexical) {
	AstNode* n = &nodes[id];
	int child, l1, l2, lok, i;
	char cc[16], cc2[16];

	switch (n->kind) {
	case AST_TS: {
		int len = (int)strlen(n->text);
		if (lexActive && !lexical) {
			fprintf(fp, "\tbsr\tws\n");
		}
		for (i = 0; i < len; i++) {
			charComment(n->text[i], cc, sizeof(cc));
			if (i == 0) {
				fprintf(fp, "\tcmpi.b\t#$%02X,(a0)\t; %s\n", (unsigned char)n->text[i], cc);
			}
			else {
				fprintf(fp, "\tcmpi.b\t#$%02X,%d(a0)\t; %s\n", (unsigned char)n->text[i], i, cc);
			}
			fprintf(fp, "\tbne\tL%d\n", failLabel);
		}
		if (lexActive && !lexical) emitLongerLiteralReject68k(fp, n->text, failLabel);
		if (lexActive && !lexical && isWordLiteral(n->text)) {
			// Word boundary: the following character must not be an identifier character.
			fprintf(fp, "\tmove.b\t%d(a0),d1\n", len);
			fprintf(fp, "\tbsr\tidch\n");
			fprintf(fp, "\ttst.b\td0\n");
			fprintf(fp, "\tbne\tL%d\t; word boundary violated\n", failLabel);
		}
		emitConsume68k(fp, len);
		break;
	}
	case AST_RNG:
		charComment(n->lo, cc, sizeof(cc));
		charComment(n->hi, cc2, sizeof(cc2));
		if (lexActive && !lexical) {
			fprintf(fp, "\tbsr\tws\n");
		}
		fprintf(fp, "\tmove.b\t(a0),d1\n");
		fprintf(fp, "\tcmpi.b\t#$%02X,d1\t; %s\n", (unsigned char)n->lo, cc);
		fprintf(fp, "\tblo\tL%d\n", failLabel);
		fprintf(fp, "\tcmpi.b\t#$%02X,d1\t; %s\n", (unsigned char)n->hi, cc2);
		fprintf(fp, "\tbhi\tL%d\n", failLabel);
		fprintf(fp, "\taddq.l\t#1,a0\n");
		break;
	case AST_NTS: {
		char aName[GEN_NAME_LEN];
		int idx = ruleIndexByName(n->text);
		sanitizeName(n->text, aName);
		if (lexActive && !lexical && idx >= 0 && ruleIsLexical[idx]) {
			fprintf(fp, "\tbsr\tws\n");
		}
		fprintf(fp, "\tbsr\tp_%s\n", aName);
		fprintf(fp, "\ttst.b\td0\n");
		fprintf(fp, "\tbeq\tL%d\n", failLabel);
		break;
	}
	case AST_SEQ:
		for (child = n->firstChild; child >= 0; child = nodes[child].nextSib) {
			genNode68k(fp, child, failLabel, lexical);
		}
		break;
	case AST_ALT: {
		lok = newLabel();
		fprintf(fp, "\tmove.l\ta0,-(a7)\t; backtrack point of choice\n");
		child = n->firstChild;
		while (child >= 0) {
			l1 = newLabel();
			genNode68k(fp, child, l1, lexical);
			fprintf(fp, "\tbra\tL%d\n", lok);
			if (nodes[child].nextSib >= 0) {
				fprintf(fp, "L%d:\tmove.l\t(a7),a0\t; next alternative\n", l1);
			}
			else {
				fprintf(fp, "L%d:\tmove.l\t(a7)+,a0\t; choice failed\n", l1);
				fprintf(fp, "\tbra\tL%d\n", failLabel);
			}
			child = nodes[child].nextSib;
		}
		fprintf(fp, "L%d:\taddq.l\t#4,a7\n", lok);
		break;
	}
	case AST_OPT:
		l1 = newLabel();
		l2 = newLabel();
		fprintf(fp, "\tmove.l\ta0,-(a7)\t; reset point option\n");
		genNode68k(fp, n->firstChild, l1, lexical);
		fprintf(fp, "\taddq.l\t#4,a7\n");
		fprintf(fp, "\tbra\tL%d\n", l2);
		fprintf(fp, "L%d:\tmove.l\t(a7)+,a0\t; option skipped\n", l1);
		fprintf(fp, "L%d:\n", l2);
		break;
	case AST_REP:
		l1 = newLabel();
		l2 = newLabel();
		fprintf(fp, "L%d:\tmove.l\ta0,-(a7)\t; reset point repetition\n", l1);
		genNode68k(fp, n->firstChild, l2, lexical);
		fprintf(fp, "\taddq.l\t#4,a7\n");
		fprintf(fp, "\tbra\tL%d\n", l1);
		fprintf(fp, "L%d:\tmove.l\t(a7)+,a0\t; repetition finished\n", l2);
		break;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    emitLexHelpers68k
// Description: Emit the LEXER-mode runtime helpers: ws skips white space and configured comments
//              (clobbers d1, preserves d0); idch tests d1 for an identifier character (d0.b =
//              1/0).
// Parameter:   FILE* fp                              output file
//              const char* cs                        comment prefix of the output format
// Return:      void
//-------------------------------------------------------------------------------------------------
static void emitLexHelpers68k(FILE* fp, const char* cs) {
	int lTop = newLabel();		// ws: loop head
	int lSkip = newLabel();		// ws: skip one character
	int lRet = newLabel();		// ws: done
	int lCmtShared = newLabel();	// ws: shared body "skip to line end" for ALL line markers
	int lLCentry[LEX_MARKERS_MAX];		// ws: entry label for each line-comment marker
	int lBCentry[LEX_MARKERS_MAX];		// ws: entry label for each block-comment marker
	int lYes = newLabel();		// idch: yes
	int lNo1 = newLabel();
	int lNo2 = newLabel();
	int lNo3 = newLabel();
	int i, j;
	char cc[16];

	for (j = 0; j < lexLineCommentCnt; j++) lLCentry[j] = newLabel();
	for (j = 0; j < lexBlockCnt; j++) lBCentry[j] = newLabel();

	fprintf(fp, "%s---------------------------------------------------------------------------\n", cs);
	fprintf(fp, "%s ws -- skip white space and comments (destroys d1%s)\n", cs,
		lexAnyBlockNested() ? "/d2" : "");
	fprintf(fp, "ws:\n");
	fprintf(fp, "L%d:\tmove.b\t(a0),d1\n", lTop);
	fprintf(fp, "\tbeq\tL%d\t; end of input\n", lRet);
	for (i = 0; i < lexWsLen; i++) {
		charComment(lexWs[i], cc, sizeof(cc));
		fprintf(fp, "\tcmpi.b\t#$%02X,d1\t; %s\n", (unsigned char)lexWs[i], cc);
		fprintf(fp, "\tbeq\tL%d\n", lSkip);
	}
	// Try line-comment markers in order. A mismatch falls through to the next
	// marker (or the first block marker / lRet after the final line marker).
	// A full match always branches explicitly to lCmtShared.
	for (j = 0; j < lexLineCommentCnt; j++) {
		int failTo = (j + 1 < lexLineCommentCnt) ? lLCentry[j + 1]
			: (lexBlockCnt > 0 ? lBCentry[0] : lRet);
		fprintf(fp, "L%d:\n", lLCentry[j]);
		for (i = 0; i < lexLineCommentLen[j]; i++) {
			charComment(lexLineComment[j][i], cc, sizeof(cc));
			if (i == 0) {
				fprintf(fp, "\tcmpi.b\t#$%02X,(a0)\t; %s\n", (unsigned char)lexLineComment[j][i], cc);
			}
			else {
				fprintf(fp, "\tcmpi.b\t#$%02X,%d(a0)\t; %s\n", (unsigned char)lexLineComment[j][i], i, cc);
			}
			fprintf(fp, "\tbne\tL%d\n", failTo);
		}
		fprintf(fp, "\tbra\tL%d\n", lCmtShared);
	}
	if (lexLineCommentCnt > 0) {
		fprintf(fp, "L%d:\tmove.b\t(a0),d1\t; comment up to the line end\n", lCmtShared);
		fprintf(fp, "\tbeq\tL%d\n", lRet);
		fprintf(fp, "\tcmpi.b\t#$0A,d1\t; LF\n");
		fprintf(fp, "\tbeq\tL%d\n", lTop);
		fprintf(fp, "\taddq.l\t#1,a0\n");
		fprintf(fp, "\tbra\tL%d\n", lCmtShared);
	}
	// Try block-comment markers in order. Each marker has its own closing
	// sequence and inner loop, so the bodies cannot share one common loop.
	for (j = 0; j < lexBlockCnt; j++) {
		int failTo = (j + 1 < lexBlockCnt) ? lBCentry[j + 1] : lRet;
		int lBk = newLabel();
		int lBk1 = newLabel();
		int lBkOpen = lexBlockNested[j] ? newLabel() : -1;

		fprintf(fp, "L%d:\n", lBCentry[j]);
		for (i = 0; i < lexBlockOnLen[j]; i++) {
			charComment(lexBlockOn[j][i], cc, sizeof(cc));
			if (i == 0) {
				fprintf(fp, "\tcmpi.b\t#$%02X,(a0)\t; %s\n", (unsigned char)lexBlockOn[j][i], cc);
			}
			else {
				fprintf(fp, "\tcmpi.b\t#$%02X,%d(a0)\t; %s\n", (unsigned char)lexBlockOn[j][i], i, cc);
			}
			fprintf(fp, "\tbne\tL%d\n", failTo);
		}
		emitConsume68k(fp, lexBlockOnLen[j]);
		if (lexBlockNested[j]) {
			fprintf(fp, "\tmoveq\t#1,d2\t; nesting depth\n");
		}
		fprintf(fp, "L%d:\tmove.b\t(a0),d1\t; inside the block comment\n", lBk);
		fprintf(fp, "\tbeq\tL%d\t; unterminated: end of input\n", lRet);
		for (i = 0; i < lexBlockOffLen[j]; i++) {
			charComment(lexBlockOff[j][i], cc, sizeof(cc));
			if (i == 0) {
				fprintf(fp, "\tcmpi.b\t#$%02X,(a0)\t; %s\n", (unsigned char)lexBlockOff[j][i], cc);
			}
			else {
				fprintf(fp, "\tcmpi.b\t#$%02X,%d(a0)\t; %s\n", (unsigned char)lexBlockOff[j][i], i, cc);
			}
			fprintf(fp, "\tbne\tL%d\n", lexBlockNested[j] ? lBkOpen : lBk1);
		}
		emitConsume68k(fp, lexBlockOffLen[j]);
		if (lexBlockNested[j]) {
			fprintf(fp, "\tsubq.l\t#1,d2\n");
			fprintf(fp, "\tbeq\tL%d\t; depth 0: comment ends, continue skipping\n", lTop);
			fprintf(fp, "\tbra\tL%d\n", lBk);
			fprintf(fp, "L%d:\n", lBkOpen);
			for (i = 0; i < lexBlockOnLen[j]; i++) {
				charComment(lexBlockOn[j][i], cc, sizeof(cc));
				if (i == 0) {
					fprintf(fp, "\tcmpi.b\t#$%02X,(a0)\t; %s\n", (unsigned char)lexBlockOn[j][i], cc);
				}
				else {
					fprintf(fp, "\tcmpi.b\t#$%02X,%d(a0)\t; %s\n", (unsigned char)lexBlockOn[j][i], i, cc);
				}
				fprintf(fp, "\tbne\tL%d\n", lBk1);
			}
			emitConsume68k(fp, lexBlockOnLen[j]);
			fprintf(fp, "\taddq.l\t#1,d2\t; nested deeper\n");
			fprintf(fp, "\tbra\tL%d\n", lBk);
		}
		else {
			fprintf(fp, "\tbra\tL%d\t; comment ends, continue skipping\n", lTop);
		}
		fprintf(fp, "L%d:\taddq.l\t#1,a0\n", lBk1);
		fprintf(fp, "\tbra\tL%d\n", lBk);
	}
	if (lexLineCommentCnt == 0 && lexBlockCnt == 0) {
		fprintf(fp, "\tbra\tL%d\n", lRet);
	}
	fprintf(fp, "L%d:\taddq.l\t#1,a0\n", lSkip);
	fprintf(fp, "\tbra\tL%d\n", lTop);
	fprintf(fp, "L%d:\trts\n\n", lRet);

	fprintf(fp, "%s---------------------------------------------------------------------------\n", cs);
	fprintf(fp, "%s idch -- d1 identifier character? d0.b = 1/0\n", cs);
	fprintf(fp, "idch:\n");
	fprintf(fp, "\tcmpi.b\t#$30,d1\t; '0'\n");
	fprintf(fp, "\tblo\tL%d\n", lNo1);
	fprintf(fp, "\tcmpi.b\t#$39,d1\t; '9'\n");
	fprintf(fp, "\tbls\tL%d\n", lYes);
	fprintf(fp, "L%d:\tcmpi.b\t#$41,d1\t; 'A'\n", lNo1);
	fprintf(fp, "\tblo\tL%d\n", lNo2);
	fprintf(fp, "\tcmpi.b\t#$5A,d1\t; 'Z'\n");
	fprintf(fp, "\tbls\tL%d\n", lYes);
	fprintf(fp, "L%d:\tcmpi.b\t#$61,d1\t; 'a'\n", lNo2);
	fprintf(fp, "\tblo\tL%d\n", lNo3);
	fprintf(fp, "\tcmpi.b\t#$7A,d1\t; 'z'\n");
	fprintf(fp, "\tbls\tL%d\n", lYes);
	fprintf(fp, "L%d:\tcmpi.b\t#$5F,d1\t; '_'\n", lNo3);
	fprintf(fp, "\tbeq\tL%d\n", lYes);
	fprintf(fp, "\tcmpi.b\t#$24,d1\t; '$'\n");
	fprintf(fp, "\tbeq\tL%d\n", lYes);
	fprintf(fp, "\tmoveq\t#0,d0\n");
	fprintf(fp, "\trts\n");
	fprintf(fp, "L%d:\tmoveq\t#1,d0\n", lYes);
	fprintf(fp, "\trts\n\n");
}

//-------------------------------------------------------------------------------------------------
// Function:    genParser68kTo
// Description: Shared core of both 68k output formats. native=0 writes plain Motorola syntax (labels
//              only, assembler-neutral); native=1 writes the native psect format with '*' comment
//              lines and a nam/psect/ends frame around the same code body.
// Parameter:   const char* path                      output file
//              int native                            1 for the native psect format
//              const char* baseName                  base name for the psect name
// Return:      int                                   1 on success
//-------------------------------------------------------------------------------------------------
static int genParser68kTo(const char* path, int native, const char* baseName) {
	FILE* fp;
	int r, fail;
	char aName[GEN_NAME_LEN];
	char psectName[GEN_NAME_LEN + 4];
	const char* cs = native ? "*" : ";";		// prefix of full comment lines

	if (!validateAstForCodegen()) {
		printf("         %s is not written.\n", path);
		return 0;
	}
	if (!computeLexicalSet()) {
		printf("         %s is not written.\n", path);
		return 0;
	}
	if (fopen_s(&fp, path, "w") != 0) {
		printf("CODEGEN: cannot write '%s'\n", path);
		return 0;
	}
	labelCnt = 0;

	if (native) {
		if (cgenPsect[0] != '\0') {
			strcpy_s(psectName, sizeof(psectName), cgenPsect);
		}
		else {
			sanitizeName((baseName != NULL) ? baseName : "parser", psectName);
			strcat_s(psectName, sizeof(psectName), "_p");
		}
	}

	fprintf(fp, "%s---------------------------------------------------------------------------\n", cs);
	fprintf(fp, "%s Generated by parsec -- do NOT edit by hand.\n", cs);
	fprintf(fp, "%s Backtracking parser (recursive descent, ordered choice), 68k/Motorola.\n", cs);
	fprintf(fp, "%s\n", cs);
	fprintf(fp, "%s Call:    a0 = ^input (NUL-terminated)\n", cs);
	fprintf(fp, "%s          bsr parse\n", cs);
	fprintf(fp, "%s Return:  d0.b = 1 success (a0 behind the recognized text), 0 failure\n", cs);
	fprintf(fp, "%s          (on failure a0 is unchanged). d1%s is destroyed.\n", cs,
		lexAnyBlockNested() ? "/d2" : "");
	fprintf(fp, "%s Complete recognition: after success check (a0) = 0 (end of input).\n", cs);
	if (lexActive) {
		fprintf(fp, "%s LEXER active: after success parse also skips trailing white space;\n", cs);
		fprintf(fp, "%s lexical rules (TOKEN closure) match adjacent characters.\n", cs);
	}
	fprintf(fp, "%s Start rule: %s\n", cs, rules[0].name);
	fprintf(fp, "%s---------------------------------------------------------------------------\n\n", cs);

	if (native) {
		fprintf(fp, "\tnam\t%s\n", psectName);
		fprintf(fp, "\tpsect\t%s,0,0,1,0,0\n\n", psectName);
	}

	sanitizeName(rules[0].name, aName);
	if (lexActive) {
		int lDone = newLabel();
		fprintf(fp, "parse:\tbsr\tp_%s\n", aName);
		fprintf(fp, "\ttst.b\td0\n");
		fprintf(fp, "\tbeq\tL%d\n", lDone);
		fprintf(fp, "\tbsr\tws\t; trailing white space belongs to the input\n");
		fprintf(fp, "L%d:\trts\n\n", lDone);
		emitLexHelpers68k(fp, cs);
	}
	else {
		fprintf(fp, "parse:\tbsr\tp_%s\n\trts\n\n", aName);
	}

	for (r = 0; r < ruleCnt; r++) {
		sanitizeName(rules[r].name, aName);
		fail = newLabel();
		fprintf(fp, "%s---------------------------------------------------------------------------\n", cs);
		fprintf(fp, "%s Rule: %s%s\n", cs, rules[r].name, ruleIsLexical[r] ? " (lexical)" : "");
		fprintf(fp, "p_%s:\n", aName);
		fprintf(fp, "\tmove.l\ta0,-(a7)\t; backtrack point of rule\n");
		genNode68k(fp, rules[r].root, fail, ruleIsLexical[r]);
		if (ruleCheckCall[r][0] != '\0' && routineText68k(ruleCheckCall[r]) != NULL) {
			fprintf(fp, "\tbsr\t%s\t%s CHECK AFTER %s (a0=end, must be preserved; d0=0 rejects)\n",
				ruleCheckCall[r], cs, rules[r].name);
			fprintf(fp, "\ttst.l\td0\n\tbeq\tL%d\n", fail);
		}
		if (ruleActionCall[r][0] != '\0' && routineText68k(ruleActionCall[r]) != NULL) {
			fprintf(fp, "\tbsr\t%s\t%s ACTION AFTER %s (a0=end, must be preserved)\n",
				ruleActionCall[r], cs, rules[r].name);
		}
		fprintf(fp, "\taddq.l\t#4,a7\n");
		fprintf(fp, "\tmoveq\t#1,d0\n");
		fprintf(fp, "\trts\n");
		fprintf(fp, "L%d:\tmove.l\t(a7)+,a0\t; rule failed, restore position\n", fail);
		fprintf(fp, "\tmoveq\t#0,d0\n");
		fprintf(fp, "\trts\n\n");
	}
	if (routines68kCnt > 0) {
		fprintf(fp, "%s---------------------------------------------------------------------------\n", cs);
		fprintf(fp, "%s ACTION routines from [USER-CODE] (copied verbatim)\n", cs);
		for (r = 0; r < routines68kCnt; r++) {
			fprintf(fp, "%s\n", routines68k[r].text);
		}
	}
	if (native) {
		fprintf(fp, "\tends\n");
	}
	fclose(fp);
	return 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    genParser68k
// Description: Generate the 68k parser <base>.s68 in plain Motorola syntax.
// Parameter:   const char* path                      output file
// Return:      int                                   1 on success
//-------------------------------------------------------------------------------------------------
int genParser68k(const char* path) {
	return genParser68kTo(path, 0, NULL);
}

//-------------------------------------------------------------------------------------------------
// Function:    genParser68kNative
// Description: Generate the 68k parser <base>_native.a in the native psect format.
// Parameter:   const char* path                      output file
//              const char* baseName                  base name for the psect name
// Return:      int                                   1 on success
//-------------------------------------------------------------------------------------------------
int genParser68kNative(const char* path, const char* baseName) {
	return genParser68kTo(path, 1, baseName);
}
