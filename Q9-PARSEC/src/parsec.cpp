//-------------------------------------------------------------------------------------------------
// File:        parsec.cpp
//
// Description: Translate EBNF grammars into parser tables and generated code.
// Owner:       afoe / cla
// Version:     2.34
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 20-04-28| 1.00| Add parser, table generation, and listing                                 | AF
// 26-07-19| 1.10| Resolve rule references and detect left recursion                         | CF
// 26-07-19| 1.20| Add ranges and optional brackets around rule names                        | CF
// 26-07-19| 1.30| Execute table tests and correct table generation                          | CF
// 26-07-19| 2.00| Add structured workfiles, preserved sections, and host portability        | CF
// 26-07-19| 2.10| Correct alternative and committed-failure handling                        | CF
// 26-07-19| 2.20| Preserve lexer configuration and correct comment filtering                | CF
// 26-07-19| 2.30| Preserve code-generation configuration and add native assembly output     | CF
// 26-07-19| 2.11| Preserve user actions and validate control characters                     | CF
// 26-11-29| 2.31| Preserve workfile headers and use English output comments                | codex
// 26-11-29| 2.32| Section names and messages in English, native psect keyword M68K NATIVE | cla
// 26-12-01| 2.33| Parser table 2048 rows, overflow reported instead of a crash             | ada
// 26-12-30| 2.34| Work file: bytes from 0x80 on as octal escapes, the file stays plain ASCII | cla
//---------+-----+--------------------------------------------------------------------------+------

//------------------------------------------------------------------------------------------------
// Supported EBNF dialect vs. ISO/IEC 14977:1996
//------------------------------------------------------------------------------------------------
// This tool deliberately follows the "Wirth dialect" used in Pascal, Modula-2
// and Oberon language reports, not ISO/IEC 14977 itself. Main differences:
//
//  - Rule terminator:   "."                instead of ISO's ";"
//  - Comments:          "#", "//", "/* */" instead of ISO's only "(* ... *)"
//  - NTS brackets:       optional "<name>", originating in classic BNF rather
//                       than ISO 14977, which uses bare meta-identifiers
//  - Range operator:     "~" for character ranges such as "a"~"z". This is a
//                       deliberate extension; "-" is already ISO's set-
//                       difference operator, for example letter - "e".
//
// All other core operators (=, ,, |, [ ], { }, ( ), quoted terminals) are
// compatible with ISO semantics. Grammars intended to be strictly ISO-14977
// compliant should avoid the extensions (<name>, ~).
//------------------------------------------------------------------------------------------------
#include <iostream>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <ctype.h>
#include <string.h>
#include "msvc_compat.h"
#include "codegen.h"

#ifdef _WIN64
#define OS "Windows 64Bit"
#elif defined _WIN32
#define OS "Windows 32Bit"
#elif defined __APPLE__
#define OS "macOS"
#elif defined __linux__
#define OS "Linux"
#else
#define OS "unknown"
#endif


#define EOS					'\0'
#define EOL					'\n'

#define IDENT_LEN			32
#define FILENAME_LEN		64
#define IDENTLIST_MAX		1024
#define LEXTAB_LEN			2048	// rows of the parser table (the QCC grammar needs more than 1024)

#define TOKEN_START			0x80
#define TOKEN_EQUAL			0x81
#define TOKEN_SEQ			0x82
#define TOKEN_OR			0x83	
#define TOKEN_BLOCKON		0x84
#define TOKEN_BLOCKOFF		0x85
#define TOKEN_OPTIONON		0x86
#define TOKEN_OPTIONOFF		0x87
#define TOKEN_REPEATON		0x88
#define TOKEN_REPEATOFF		0x89
#define TOKEN_IDENT			0x8A
#define TOKEN_LITERAL		0x8B
#define TOKEN_QUOT			0x8C
#define TOKEN_END			0x8F
#define TOKEN_EXIT			0x90
#define TOKEN_ERROR			0x91
#define TOKEN_RANGE			0x92

//------------------------------------------------------------------------------------------------
// globals
//------------------------------------------------------------------------------------------------	
char aktChar = EOL;
char lastChar = EOS;
char nextChar = EOS;
int aktToken = TOKEN_START;
int lastToken = TOKEN_START;
int restartToken[16];
char aktName[IDENT_LEN + 1];
char lastName[IDENT_LEN + 1];
char aktRule[IDENT_LEN + 1];
char aktString[IDENT_LEN+1];
char lastString[IDENT_LEN+1];

FILE* fpIn, * fpOut, * fpLst;
int aktTabIndex = 0;
unsigned int errorCnt = 0;
int tableReady = 0;		// 1 once a complete table exists (successful parse or loaded workfile);
						// only then may writeWorkfile() run

//void test(int checkTS, char* msg);
void put();
char getAktChar();
char* getAktLine();
void ebnfSyntax();
void semantischeAnylyse();
void lexikalischeAnalyse();
void exitProgram(int exitCode);
int execFrom(int startRow, int* pos);
static int loadPreservedHeader(const char* path);
void loadPreservedTests(const char* path);
void writeWorkfile(FILE* fp);
static void loadRawEbnf(const char* path);
int loadWorkfileAsGrammar(const char* path);
void rebuildFirstEdgesFromTable();
int runTests();
void resolveCallAddresses();
void checkLeftRecursion();
void printLexTab();
extern int leftRecursionFound;
extern const char* inputBuf;
extern int inputLen;
extern char quelltextBuf[];
extern char lexerCfgBuf[];
extern char cgenCfgBuf[];
extern char userCodeBuf[];
extern int tableReady;

//------------------------------------------------------------------------------------------------
// Main program
//------------------------------------------------------------------------------------------------	
//-------------------------------------------------------------------------------------------------
// Function:    main
// Description: Translate a grammar and optionally run its tests.
// Parameter:   int argc                                argument count
//              char* argv[]                            argument strings
// Return:      int: process exit status
//-------------------------------------------------------------------------------------------------
int main(int argc, char* argv[]) {

	char inputFileName[FILENAME_LEN + 6];
	char outputFileName[FILENAME_LEN + 8];
	char listFileName[FILENAME_LEN + 8];
	char cgenCName[FILENAME_LEN + 8];
	char cgen68kName[FILENAME_LEN + 8];
	char cgenNativeName[FILENAME_LEN + 8];

	int fileRet;
	int fallB = 0;

	if (argc < 2) {
		printf("usage: %s <inputfile> [<teststring>]\n", argv[0]);
		printf("Translate EBNF grammar to syntax table\n");
		exitProgram(-1);
	}

	size_t len = strlen(argv[1]);
	if (len > FILENAME_LEN) len = FILENAME_LEN;
	strncpy_s(inputFileName, sizeof(inputFileName), argv[1], len);
	strcat_s(inputFileName, sizeof(inputFileName), ".ebnf");
	strncpy_s(outputFileName, sizeof(outputFileName), argv[1], len);
	strcat_s(outputFileName, sizeof(outputFileName), ".lextab");
	strncpy_s(listFileName, sizeof(listFileName), argv[1], len);
	strcat_s(listFileName, sizeof(listFileName), ".lexlst");
	strncpy_s(cgenCName, sizeof(cgenCName), argv[1], len);
	strcat_s(cgenCName, sizeof(cgenCName), "_p.c");
	strncpy_s(cgen68kName, sizeof(cgen68kName), argv[1], len);
	strcat_s(cgen68kName, sizeof(cgen68kName), ".s68");

	printf("Parsec EBNF Translator on %s\n", OS);
	astReset();

	// IMPORTANT (ordering): preserve the TESTS block from the old workfile
	// BEFORE opening it with "w", which would clear it.
	if (loadPreservedHeader(outputFileName) != 0) {
		fprintf(stderr, "error: cannot preserve workfile header: %s\n", outputFileName);
		return 1;
	}
	loadPreservedTests(outputFileName);

	fileRet = fopen_s(&fpIn, inputFileName, "r");
	if (fileRet != 0) {
		// Case B: no .ebnf source; the workfile itself is the grammar source.
		fallB = 1;
		printf("Note: '%s' not found -- loading grammar from work file '%s'\n",
			inputFileName, outputFileName);
		if (!loadWorkfileAsGrammar(outputFileName)) {
			printf("usage: %s <inputfile> [<teststring>]\n", argv[0]);
			printf("    error: neither '%s' nor a work file '%s' is readable\n",
				inputFileName, outputFileName);
			exitProgram(-2);
		}
	}
	else {
		loadRawEbnf(inputFileName);
	}

	fileRet = fopen_s(&fpLst, listFileName, "w");
	if (fileRet != 0) {
		printf("usage: %s <inputfile> [<teststring>]\n", argv[0]);
		printf("    error: can't open list file: %s", listFileName);
		exitProgram(-2);
	}

	if (fallB) {
		// Case A performs all of this inside ebnfSyntax()/semantischeAnylyse().
		resolveCallAddresses();
		rebuildFirstEdgesFromTable();
		checkLeftRecursion();
		printf("%s", quelltextBuf);
		fprintf(fpLst, "%s", quelltextBuf);
		printLexTab();
		tableReady = 1;
	}
	else {
		ebnfSyntax();
	}

	// Rewrite the workfile only now (after loadPreservedTests), and only when a
	// complete table was produced. On parse errors, preserve the old workfile
	// including its TESTS block instead of clearing it as before.
	if (tableReady) {
		fileRet = fopen_s(&fpOut, outputFileName, "w");
		if (fileRet != 0) {
			printf("usage: %s <inputfile> [<teststring>]\n", argv[0]);
			printf("    error: can't open output file: %s", outputFileName);
			exitProgram(-2);
		}
		writeWorkfile(fpOut);
	}
	else {
		printf("Note: grammar has errors -- work file '%s' stays unchanged.\n",
			outputFileName);
	}

	// Code generation (see docs/PARSEC_ARCHITECTURE.md): only in case A, where the real
	// .ebnf was parsed and an AST exists, and only for an error-free grammar
	// without left recursion. Generate the host-testable C counterpart
	// (<base>_p.c) and the 68k parser (<base>.s68).
	if (!fallB && tableReady && errorCnt == 0 && !leftRecursionFound) {
		actionsParseConfig(userCodeBuf);
		if (!lexParseConfig(lexerCfgBuf) || !cgenParseConfig(cgenCfgBuf)) {
			printf("CODEGEN: configuration has errors -- code generation skipped.\n");
		}
		else if (genParserC(cgenCName) && genParser68k(cgen68kName)) {
			printf("CODEGEN: '%s' and '%s' written.\n", cgenCName, cgen68kName);
			if (cgenWantNative()) {
				// Use the basename without its directory as the default psect name.
				const char* base = argv[1];
				const char* slash = strrchr(base, '/');
				if (slash == NULL) slash = strrchr(base, '\\');
				if (slash != NULL) base = slash + 1;
				strncpy_s(cgenNativeName, sizeof(cgenNativeName), argv[1], len);
				strcat_s(cgenNativeName, sizeof(cgenNativeName), "_native.a");
				if (genParser68kNative(cgenNativeName, base)) {
					printf("CODEGEN: '%s' (native psect format) written.\n", cgenNativeName);
				}
			}
		}
	}

	runTests();

	// Optional test run: ebnf <basename> <teststring>. Execute the generated
	// table as a stack machine against <teststring>, starting at row 0 (the
	// first rule defined in the .ebnf and therefore the start rule).
	if (argc >= 3) {
		if (leftRecursionFound) {
			printf("\nNote: grammar is left-recursive -- test run skipped (would never end).\n");
		}
		else if (errorCnt > 0) {
			printf("\nNote: grammar contains errors -- test run skipped.\n");
		}
		else {
			inputBuf = argv[2];
			inputLen = (int)strlen(inputBuf);
			int pos = 0;
			int ok = execFrom(0, &pos);

			printf("\n=== test run against input \"%s\" ===\n", inputBuf);
			if (ok && pos == inputLen) {
				printf("RESULT: completely recognized (%d characters)\n", pos);
			}
			else if (ok) {
				printf("RESULT: partially recognized, %d of %d characters (rest: \"%s\")\n", pos, inputLen, inputBuf + pos);
			}
			else {
				printf("RESULT: NOT recognized\n");
			}
		}
	}

	exitProgram(0);
}

