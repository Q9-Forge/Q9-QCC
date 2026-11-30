//-------------------------------------------------------------------------------------------------
// File:        codegen.h
//
// Description: Interface of AST construction and code generation. parsec.cpp builds an AST
//              through astPush*/astGroup* calls during normal parsing;
//              genParserC()/genParser68k() then generate a backtracking recursive-descent parser
//              (C counterpart for validation, 68k assembly as the primary target).
// Owner:       afoe / cla
// Version:     1.10
//
// This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-07-19| 1.00| Initial version: AST stack API plus C and 68k backends                   | CF
// 26-11-29| 1.10| Header layout as in all files, comments in English                       | cla
//---------+-----+--------------------------------------------------------------------------+------
#ifndef CODEGEN_H
#define CODEGEN_H

//------------------------------------------------------------------------------------------------
// AST construction, called by parsec.cpp during parsing. Convention: factor()
// leaves exactly one node on the AST stack; term()/expression() group everything
// above astMark() with astGroupSeq()/astGroupAlt(); rule() closes with
// astFinishRule(). The AST is unused when errorCnt>0; these functions tolerate
// unbalanced calls during error recovery.
//------------------------------------------------------------------------------------------------
void astReset();
int  astMark();
void astPushTS(const char* text);
void astPushRNG(char lo, char hi);
void astPushNTS(const char* name);
void astGroupSeq(int mark);		// Stack[mark..] -> one SEQ node (a single node stays unchanged)
void astGroupAlt(int mark);		// Stack[mark..] -> one ALT node (a single node stays unchanged)
void astWrapOpt();				// top node -> [..]
void astWrapRep();				// top node -> {..}
void astFinishRule(const char* name);

//------------------------------------------------------------------------------------------------
// LEXER configuration from the workfile's [LEXER] block (see PARSEC_ARCHITECTURE.md section 4).
// buf is the complete raw block, with lines separated by \n; NULL/empty means
// no lexer configuration and preserves character-based generation. Return 1 on
// success and 0 on configuration error. Supported lines:
//   WHITESPACE = " \t\r\n"        characters skipped between symbols
//   TOKEN <rule>                  lexical rule root; its transitive closure is
//                                 generated without whitespace skipping
//   COMMENT LINE = "//"           object-language line comment through line end
//------------------------------------------------------------------------------------------------
int lexParseConfig(const char* buf);

//------------------------------------------------------------------------------------------------
// CODEGEN configuration from the workfile's [CODEGEN] block.
// buf = complete raw block content, NULL/empty = defaults. Supported lines:
//   M68K NATIVE             also write <base>_native.a in the native psect format
//   M68K PSECT = <name>     psect name (default: <basename>_p)
//   START = <rule>          Start rule (default: first grammar rule) -- applies to
//                           generated parsers AND the table test run
//------------------------------------------------------------------------------------------------
int cgenParseConfig(const char* buf);
int cgenWantNative();
const char* cgenStartRule();		// "" when not configured

//------------------------------------------------------------------------------------------------
// ACTIONS configuration from the workfile's [USER-CODE] block (see PARSEC_ARCHITECTURE.md section 5).
// buf = complete raw block content; NULL/empty means no actions. Supported lines:
//   ACTION AFTER <rule> CALL <name>     Call immediately after <rule> succeeds
//   ROUTINE C <name> ... END            raw C function void <name>(const char*,const char*)
//   ROUTINE M68K <name> ... END         raw 68k subroutine (label <name>:, a0=end, rts)
// Must be called BEFORE genParserC()/genParser68k(). Always returns 1 (errors become
// warnings and remove the affected action without aborting code generation).
//------------------------------------------------------------------------------------------------
int actionsParseConfig(const char* buf);

//------------------------------------------------------------------------------------------------
// Call code generation only for an error-free, non-left-recursive grammar.
// Return 1 on success and 0 on error (a diagnostic has already been printed).
// genParser68kNative is like genParser68k but uses the native psect format
// (nam/psect/ends and '*' comment lines); baseName is the path-free basename
// used for the default psect name.
//------------------------------------------------------------------------------------------------
int genParserC(const char* path);
int genParser68k(const char* path);
int genParser68kNative(const char* path, const char* baseName);

#endif // CODEGEN_H
