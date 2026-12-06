/*-------------------------------------------------------------------------------------------------
 * File:        qcc_backend_c.c
 *
 * Description: qirx86: x86-32 backend of the Q9 C compiler. Translates Q9 stack IR (.ir) into
 *              Intel-syntax x86-32 assembly (.sx86) for qox86. The IR stack is emulated on the
 *              machine stack; globals are addressed position-independently (CALL $+5 / POP /
 *              LEA), relocation is done by the assembler and linker. Reference semantics:
 *              tools/qccvm.py; opcodes: docs/IR_OPCODES.md.
 * Owner:       afoe / cla
 * Version:     0.22
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-17| 0.10| Initial version                                                          | afoe
 * 26-11-29| 0.20| File and function headers, Q9 module wording                             | cla
 * 26-12-05| 0.21| Fixed-width types instead of long (CODING_RULES 4): IR operands read as  | cla
 *         |     | int32_t                                                                  |
 * 26-12-05| 0.22| Signed and unsigned char/short (KNOWN_BUGS 15): tags C (signed char) and | cla
 *         |     | H (unsigned short), h and C load sign-extended;                          |
 *         |     | LOADCS/LOADLHU/LOADGCS/LOADGHU, NARROWCS/NARROWHU                        |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>

/* === Capacity limits (from 68k backend, adjusted for x86) === */
#define MAX_IR_LINES    65536
#define MAX_FUNCS       1024
#define MAX_GLOBALS     3072
#define MAX_ARRAY_LEN   4096
#define MAX_ARGS        6
#define NAME_LEN        256
#define OP_LEN          32
#define ARG_LEN         128
#define ARG_POOL_BYTES  1048576

/* === Data Structures === */

typedef struct {
	char op[OP_LEN];
	char* args[MAX_ARGS];
	int argc;
	int line;
} Instr;

typedef struct {
	char name[NAME_LEN];
	int nargs, first, last, locals, frameBytes;
	int declOnly, isStatic;
} Function;

typedef struct {
	char name[NAME_LEN];
	int initialValue;
	int elemSize;  /* 1=char, 2=short, 4=int/pointer */
	int isArray;
	int length;
	int* init;
	int initLen;
	int hasGinit;
	int hasInitAddr;
	int declOnly, isStatic;
} Global;

/* === Static IR storage === */

static Instr ir[MAX_IR_LINES];
static int irCount = 0;

static Function funcs[MAX_FUNCS];
static int funcCount = 0;

static Global globals[MAX_GLOBALS];
static int globalCount = 0;

static char argPool[ARG_POOL_BYTES];
static int argPoolUsed = 0;
static char argEmpty[1];

/* Label counter for conditional jumps */
static int labelCount = 0;

/*-------------------------------------------------------------------------------------------------
 * Function:    fatal
 * Description: Print an error message and terminate with exit status 1.
 * Parameter:   const char* msg                       message text
 * Return:      void                                  does not return
 *-------------------------------------------------------------------------------------------------*/