//------------------------------------------------------------------------------------------------
// end program
//-------------------------------------------------------------------------------------------------
// Function:    exitProgram
// Description: Close open files and terminate the process.
// Parameter:   int exitCode                            exit status
// Return:      void: does not return
//-------------------------------------------------------------------------------------------------
void exitProgram(int exitCode){
	fflush(stdout);
	if (fpIn != NULL) {
		fclose(fpIn);
	}
	if (fpOut != NULL) {
		fclose(fpOut);
	}
	if (fpLst != NULL) {
		fclose(fpLst);
	}
	exit(exitCode);
}



//------------------------------------------------------------------------------------------------
// Source-text collection buffer for the workfile ("EBNF-SOURCE" block)
//------------------------------------------------------------------------------------------------
// Collects the same formatted text already printed per rule to the console and
// .lexlst file (see rule()), so the workfile shows the source as in the listing
// without reconstructing it from the table a second time.
#define QUELLTEXT_BUF_SIZE 65536
char quelltextBuf[QUELLTEXT_BUF_SIZE];
int quelltextLen = 0;
char rawEbnfBuf[QUELLTEXT_BUF_SIZE];
int rawEbnfLen = 0;

//-------------------------------------------------------------------------------------------------
// Function:    appendQuelltext
// Description: Append text to the formatted grammar buffer.
// Parameter:   const char* text                        text to append
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void appendQuelltext(const char* text) {
	size_t len = strlen(text);
	if (quelltextLen + (int)len < QUELLTEXT_BUF_SIZE - 1) {
		memcpy(quelltextBuf + quelltextLen, text, len);
		quelltextLen += (int)len;
		quelltextBuf[quelltextLen] = EOS;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    loadRawEbnf
// Description: Read the raw grammar source for the workfile.
// Parameter:   const char* path                        file path
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
static void loadRawEbnf(const char* path) {
	FILE* raw;
	size_t n;
	rawEbnfLen = 0;
	if (fopen_s(&raw, path, "rb") != 0) return;
	n = fread(rawEbnfBuf, 1, sizeof(rawEbnfBuf) - 1, raw);
	fclose(raw);
	rawEbnfLen = (int)n;
	rawEbnfBuf[rawEbnfLen] = EOS;
}

//------------------------------------------------------------------------------------------------
// List Buffer
//------------------------------------------------------------------------------------------------
char lst[8192];

//-------------------------------------------------------------------------------------------------
// Function:    clearLst
// Description: Clear the listing buffer.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void clearLst() {
	lst[0] = EOS;
}

//-------------------------------------------------------------------------------------------------
// Function:    addLst
// Description: Append text and padding to the listing buffer.
// Parameter:   const char* str                         text to append
//              int num                                 field width
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void addLst(const char* str, int num) {
	int i;

	strcat_s(lst, sizeof(lst), " ");
	strcat_s(lst, sizeof(lst), str);
	if (num > 0) {
		num = num - (int)strlen(str);
		for(i=0; i<num; i++){
			strcat_s(lst, sizeof(lst), " ");
		}
	}
	//printf("#%s# ",str);
}


//------------------------------------------------------------------------------------------
// Semantic table
//------------------------------------------------------------------------------------------------	
#define STAT_TRUE			-1
#define STAT_FALSE			-2
#define STAT_ERROR			-3
#define STAT_NEXT			-4  
#define STAT_NONE			-5

char statString[] =  " TFEN-";		// Short sign for TURE, FALSE, ERROR, NEXT
const char* head0 =  "+-----+---------------------------------+-----+---------------------------------+------+----+----+\n";
const char* head1 =  "| Nr  | Rule                            | Mode| NTS/TS                          | Addr | T  | F  |\n";
const char* value0 = "| %-4d| %-32s| %-4s| %-32s| %-5s| %-3s| %-3s|\n";

typedef struct {
	char ident[IDENT_LEN + 1];
	char* mode;
	char TS[IDENT_LEN + 1];
	int trueAction;
	int falseAction;
	int callAddr;		// resolved target address for rule references (-1 means unresolved)
	char rangeLo;		// lower character-range bound for RNG mode
	char rangeHi;		// upper character-range bound for RNG mode
	char ambigF;		// parse-time flag: this failure follows a skippable
						// group" -- a jump to a real row is runtime-ambiguous because the
						// input position may not be reset; issue a warning.
} TabEntry;

TabEntry lexTab[LEXTAB_LEN];

//-------------------------------------------------------------------------------------------------
// Function:    printLexTab
// Description: Print the parser table and write its listing.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void printLexTab() {
	char trueStr[8];
	char falseStr[8];
	char addrStr[8];
	char identDisp[IDENT_LEN + 3];
	char tsDisp[IDENT_LEN + 3];
	int i, stat;

	printf("%s", head0);
	printf("%s", head1);
	fprintf(fpLst, "%s", head0);
	fprintf(fpLst, "%s", head1);
	for (i = 0; i < aktTabIndex; i++) {
		if (strlen(lexTab[i].ident)) {
			printf("%s", head0);
			fprintf(fpLst, "%s", head0);
		}
		stat = lexTab[i].trueAction;
		if (stat < 0) {
			trueStr[0] = statString[-stat];
			trueStr[1] = EOS;
		}
		else {
			_itoa_s(stat, trueStr, sizeof(trueStr), 10);
		}
		stat = lexTab[i].falseAction;
		if (stat < 0) {
			falseStr[0] = statString[-stat];
			falseStr[1] = EOS;
		}
		else {
			_itoa_s(stat, falseStr, sizeof(falseStr), 10);
		}
		if (strcmp(lexTab[i].mode, "NTS") == 0) {
			if (lexTab[i].callAddr >= 0) {
				_itoa_s(lexTab[i].callAddr, addrStr, sizeof(addrStr), 10);
			}
			else {
				strcpy_s(addrStr, sizeof(addrStr), "???");
			}
		}
		else {
			strcpy_s(addrStr, sizeof(addrStr), "-");
		}
		// Display variants with <NTS> brackets are only for screen/listing output;
		// .lextab (fpOut) remains raw for later machine processing.
		if (strlen(lexTab[i].ident)) {
			sprintf_s(identDisp, sizeof(identDisp), "<%s>", lexTab[i].ident);
		}
		else {
			identDisp[0] = EOS;
		}
		if (strcmp(lexTab[i].mode, "NTS") == 0) {
			sprintf_s(tsDisp, sizeof(tsDisp), "<%s>", lexTab[i].TS);
		}
		else {
			strncpy_s(tsDisp, sizeof(tsDisp), lexTab[i].TS, IDENT_LEN);
		}
		printf(value0, i, identDisp, lexTab[i].mode, tsDisp, addrStr, trueStr, falseStr);
		fprintf(fpLst, value0, i, identDisp, lexTab[i].mode, tsDisp, addrStr, trueStr, falseStr);
		// fpOut (.lextab) is no longer written here: the old raw CSV format was
		// replaced by the structured workfile; see writeWorkfile().
	}
	printf("%s", head0);
	fprintf(fpLst, "%s", head0);
}

//------------------------------------------------------------------------------------------------
// Rule address resolution (rule name -> start row)
//------------------------------------------------------------------------------------------------
#define MAX_RULES 512
typedef struct {
	char name[IDENT_LEN + 1];
	int addr;
} RuleSym;

RuleSym ruleSymbols[MAX_RULES];
int ruleSymbolCnt = 0;

//-------------------------------------------------------------------------------------------------
// Function:    resolveCallAddresses
// Description: Resolve rule references to parser-table addresses.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void resolveCallAddresses() {
	int i, j, found;

	ruleSymbolCnt = 0;
	for (i = 0; i < aktTabIndex; i++) {
		/* Report rule-table overflow instead of silently omitting entries. */
		if (strlen(lexTab[i].ident) && ruleSymbolCnt >= MAX_RULES) {
			printf("ERROR: too many rules (MAX_RULES=%d) -- rule '%s' and all following ones are dropped\n",
			       MAX_RULES, lexTab[i].ident);
		}
		if (strlen(lexTab[i].ident) && ruleSymbolCnt < MAX_RULES) {
			strncpy_s(ruleSymbols[ruleSymbolCnt].name, sizeof(ruleSymbols[ruleSymbolCnt].name), lexTab[i].ident, IDENT_LEN);
			ruleSymbols[ruleSymbolCnt].addr = i;
			ruleSymbolCnt++;
		}
	}

	for (i = 0; i < aktTabIndex; i++) {
		if (strcmp(lexTab[i].mode, "NTS") == 0) {
			found = -1;
			for (j = 0; j < ruleSymbolCnt; j++) {
				if (strcmp(ruleSymbols[j].name, lexTab[i].TS) == 0) {
					found = ruleSymbols[j].addr;
					break;
				}
			}
			lexTab[i].callAddr = found;
			if (found < 0) {
				printf("ERROR: line %d references undefined rule '%s'\n", i, lexTab[i].TS);
				errorCnt++;
			}
		}
		else {
			lexTab[i].callAddr = -1;
		}
	}
}

//------------------------------------------------------------------------------------------------
// Left-recursion detection
//------------------------------------------------------------------------------------------------
// A call from rule A to rule B is at the "first position" when it is reachable
// without consuming a terminal first (directly after '=' or '|', or after a
// skippable [option]/{repeat} group). Cycles in this graph are left recursion;
// recursive descent and a call/return stack machine would never terminate.
char currentDefRule[IDENT_LEN + 1] = "";
int firstPos = 1;

// Indicates whether the last factor set its trueAction/falseAction itself
// (block()/repeat()/option()), unlike ident()/literal(), which rely on term()'s
// generic backpatching of the first row. term() may apply that patch only when
// the first factor was simple; otherwise it destroys the links fixed by the
// grouping constructs.
int lastFactorWasComplex = 0;

// Indicates whether the last factor is skippable ([option]/{repeat} may fail
// without failing the sequence or consuming input). Required factors
// (ident/literal/block) commit after success; a later failure may not select
// another alternative because input was consumed and the machine resets
// positions only at NTS-call boundaries.
int lastFactorSkippable = 0;

// Emit at most one warning per rule when runtime-ambiguous F wiring is created
// (a factor after a skippable group whose failure jumps to a real row).
int ambigFalseWarned = 0;

#define MAX_RULE_NAMES 512
char ruleNameList[MAX_RULE_NAMES][IDENT_LEN + 1];
int ruleNameListCnt = 0;

//-------------------------------------------------------------------------------------------------
// Function:    addRuleNameIfNew
// Description: Add a rule name if it is not already recorded.
// Parameter:   const char* name                        rule name
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void addRuleNameIfNew(const char* name) {
	int i;
	for (i = 0; i < ruleNameListCnt; i++) {
		if (strcmp(ruleNameList[i], name) == 0) return;
	}
	if (ruleNameListCnt >= MAX_RULE_NAMES) {
		printf("ERROR: too many rule names (MAX_RULE_NAMES=%d) -- '%s' is dropped\n", MAX_RULE_NAMES, name);
	}
	if (ruleNameListCnt < MAX_RULE_NAMES) {
		strncpy_s(ruleNameList[ruleNameListCnt], sizeof(ruleNameList[ruleNameListCnt]), name, IDENT_LEN);
		ruleNameListCnt++;
	}
}

#define MAX_EDGES 2048
typedef struct {
	char from[IDENT_LEN + 1];
	char to[IDENT_LEN + 1];
} Edge;

Edge firstEdges[MAX_EDGES];
int firstEdgeCnt = 0;

//-------------------------------------------------------------------------------------------------
// Function:    addFirstEdge
// Description: Record an edge in the first-position graph.
// Parameter:   const char* from                        source rule name
//              const char* to                          destination rule name
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void addFirstEdge(const char* from, const char* to) {
	if (firstEdgeCnt >= MAX_EDGES) {
		printf("ERROR: too many FIRST edges (MAX_EDGES=%d) -- '%s' -> '%s' is dropped\n", MAX_EDGES, from, to);
	}
	if (firstEdgeCnt < MAX_EDGES) {
		strncpy_s(firstEdges[firstEdgeCnt].from, sizeof(firstEdges[firstEdgeCnt].from), from, IDENT_LEN);
		strncpy_s(firstEdges[firstEdgeCnt].to, sizeof(firstEdges[firstEdgeCnt].to), to, IDENT_LEN);
		firstEdgeCnt++;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    findRuleNameIndex
// Description: Find a rule name in the graph.
// Parameter:   const char* name                        rule name
// Return:      int: rule index, or -1 when absent
//-------------------------------------------------------------------------------------------------
int findRuleNameIndex(const char* name) {
	int i;
	for (i = 0; i < ruleNameListCnt; i++) {
		if (strcmp(ruleNameList[i], name) == 0) return i;
	}
	return -1;
}

int dfsColor[MAX_RULE_NAMES];		// 0=white, 1=grey (on the stack), 2=black (done)
char dfsPath[MAX_RULE_NAMES][IDENT_LEN + 1];
int dfsPathLen = 0;

int leftRecursionFound = 0;

//-------------------------------------------------------------------------------------------------
// Function:    printCyclePath
// Description: Report a detected recursion cycle.
// Parameter:   int targetIdx                           cycle target index
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void printCyclePath(int targetIdx) {
	int i, startPos = 0;
	for (i = 0; i < dfsPathLen; i++) {
		if (strcmp(dfsPath[i], ruleNameList[targetIdx]) == 0) {
			startPos = i;
			break;
		}
	}
	printf("ERROR: LEFT RECURSION detected: ");
	for (i = startPos; i < dfsPathLen; i++) {
		printf("%s -> ", dfsPath[i]);
	}
	printf("%s\n", ruleNameList[targetIdx]);
	leftRecursionFound = 1;
}

//-------------------------------------------------------------------------------------------------
// Function:    dfsVisit
// Description: Visit first-position graph edges for cycle detection.
// Parameter:   int idx                                 rule index
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void dfsVisit(int idx) {
	int i, targetIdx;

	dfsColor[idx] = 1;
	strncpy_s(dfsPath[dfsPathLen], sizeof(dfsPath[dfsPathLen]), ruleNameList[idx], IDENT_LEN);
	dfsPathLen++;

	for (i = 0; i < firstEdgeCnt; i++) {
		if (strcmp(firstEdges[i].from, ruleNameList[idx]) == 0) {
			targetIdx = findRuleNameIndex(firstEdges[i].to);
			if (targetIdx < 0) {
				continue;	// undefined rule; reported by resolveCallAddresses
			}
			if (dfsColor[targetIdx] == 1) {
				printCyclePath(targetIdx);
				errorCnt++;
			}
			else if (dfsColor[targetIdx] == 0) {
				dfsVisit(targetIdx);
			}
		}
	}

	dfsPathLen--;
	dfsColor[idx] = 2;
}

//-------------------------------------------------------------------------------------------------
// Function:    checkLeftRecursion
// Description: Check the first-position graph for left recursion.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void checkLeftRecursion() {
	int i;
	for (i = 0; i < ruleNameListCnt; i++) {
		dfsColor[i] = 0;
	}
	for (i = 0; i < ruleNameListCnt; i++) {
		if (dfsColor[i] == 0) {
			dfsPathLen = 0;
			dfsVisit(i);
		}
	}
}

//------------------------------------------------------------------------------------------------
// Stack machine: execute the completed table against real input text
//------------------------------------------------------------------------------------------------
// Core idea (call/return rather than plain goto):
//  - TS/RNG rows compare directly with the next input character (or the next
//    input segment for TS) and advance the position on success.
//  - NTS rows are a "subroutine call": remember the input position BEFORE the
//    call, then recursively invoke the target rule (Addr column). The native C++ call
//    stack provides the Call/Return behavior; a stack entry is implicit in the caller's
//    trueAction/falseAction return row and the local curPos reset position.
//  - falseAction distinguishes two failure types: STAT_FALSE (or a jump to
//    another row = next alternative) means failure WITHOUT input consumption; only such
//    failures may select another alternative because positions reset only at NTS-call
//    boundaries. STAT_ERROR means "committed": a required factor consumed input and the
//    failure is final. term() wires this during generation. Known limitation: if a
//    skippable group did consume input and a following factor fails, the machine continues
//    without resetting the position; table generation warns clearly (ambigF).
//  - Left-recursive grammars would end in infinite recursion here, as with any
//    infinite recursion; checkLeftRecursion() therefore runs before every start, and main()
//    skips test execution when left recursion is found.
const char* inputBuf = NULL;
int inputLen = 0;

//-------------------------------------------------------------------------------------------------
// Function:    extractLiteralText
// Description: Copy the contents of a quoted literal.
// Parameter:   const char* quoted                      quoted literal
//              char* out                               destination buffer
//              int outMax                              destination capacity
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void extractLiteralText(const char* quoted, char* out, int outMax) {
	int len = (int)strlen(quoted);
	int n = len - 2;		// without the two surrounding quotation marks
	if (n < 0) n = 0;
	if (n > outMax - 1) n = outMax - 1;
	strncpy_s(out, outMax, quoted + 1, n);
	out[n] = EOS;
}

//-------------------------------------------------------------------------------------------------
// Function:    execFrom
// Description: Execute the parser table from a row and input position.
// Parameter:   int startRow                            starting table row
//              int* pos                                input position, updated on success
// Return:      int: nonzero when the input matches
//-------------------------------------------------------------------------------------------------
int execFrom(int startRow, int* pos) {
	int row = startRow;
	int curPos = *pos;

	while (1) {
		int matched = 0;

		if (strcmp(lexTab[row].mode, "TS") == 0) {
			char lit[IDENT_LEN + 1];
			int litLen;
			extractLiteralText(lexTab[row].TS, lit, IDENT_LEN + 1);
			litLen = (int)strlen(lit);
			if (curPos + litLen <= inputLen && strncmp(inputBuf + curPos, lit, litLen) == 0) {
				matched = 1;
				curPos += litLen;
			}
		}
		else if (strcmp(lexTab[row].mode, "RNG") == 0) {
			if (curPos < inputLen
				&& (unsigned char)inputBuf[curPos] >= (unsigned char)lexTab[row].rangeLo
				&& (unsigned char)inputBuf[curPos] <= (unsigned char)lexTab[row].rangeHi) {
				matched = 1;
				curPos += 1;
			}
		}
		else if (strcmp(lexTab[row].mode, "NTS") == 0) {
			int subPos;
			if (lexTab[row].callAddr < 0) {
				printf("RUNTIME ERROR: call of an undefined rule in line %d\n", row);
				return 0;
			}
			subPos = curPos;		// save the position before the call
			if (execFrom(lexTab[row].callAddr, &subPos)) {
				matched = 1;
				curPos = subPos;	// on success, keep the subcall position
			}
			else {
				matched = 0;		// failure: curPos stays unchanged (nothing consumed)
			}
		}
		else {
			printf("RUNTIME ERROR: unknown mode '%s' in line %d\n", lexTab[row].mode, row);
			return 0;
		}

		{
			int next = matched ? lexTab[row].trueAction : lexTab[row].falseAction;

			if (next == STAT_TRUE) {
				*pos = curPos;
				return 1;
			}
			if (next == STAT_FALSE || next == STAT_ERROR) {
				return 0;
			}
			if (next < 0) {
				printf("RUNTIME ERROR: unexpected status %d in line %d\n", next, row);
				return 0;
			}
			row = next;
		}
	}
}

//------------------------------------------------------------------------------------------------
// Workfile (<base>.lextab)
//------------------------------------------------------------------------------------------------
// .lextab is no longer a raw CSV table but a structured workfile with five
// blocks (block start = "[NAME]", block end = "[END]"):
//
//   [EBNF-SOURCE]     formatted, syntax-error-free source as shown in the listing
//   [TS-SYMBOL-TABLE]   all distinct terminals (TS literals and RNG ranges)
//   [NTS-SYMBOL-TABLE]  all rule names and their parser-table start rows
//   [PARSER-TABLE]     the machine-readable table, one entry per row:
//                        row true false addr rngLo rngHi rule mode symbol
//                        (true/false/addr use the internal integer values;
//                        rule is "-" when empty; symbol is the rest verbatim)
//   [TESTS]              user-editable test rows: TEST "<input>" OK|FAIL
//   [USER-CODE]        unchanged space reserved for future semantic actions
//
// The workfile is also an input:
//   Case A (normal): <base>.ebnf exists and is authoritative. Everything is rebuilt;
//     TESTS and USER-CODE from the old workfile are preserved unchanged first.
//   Case B: <base>.ebnf is absent but the workfile exists. Load the table directly
//     from PARSER-TABELLE, then run resolveCallAddresses() and checkLeftRecursion().
//
// Deliberate limitation: test inputs may not contain '"' because escapes are unsupported.
//------------------------------------------------------------------------------------------------
#define MAX_TESTS       256
#define TEST_INPUT_LEN  256
#define WORKFILE_LINE   512
#define USER_CODE_LEN   1048576

typedef struct {
	char input[TEST_INPUT_LEN];
	int expectOk;			// 1 = expect OK, 0 = expect FAIL
} TestCase;

TestCase testCases[MAX_TESTS];
int testCaseCnt = 0;
char userCodeBuf[USER_CODE_LEN];
int userCodeLen = 0;
int userCodeTruncated = 0;

//-------------------------------------------------------------------------------------------------
// Function:    appendUserCodeLine
// Description: Append a line to the preserved user-code block.
// Parameter:   const char* line                        input line or table row
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void appendUserCodeLine(const char* line) {
	int n = (int)strlen(line);
	if (userCodeLen + n + 2 >= USER_CODE_LEN) {
		userCodeTruncated = 1;
		return;
	}
	memcpy(userCodeBuf + userCodeLen, line, n);
	userCodeLen += n;
	userCodeBuf[userCodeLen++] = EOL;
	userCodeBuf[userCodeLen] = EOS;
}

// [LEXER] block: preserved verbatim like USER-CODE; additionally passed to
// lexParseConfig() (codegen.cpp) before code generation.
#define LEXER_CFG_LEN 4096
char lexerCfgBuf[LEXER_CFG_LEN];
int lexerCfgLen = 0;

//-------------------------------------------------------------------------------------------------
// Function:    appendLexerCfgLine
// Description: Append a line to the preserved lexer configuration.
// Parameter:   const char* line                        input line or table row
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void appendLexerCfgLine(const char* line) {
	int n = (int)strlen(line);
	if (lexerCfgLen + n + 2 >= LEXER_CFG_LEN) {
		printf("WARNING: [LEXER] block larger than %d bytes -- rest ignored.\n", LEXER_CFG_LEN - 1);
		return;
	}
	memcpy(lexerCfgBuf + lexerCfgLen, line, n);
	lexerCfgLen += n;
	lexerCfgBuf[lexerCfgLen++] = EOL;
	lexerCfgBuf[lexerCfgLen] = EOS;
}

// [CODEGEN] block: preserved verbatim like LEXER and passed to cgenParseConfig()
// (codegen.cpp) before generation, for example for 68k native psect output.
#define CGEN_CFG_LEN 4096
char cgenCfgBuf[CGEN_CFG_LEN];
int cgenCfgLen = 0;

//-------------------------------------------------------------------------------------------------
// Function:    appendCgenCfgLine
// Description: Append a line to the preserved code-generation configuration.
// Parameter:   const char* line                        input line or table row
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void appendCgenCfgLine(const char* line) {
	int n = (int)strlen(line);
	if (cgenCfgLen + n + 2 >= CGEN_CFG_LEN) {
		printf("WARNING: [CODEGEN] block larger than %d bytes -- rest ignored.\n", CGEN_CFG_LEN - 1);
		return;
	}
	memcpy(cgenCfgBuf + cgenCfgLen, line, n);
	cgenCfgLen += n;
	cgenCfgBuf[cgenCfgLen++] = EOL;
	cgenCfgBuf[cgenCfgLen] = EOS;
}

//------------------------------------------------------------------------------------------------
// Escape sequences in literals
//------------------------------------------------------------------------------------------------
// The lexer reads literals verbatim, including backslash escapes; decode them
// here before filling the table and AST. The listing still shows the original
// spelling. Supported: \ddd (1-3 octal digits, e.g. \042 = '"'), \t, \n, \r,
// \\ and \"; all other \x sequences produce x.
//-------------------------------------------------------------------------------------------------
// Function:    decodeEscapes
// Description: Decode escapes in a literal in place.
// Parameter:   char* s                                 input string
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void decodeEscapes(char* s) {
	char* r = s;
	char* w = s;

	while (*r) {
		if (*r == '\\' && r[1] != EOS) {
			r++;
			if (*r >= '0' && *r <= '7') {
				int v = 0, n = 0;
				while (n < 3 && *r >= '0' && *r <= '7') {
					v = v * 8 + (*r - '0');
					r++;
					n++;
				}
				*w++ = (char)v;
				continue;
			}
			switch (*r) {
			case 't': *w++ = '\t'; break;
			case 'n': *w++ = '\n'; break;
			case 'r': *w++ = '\r'; break;
			default:  *w++ = *r;   break;	// \\ and \" and all other escapes: the character itself
			}
			r++;
		}
		else {
			*w++ = *r++;
		}
	}
	*w = EOS;
}

// Workfile counterpart: encode control characters, bytes from 0x7F on and backslashes as \ooo so
// the line-based PARSER-TABELLE remains robust and case-B reload restores the
// original content through decodeEscapes().
//-------------------------------------------------------------------------------------------------
// Function:    encodeTSField
// Description: Encode control characters for a workfile field.
// Parameter:   const char* in                          input string
//              char* out                               destination buffer
//              int outMax                              destination capacity
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void encodeTSField(const char* in, char* out, int outMax) {
	int n = 0;

	while (*in && n < outMax - 5) {
		unsigned char c = (unsigned char)*in;
		if (c < 32 || c >= 127 || c == '\\') {
			n += snprintf(out + n, outMax - n, "\\%03o", c);
		}
		else {
			out[n++] = *in;
		}
		in++;
	}
	out[n] = EOS;
}

// Remove line endings (\n and optional Windows \r); workfiles may come from
// either platform.
//-------------------------------------------------------------------------------------------------
// Function:    chompLine
// Description: Remove trailing line endings from a string.
// Parameter:   char* line                              input line or table row
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void chompLine(char* line) {
	size_t len = strlen(line);
	while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) {
		line[--len] = EOS;
	}
}