static void fatal(const char* msg) {
	fprintf(stderr, "ERROR: %s\n", msg);
	exit(1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xmalloc
 * Description: Allocate memory; aborts if the allocation fails.
 * Parameter:   size_t size                           number of bytes
 * Return:      void*                                 allocated block
 *-------------------------------------------------------------------------------------------------*/
static void* xmalloc(size_t size) {
	void* p = malloc(size);
	if (!p) fatal("out of memory");
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    poolArg
 * Description: Copy an IR operand into the argument pool so that Instr can keep a pointer to it.
 * Parameter:   const char* arg                       operand text
 * Return:      const char*                           pooled copy
 *-------------------------------------------------------------------------------------------------*/
static const char* poolArg(const char* arg) {
	int len = strlen(arg) + 1;
	if (argPoolUsed + len > ARG_POOL_BYTES) {
		fatal("argument pool exhausted");
	}
	char* p = &argPool[argPoolUsed];
	strcpy(p, arg);
	argPoolUsed += len;
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    number
 * Description: Convert an IR operand to an int; aborts with the IR line number if it is not a
 *              complete decimal number.
 * Parameter:   const char* s                         operand text
 *              int lineNum                           IR line for the error message
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int number(const char* s, int lineNum) {
	char* end;
	int32_t val = (int32_t)strtol(s, &end, 10);
	/* qcir preserves offsets containing pointer-sized struct fields as
	 * k+nP.  Resolve that symbolic part for the i386 backend (P = 4). */
	if (*end == '+') {
		char *pointer_end;
		int32_t pointers = (int32_t)strtol(end + 1, &pointer_end, 10);
		if (*pointer_end == 'P' && pointer_end[1] == '\0')
			return (int)(val + pointers * 4);
	}
	if (*end != '\0') {
		fprintf(stderr, "ERROR line %d: not a number: %s\n", lineNum, s);
		exit(1);
	}
	return (int)val;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    tagSize
 * Description: Return the size in bytes of an IR type tag (c/b 1, h 2, everything else 4).
 * Parameter:   const char* tag                       IR type tag, may be NULL
 * Return:      int                                   size in bytes
 *-------------------------------------------------------------------------------------------------*/
static int tagSize(const char* tag) {
	if (!tag || !*tag) return 4;
	if (tag[0] == 'c' || tag[0] == 'C' || tag[0] == 'b') return 1;
	if (tag[0] == 'h' || tag[0] == 'H') return 2;
	return 4;
}

/* Load extension of a 1- or 2-byte tag (KNOWN_BUGS 15): C signed char and h short sign-extend,
   c char/unsigned char and H unsigned short zero-extend. */
static const char* loadExt(const char* tag) {
	return (tag && (tag[0] == 'C' || tag[0] == 'h')) ? "movsx" : "movzx";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isNumWord
 * Description: Check whether an IR type word denotes a scalar value type.
 * Parameter:   const char* tag                       IR type word
 * Return:      int                                   1 for a scalar type word
 *-------------------------------------------------------------------------------------------------*/
static int isNumWord(const char* tag) {
	if (!tag || !*tag) return 0;
	return tag[0] == 'c' || tag[0] == 'C' || tag[0] == 'b' || tag[0] == 'h' || tag[0] == 'H' || tag[0] == 'p' || isdigit(tag[0]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    findGlobal
 * Description: Look up a global variable by name.
 * Parameter:   const char* name                      variable name
 * Return:      int                                   index into globals[], -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int findGlobal(const char* name) {
	int i;
	for (i = 0; i < globalCount; i++) {
		if (strcmp(globals[i].name, name) == 0) return i;
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    findFunction
 * Description: Look up a function by name.
 * Parameter:   const char* name                      function name
 * Return:      int                                   index into funcs[], -1 if unknown
 *-------------------------------------------------------------------------------------------------*/
static int findFunction(const char* name) {
	int i;
	for (i = 0; i < funcCount; i++) {
		if (strcmp(funcs[i].name, name) == 0) return i;
	}
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    readIR
 * Description: Read an IR file into ir[]: one instruction per line, operands split at white
 *              space; comment lines and the parser status lines OK/FAIL are skipped.
 * Parameter:   FILE* in                              open IR file
 * Return:      int                                   number of IR lines read
 *-------------------------------------------------------------------------------------------------*/
static int readIR(FILE* in) {
	char line[1024];
	int lineNum = 0;

	while (fgets(line, sizeof(line), in)) {
		lineNum++;
		
		/* Remove trailing whitespace */
		int len = strlen(line);
		while (len > 0 && isspace(line[len-1])) line[--len] = '\0';
		
		/* Skip empty lines and comments */
		if (!len || line[0] == ';' || line[0] == '#') continue;
		
		if (irCount >= MAX_IR_LINES) {
			fatal("IR line limit exceeded");
		}
		
		Instr* p = &ir[irCount];
		p->line = lineNum;
		
		/* Parse: OPCODE [arg1 [arg2 ...]] */
		char* tok = strtok(line, " \t");
		if (!tok) continue;
		
		strncpy(p->op, tok, OP_LEN - 1);
		p->op[OP_LEN - 1] = '\0';
		
		p->argc = 0;
		while ((tok = strtok(NULL, " \t")) && p->argc < MAX_ARGS) {
			p->args[p->argc++] = (char*)poolArg(tok);
		}
		
		/* Fill unused slots with empty string pointer (don't increment argc) */
		int j;
		for (j = p->argc; j < MAX_ARGS; j++) {
			p->args[j] = argEmpty;
		}
		
		irCount++;
	}
	
	return irCount;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    collectGlobals
 * Description: Extract the global variables and their initializers (GLOBAL, GARRAY, GLOBALDECL,
 *              GINIT, GINITADDR) from the IR.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void collectGlobals(void) {
	int i, gi, len;
	char msg[300];
	
	globalCount = 0;
	
	for (i = 0; i < irCount; i++) {
		Instr* insP = &ir[i];
		
		if (strcmp(insP->op, "GARRAY") == 0) {
			if ((insP->argc != 3 && insP->argc != 4)) {
				fatal("invalid GARRAY");
			}
			if (findGlobal(insP->args[0]) >= 0) {
				fatal("duplicate global variable");
			}
			len = number(insP->args[2], insP->line);
			if (len <= 0) fatal("GARRAY length must be positive");
			if (globalCount >= MAX_GLOBALS) fatal("too many globals");
			
			gi = globalCount++;
			memset(&globals[gi], 0, sizeof(Global));
			strncpy(globals[gi].name, insP->args[0], NAME_LEN - 1);
			globals[gi].elemSize = tagSize(insP->args[1]);
			globals[gi].isArray = 1;
			globals[gi].length = len;
			globals[gi].isStatic = insP->argc >= 4 && number(insP->args[3], insP->line) != 0;
			continue;
		}
		
		if (strcmp(insP->op, "GLOBAL") != 0) continue;
		
		/* GLOBAL can be:
		   - GLOBAL <name>                           (1 arg)
		   - GLOBAL <name> <init>                    (2 args)
		   - GLOBAL <name> <init> <type> [<static>] (3-4 args)
		*/
		if (insP->argc < 1 || insP->argc > 4) {
			sprintf(msg, "line %d: invalid GLOBAL (argc=%d)", insP->line, insP->argc);
			fatal(msg);
		}
		if (findGlobal(insP->args[0]) >= 0) {
			sprintf(msg, "line %d: duplicate global %s", insP->line, insP->args[0]);
			fatal(msg);
		}
		
		if (globalCount >= MAX_GLOBALS) fatal("too many globals");
		gi = globalCount++;
		memset(&globals[gi], 0, sizeof(Global));
		strncpy(globals[gi].name, insP->args[0], NAME_LEN - 1);
		
		/* Parse arguments based on argc */
		globals[gi].initialValue = (insP->argc >= 2) ? number(insP->args[1], insP->line) : 0;
		globals[gi].elemSize = (insP->argc >= 3) ? tagSize(insP->args[2]) : 4;
		globals[gi].isArray = 0;
		globals[gi].length = 1;
		globals[gi].isStatic = (insP->argc >= 4) ? (number(insP->args[3], insP->line) != 0) : 0;
	}
	
	/* GLOBALDECL: forward declarations from other files */
	for (i = 0; i < irCount; i++) {
		Instr* insP = &ir[i];
		if (strcmp(insP->op, "GLOBALDECL") != 0) continue;
		
		if (insP->argc != 2 && insP->argc != 3) fatal("invalid GLOBALDECL");
		if (findGlobal(insP->args[0]) >= 0) {
			sprintf(msg, "line %d: duplicate global %s", insP->line, insP->args[0]);
			fatal(msg);
		}
		if (globalCount >= MAX_GLOBALS) fatal("too many globals");
		
		gi = globalCount++;
		memset(&globals[gi], 0, sizeof(Global));
		strncpy(globals[gi].name, insP->args[0], NAME_LEN - 1);
		globals[gi].elemSize = tagSize(insP->args[1]);
		globals[gi].isStatic = insP->argc == 3 && number(insP->args[2], insP->line) != 0;
		globals[gi].declOnly = 1;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    collectFunctions
 * Description: Extract the functions (FUNC ... ENDFUNC, FUNCDECL) from the IR and compute their
 *              frame sizes.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void collectFunctions(void) {
	int i, open = 0;
	Function current;
	char msg[300];
	
	funcCount = 0;
	memset(&current, 0, sizeof(current));
	
	for (i = 0; i < irCount; i++) {
		Instr* insP = &ir[i];
		
		if (strcmp(insP->op, "FUNC") == 0) {
			if (open) {
				sprintf(msg, "line %d: nested FUNC", insP->line);
				fatal(msg);
			}
			if (insP->argc < 2 || insP->argc > 4) {
				sprintf(msg, "line %d: invalid FUNC", insP->line);
				fatal(msg);
			}
			
			memset(&current, 0, sizeof(current));
			strncpy(current.name, insP->args[0], NAME_LEN - 1);
			current.nargs = number(insP->args[1], insP->line);
			current.first = i + 1;
			current.last = -1;
			current.isStatic = insP->argc >= 3 && number(insP->args[2], insP->line) != 0;
			if (insP->argc == 4) {
				int attrs = number(insP->args[3], insP->line);
				if (attrs < 0 || attrs > 7) fatal("invalid FUNC attributes");
				if (attrs != 0) fatal("FUNC attributes not supported on x86");
			}
			open = 1;
		} 
		else if (strcmp(insP->op, "ENDFUNC") == 0) {
			if (!open) {
				sprintf(msg, "line %d: ENDFUNC without FUNC", insP->line);
				fatal(msg);
			}
			current.last = i;
			if (funcCount >= MAX_FUNCS) fatal("too many functions");
			funcs[funcCount++] = current;
			open = 0;
		}
	}
	
	if (open) fatal("IR: missing ENDFUNC");
	if (funcCount == 0) fatal("IR: no function");
	
	/* FUNCDECL: forward declarations from other files */
	for (i = 0; i < irCount; i++) {
		Instr* insP = &ir[i];
		int existing;
		
		if (strcmp(insP->op, "FUNCDECL") != 0) continue;
		
		if (insP->argc != 2 && insP->argc != 3) fatal("invalid FUNCDECL");
		
		existing = findFunction(insP->args[0]);
		if (existing >= 0) {
			if (!funcs[existing].declOnly) continue;
			fprintf(stderr, "qirx86: duplicate function %s\n", insP->args[0]);
			fatal("duplicate function");
		}
		
		if (funcCount >= MAX_FUNCS) fatal("too many functions");
		memset(&current, 0, sizeof(current));
		strncpy(current.name, insP->args[0], NAME_LEN - 1);
		current.nargs = number(insP->args[1], insP->line);
		current.first = -1;
		current.last = -1;
		current.isStatic = insP->argc == 3 && number(insP->args[2], insP->line) != 0;
		current.declOnly = 1;
		funcs[funcCount++] = current;
	}
	
	/* Calculate local frame size for each function */
	for (i = 0; i < funcCount; i++) {
		Function* fn = &funcs[i];
		int highest = fn->nargs - 1;
		int k;
		
		if (fn->declOnly) continue;  /* No body, skip frame calculation */
		
		for (k = fn->first; k < fn->last; k++) {
			Instr* x = &ir[k];
			int slotN;
			
			/* Check for local variable access */
			if ((strcmp(x->op, "LOADL") == 0 || strcmp(x->op, "STOREL") == 0 || 
			     strcmp(x->op, "LOADC") == 0 || strcmp(x->op, "STOREC") == 0 ||
			     strcmp(x->op, "LOADCS") == 0 || strcmp(x->op, "STORECS") == 0 ||
			     strcmp(x->op, "LOADLHU") == 0 || strcmp(x->op, "STORELHU") == 0 ||
			     strcmp(x->op, "LOADP") == 0 || strcmp(x->op, "STOREP") == 0 ||
			     strcmp(x->op, "ADDRL") == 0 || strcmp(x->op, "LARRAY") == 0 || strcmp(x->op, "LOADLH") == 0 || strcmp(x->op, "STORELH") == 0) && x->argc > 0) {
				slotN = number(x->args[0], x->line);
				if (slotN < 0) {
					sprintf(msg, "line %d: negative local slot", x->line);
					fatal(msg);
				}
				if (slotN > highest) highest = slotN;
			}
		}
		
		fn->locals = highest >= fn->nargs ? highest - fn->nargs + 1 : 0;
		fn->frameBytes = fn->locals * 4;
        for (k = fn->first; k < fn->last; k++) {
            if (strcmp(ir[k].op, "LARRAY") == 0) {
                int len = number(ir[k].args[2], ir[k].line);
                if (len <= 0 || len > 1048576) fatal("invalid local array length");
                fn->frameBytes += (len * tagSize(ir[k].args[1]) + 3) & ~3;
            }
        }
	}
}

/* === Codegen helpers === */

/*-------------------------------------------------------------------------------------------------
 * Function:    emitHeader
 * Description: Write the comment header of the generated assembly file.
 * Parameter:   FILE* out                             output file
 *              const char* moduleName                module name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitHeader(FILE* out, const char* moduleName) {
	fprintf(out, "; Q9-QCC x86-32 Backend output\n");
	fprintf(out, "; Module: %s\n", moduleName);
	fprintf(out, "; Generated from IR\n");
	fprintf(out, "\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitFooter
 * Description: Write the closing comment of the generated assembly file.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFooter(FILE* out) {
	fprintf(out, "\n; End of module\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPsectStart
 * Description: Write the nam and psect directives of the Q9 module section (type 0x00 object
 *              code, language 0x02 x86).
 * Parameter:   FILE* out                             output file
 *              const char* name                      section name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPsectStart(FILE* out, const char* name) {
	fprintf(out, "\tnam\t%s\n", name);
	fprintf(out, "\tpsect\t%s,0x0002,0,1,0,0\n", name);
	fprintf(out, "\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitFunctionPrologue
 * Description: Write the entry points and the prologue of a function: a public label unless
 *              static, a cdecl wrapper __cdecl_<name> used by all function pointers (it re-pushes
 *              the arguments in source order and calls the internal entry), and the internal
 *              entry tc_<name> with the ebp frame.
 * Parameter:   FILE* out                             output file
 *              const char* funcName                  function name
 *              int frameBytes                        frame size in bytes
 *              int isStatic                          1 for a static function
 *              int nargs                             number of parameters
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFunctionPrologue(FILE* out, const char* funcName, int frameBytes, int isStatic, int nargs) {
    int i;
    if (!isStatic) fprintf(out, "\tglobal\ttc_%s,%s\n%s:\n", funcName, funcName, funcName);
    /* All function pointers use cdecl, including static callbacks. Internal
     * direct calls continue to use the source-order tc_ entry. */
    fprintf(out, "__cdecl_%s:\n\tpush\tebp\n\tmov\tebp, esp\n", funcName);
    for (i = 0; i < nargs; i++) fprintf(out, "\tpush\tdword [ebp + %d]\n", 8 + i * 4);
    fprintf(out, "\tcall\ttc_%s\n", funcName);
    if (nargs) fprintf(out, "\tadd\tesp, %d\n", nargs * 4);
    fprintf(out, "\tleave\n\tret\n");
    fprintf(out, "tc_%s:\n\tpush\tebp\n\tmov\tebp, esp\n", funcName);
    if (frameBytes > 0) fprintf(out, "\tsub\tesp, %d\n", frameBytes);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitFunctionEpilogue
 * Description: Write the function epilogue: release the frame and return.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitFunctionEpilogue(FILE* out) {
	fprintf(out, "\tmov\tesp, ebp\n");
	fprintf(out, "\tpop\tebp\n");
	fprintf(out, "\tret\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPush
 * Description: Push a constant onto the evaluation stack (the machine stack).
 * Parameter:   FILE* out                             output file
 *              int value                             constant
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPush(FILE* out, int value) {
	fprintf(out, "\tpush\tdword %d\n", value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPop
 * Description: Pop the top of the evaluation stack into eax.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPop(FILE* out) {
	fprintf(out, "\tpop\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLoadL
 * Description: Push the value of a local or parameter slot (ebp-relative).
 * Parameter:   FILE* out                             output file
 *              int slot                              slot number
 *              int paramCount                        number of parameters of the function
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLoadL(FILE* out, int slot, int paramCount) {
	/* slot 0..paramCount-1 = parameters (on stack above return addr)
	   slot paramCount+ = locals (below EBP)
	   
	   Stack layout (x86):
	   [ESP]           <- top of stack (will grow down)
	   ...
	   [EBP+4]         <- return address
	   [EBP+8]         <- param 0
	   [EBP+12]        <- param 1
	   ...
	   [EBP-4]         <- local 0 (slot paramCount)
	   [EBP-8]         <- local 1
	   ...
	*/
	
	if (slot < paramCount) {
		int offset = 8 + (paramCount - 1 - slot) * 4;
		fprintf(out, "\tmov\teax, [ebp + %d]\n", offset);
	} else {
		int localIndex = slot - paramCount;
		int offset = -(localIndex + 1) * 4;
		fprintf(out, "\tmov\teax, [ebp + %d]\n", offset);
	}
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitStoreL
 * Description: Pop the top of the stack into a local or parameter slot.
 * Parameter:   FILE* out                             output file
 *              int slot                              slot number
 *              int paramCount                        number of parameters of the function
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitStoreL(FILE* out, int slot, int paramCount) {
	if (slot < paramCount) {
		int offset = 8 + (paramCount - 1 - slot) * 4;
		fprintf(out, "\tpop\teax\n");
		fprintf(out, "\tmov\t[ebp + %d], eax\n", offset);
	} else {
		int localIndex = slot - paramCount;
		int offset = -(localIndex + 1) * 4;
		fprintf(out, "\tpop\teax\n");
		fprintf(out, "\tmov\t[ebp + %d], eax\n", offset);
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLoadGlobalAddress
 * Description: Load the address of a global position-independently into eax: CALL $+5 / POP / LEA
 *              with an offset the linker fills in. Simplified version; the offset calculation is
 *              done by the linker.
 * Parameter:   FILE* out                             output file
 *              const char* globalName                variable name
 *              int globalIndex                       index into globals[]
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLoadGlobalAddress(FILE* out, const char* globalName, int globalIndex) {
	fprintf(out, "\tcall\t$ + 5\n");          /* push next instruction addr */
	fprintf(out, "\tpop\tedx\n");             /* EDX = base (current IP) */
	fprintf(out, "\tlea\teax, [edx + __offset_%s]\n", globalName);  /* relative offset (linker fills in) */
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLoadG
 * Description: Push the value of a global variable.
 * Parameter:   FILE* out                             output file
 *              const char* globalName                variable name
 *              int globalIndex                       index into globals[]
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLoadG(FILE* out, const char* globalName, int globalIndex) {
	emitLoadGlobalAddress(out, globalName, globalIndex);
	fprintf(out, "\tmov\teax, [eax]\n");      /* dereference */
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitAddrL
 * Description: Push the address of a local slot.
 * Parameter:   FILE* out                             output file
 *              int slot                              slot number
 *              int paramCount                        number of parameters of the function
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitAddrL(FILE* out, int slot, int paramCount) {
	int offset = (slot < paramCount) 
		? (8 + (paramCount - 1 - slot) * 4)      /* parameter offset */
		: (-4 - (slot - paramCount) * 4);        /* local offset */
	fprintf(out, "\tlea\teax, [ebp + %d]\n", offset);
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitAddrG
 * Description: Push the address of a global variable.
 * Parameter:   FILE* out                             output file
 *              const char* globalName                variable name
 *              int globalIndex                       index into globals[]
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitAddrG(FILE* out, const char* globalName, int globalIndex) {
	emitLoadGlobalAddress(out, globalName, globalIndex);
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLoadInd
 * Description: Replace the pointer on top of the stack by the value it points to (dereference).
 * Parameter:   FILE* out                             output file
 *              const char* type                      IR type tag of the value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLoadInd(FILE* out, const char* type) {
	fprintf(out, "\tpop\teax\n");  /* pointer */
	int elemSize = tagSize(type);
	switch (elemSize) {
		case 1:
			fprintf(out, "\t%s\teax, byte [eax]\n", loadExt(type));
			break;
		case 2:
			fprintf(out, "\t%s\teax, word [eax]\n", loadExt(type));
			break;
		default: /* 4 */
			fprintf(out, "\tmov\teax, [eax]\n");
			break;
	}
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitStoreInd
 * Description: Store the top value through the pointer below it and pop both.
 * Parameter:   FILE* out                             output file
 *              const char* type                      IR type tag of the value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitStoreInd(FILE* out, const char* type) {
	fprintf(out, "\tpop\teax\n");  /* value */
	fprintf(out, "\tpop\tecx\n");  /* pointer */
	int elemSize = tagSize(type);
	switch (elemSize) {
		case 1:
			fprintf(out, "\tmov\t[ecx], al\n");
			break;
		case 2:
			fprintf(out, "\tmov\t[ecx], ax\n");
			break;
		default: /* 4 */
			fprintf(out, "\tmov\t[ecx], eax\n");
			break;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLoadIdx
 * Description: Load an array element: base address and index on the stack are replaced by the
 *              element value.
 * Parameter:   FILE* out                             output file
 *              const char* type                      IR type tag of the element
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLoadIdx(FILE* out, const char* type) {
	fprintf(out, "\tpop\tecx\n");  /* index */
	fprintf(out, "\tpop\teax\n");  /* array base */
	int elemSize = tagSize(type);
	if (elemSize == 1) {
		fprintf(out, "\t%s\teax, byte [eax + ecx]\n", loadExt(type));
	} else if (elemSize == 2) {
		fprintf(out, "\t%s\teax, word [eax + ecx*2]\n", loadExt(type));
	} else { /* 4 */
		fprintf(out, "\tmov\teax, [eax + ecx*4]\n");
	}
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitStoreIdx
 * Description: Store an array element: value, index and base address are taken from the stack.
 * Parameter:   FILE* out                             output file
 *              const char* type                      IR type tag of the element
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitStoreIdx(FILE* out, const char* type) {
	fprintf(out, "\tpop\teax\n");  /* value */
	fprintf(out, "\tpop\tecx\n");  /* index */
	fprintf(out, "\tpop\tedx\n");  /* array base */
	int elemSize = tagSize(type);
	if (elemSize == 1) {
		fprintf(out, "\tmov\t[edx + ecx], al\n");
	} else if (elemSize == 2) {
		fprintf(out, "\tmov\t[edx + ecx*2], ax\n");
	} else { /* 4 */
		fprintf(out, "\tmov\t[edx + ecx*4], eax\n");
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPAdd
 * Description: Pointer addition: add the top value to the pointer below it.
 * Parameter:   FILE* out                             output file
 *              const char *type
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPAdd(FILE* out, const char *type) {
	fprintf(out, "\tpop\tecx\n");  /* offset */
	fprintf(out, "\tpop\teax\n");  /* pointer */
    if (tagSize(type) > 1) fprintf(out, "\tshl\tecx, %d\n", tagSize(type) == 2 ? 1 : 2);
	fprintf(out, "\tadd\teax, ecx\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPSub
 * Description: Pointer subtraction: subtract the top value from the pointer below it.
 * Parameter:   FILE* out                             output file
 *              const char *type
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPSub(FILE* out, const char *type) {
	fprintf(out, "\tpop\tecx\n");  /* offset */
	fprintf(out, "\tpop\teax\n");  /* pointer */
    if (tagSize(type) > 1) fprintf(out, "\tshl\tecx, %d\n", tagSize(type) == 2 ? 1 : 2);
	fprintf(out, "\tsub\teax, ecx\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitLoadP
 * Description: Load a pointer value through the address on top of the stack.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitLoadP(FILE* out) {
	fprintf(out, "\tpop\teax\n");  /* pointer */
	fprintf(out, "\tmov\teax, [eax]\n");  /* dereference */
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitStoreP
 * Description: Store a pointer value through the address below it.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitStoreP(FILE* out) {
	fprintf(out, "\tpop\teax\n");  /* value */
	fprintf(out, "\tpop\tecx\n");  /* pointer */
	fprintf(out, "\tmov\t[ecx], eax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPtrIndex
 * Description: Pointer index calculation: scale the index by the element size and add it to the
 *              pointer.
 * Parameter:   FILE* out                             output file
 *              const char* type                      IR type tag of the element
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPtrIndex(FILE* out, const char* type) {
	fprintf(out, "\tpop\teax\n");  /* index */
	fprintf(out, "\tpop\tecx\n");  /* pointer */
	int elemSize = tagSize(type);
	if (elemSize == 1) {
		fprintf(out, "\tadd\teax, ecx\n");
	} else if (elemSize == 2) {
		fprintf(out, "\tmov\tedx, ecx\n");
		fprintf(out, "\tshl\tedx, 1\n");
		fprintf(out, "\tadd\teax, edx\n");
	} else { /* 4 */
		fprintf(out, "\tmov\tedx, ecx\n");
		fprintf(out, "\tshl\tedx, 2\n");
		fprintf(out, "\tadd\teax, edx\n");
	}
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitIPAdd
 * Description: IPADD: pop offset and pointer and push pointer + offset * element size.
 * Parameter:   FILE* out                             output file
 *              const char* type                      IR type tag of the element
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitIPAdd(FILE* out, const char* type) {
	fprintf(out, "\tpop\teax\n\tpop\tecx\n");
    if (tagSize(type) > 1) fprintf(out, "\tshl\tecx, %d\n", tagSize(type) == 2 ? 1 : 2);
    fprintf(out, "\tadd\teax, ecx\n\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPDiff
 * Description: PDIFF: pop two pointers and push their difference in elements.
 * Parameter:   FILE* out                             output file
 *              const char *type                      IR type tag of the element
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPDiff(FILE* out, const char *type) {
	fprintf(out, "\tpop\tecx\n");  /* ptr2 */
	fprintf(out, "\tpop\teax\n");  /* ptr1 */
	fprintf(out, "\tsub\teax, ecx\n");
    if (tagSize(type) > 1) fprintf(out, "\tsar\teax, %d\n", tagSize(type) == 2 ? 1 : 2);
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPCompare
 * Description: Pointer comparisons (PCMPEQ, PCMPNE, PCMPLT, ...): unsigned compare of the two top
 *              values, result 0 or 1 on the stack.
 * Parameter:   FILE* out                             output file
 *              const char* op                        IR comparison opcode
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPCompare(FILE* out, const char* op) {
	const char* mnem = NULL;
	
	if (strcmp(op, "PCMPEQ") == 0) mnem = "sete";
	else if (strcmp(op, "PCMPNE") == 0) mnem = "setne";
	else if (strcmp(op, "PCMPLT") == 0) mnem = "setb";
	else if (strcmp(op, "PCMPLE") == 0) mnem = "setbe";
	else if (strcmp(op, "PCMPGT") == 0) mnem = "seta";
	else if (strcmp(op, "PCMPGE") == 0) mnem = "setae";
	
	if (!mnem) return;
	
	fprintf(out, "\tpop\tecx\n");
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\tcmp\teax, ecx\n");
	fprintf(out, "\t%s\tal\n", mnem);
	fprintf(out, "\tmovzx\teax, al\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitPrintC
 * Description: PRINTC: print the character on top of the stack via putchar.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitPrintC(FILE* out) {
	fprintf(out, "\tcall\tputchar\n\tadd\tesp, 4\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitCompare
 * Description: Signed and unsigned comparisons (CMPEQ ... CMPUGE): result 0 or 1 on the stack.
 * Parameter:   FILE* out                             output file
 *              const char* op                        IR comparison opcode
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitCompare(FILE* out, const char* op) {
	const char* mnem = NULL;
	
	if (strcmp(op, "CMPEQ") == 0) mnem = "sete";
	else if (strcmp(op, "CMPNE") == 0) mnem = "setne";
	else if (strcmp(op, "CMPLT") == 0) mnem = "setl";
	else if (strcmp(op, "CMPLE") == 0) mnem = "setle";
	else if (strcmp(op, "CMPGT") == 0) mnem = "setg";
	else if (strcmp(op, "CMPGE") == 0) mnem = "setge";
	else if (strcmp(op, "CMPULT") == 0) mnem = "setb";
	else if (strcmp(op, "CMPULE") == 0) mnem = "setbe";
	else if (strcmp(op, "CMPUGT") == 0) mnem = "seta";
	else if (strcmp(op, "CMPUGE") == 0) mnem = "setae";
	
	if (!mnem) return;  /* Unknown comparison */
	
	/* Pop two values and materialize the condition as 0 or 1. */
	fprintf(out, "\tpop\tecx\n");           /* right operand */
	fprintf(out, "\tpop\teax\n");           /* left operand */
	fprintf(out, "\tcmp\teax, ecx\n");
	fprintf(out, "\t%s\tal\n", mnem);
	fprintf(out, "\tmovzx\teax, al\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitNot
 * Description: Logical NOT of the top value (0 becomes 1, everything else 0).
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitNot(FILE* out) {
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\ttest\teax, eax\n");
	fprintf(out, "\tsete\tal\n");           /* AL = 1 if zero, else 0 */
	fprintf(out, "\tmovzx\teax, al\n");     /* Zero-extend to 32-bit */
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitNotBit
 * Description: Bitwise NOT of the top value.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitNotBit(FILE* out) {
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\tnot\teax\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitMul
 * Description: Multiply the two top stack values.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitMul(FILE* out) {
	fprintf(out, "\tpop\tecx\n");
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\timul\teax, ecx\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitDiv
 * Description: Signed division of the two top stack values.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitDiv(FILE* out) {
	fprintf(out, "\tpop\tecx\n");
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\tcdq\n");                /* sign-extend EAX to EDX:EAX */
	fprintf(out, "\tidiv\tecx\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitMod
 * Description: Signed remainder of the two top stack values.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitMod(FILE* out) {
	fprintf(out, "\tpop\tecx\n");
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\tcdq\n");
	fprintf(out, "\tidiv\tecx\n");
	fprintf(out, "\tmov\teax, edx\n");      /* remainder in EDX */
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitUDiv
 * Description: Unsigned division of the two top stack values.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitUDiv(FILE* out) {
	fprintf(out, "\tpop\tecx\n");
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\txor\tedx, edx\n");      /* EDX:EAX setup for unsigned */
	fprintf(out, "\tdiv\tecx\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitUMod
 * Description: Unsigned remainder of the two top stack values.
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitUMod(FILE* out) {
	fprintf(out, "\tpop\tecx\n");
	fprintf(out, "\tpop\teax\n");
	fprintf(out, "\txor\tedx, edx\n");
	fprintf(out, "\tdiv\tecx\n");
	fprintf(out, "\tmov\teax, edx\n");
	fprintf(out, "\tpush\teax\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    emitIR
 * Description: Translate all collected functions and globals into x86-32 assembly (Intel syntax).
 * Parameter:   FILE* out                             output file
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void emitIR(FILE* out) {
	int i, fi, ki;
	
	/* Emit module header */
	emitPsectStart(out, "tc_prog");
	
	/* Emit each function */
	for (fi = 0; fi < funcCount; fi++) {
		Function* fn = &funcs[fi];
		
		if (fn->declOnly) {
			fprintf(out, "; FUNCDECL %s (external)\n", fn->name);
			continue;
		}
		
		emitFunctionPrologue(out, fn->name, fn->frameBytes, fn->isStatic, fn->nargs);
		fprintf(out, "\n");
		
		/* Emit function body: process IR instructions */
		for (ki = fn->first; ki < fn->last; ki++) {
			Instr* insP = &ir[ki];
			const char* op = insP->op;
			
			if (strcmp(op, "PUSH") == 0) {
				int val = number(insP->args[0], insP->line);
				fprintf(out, "\t; PUSH %d\n", val);
				emitPush(out, val);
			}
			else if (strcmp(op, "LOADL") == 0) {
				int slot = number(insP->args[0], insP->line);
				fprintf(out, "\t; LOADL %d\n", slot);
				emitLoadL(out, slot, fn->nargs);
			}
			else if (strcmp(op, "STOREL") == 0) {
				int slot = number(insP->args[0], insP->line);
				fprintf(out, "\t; STOREL %d\n", slot);
				emitStoreL(out, slot, fn->nargs);
			}
			else if (strcmp(op, "LOADG") == 0 || strcmp(op, "LOADGP") == 0) {
				fprintf(out, "\t; LOADG %s\n", insP->args[0]);
				emitLoadG(out, insP->args[0], findGlobal(insP->args[0]));
			}
            else if (strcmp(op, "STOREG") == 0 || strcmp(op, "STOREGP") == 0) {
                emitLoadGlobalAddress(out, insP->args[0], findGlobal(insP->args[0]));
                fprintf(out, "\tpop\tecx\n\tmov\t[eax], ecx\n");
            }
            else if (strcmp(op, "LOADLH") == 0 || strcmp(op, "STORELH") == 0 ||
                     strcmp(op, "LOADLHU") == 0 || strcmp(op, "STORELHU") == 0 ||
                     strcmp(op, "LOADC") == 0 || strcmp(op, "STOREC") == 0 ||
                     strcmp(op, "LOADCS") == 0 || strcmp(op, "STORECS") == 0) {
                int slot = number(insP->args[0], insP->line);
                int offset = slot < fn->nargs ? 8 + (fn->nargs-1-slot)*4 : -4*(slot-fn->nargs+1);
                int byte = strstr(op, "C") != NULL;
                /* short and signed char sign-extend (KNOWN_BUGS 15) */
                int sx = strcmp(op, "LOADLH") == 0 || strcmp(op, "LOADCS") == 0;
                if (strncmp(op, "LOAD", 4) == 0)
                    fprintf(out, "\t%s\teax, %s [ebp + %d]\n\tpush\teax\n", sx ? "movsx" : "movzx", byte ? "byte" : "word", offset);
                else fprintf(out, "\tpop\teax\n\tmov\t[ebp + %d], %s\n", offset, byte ? "al" : "ax");
            }
            else if (strcmp(op, "LOADGC") == 0 || strcmp(op, "LOADGH") == 0 ||
                     strcmp(op, "STOREGC") == 0 || strcmp(op, "STOREGH") == 0 ||
                     strcmp(op, "LOADGCS") == 0 || strcmp(op, "LOADGHU") == 0 ||
                     strcmp(op, "STOREGCS") == 0 || strcmp(op, "STOREGHU") == 0) {
                int byte = op[5] == 'C' || op[6] == 'C';
                int sx = strcmp(op, "LOADGH") == 0 || strcmp(op, "LOADGCS") == 0;
                emitLoadGlobalAddress(out, insP->args[0], findGlobal(insP->args[0]));
                if (strncmp(op, "LOAD", 4) == 0)
                    fprintf(out, "\t%s\teax, %s [eax]\n\tpush\teax\n", sx ? "movsx" : "movzx", byte ? "byte" : "word");
                else fprintf(out, "\tpop\tecx\n\tmov\t[eax], %s\n", byte ? "cl" : "cx");
            }
            else if (strcmp(op, "NARROWC") == 0 || strcmp(op, "NARROWHU") == 0) {
                fprintf(out, "\tpop\teax\n\tand\teax, %d\n\tpush\teax\n", strcmp(op, "NARROWC") == 0 ? 255 : 65535);
            }
            else if (strcmp(op, "NARROWCS") == 0 || strcmp(op, "NARROWH") == 0) {
                /* signed char and short sign-extend (KNOWN_BUGS 15) */
                fprintf(out, "\tpop\teax\n\tmovsx\teax, %s\n\tpush\teax\n", strcmp(op, "NARROWCS") == 0 ? "al" : "ax");
            }
			else if (strcmp(op, "ADD") == 0) {
				fprintf(out, "\t; ADD\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tpop\tecx\n");
				fprintf(out, "\tadd\teax, ecx\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "SUB") == 0) {
				fprintf(out, "\t; SUB\n");
				fprintf(out, "\tpop\tecx\n");           /* right operand */
				fprintf(out, "\tpop\teax\n");           /* left operand */
				fprintf(out, "\tsub\teax, ecx\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "NEG") == 0) {
				fprintf(out, "\t; NEG\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tneg\teax\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "NOT") == 0) {
				fprintf(out, "\t; NOT\n");
				emitNot(out);
			}
			else if (strcmp(op, "NOTBIT") == 0) {
				fprintf(out, "\t; NOTBIT\n");
				emitNotBit(out);
			}
			else if (strcmp(op, "MUL") == 0) {
				fprintf(out, "\t; MUL\n");
				emitMul(out);
			}
			else if (strcmp(op, "DIV") == 0) {
				fprintf(out, "\t; DIV\n");
				emitDiv(out);
			}
			else if (strcmp(op, "MOD") == 0) {
				fprintf(out, "\t; MOD\n");
				emitMod(out);
			}
			else if (strcmp(op, "UDIV") == 0) {
				fprintf(out, "\t; UDIV\n");
				emitUDiv(out);
			}
			else if (strcmp(op, "UMOD") == 0) {
				fprintf(out, "\t; UMOD\n");
				emitUMod(out);
			}
			else if (strcmp(op, "CMPEQ") == 0 || strcmp(op, "CMPNE") == 0 ||
					 strcmp(op, "CMPLT") == 0 || strcmp(op, "CMPLE") == 0 ||
					 strcmp(op, "CMPGT") == 0 || strcmp(op, "CMPGE") == 0 ||
					 strcmp(op, "CMPULT") == 0 || strcmp(op, "CMPULE") == 0 ||
					 strcmp(op, "CMPUGT") == 0 || strcmp(op, "CMPUGE") == 0) {
				fprintf(out, "\t; %s\n", op);
				emitCompare(out, op);
			}
			else if (strcmp(op, "JMP") == 0) {
				fprintf(out, "\t; JMP %s\n", insP->args[0]);
				fprintf(out, "\tjmp\t%s\n", insP->args[0]);
			}
			else if (strcmp(op, "JZ") == 0) {
				fprintf(out, "\t; JZ %s\n", insP->args[0]);
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\ttest\teax, eax\n");
				fprintf(out, "\tjz\t%s\n", insP->args[0]);
			}
			else if (strcmp(op, "JNZ") == 0) {
				fprintf(out, "\t; JNZ %s\n", insP->args[0]);
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\ttest\teax, eax\n");
				fprintf(out, "\tjnz\t%s\n", insP->args[0]);
			}
			else if (strcmp(op, "BAND") == 0) {
				fprintf(out, "\t; BAND\n");
				fprintf(out, "\tpop\tecx\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tand\teax, ecx\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "BOR") == 0) {
				fprintf(out, "\t; BOR\n");
				fprintf(out, "\tpop\tecx\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tor\teax, ecx\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "BXOR") == 0) {
				fprintf(out, "\t; BXOR\n");
				fprintf(out, "\tpop\tecx\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\txor\teax, ecx\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "SHL") == 0) {
				fprintf(out, "\t; SHL\n");
				fprintf(out, "\tpop\tecx\n");           /* shift amount */
				fprintf(out, "\tpop\teax\n");           /* value */
				fprintf(out, "\tshl\teax, cl\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "SHR") == 0) {
				fprintf(out, "\t; SHR (arithmetic)\n");
				fprintf(out, "\tpop\tecx\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tsar\teax, cl\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "USHR") == 0) {
				fprintf(out, "\t; USHR (logical)\n");
				fprintf(out, "\tpop\tecx\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tshr\teax, cl\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "NARROWC") == 0) {
				fprintf(out, "\t; NARROWC\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tand\teax, 0xFF\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "DROP") == 0) {
				fprintf(out, "\t; DROP\n");
				fprintf(out, "\tadd\tesp, 4\n");
			}
			else if (strcmp(op, "PRINT") == 0) {
				fprintf(out, "\t; PRINT (debug)\n");
				fprintf(out, "\tpop\teax\n");
				fatal("PRINT integer debug output is not implemented for x86");
			}
			else if (strcmp(op, "PRINTU") == 0) {
				fprintf(out, "\t; PRINTU (debug unsigned)\n");
				fprintf(out, "\tpop\teax\n");
				fatal("PRINT integer debug output is not implemented for x86");
			}
			else if (strcmp(op, "SWAP") == 0) {
				fprintf(out, "\t; SWAP\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tpop\tecx\n");
				fprintf(out, "\tpush\teax\n");
				fprintf(out, "\tpush\tecx\n");
			}
			else if ((strcmp(op, "DUP") == 0 || strcmp(op, "DUPP") == 0)) {
				fprintf(out, "\t; DUP\n");
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tpush\teax\n");
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "LABEL") == 0) {
				fprintf(out, "%s:\n", insP->args[0]);
			}
			else if (strcmp(op, "CALL") == 0) {
				const char* fname = insP->args[0];
				int nargs = number(insP->args[1], insP->line);
				fprintf(out, "\t; CALL %s (%d args)\n", fname, nargs);
				fprintf(out, "\tcall\ttc_%s\n", fname);
                if (nargs > 0) fprintf(out, "\tadd\tesp, %d\n", nargs * 4);
                fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "CALLP") == 0) {
				/* CALLP denotes a direct QCC function whose result is a pointer.
				 * Its IR layout is the same as CALL: <name> <nargs>. */
				const char* fname = insP->args[0];
				int nargs = number(insP->args[1], insP->line);
				fprintf(out, "\t; CALLP %s (%d args)\n", fname, nargs);
				fprintf(out, "\tcall\ttc_%s\n", fname);
				if (nargs > 0) fprintf(out, "\tadd\tesp, %d\n", nargs * 4);
				fprintf(out, "\tpush\teax\n");
			}
            else if (strcmp(op, "PUSHFN") == 0 || strcmp(op, "PUSHFNEXT") == 0) {
                char symbol[NAME_LEN + 16];
                snprintf(symbol, sizeof(symbol), "%s%s", strcmp(op, "PUSHFN") == 0 ? "__cdecl_" : "", insP->args[0]);
                emitAddrG(out, symbol, -1);
            }
			else if (strcmp(op, "RET") == 0 || strcmp(op, "RETP") == 0) {
				fprintf(out, "\t; %s\n", op);
				fprintf(out, "\tpop\teax\n");
				fprintf(out, "\tmov\tesp, ebp\n");
				fprintf(out, "\tpop\tebp\n");
				fprintf(out, "\tret\n");
			}
            else if (strcmp(op, "CALLIND") == 0 || strcmp(op, "CALLINDP") == 0) {
                int nargs = number(insP->args[0], insP->line), ai;
                /* IR pushes the callee before its arguments. Keep it below
                 * them while reversing argument words into cdecl order. */
                fprintf(out, "\tmov\tedx, [esp + %d]\n", nargs * 4);
                for (ai = 0; ai < nargs / 2; ai++) {
                    fprintf(out, "\tmov\teax, [esp + %d]\n\tmov\tecx, [esp + %d]\n", ai*4, (nargs-1-ai)*4);
                    fprintf(out, "\tmov\t[esp + %d], ecx\n\tmov\t[esp + %d], eax\n", ai*4, (nargs-1-ai)*4);
                }
                fprintf(out, "\tcall\tedx\n\tadd\tesp, %d\n\tpush\teax\n", (nargs+1)*4);
            }
			else if (strcmp(op, "ADDRL") == 0) {
				int slot = number(insP->args[0], insP->line);
				fprintf(out, "\t; ADDRL %d\n", slot);
				emitAddrL(out, slot, fn->nargs);
			}
			else if (strcmp(op, "ADDRG") == 0) {
				fprintf(out, "\t; ADDRG %s\n", insP->args[0]);
				emitAddrG(out, insP->args[0], findGlobal(insP->args[0]));
			}
			else if (strcmp(op, "LOADIND") == 0) {
				fprintf(out, "\t; LOADIND %s\n", insP->args[0]);
				emitLoadInd(out, insP->args[0]);
			}
			else if (strcmp(op, "STOREIND") == 0 || strcmp(op, "STOREINDKEEP") == 0) {
				fprintf(out, "\t; STOREIND %s\n", insP->args[0]);
				emitStoreInd(out, insP->args[0]);
                if (strcmp(op, "STOREINDKEEP") == 0) fprintf(out, "\tpush\teax\n");
			}
            else if (strcmp(op, "LOADIDX") == 0 || strcmp(op, "STOREIDX") == 0) {
                int store = strcmp(op, "STOREIDX") == 0;
                if (insP->argc == 3) {
                    int ak, offset = fn->locals * 4, found = 0;
                    if (store) fprintf(out, "\tpop\teax\n");
                    fprintf(out, "\tpop\tecx\n");
                    if (strcmp(insP->args[0], "L") == 0) {
                        int slot = number(insP->args[1], insP->line);
                        for (ak = fn->first; ak < fn->last; ak++) {
                            if (strcmp(ir[ak].op, "LARRAY") != 0) continue;
                            offset += (number(ir[ak].args[2], ir[ak].line) * tagSize(ir[ak].args[1]) + 3) & ~3;
                            if (number(ir[ak].args[0], ir[ak].line) == slot) { found = 1; break; }
                        }
                        if (!found) fatal("indexed local is not an array");
                        fprintf(out, "\tlea\tedx, [ebp + %d]\n", -offset);
                    } else if (strcmp(insP->args[0], "G") == 0) {
                        if (store) fprintf(out, "\tpush\teax\n");
                        fprintf(out, "\tpush\tecx\n");
                        emitLoadGlobalAddress(out, insP->args[1], findGlobal(insP->args[1]));
                        fprintf(out, "\tmov\tedx, eax\n\tpop\tecx\n");
                        if (store) fprintf(out, "\tpop\teax\n");
                    } else fatal("unsupported indexed storage class");
                    fprintf(out, "\tpush\tedx\n\tpush\tecx\n");
                    if (store) fprintf(out, "\tpush\teax\n");
                    if (store) emitStoreIdx(out, insP->args[2]);
                    else emitLoadIdx(out, insP->args[2]);
                } else if (insP->argc == 1) {
                    if (store) emitStoreIdx(out, insP->args[0]);
                    else emitLoadIdx(out, insP->args[0]);
                } else fatal("invalid indexed operation");
            }
			else if (strcmp(op, "PADD") == 0) {
				fprintf(out, "\t; PADD\n");
				emitPAdd(out, insP->args[0]);
			}
			else if (strcmp(op, "PSUB") == 0) {
				fprintf(out, "\t; PSUB\n");
				emitPSub(out, insP->args[0]);
			}
			else if (strcmp(op, "LOADP") == 0) {
				fprintf(out, "\t; LOADP\n");
				emitLoadL(out, number(insP->args[0], insP->line), fn->nargs);
			}
			else if (strcmp(op, "STOREP") == 0) {
				fprintf(out, "\t; STOREP\n");
				emitStoreL(out, number(insP->args[0], insP->line), fn->nargs);
			}
			else if (strcmp(op, "PUSHADDR") == 0) {
				/* PUSHADDR can be either PUSHADDR L <slot> or PUSHADDR G <name> */
				if (insP->argc >= 2) {
					if (strcmp(insP->args[0], "L") == 0) {
						int slot = number(insP->args[1], insP->line);
                        int ak, offset = fn->locals * 4, found = 0;
                        for (ak = fn->first; ak < fn->last; ak++) {
                            if (strcmp(ir[ak].op, "LARRAY") != 0) continue;
                            offset += (number(ir[ak].args[2], ir[ak].line) * tagSize(ir[ak].args[1]) + 3) & ~3;
                            if (number(ir[ak].args[0], ir[ak].line) == slot) { found = 1; break; }
                        }
                        if (found) fprintf(out, "\tlea\teax, [ebp + %d]\n\tpush\teax\n", -offset);
                        else emitAddrL(out, slot, fn->nargs);
					} else if (strcmp(insP->args[0], "G") == 0) {
						fprintf(out, "\t; PUSHADDR G %s\n", insP->args[1]);
						emitAddrG(out, insP->args[1], findGlobal(insP->args[1]));
					}
				}
			}
			else if (strcmp(op, "PTRINDEX") == 0) {
				fprintf(out, "\t; PTRINDEX %s\n", insP->args[0]);
				emitPtrIndex(out, insP->args[0]);
			}
            else if (strcmp(op, "IPADDN") == 0) {
                int bytes = number(insP->args[0], insP->line);
                if (bytes <= 0) fatal("invalid struct/array pointer stride");
                fprintf(out, "\tpop\teax\n\tpop\tecx\n\tmov\tedx, %d\n\timul\tecx, edx\n\tadd\teax, ecx\n\tpush\teax\n", bytes);
            }
			else if (strcmp(op, "IPADD") == 0) {
				fprintf(out, "\t; IPADD %s\n", insP->args[0]);
				emitIPAdd(out, insP->args[0]);
			}
			else if (strcmp(op, "PRINTC") == 0) {
				fprintf(out, "\t; PRINTC\n");
				emitPrintC(out);
			}
			else if (strcmp(op, "LARRAY") == 0) {
				/* LARRAY <slot> <type> <length>
				   Local array - allocate space on stack
				   Just a declarative statement for now (space already allocated in prologue)
				*/
				fprintf(out, "\t; LARRAY %s %s %s (space pre-allocated)\n", 
					insP->args[0], insP->args[1], insP->args[2]);
			}
			else if (strcmp(op, "GARRAY") == 0 || strcmp(op, "GLOBAL") == 0) {
				/* GARRAY can appear as IR directive at function level
				   Format: GARRAY <name> <type> <length> [<static>]
				   This is similar to top-level GARRAY but inside function
				   Probably means: declare a static local array
				*/
				fprintf(out, "\t; GARRAY %s %s %s (static local array)\n",
					insP->args[0], insP->args[1], insP->args[2]);
			}
			else if (strcmp(op, "GINIT") == 0) {
				/* GINIT <name> <index> <value>
				   Initialize array element or global
				   Can appear at function level or module level
				   For now: just comment it (linker/loader will handle)
				*/
				fprintf(out, "\t; GINIT %s[%s] = %s (emitted in data section)\n",
					insP->args[0], insP->args[1], insP->args[2]);
			}
			else if (strcmp(op, "CALLEXT") == 0 || strcmp(op, "CALLEXTP") == 0) {
				/* The frontend uses CALLEXTP for an external call that returns a
				 * pointer, not for an indirect call.  Both forms have the same IR
				 * fields: <name> <nargs> <fixed-count> [argument-widths]. */
				const char* fname = insP->args[0];
				int nargs;
				if (insP->argc < 3 || insP->argc > 4) {
					fprintf(stderr, "qirx86: line %d: invalid %s\n", insP->line, op);
					exit(1);
				}
				nargs = number(insP->args[1], insP->line);
                if (insP->argc == 4 && strchr(insP->args[3], '8')) fatal("x86 external 8-byte arguments are not implemented");
				fprintf(out, "\t; %s %s (%d args)\n", op, fname, nargs);
				/* Reverse the source-order IR stack into i386 cdecl order. */
                {
                    int ai;
                    for (ai = 0; ai < nargs / 2; ai++) {
                        fprintf(out, "\tmov\teax, [esp + %d]\n", ai * 4);
                        fprintf(out, "\tmov\tecx, [esp + %d]\n", (nargs - 1 - ai) * 4);
                        fprintf(out, "\tmov\t[esp + %d], ecx\n", ai * 4);
                        fprintf(out, "\tmov\t[esp + %d], eax\n", (nargs - 1 - ai) * 4);
                    }
                }
                fprintf(out, "\tcall\t%s\n", fname);  /* cdecl external */
				/* Arguments occupy the IR operand stack, which is the x86 stack
				 * in this backend.  Remove them before preserving EAX as the IR
				 * result; the old order discarded the return value. */
				if (nargs > 0) fprintf(out, "\tadd\tesp, %d\n", nargs * 4);
				fprintf(out, "\tpush\teax\n");
			}
			else if (strcmp(op, "PDIFF") == 0) {
				fprintf(out, "\t; PDIFF\n");
				emitPDiff(out, insP->args[0]);
			}
			else if (strcmp(op, "PCMPEQ") == 0 || strcmp(op, "PCMPNE") == 0 ||
					 strcmp(op, "PCMPLT") == 0 || strcmp(op, "PCMPLE") == 0 ||
					 strcmp(op, "PCMPGT") == 0 || strcmp(op, "PCMPGE") == 0) {
				fprintf(out, "\t; %s\n", op);
				emitPCompare(out, op);
			}
			else if (strcmp(op, "ENDFUNC") == 0) {
				break;  /* end of function */
			}
			else {
				fprintf(stderr, "qirx86: line %d: unsupported IR opcode %s\n", insP->line, op);
                exit(1);
			}
		}
		
		fprintf(out, "\n");
		emitFunctionEpilogue(out);
		fprintf(out, "\n\n");
	}
	
	/* Emit global variables section */
	if (globalCount > 0) {
		fprintf(out, "; Global variables (data section)\n");
		fprintf(out, "\tvsect\n");
		
		int gi;
		for (gi = 0; gi < globalCount; gi++) {
			Global* g = &globals[gi];
			
			if (g->declOnly) {
				fprintf(out, "; GLOBALDECL %s (external)\n", g->name);
				continue;
			}
			
			if (!g->isStatic)
				fprintf(out, "\tglobal\ttc_g_%s,__offset_%s\n", g->name, g->name);
			fprintf(out, "tc_g_%s:\n", g->name);
			fprintf(out, "__offset_%s:\n", g->name);
            if (g->isArray) {
                int k, j, hasInit = 0;
                for (k = 0; k < irCount; k++)
                    if (strcmp(ir[k].op, "GINIT") == 0 && strcmp(ir[k].args[0], g->name) == 0) hasInit = 1;
                if (!hasInit) fprintf(out, "\tds.b\t%d\n", g->length * g->elemSize);
                else {
                    unsigned int *values = calloc(g->length, sizeof(unsigned int));
                    if (!values) fatal("array initializer allocation failed");
                    for (k = 0; k < irCount; k++) {
                        if (strcmp(ir[k].op, "GINIT") == 0 && strcmp(ir[k].args[0], g->name) == 0) {
                            j = number(ir[k].args[1], ir[k].line);
                            if (j < 0 || j >= g->length) fatal("array initializer outside bounds");
                            values[j] = (unsigned int)number(ir[k].args[2], ir[k].line);
                        }
                    }
                    for (k = 0; k < g->length; k++)
                        for (j = 0; j < g->elemSize; j++)
                            fprintf(out, "\tdc.b\t%u\n", (values[k] >> (8*j)) & 255U);
                    free(values);
                }
            } else fprintf(out, "\tdc.l\t%d\n", g->initialValue);
		}
		
		fprintf(out, "\tends\n");
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Command line entry: qirx86 <input.ir> [output.sx86]; without an output file the
 *              assembly goes to stdout.
 * Parameter:   int argc                              argument count
 *              char** argv                           arguments
 * Return:      int                                   0 on success, 1 on errors
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char** argv) {
	if (argc < 2) {
		fprintf(stderr, "usage: %s <input.ir> [output.sx86]\n", argv[0]);
		return 1;
	}
	
	const char* infile = argv[1];
	const char* outfile = (argc > 2) ? argv[2] : NULL;
	
	FILE* in = fopen(infile, "r");
	if (!in) {
		perror(infile);
		return 1;
	}
	
	if (readIR(in) == 0) {
		fprintf(stderr, "no IR lines read\n");
		fclose(in);
		return 1;
	}
	fclose(in);
	
	/* Extract functions and globals */
	collectGlobals();
	collectFunctions();
	
	FILE* out = stdout;
	if (outfile) {
		out = fopen(outfile, "w");
		if (!out) {
			perror(outfile);
			return 1;
		}
	}
	
	/* Emit skeleton */
	emitHeader(out, "tc_prog");
	
	/* Emit IR code */
	emitIR(out);
	
	/* Emit footer */
	emitFooter(out);
	
	if (outfile) fclose(out);
	
	fprintf(stderr, "OK: %d IR lines, %d funcs, %d globals\n", irCount, funcCount, globalCount);
	return 0;
}