// Workfile metadata is read before the old file is opened for writing.
static char savedWorkfileHeader[16384];
//-------------------------------------------------------------------------------------------------
// Function:    loadPreservedHeader
// Description: Preserve a structured workfile header without truncating its history.
// Parameter:   const char* path                         workfile path
// Return:      int                                     0 on success, -1 on read or size error
//-------------------------------------------------------------------------------------------------
static int loadPreservedHeader(const char* path) {
	FILE* fp;
	char line[4096];
	size_t used = 0;
	savedWorkfileHeader[0] = EOS;
	errno = 0;
	if (fopen_s(&fp, path, "r") != 0) return errno == ENOENT ? 0 : -1;
	if (!fgets(line, sizeof(line), fp)) {
		int failed = ferror(fp);
		fclose(fp);
		return failed ? -1 : 0;
	}
	if (strncmp(line, "#---", 4) != 0) {
		fclose(fp);
		return 0;
	}
	do {
		size_t n;
		if (line[0] != '#' || strncmp(line, "#===", 4) == 0) break;
		n = strlen(line);
		if ((n > 0 && line[n - 1] != '\n' && !feof(fp)) ||
		    n >= sizeof(savedWorkfileHeader) - used) {
			fclose(fp);
			return -1;
		}
		memcpy(savedWorkfileHeader + used, line, n);
		used += n;
		savedWorkfileHeader[used] = EOS;
	} while (fgets(line, sizeof(line), fp));
	if (ferror(fp)) {
		fclose(fp);
		return -1;
	}
	fclose(fp);
	return 0;
}

// Preserve the TESTS block from an old workfile BEFORE opening it with "w".
// Legacy CSV .lextab files have no [TESTS] block; finding nothing is harmless.
//-------------------------------------------------------------------------------------------------
// Function:    loadPreservedTests
// Description: Load preserved tests and configuration from a workfile.
// Parameter:   const char* path                        file path
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void loadPreservedTests(const char* path) {
	FILE* fp;
	char line[WORKFILE_LINE];
	int inTests = 0;
	int inUserCode = 0;
	int inLexer = 0;
	int inCgen = 0;

	testCaseCnt = 0;
	userCodeLen = 0;
	userCodeTruncated = 0;
	userCodeBuf[0] = EOS;
	lexerCfgLen = 0;
	lexerCfgBuf[0] = EOS;
	cgenCfgLen = 0;
	cgenCfgBuf[0] = EOS;
	if (fopen_s(&fp, path, "r") != 0) {
		return;					// no old work file -- nothing to preserve
	}
	while (fgets(line, WORKFILE_LINE, fp) != NULL) {
		chompLine(line);
		if (inUserCode) {
			if (strcmp(line, "[END]") == 0) {
				inUserCode = 0;
			}
			else {
				appendUserCodeLine(line);
			}
			continue;
		}
		if (inLexer) {
			if (strcmp(line, "[END]") == 0) {
				inLexer = 0;
			}
			else {
				appendLexerCfgLine(line);
			}
			continue;
		}
		if (inCgen) {
			if (strcmp(line, "[END]") == 0) {
				inCgen = 0;
			}
			else {
				appendCgenCfgLine(line);
			}
			continue;
		}
		if (line[0] == '[') {
			inTests = (strncmp(line, "[TESTS]", 7) == 0);
			inUserCode = (strncmp(line, "[USER-CODE]", 11) == 0);
			inLexer = (strncmp(line, "[LEXER]", 7) == 0);
			inCgen = (strncmp(line, "[CODEGEN]", 9) == 0);
			continue;
		}
		if (inTests && strncmp(line, "TEST", 4) == 0) {
			char* firstQuote = strchr(line, '"');
			char* lastQuote = strrchr(line, '"');
			if (firstQuote != NULL && lastQuote != NULL && lastQuote > firstQuote
				&& testCaseCnt < MAX_TESTS) {
				size_t n = (size_t)(lastQuote - firstQuote - 1);
				if (n > TEST_INPUT_LEN - 1) n = TEST_INPUT_LEN - 1;
				memcpy(testCases[testCaseCnt].input, firstQuote + 1, n);
				testCases[testCaseCnt].input[n] = EOS;
				testCases[testCaseCnt].expectOk = (strstr(lastQuote + 1, "FAIL") == NULL);
				testCaseCnt++;
			}
		}
	}
	fclose(fp);
	if (userCodeTruncated) {
		printf("WARNING: [USER-CODE] is larger than %d bytes and was truncated.\n", USER_CODE_LEN - 1);
	}
}

// Collect distinct terminals (TS + RNG) from the completed parser table. This
// feeds the TS-SYMBOLTABELLE and later the table-based lexer (pass 1).
//-------------------------------------------------------------------------------------------------
// Function:    tsSymbolIndexOf
// Description: Find a terminal symbol in a table.
// Parameter:   char tsList[][IDENT_LEN + 1]            terminal symbol table
//              int tsCnt                               number of symbols
//              const char* sym                         symbol to find
// Return:      int: symbol index, or -1 when absent
//-------------------------------------------------------------------------------------------------
int tsSymbolIndexOf(char tsList[][IDENT_LEN + 1], int tsCnt, const char* sym) {
	int i;
	for (i = 0; i < tsCnt; i++) {
		if (strcmp(tsList[i], sym) == 0) return i;
	}
	return -1;
}

// Write the complete workfile. fp is already open with "w"; it must be opened
// only AFTER loadPreservedTests(), or the old TESTS block is lost.
//-------------------------------------------------------------------------------------------------
// Function:    writeWorkfile
// Description: Write parser tables and preserved data to a workfile.
// Parameter:   FILE* fp                                output stream
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void writeWorkfile(FILE* fp) {
	static char tsList[LEXTAB_LEN][IDENT_LEN + 1];
	static char tsMode[LEXTAB_LEN][4];
	int tsCnt = 0;
	int i;

	if (savedWorkfileHeader[0] != EOS) {
		size_t n = strlen(savedWorkfileHeader);
		fprintf(fp, "%s", savedWorkfileHeader);
		if (savedWorkfileHeader[n - 1] != '\n') fputc('\n', fp);
	}
	fprintf(fp, "#================================================================================\n");
	fprintf(fp, "# EBNF work file generated by the parser generator.\n");
	fprintf(fp, "# The [TESTS] and [USER-CODE] sections can be edited and are preserved\n");
	fprintf(fp, "# when regenerating this file.\n");
	fprintf(fp, "# User code and generation options are stored in separate sections.\n");
	fprintf(fp, "# When an EBNF file exists it defines the grammar; otherwise the parser\n");
	fprintf(fp, "# table in this file can be loaded directly.\n");
	fprintf(fp, "#================================================================================\n\n");

	// Block 1: EBNF-QUELLTEXT (collected by rule() during parsing)
	fprintf(fp, "[EBNF-SOURCE]\n");
	fprintf(fp, "%s", quelltextBuf);
	if (quelltextLen > 0 && quelltextBuf[quelltextLen - 1] != EOL) {
		fprintf(fp, "\n");
	}
	fprintf(fp, "[END]\n\n");
	fprintf(fp, "[EBNF-RAW-SOURCE]\n");
	if (rawEbnfLen > 0) fprintf(fp, "%s", rawEbnfBuf);
	fprintf(fp, "\n[END]\n\n");

	// Block 2: TS-SYMBOLTABELLE (distinct terminals, first-occurrence order)
	for (i = 0; i < aktTabIndex; i++) {
		if ((strcmp(lexTab[i].mode, "TS") == 0 || strcmp(lexTab[i].mode, "RNG") == 0)
			&& tsSymbolIndexOf(tsList, tsCnt, lexTab[i].TS) < 0 && tsCnt < LEXTAB_LEN) {
			strncpy_s(tsList[tsCnt], sizeof(tsList[tsCnt]), lexTab[i].TS, IDENT_LEN);
			strcpy_s(tsMode[tsCnt], sizeof(tsMode[tsCnt]), lexTab[i].mode);
			tsCnt++;
		}
	}
	fprintf(fp, "[TS-SYMBOL-TABLE]\n");
	fprintf(fp, "# nr  typ  symbol\n");
	for (i = 0; i < tsCnt; i++) {
		char enc[2 * IDENT_LEN + 8];
		encodeTSField(tsList[i], enc, (int)sizeof(enc));
		fprintf(fp, "%-4d %-4s %s\n", i, tsMode[i], enc);
	}
	fprintf(fp, "[END]\n\n");

	// Block 3: NTS-SYMBOLTABELLE (ruleSymbols: rule name and start row)
	fprintf(fp, "[NTS-SYMBOL-TABLE]\n");
	fprintf(fp, "# index  starting line  name\n");
	for (i = 0; i < ruleSymbolCnt; i++) {
		fprintf(fp, "%-4d %-11d %s\n", i, ruleSymbols[i].addr, ruleSymbols[i].name);
	}
	fprintf(fp, "[END]\n\n");

	// Block 4: PARSER-TABELLE (internal integer values unchanged, symbol = row remainder)
	fprintf(fp, "[PARSER-TABLE]\n");
	fprintf(fp, "# line true false addr rngLo rngHi rule mode symbol\n");
	fprintf(fp, "# Control characters and backslashes in symbols use octal escapes.\n");
	for (i = 0; i < aktTabIndex; i++) {
		char enc[2 * IDENT_LEN + 8];
		encodeTSField(lexTab[i].TS, enc, (int)sizeof(enc));
		fprintf(fp, "%-5d %-5d %-5d %-5d %-5d %-5d %-16s %-4s %s\n",
			i,
			lexTab[i].trueAction,
			lexTab[i].falseAction,
			lexTab[i].callAddr,
			(strcmp(lexTab[i].mode, "RNG") == 0) ? (int)(unsigned char)lexTab[i].rangeLo : 0,
			(strcmp(lexTab[i].mode, "RNG") == 0) ? (int)(unsigned char)lexTab[i].rangeHi : 0,
			strlen(lexTab[i].ident) ? lexTab[i].ident : "-",
			lexTab[i].mode,
			enc);
	}
	fprintf(fp, "[END]\n\n");

	// Block 5: TESTS (preserved from the old workfile and written unchanged)
	fprintf(fp, "[TESTS]\n");
	fprintf(fp, "# TEST \"<input>\" OK|FAIL -- executed automatically during each run.\n");
	for (i = 0; i < testCaseCnt; i++) {
		fprintf(fp, "TEST \"%s\" %s\n", testCases[i].input, testCases[i].expectOk ? "OK" : "FAIL");
	}
	fprintf(fp, "[END]\n");

	// Block 6: LEXER configuration (preserved verbatim and passed to
	// lexParseConfig() before code generation; see codegen.h/docs/PARSEC_ARCHITECTURE.md section 4)
	fprintf(fp, "\n[LEXER]\n");
	if (lexerCfgLen == 0) {
		fprintf(fp, "# Optional whitespace and comment handling in the generated parser.\n");
		fprintf(fp, "# WHITESPACE = \" \\t\\r\\n\"\n");
		fprintf(fp, "# TOKEN ident            (the rule is lexical and characters must be adjacent)\n");
		fprintf(fp, "# COMMENT LINE = \"//\"\n");
		fprintf(fp, "# COMMENT BLOCK = \"(*\" \"*)\"          (NESTED enables nesting)\n");
	}
	else {
		fprintf(fp, "%s", lexerCfgBuf);
	}
	fprintf(fp, "[END]\n");

	// Block 6b: CODEGEN options (preserved verbatim and parsed by cgenParseConfig())
	fprintf(fp, "\n[CODEGEN]\n");
	if (cgenCfgLen == 0) {
		fprintf(fp, "# Optional code-generation settings.\n");
		fprintf(fp, "# Additional target-specific assembly output can be selected here.\n");
		fprintf(fp, "# M68K PSECT = name      (section name; default: <basename>_p)\n");
	}
	else {
		fprintf(fp, "%s", cgenCfgBuf);
	}
	fprintf(fp, "[END]\n");

	// Block 7: USER-CODE. Content remains deliberately raw so C, 68k and future
	// action metadata can be stored without requiring EBNF parser knowledge.
	fprintf(fp, "\n[USER-CODE]\n");
	if (userCodeLen == 0) {
		fprintf(fp, "# Semantic action example:\n");
		fprintf(fp, "# ACTION AFTER <rule> CALL <name>\n");
		fprintf(fp, "# ROUTINE C <name>\n");
		fprintf(fp, "# void <name>(const char* start, const char* end) { /* ... */ }\n");
		fprintf(fp, "# END\n");
		fprintf(fp, "# ROUTINE M68K <name>\n");
		fprintf(fp, "# <name>:\t; a0 points to the end of matched text and must be preserved\n");
		fprintf(fp, "#\trts\n");
		fprintf(fp, "# END\n");
	}
	else {
		fprintf(fp, "%s", userCodeBuf);
		if (userCodeTruncated) fprintf(fp, "# WARNING: input was larger than %d bytes.\n", USER_CODE_LEN - 1);
	}
	fprintf(fp, "[END]\n");
}

// Case B: reconstruct left-recursion edges from the loaded table.
// Idea: a failure consumes no input. Everything reachable from a rule start
// using only falseAction edges is at the rule's first position. Each NTS row
// on this path creates a rule-to-target edge, with the same semantics as normal
// parsing through firstPos. The documented empty-rule limitation also applies.
//-------------------------------------------------------------------------------------------------
// Function:    rebuildFirstEdgesFromTable
// Description: Rebuild the first-position graph from a loaded table.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void rebuildFirstEdgesFromTable() {
	static int visited[LEXTAB_LEN];
	int r, row, i;

	firstEdgeCnt = 0;
	ruleNameListCnt = 0;
	for (r = 0; r < aktTabIndex; r++) {
		if (strlen(lexTab[r].ident) == 0) continue;
		addRuleNameIfNew(lexTab[r].ident);
		for (i = 0; i < aktTabIndex; i++) visited[i] = 0;
		row = r;
		while (row >= 0 && row < aktTabIndex && !visited[row]) {
			visited[row] = 1;
			if (strcmp(lexTab[row].mode, "NTS") == 0) {
				addFirstEdge(lexTab[r].ident, lexTab[row].TS);
			}
			row = lexTab[row].falseAction;		// failure edges do not consume input
		}
	}
}

// Case B: load the PARSER-TABELLE and EBNF-QUELLTEXT blocks directly from the
// workfile when no .ebnf exists. Return 1 on success, or 0 for a legacy CSV
// file, an invalid new-format workfile, or an unreadable file.
//-------------------------------------------------------------------------------------------------
// Function:    loadWorkfileAsGrammar
// Description: Load a parser table from a workfile.
// Parameter:   const char* path                        file path
// Return:      int: load status
//-------------------------------------------------------------------------------------------------
int loadWorkfileAsGrammar(const char* path) {
	FILE* fp;
	char line[WORKFILE_LINE];
	enum { BLK_NONE, BLK_QUELLTEXT, BLK_ROHQUELLTEXT, BLK_PARSERTAB, BLK_SONST } blk = BLK_NONE;
	int rowsLoaded = 0;

	if (fopen_s(&fp, path, "r") != 0) {
		return 0;
	}
	aktTabIndex = 0;
	quelltextLen = 0;
	quelltextBuf[0] = EOS;
	rawEbnfLen = 0;
	rawEbnfBuf[0] = EOS;

	while (fgets(line, WORKFILE_LINE, fp) != NULL) {
		chompLine(line);
		if (line[0] == '[') {
			if (strncmp(line, "[EBNF-SOURCE]", 13) == 0)      blk = BLK_QUELLTEXT;
			else if (strncmp(line, "[EBNF-RAW-SOURCE]", 17) == 0) blk = BLK_ROHQUELLTEXT;
			else if (strncmp(line, "[PARSER-TABLE]", 14) == 0) blk = BLK_PARSERTAB;
			else                                                 blk = BLK_SONST;
			continue;
		}
		if (blk == BLK_QUELLTEXT) {
			appendQuelltext(line);
			appendQuelltext("\n");
		}
		else if (blk == BLK_ROHQUELLTEXT) {
			if (rawEbnfLen + (int)strlen(line) + 1 < QUELLTEXT_BUF_SIZE - 1) {
				strcpy_s(rawEbnfBuf + rawEbnfLen, sizeof(rawEbnfBuf) - (size_t)rawEbnfLen, line);
				rawEbnfLen += (int)strlen(line);
				rawEbnfBuf[rawEbnfLen++] = '\n';
				rawEbnfBuf[rawEbnfLen] = EOS;
			}
		}
		else if (blk == BLK_PARSERTAB) {
			int nr, tA, fA, addr, lo, hi, consumed = -1;
			char identBuf[IDENT_LEN + 1];
			char modeBuf[8];
			if (line[0] == '#' || line[0] == EOS) continue;
			if (sscanf(line, "%d %d %d %d %d %d %32s %7s %n",
				&nr, &tA, &fA, &addr, &lo, &hi, identBuf, modeBuf, &consumed) >= 8
				&& consumed >= 0 && aktTabIndex < LEXTAB_LEN) {
				TabEntry* e = &lexTab[aktTabIndex];
				if (strcmp(identBuf, "-") == 0) {
					e->ident[0] = EOS;
				}
				else {
					strncpy_s(e->ident, sizeof(e->ident), identBuf, IDENT_LEN);
				}
				// Keep mode as persistent static strings, never pointers into buffers.
				if (strcmp(modeBuf, "TS") == 0)       e->mode = (char*)"TS";
				else if (strcmp(modeBuf, "NTS") == 0) e->mode = (char*)"NTS";
				else if (strcmp(modeBuf, "RNG") == 0) e->mode = (char*)"RNG";
				else {
					printf("ERROR: work file line %d: unknown mode '%s'\n", nr, modeBuf);
					errorCnt++;
					continue;
				}
				e->trueAction = tA;
				e->falseAction = fA;
				e->callAddr = addr;
				e->rangeLo = (char)lo;
				e->rangeHi = (char)hi;
				e->ambigF = 0;		// parse-time flag; not serialized
				strncpy_s(e->TS, sizeof(e->TS), line + consumed, IDENT_LEN);
				decodeEscapes(e->TS);	// reverse the encoding used when writing
				aktTabIndex++;
				rowsLoaded++;
			}
		}
	}
	fclose(fp);

	if (rowsLoaded == 0) {
		printf("ERROR: '%s' contains no [PARSER-TABLE] block (old CSV file?)\n", path);
		return 0;
	}
	return 1;
}

// Run all TEST rows through the stack machine and compare the expected result.
// Return the number of mismatches (0 means all tests passed).
//-------------------------------------------------------------------------------------------------
// Function:    runTests
// Description: Execute the preserved grammar test cases.
// Parameter:   void                                    no parameters
// Return:      int: number of mismatched tests
//-------------------------------------------------------------------------------------------------
int runTests() {
	int i, mismatches = 0;

	if (testCaseCnt == 0) {
		return 0;
	}
	printf("\n=== TESTS (%d test cases) ===\n", testCaseCnt);
	if (leftRecursionFound || errorCnt > 0) {
		printf("skipped: grammar is %s\n",
			leftRecursionFound ? "left-recursive" : "faulty");
		return 0;
	}
	for (i = 0; i < testCaseCnt; i++) {
		int pos = 0;
		int ok, fullOk;

		inputBuf = testCases[i].input;
		inputLen = (int)strlen(inputBuf);
		ok = execFrom(0, &pos);
		fullOk = (ok && pos == inputLen);
		if (fullOk == testCases[i].expectOk) {
			printf("PASS      TEST \"%s\" %s\n", testCases[i].input,
				testCases[i].expectOk ? "OK" : "FAIL");
		}
		else {
			printf("MISMATCH  TEST \"%s\" expected %s, got %s", testCases[i].input,
				testCases[i].expectOk ? "OK" : "FAIL", fullOk ? "OK" : "FAIL");
			if (ok && !fullOk) {
				printf(" (only %d of %d characters recognized)", pos, inputLen);
			}
			printf("\n");
			mismatches++;
		}
	}
	printf("=== %d/%d PASS%s ===\n", testCaseCnt - mismatches, testCaseCnt,
		mismatches ? ", MISMATCHES!" : "");
	return mismatches;
}

//------------------------------------------------------------------------------------------------
// NTS Collection
//------------------------------------------------------------------------------------------------
char identList[IDENT_LEN + 1][IDENTLIST_MAX + 2];
int identListCnt = 0;
//-------------------------------------------------------------------------------------------------
// Function:    addIdentList
// Description: Record the current identifier if capacity permits.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void addIdentList() {
	// printf("IDENT_LIST ADD %s \n", aktName);
	if (identListCnt < IDENTLIST_MAX) {
	//	strncpy_s(identList[identListCnt++], sizeof(identList[identListCnt++]), aktName, IDENT_LEN);
	}
}

//------------------------------------------------------------------------------------------------
// lineStack
//------------------------------------------------------------------------------------------------

#define LINESTACK_MAX 1024
int lineStack[LINESTACK_MAX];
int lineStackIndex = 0;

//-------------------------------------------------------------------------------------------------
// Function:    push
// Description: Push a parser-table row on the line stack.
// Parameter:   int line                                input line or table row
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void push(int line) {
	if (lineStackIndex < LINESTACK_MAX) {
		lineStack[lineStackIndex++] = line;
	}
	else {
		printf("LEX_ERROR >>> Stack Overflow");
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    pop
// Description: Pop a parser-table row from the line stack.
// Parameter:   void                                    no parameters
// Return:      int: popped row, or -1 on underflow
//-------------------------------------------------------------------------------------------------
int pop() {
	if (lineStackIndex > 0) {
		return lineStack[--lineStackIndex];
	}
	else {
		printf("LEX_ERROR >>> Stack underflow");
		return -1;
	}
}


//------------------------------------------------------------------------------------------------
// Pharser
//------------------------------------------------------------------------------------------------

void literal();
void ident();
void block();
void repeat();
void option();
void factor();
void term();
void expression();
void rule();
void patchLocalTrue(int fromRow, int toRowExclusive, int target);
void patchLocalFalse(int fromRow, int toRowExclusive, int target);

//-------------------------------------------------------------------------------------------------
// Function:    restart
// Description: Check whether the current token allows parser recovery.
// Parameter:   void                                    no parameters
// Return:      int: nonzero when recovery is possible
//-------------------------------------------------------------------------------------------------
int restart() {
	int i = 0;
	while (restartToken[i]) {
		if (aktToken == restartToken[i++]) {
			return 1;
		}
	}
	return 0;
}

//-------------------------------------------------------------------------------------------------
// Function:    errorMsg
// Description: Report a syntax error and seek a recovery token.
// Parameter:   const char* msg                         diagnostic message
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void errorMsg(const char* msg) {
	printf("<< %s expected. >>", msg);
	errorCnt++;
	while (!restart()) {
		lexikalischeAnalyse();
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    test
// Description: Require a token and report an error if it is absent.
// Parameter:   int checkTS                             required token
//              const char* msg                         diagnostic message
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void test(int checkTS, const char* msg) {
	if (aktToken != checkTS) {
		errorMsg(msg);
	}
	else {
		lexikalischeAnalyse();
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    ebnfSyntax
// Description: Parse the input grammar.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void ebnfSyntax() {

	restartToken[0] = TOKEN_END;
	restartToken[1] = TOKEN_EXIT;
	restartToken[2] = EOS;

	getAktChar();
	lexikalischeAnalyse();
	while (aktToken != TOKEN_EXIT) {
		rule();
	}
	put();
}

//-------------------------------------------------------------------------------------------------
// Function:    rule
// Description: Parse and record a grammar rule.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void rule() {
	char bracketedName[IDENT_LEN + 3];
	int ruleStart = aktTabIndex;

	clearLst();
	test(TOKEN_IDENT, (char *)"IDENT ident ");
	addIdentList();
	sprintf_s(bracketedName, sizeof(bracketedName), "<%s>", aktName);		// the listing always shows an NTS as <name>
	addLst(bracketedName, 32);
	strncpy_s(aktRule, sizeof(aktRule), aktName, IDENT_LEN);
	strncpy_s(currentDefRule, sizeof(currentDefRule), aktName, IDENT_LEN);
	addRuleNameIfNew(currentDefRule);
	firstPos = 1;
	ambigFalseWarned = 0;
	test(TOKEN_EQUAL, (char *)"EQUAL Symbol =");
	addLst((const char*)"=", 0);
	expression();
	if (aktToken == TOKEN_END) {
		put();
		test(TOKEN_END, (char *)"END Symbol .");
		
		// Scan the ENTIRE rule, not only its last row: a final {..}/[..]/(..)
		// as the rule's final construct patches its own falseAction/trueAction
		// (loop/group end) to aktTabIndex at patch time. If nothing follows in
		// THIS rule, that would incorrectly target the next rule. The dangling
		// reference need not be on the final row, for example in "X = A {B A}.".
		{
			int i;
			for (i = ruleStart; i < aktTabIndex; i++) {
				if (lexTab[i].trueAction >= aktTabIndex) {
					lexTab[i].trueAction = STAT_TRUE;
				}
				if (lexTab[i].falseAction >= aktTabIndex) {
					lexTab[i].falseAction = STAT_TRUE;
				}
			}
		}
		
		// strncpy_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), ".", IDENT_LEN);
		// aktTabIndex++;

		addLst((const char*)".", 0);
		printf("%s\n\n", lst);
		fprintf(fpLst, "%s\n\n", lst);
		appendQuelltext(lst);
		appendQuelltext("\n\n");
	}
	astFinishRule(currentDefRule);

}

int expressionCount = 0;
//-------------------------------------------------------------------------------------------------
// Function:    expression
// Description: Parse grammar alternatives.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void expression() {
	int entryFirstPos = firstPos;		// Every alternative starts at the same first position.
	int altStart = aktTabIndex;		// Start row of the current alternative.
	int astM = astMark();			// collect all alternatives in the AST

	push(aktTabIndex);
	term();

	while (aktToken == TOKEN_OR) {
		// This alternative has been parsed (aktToken now points to '|').
		// Apply this to the ENTIRE row range of the alternative, not only its
		// start row. Earlier code incorrectly completed multi-factor alternatives
		// after the first factor and damaged complex first-factor wiring.
		//  - success (STAT_TRUE or a dangling forward reference beyond the end)
		//    completes the selection;
		//  - failure without consumption (STAT_FALSE) starts the next alternative;
		//  - committed failures (STAT_ERROR) remain errors.
		patchLocalTrue(altStart, aktTabIndex, STAT_TRUE);
		patchLocalFalse(altStart, aktTabIndex, aktTabIndex);

		if (expressionCount == 0) {
			addLst("\n", 34);
		}
		addLst("|", 0);
		lexikalischeAnalyse();
		expressionCount++;
		firstPos = entryFirstPos;
		altStart = aktTabIndex;		// Remember the next alternative's start row.
		term();
		expressionCount--;
	}
	// Last (or only) alternative: term() has already set its start row correctly
	// already set the start row (internal sequence continuation or STAT_FALSE
	// outward). rule() redirects a dangling trueAction at rule end to STAT_TRUE;
	// nothing else is needed here except balancing the stack.
	if (lineStackIndex > 0) {
		pop();
	}
	astGroupAlt(astM);
}

//-------------------------------------------------------------------------------------------------
// Function:    term
// Description: Parse a sequence of grammar factors.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void term(void) {

	int last = 0;
	int firstFactorComplex;
	int committed = 0;		// has an earlier factor of this sequence surely consumed input?
	int hadSkippable = 0;	// did this sequence already contain a skippable group?
	int factorStart;
	int wasAmbig;
	int i;
	int astM = astMark();	// collect all factors in the AST

	if (aktToken == TOKEN_END) {
		return;
	}

	push(aktTabIndex);
	factor();
	firstFactorComplex = lastFactorWasComplex;	// Read immediately after the FIRST factor,
																// before later factor() calls overwrite it.
	if (lastFactorSkippable) hadSkippable = 1;
	else committed = 1;

	while (aktToken == TOKEN_IDENT || aktToken == TOKEN_LITERAL || aktToken == TOKEN_BLOCKON || aktToken == TOKEN_REPEATON || aktToken == TOKEN_OPTIONON || aktToken == TOKEN_SEQ) {
		// Pre-wire the next factor: success -> next row. On failure:
		// As long as only skippable groups preceded this factor, no input has been
		// consumed: use STAT_FALSE so another alternative may be tried. After a
		// definitely consuming factor, use STAT_ERROR and do not backtrack. This
		// avoids treating committed input as an alternative failure.
		wasAmbig = (!committed && hadSkippable);
		lexTab[aktTabIndex].trueAction = aktTabIndex+1;
		lexTab[aktTabIndex].falseAction = committed ? STAT_ERROR : STAT_FALSE;

		if (aktToken == TOKEN_SEQ) {
			lexikalischeAnalyse();
		}
		if (aktToken == TOKEN_IDENT || aktToken == TOKEN_LITERAL || aktToken == TOKEN_BLOCKON || aktToken == TOKEN_REPEATON || aktToken == TOKEN_OPTIONON) {
			factorStart = aktTabIndex;
			factor();
			if (committed) {
				// Block-internal failure-without-consumption rows (F) are committed
				// after a definitely consuming factor; otherwise later alternative
				// dispatch could continue with already consumed input.
				patchLocalFalse(factorStart, aktTabIndex, STAT_ERROR);
			}
			else if (wasAmbig) {
				// A factor preceded only by skippable groups is runtime-ambiguous because
				// a group may have consumed input. Mark its F rows and warn only when
				// they actually become row jumps.
				for (i = factorStart; i < aktTabIndex; i++) {
					if (lexTab[i].falseAction == STAT_FALSE) {
						lexTab[i].ambigF = 1;
					}
				}
			}
			if (lastFactorSkippable) hadSkippable = 1;
			else committed = 1;
		}
	}
	if (lineStackIndex > 0) {
		last = pop();
		// Apply this only when the FIRST factor was simple (ident/literal) and has
		// not set its own actions. Complex factors (block/repeat/option) already
		// wired themselves correctly; changing them here would break that wiring.
		if (!firstFactorComplex) {
			lexTab[last].trueAction = last+1;
			lexTab[last].falseAction = STAT_FALSE;
		}
	}
	astGroupSeq(astM);

}

//-------------------------------------------------------------------------------------------------
// Function:    factor
// Description: Parse a grammar factor.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void factor() {
	// Every identifier and literal takes one table row. Without this check a
	// grammar with more rows than LEXTAB_LEN wrote behind lexTab and crashed
	// later without a message (found with the QCC grammar at 1024 rows).
	if (aktTabIndex >= LEXTAB_LEN - 2) {
		fprintf(stderr, "ERROR: grammar too large, more than %d parser table rows (LEXTAB_LEN)\n", LEXTAB_LEN - 2);
		exit(1);
	}
	switch (aktToken) {
	case TOKEN_IDENT:
		ident();
		aktTabIndex++;
		break;
	case TOKEN_BLOCKON:
		block();
		break;
	case TOKEN_REPEATON:
		repeat();
		break;
	case TOKEN_OPTIONON:
		option();
		break;
	case TOKEN_LITERAL:
		literal();
		aktTabIndex++;
		break;
	default:
		errorMsg((char *)"IDENT or BLOCK or REPEAT or OPTION or LITERAL");
	}

}

// Post-processing for block()/repeat()/option(): expression() sets the last
// (or only) alternative's trueAction to STAT_TRUE, or leaves falseAction as
// STAT_FALSE, because it cannot know whether it is inside a (..)/{..}/[..]
// construct rather than at the end of the complete rule. STAT_TRUE would
// incorrectly finish the whole rule at runtime when used inside a group. These
// functions redirect open STAT_TRUE/STAT_FALSE entries in the completed range
// to the meaning required by the current context (see the callers).
//-------------------------------------------------------------------------------------------------
// Function:    patchLocalTrue
// Description: Resolve success transitions within a local group.
// Parameter:   int fromRow                             first row
//              int toRowExclusive                      row after the last row
//              int target                              transition target
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void patchLocalTrue(int fromRow, int toRowExclusive, int target) {
	int i;
	for (i = fromRow; i < toRowExclusive; i++) {
		// STAT_TRUE means a nested alternative was short-circuited to this point.
		// A dangling target (>= toRowExclusive) is a nested term's next-row
		// placeholder, which does not exist yet. Resolve it here in the local
		// group context instead of leaving it to the outer rule cleanup.
		if (lexTab[i].trueAction == STAT_TRUE || lexTab[i].trueAction >= toRowExclusive) {
			lexTab[i].trueAction = target;
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    patchLocalFalse
// Description: Resolve failure transitions within a local group.
// Parameter:   int fromRow                             first row
//              int toRowExclusive                      row after the last row
//              int target                              transition target
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void patchLocalFalse(int fromRow, int toRowExclusive, int target) {
	int i;
	for (i = fromRow; i < toRowExclusive; i++) {
		if (lexTab[i].falseAction == STAT_FALSE) {
			// If a failure after a skippable group is redirected to a REAL row,
			// redirected (next alternative or continuation after [..]/{..}), the
			// machine may continue with consumed input if the group matched at
			// runtime. The flat table has no reset point for this known limitation;
			// issue a clear warning.
			if (target >= 0 && lexTab[i].ambigF && !ambigFalseWarned) {
				printf("WARNING: rule '%s': mandatory factor after a skippable group ([..]/{..})\n"
					"         before an alternative/enclosing group: if the group consumes\n"
					"         input and the factor fails, the position is NOT\n"
					"         reset (possible false accept). Consider rewriting the grammar.\n",
					currentDefRule);
				ambigFalseWarned = 1;
			}
			lexTab[i].falseAction = target;
		}
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    block
// Description: Parse a required parenthesized group.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void block(void) {
	int blockStart = aktTabIndex;

	addLst("(", 0);

	// Inherit firstPos unchanged from the surrounding context: once a terminal
	// was consumed (firstPos==0), the contents of "(...)" are no longer reachable
	// at the outer rule's first position.
	lexikalischeAnalyse();
	expression();
	test(TOKEN_BLOCKOFF, (char *)"BLOCKOFF Symbol )");
	addLst(")", 0);
	firstPos = 0;		// a required block breaks a left-recursion chain

	// Success continues with the next factor after the block (aktTabIndex points
	// there because nothing has been written yet). Failure remains
	// STAT_FALSE/STAT_ERROR: a required block that does not match must fail the
	// enclosing rule, as intended for "(...)" unlike "[...]"/"{...}".
	patchLocalTrue(blockStart, aktTabIndex, aktTabIndex);
	lastFactorWasComplex = 1;
	lastFactorSkippable = 0;	// a required group normally consumes input on success
}

//-------------------------------------------------------------------------------------------------
// Function:    repeat
// Description: Parse a repeated group.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void repeat() {
	int repStart = aktTabIndex;
	int savedFirstPos = firstPos;

	addLst("{", 0);

	// Inherit firstPos from the caller; see block().
	lexikalischeAnalyse();
	expression();
	test(TOKEN_REPEATOFF, (char *)"REPEATOFF Symbol }");
	addLst("}", 0);
	firstPos = savedFirstPos;	// {..} is skippable; first position remains unchanged.

	// Success returns to the beginning of the repeated content for another try.
	// Failure is normal loop termination, not an error; zero matches are allowed.
	patchLocalTrue(repStart, aktTabIndex, repStart);
	patchLocalFalse(repStart, aktTabIndex, aktTabIndex);
	lastFactorWasComplex = 1;
	lastFactorSkippable = 1;	// {..} may match zero times
	astWrapRep();
}

//-------------------------------------------------------------------------------------------------
// Function:    option
// Description: Parse an optional group.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void option() {
	int optStart = aktTabIndex;
	int savedFirstPos = firstPos;

	addLst("[", 0);

	// Inherit firstPos from the caller; see block().
	lexikalischeAnalyse();
	expression();
	test(TOKEN_OPTIONOFF, (char *)"OPTIONOFF Symbol ]");
	addLst("]", 0);
	firstPos = savedFirstPos;	// [..] is skippable; first position remains unchanged.

	// Both success and failure continue with the next factor: an option matches
	// zero or one times, so failure is not an error.
	patchLocalTrue(optStart, aktTabIndex, aktTabIndex);
	patchLocalFalse(optStart, aktTabIndex, aktTabIndex);
	lastFactorWasComplex = 1;
	lastFactorSkippable = 1;	// [..] may match zero times
	astWrapOpt();
}

//-------------------------------------------------------------------------------------------------
// Function:    ident
// Description: Parse a rule identifier.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void ident() {
	char bracketedName[IDENT_LEN + 3];

	if (firstPos) {
		addFirstEdge(currentDefRule, aktName);
	}
	firstPos = 0;
	lastFactorWasComplex = 0;
	lastFactorSkippable = 0;
	astPushNTS(aktName);
	sprintf_s(bracketedName, sizeof(bracketedName), "<%s>", aktName);		// the listing always shows an NTS as <name>
	addLst(bracketedName, 0);
	put();
	lexikalischeAnalyse();
}

//-------------------------------------------------------------------------------------------------
// Function:    literal
// Description: Parse a literal or character range.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void literal() {
	char loChar[IDENT_LEN + 1];
	char loRaw[IDENT_LEN + 1];

	firstPos = 0;
	lastFactorWasComplex = 0;
	lastFactorSkippable = 0;
	strncpy_s(loRaw, sizeof(loRaw), aktString, IDENT_LEN);		// original spelling for the listing
	strncpy_s(loChar, sizeof(loChar), aktString, IDENT_LEN);
	decodeEscapes(loChar);						// decode for the table and AST
	lexikalischeAnalyse();		// look ahead for the range operator

	if (aktToken == TOKEN_RANGE) {
		lexikalischeAnalyse();	// consume '~'
		if (aktToken != TOKEN_LITERAL) {
			errorMsg((char *)"LITERAL expected after '~' (character range)");
			return;
		}
		else {
			char hiChar[IDENT_LEN + 1];
			char hiRaw[IDENT_LEN + 1];
			strncpy_s(hiRaw, sizeof(hiRaw), aktString, IDENT_LEN);
			strncpy_s(hiChar, sizeof(hiChar), aktString, IDENT_LEN);
			decodeEscapes(hiChar);

			astPushRNG(loChar[0], hiChar[0]);
			strcat_s(lst, sizeof(lst), " \"");
			strcat_s(lst, sizeof(lst), loRaw);
			strcat_s(lst, sizeof(lst), "\"~\"");
			strcat_s(lst, sizeof(lst), hiRaw);
			strcat_s(lst, sizeof(lst), "\"");

			if (errorCnt == 0) {
				if (strlen(aktRule)) {
					strncpy_s(lexTab[aktTabIndex].ident, sizeof(lexTab[aktTabIndex].ident), aktRule, IDENT_LEN);
					aktRule[0] = EOS;
				}
				else {
					lexTab[aktTabIndex].ident[0] = EOS;
				}
				lexTab[aktTabIndex].mode = (char *)"RNG";
				lexTab[aktTabIndex].rangeLo = loChar[0];
				lexTab[aktTabIndex].rangeHi = hiChar[0];
				strcpy_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), "\"");
				strncat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), loChar, IDENT_LEN);
				strcat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), "\"~\"");
				strncat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), hiChar, IDENT_LEN);
				strcat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), "\"");
			}
			lexikalischeAnalyse();	// advance beyond the second literal
		}
	}
	else {
		astPushTS(loChar);
		strcat_s(lst, sizeof(lst), " \"");
		strcat_s(lst, sizeof(lst), loRaw);
		strcat_s(lst, sizeof(lst), "\"");

		if (errorCnt == 0) {
			if (strlen(aktRule)) {
				strncpy_s(lexTab[aktTabIndex].ident, sizeof(lexTab[aktTabIndex].ident), aktRule, IDENT_LEN);
				aktRule[0] = EOS;
			}
			else {
				lexTab[aktTabIndex].ident[0] = EOS;
			}
			lexTab[aktTabIndex].mode = (char *)"TS";
			strcpy_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), "\"");
			strncat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), loChar, IDENT_LEN);
			strcat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), "\"");
		}
		// aktToken already points to the next token; do not call
		// lexikalischeAnalyse() again here.
	}
}


//------------------------------------------------------------------------------------------------
// Lexical analysis
//------------------------------------------------------------------------------------------------
int flagEOF = 0;


//-------------------------------------------------------------------------------------------------
// Function:    isIdentChar
// Description: Check whether a character is valid in an identifier.
// Parameter:   char ch                                 character to check
// Return:      int: nonzero if accepted
//-------------------------------------------------------------------------------------------------
int isIdentChar(char ch) {
	if (isalnum(ch) || ch == '_' || ch == '$') {
		return 1;
	}
	else {
		return 0;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    isFirstIdentChar
// Description: Check whether a character may begin an identifier.
// Parameter:   char ch                                 character to check
// Return:      int: nonzero if accepted
//-------------------------------------------------------------------------------------------------
int isFirstIdentChar(char ch) {
	if (isalpha(ch) || ch == '_' || ch == '$') {
		return 1;
	}
	else {
		return 0;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    isLiteralDelimiter
// Description: Check whether a character delimits a literal.
// Parameter:   char ch                                 character to check
// Return:      int: nonzero if accepted
//-------------------------------------------------------------------------------------------------
int isLiteralDelimiter(char ch) {
	if (ch == '"') {
		return 1;
	}
	else {
		return 0;
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    lexikalischeAnalyse
// Description: Read the next grammar token.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void lexikalischeAnalyse() {
	int index = 0;

	// ignore spaces 
	while (isspace(aktChar) && aktChar != EOF) {
		getAktChar();
	};
	if (aktChar == EOF) {
		lastToken = aktToken;
		aktToken = TOKEN_EXIT;
		return;
	}
	// Check for identifiers.
	if (isFirstIdentChar(aktChar)) {
		aktName[index++] = aktChar;
		getAktChar();
		strcpy_s(lastName, sizeof(lastName), aktName);
		while (isIdentChar(aktChar)) {
			if (index < IDENT_LEN) {
				aktName[index++] = aktChar;
			}
			getAktChar();
		}
		aktName[index] = EOS;
		lastToken = aktToken;
		aktToken = TOKEN_IDENT;
	} else if (aktChar == '<') {
		// Alternative NTS spelling <name>; treat it as a normal identifier so the
		// parser and semantic analysis see no difference from a bare identifier.
		getAktChar();
		while (isIdentChar(aktChar)) {
			if (index < IDENT_LEN) {
				aktName[index++] = aktChar;
			}
			getAktChar();
		}
		aktName[index] = EOS;
		if (aktChar == '>') {
			getAktChar();
		}
		else {
			printf("LEX_ERROR: '>' expected after <%s\n", aktName);
		}
		lastToken = aktToken;
		aktToken = TOKEN_IDENT;
	} else if (isLiteralDelimiter(aktChar)) {
		// Literal
		getAktChar();
		strcpy_s(lastString, sizeof(lastString), aktString);
		while (!(aktChar == '"' && lastChar != '\\')) {
			if (index < IDENT_LEN) {
				aktString[index++] = aktChar;
			}
			getAktChar();
		}	
		aktString[index] = EOS;
		getAktChar();
		lastToken = aktToken;
		aktToken = TOKEN_LITERAL;
	} else {
		if (flagEOF) {
			lastToken = aktToken;
			aktToken = TOKEN_EXIT;
		}
		else {
			// Spezial Token
			lastToken = aktToken;
			switch (aktChar) {
				case '=': aktToken = TOKEN_EQUAL; 		break;
				case ',': aktToken = TOKEN_SEQ; 		break;
				case '|': aktToken = TOKEN_OR;			break;
				case '"': aktToken = TOKEN_QUOT;		break;
				case '(': aktToken = TOKEN_BLOCKON; 	break;
				case ')': aktToken = TOKEN_BLOCKOFF; 	break;
				case '[': aktToken = TOKEN_OPTIONON; 	break;
				case ']': aktToken = TOKEN_OPTIONOFF; 	break;
				case '{': aktToken = TOKEN_REPEATON; 	break;
				case '}': aktToken = TOKEN_REPEATOFF; 	break;
				case ';': aktToken = TOKEN_END; 		break;
				case '.': aktToken = TOKEN_END; 		break;
				case '~': aktToken = TOKEN_RANGE; 		break;	// Range operator; "-" is already
																// ISO 14977's set-difference operator.
				case EOF: aktToken = TOKEN_EXIT; 		break;
				default:  aktToken = TOKEN_ERROR;
					printf("LEX_ERROR: wrong character <%c>\n", aktChar);
			}
		}
		getAktChar();
	}
}


//------------------------------------------------------------------------------------------------
// Semantic analysis
//------------------------------------------------------------------------------------------------
int tableIdentFlag = 0;


//-------------------------------------------------------------------------------------------------
// Function:    put
// Description: Perform semantic analysis when no syntax error is present.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void put() {
	if (errorCnt == 0) {
		semantischeAnylyse();
	}
}

//-------------------------------------------------------------------------------------------------
// Function:    semantischeAnylyse
// Description: Update the parser table for the current token.
// Parameter:   void                                    no parameters
// Return:      void: no return
//-------------------------------------------------------------------------------------------------
void semantischeAnylyse() {

	switch (aktToken) {
	case TOKEN_IDENT:
		if (strlen(aktRule)) {
			strncpy_s(lexTab[aktTabIndex].ident, sizeof(lexTab[aktTabIndex].ident), aktRule, IDENT_LEN);
			aktRule[0] = '\0';
		}
		else {
			lexTab[aktTabIndex].ident[0] = '\0';
		}
		lexTab[aktTabIndex].mode = (char *)"NTS";
		strncpy_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), aktName, IDENT_LEN);
		//aktTabIndex++;
		break;

	case TOKEN_LITERAL:
		if (strlen(aktRule)) {
			strncpy_s(lexTab[aktTabIndex].ident, sizeof(lexTab[aktTabIndex].ident), aktRule, IDENT_LEN);
			aktRule[0] = EOS;
		}
		else {
			lexTab[aktTabIndex].ident[0] = EOS;
		}
		lexTab[aktTabIndex].mode = (char *)"TS";
		strcpy_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), "\"");
		strncat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), aktString, IDENT_LEN);
		strcat_s(lexTab[aktTabIndex].TS, sizeof(lexTab[aktTabIndex].TS), "\"");
		//aktTabIndex++;
		break;

	case TOKEN_START:
	case TOKEN_EQUAL:
	case TOKEN_SEQ:
	case TOKEN_OR:
	case TOKEN_BLOCKON:
	case TOKEN_BLOCKOFF:
	case TOKEN_OPTIONON:
	case TOKEN_OPTIONOFF:
	case TOKEN_REPEATON:
	case TOKEN_REPEATOFF:
	case TOKEN_QUOT:
	case TOKEN_END:
		break;
	case TOKEN_EXIT:
		resolveCallAddresses();
		checkLeftRecursion();
		printLexTab();
		tableReady = 1;
		break;
	case TOKEN_ERROR:
		break;
	default:
		break;
	}
}

//------------------------------------------------------------------------------------------------
// lexicalic scanner
//------------------------------------------------------------------------------------------------
#define CHARBUFFER_LEN   512
char sourceBuffer[CHARBUFFER_LEN];
char* sourcePtr;


int flagStartLineComment = 1;
const char* startLineCommentString = "#";
int flagRestLineComment = 1;
const char* restLineCommendString = "//";
int flagBlockComment = 1;
int flagBlockCommentActive = 0;
const char* startBlockCommandString = "/*";
const char* endBlockCommandString = "*/";
int lineCnt = 0;
int charLen = 0;


//-------------------------------------------------------------------------------------------------
// Function:    getNext
// Description: Read the next source character.
// Parameter:   void                                    no parameters
// Return:      char: next source character or end marker
//-------------------------------------------------------------------------------------------------
char getNext() {
	if (charLen > 0) {
		lastChar = aktChar;
		aktChar = *sourcePtr++;
		nextChar = *sourcePtr;
		charLen--;
		return aktChar;
	} else {
		if (flagEOF) {
			lastChar = aktChar;
			aktChar = EOF;
			nextChar = EOF;
			return aktChar;
		} else {
			sourcePtr = getAktLine();
			lastChar = aktChar;
			aktChar = *sourcePtr++;
			nextChar = *sourcePtr;
			charLen--;
			return aktChar;
		}
	}
}


//-------------------------------------------------------------------------------------------------
// Function:    getAktChar
// Description: Read and normalize the next source character.
// Parameter:   void                                    no parameters
// Return:      char: normalized character or end marker
//-------------------------------------------------------------------------------------------------
char getAktChar() {

	if (flagEOF || aktChar == EOF) {
		return EOF;
	}

	aktChar = getNext();

	// overread white chars 
	if (isspace(aktChar)) {
		while (isspace(nextChar)) {
			aktChar = getNext();
		}
		aktChar = ' ';
	}
	if (aktChar < 32 || aktChar > 127) {
		// Error, invalid character
		aktChar = '?';
	}
	return aktChar;
}

//-------------------------------------------------------------------------------------------------
// Function:    comment
// Description: Remove configured comments from the current source buffer.
// Parameter:   void                                    no parameters
// Return:      char *: filtered source buffer
//-------------------------------------------------------------------------------------------------
char * comment() {
	char* index;
	char* indexEnd;
	int len;

	// filter block Comment
	if (flagBlockCommentActive) {
		if (flagBlockComment) {
			// search for end block comment
			index = strstr(sourceBuffer, endBlockCommandString);
			if (index != NULL) {
				// End-block marker found; delete everything before it.
				strcpy_s(sourceBuffer, sizeof(sourceBuffer), index + strlen(endBlockCommandString));
				charLen = (int)strlen(sourceBuffer);
				flagBlockCommentActive = 0;
			} else {
				// End-block marker not found; delete the whole line.
				sourceBuffer[0] = EOS;
				charLen = 0;
			}
		}
	} else {
		if (flagBlockComment && strlen(startBlockCommandString) > 0 && strlen(endBlockCommandString) > 0) {
			// Search for the start of a block comment.
			index = strstr(sourceBuffer, startBlockCommandString);
			if (index != NULL) {
				// search for end block comment in same line
				indexEnd = strstr(sourceBuffer, endBlockCommandString);
				if (indexEnd != NULL) {
					// copy rest of line after start block
					len = (int)strlen(endBlockCommandString);
					indexEnd += len;
					// Use the remaining destination capacity so the text after a
					// block comment is retained.
					strcpy_s(index, sizeof(sourceBuffer) - (size_t)(index - sourceBuffer), indexEnd);
					charLen = (int)strlen(sourceBuffer);
				} else {
					// comment block aktive over more than one line						
					*index = EOS;
					charLen = (int)strlen(sourceBuffer);
					flagBlockCommentActive = 1;
				}
			}
		}
	}

	// Filter start-of-line comments only when the marker is the first non-space
	// character. Previously any '#' was treated as a comment, which could delete
	// a complete rule containing a quoted "#" literal.
	if (flagStartLineComment && strlen(startLineCommentString) > 0) {
		index = sourceBuffer;
		while (*index == ' ' || *index == '\t') {
			index++;
		}
		if (strncmp(index, startLineCommentString, strlen(startLineCommentString)) == 0) {
			// Start-of-line comment found; delete the whole line.
			sourceBuffer[0] = EOS;
			charLen = 0;
		}
	}

	// filter rest line comments
	if (flagRestLineComment && strlen(restLineCommendString) > 0) {
		// Search for a rest-of-line comment marker.
		index = strstr(sourceBuffer, restLineCommendString);
		if (index != NULL) {
			// Rest-of-line comment found; delete the remainder.
			*index = EOS;
			charLen = (int)strlen(sourceBuffer);
		}
	}
	return sourceBuffer;
}


char* readPtr = NULL;
//-------------------------------------------------------------------------------------------------
// Function:    getAktLine
// Description: Read the next source line into the scanner buffer.
// Parameter:   void                                    no parameters
// Return:      char *: current source buffer
//-------------------------------------------------------------------------------------------------
char* getAktLine() {

	while (charLen == 0 && !feof(fpIn)) {
		// Read until the buffer contains data or EOF is reached.
		lineCnt++;
		readPtr = fgets(sourceBuffer, CHARBUFFER_LEN, fpIn);
		if (readPtr != NULL) {
			charLen = (int)strlen(sourceBuffer);
			comment();
		} else {
			// Scan Error
			charLen = 0;
			break;
		}
	}
	if (charLen == 0 && feof(fpIn)) {
		// EOF.
		printf("EOF\n");
		flagEOF = true;
		sourceBuffer[0] = EOS;
		readPtr = sourceBuffer;
	}
	else if (charLen == 0 && !feof(fpIn)) {
		// Error: buffer is empty but EOF was not reached.
		printf("LINE %-3d %s Scanner read Error, \n", lineCnt, sourceBuffer);
		sourceBuffer[0] = EOL;
		readPtr = sourceBuffer;
	} else if (charLen > 0) {
		// Return buffer.
		//printf("LINE %-3d %s\n", lineCnt, sourceBuffer);
		readPtr = sourceBuffer;
	}
	return readPtr;
}
