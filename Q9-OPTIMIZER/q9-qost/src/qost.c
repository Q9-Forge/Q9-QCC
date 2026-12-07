/*-------------------------------------------------------------------------------------------------
 * File:        qost.c
 *
 * Description: Fold constant expressions in Q9 stack intermediate representation.
 * Owner:       Q9-Forge
 * Version:     0.12
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-28| 0.01| Add initial constant-folding optimizer                                     | afoe
 * 26-11-26| 0.10| Add file and function headers; translate diagnostic                       | codex
 * 26-12-05| 0.11| Fixed-width types instead of long (CODING_RULES 4): constant folding     | cla
 *         |     | with int32_t/uint32_t, range check of PUSH constants with 64 bits        |
 * 26-12-07| 0.12| Parse PUSH literals in pure C89 uint32_t without strtoll/int64_t         | isa
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdint.h>

#define READ_CHUNK 8192
#define U32_MASK 0xffffffffu
#define U32_SIGN 0x80000000u
/* Smallest and largest signed 32-bit value. */
#define S32_MIN (-2147483647 - 1)
#define S32_MAX 2147483647

typedef struct {
	char *text;
	char *replacement;
	int eol;
	int removed;
} IrLine;

static char *source;
static int source_size;
static int source_capacity;
static IrLine *lines;
static int line_count;
static int optimizations;

/*-------------------------------------------------------------------------------------------------
 * Function:    fail
 * Description: Report an error and terminate the process.
 * Parameter:   const char *message                   error description
 * Return:      void                                  does not return
 *-------------------------------------------------------------------------------------------------*/
static void fail(const char *message)
{
	fprintf(stderr, "qost: %s\n", message);
	exit(1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    grow
 * Description: Resize an allocation and terminate on failure.
 * Parameter:   void *old                             previous allocation
 *              size_t size                           required size in bytes
 * Return:      void *                                resized allocation
 *-------------------------------------------------------------------------------------------------*/
static void *grow(void *old, size_t size)
{
	void *next = realloc(old, size);
	if (next == 0) fail("not enough memory");
	return next;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    load_file
 * Description: Read an input file into the source buffer.
 * Parameter:   const char *path                      input file path
 * Return:      void                                  no return
 *-------------------------------------------------------------------------------------------------*/
static void load_file(const char *path)
{
	FILE *fp = fopen(path, "rb");
	char chunk[READ_CHUNK];
	int got;
	if (fp == 0) fail("cannot open input file");
	source_capacity = READ_CHUNK;
	source = (char *)grow(0, (size_t)source_capacity + 1);
	for (;;) {
		got = (int)fread(chunk, 1, sizeof chunk, fp);
		if (got <= 0) break;
		if (source_size > INT_MAX - got - 1) fail("input is too large");
		if (source_size + got + 1 > source_capacity) {
			int cap = source_capacity;
			while (cap < source_size + got + 1) {
				if (cap > INT_MAX / 2) { cap = source_size + got + 1; break; }
				cap *= 2;
			}
			source = (char *)grow(source, (size_t)cap + 1);
			source_capacity = cap;
		}
		memcpy(source + source_size, chunk, (size_t)got);
		source_size += got;
	}
	if (ferror(fp)) fail("error reading input file");
	fclose(fp);
	source[source_size] = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    split_lines
 * Description: Index input lines and record their line endings.
 * Parameter:   void                                  no parameters
 * Return:      void                                  no return
 *-------------------------------------------------------------------------------------------------*/
static void split_lines(void)
{
	int i, count = 1, paired;
	for (i = 0; i < source_size; ++i) {
		if (source[i] == '\r' || source[i] == '\n') {
			paired = source[i] == '\r' && i + 1 < source_size && source[i + 1] == '\n';
			if (paired) ++i;
			if (i + 1 < source_size) ++count;
		}
	}
	if ((size_t)count > ((size_t)-1) / sizeof(IrLine)) fail("too many IR lines");
	lines = (IrLine *)grow(0, (size_t)count * sizeof(IrLine));
	line_count = 0;
	lines[line_count].text = source;
	lines[line_count].replacement = 0;
	lines[line_count].eol = 0;
	lines[line_count++].removed = 0;
	for (i = 0; i < source_size; ++i) {
		if (source[i] != '\r' && source[i] != '\n') continue;
		paired = source[i] == '\r' && i + 1 < source_size && source[i + 1] == '\n';
		if (paired) lines[line_count - 1].eol = 2;
		else lines[line_count - 1].eol = source[i] == '\r' ? 3 : 1;
		source[i] = 0;
		if (paired) {
			source[i + 1] = 0;
			++i;
		}
		if (i + 1 < source_size) {
			lines[line_count].text = source + i + 1;
			lines[line_count].replacement = 0;
			lines[line_count].eol = 0;
			lines[line_count++].removed = 0;
		}
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    next_live
 * Description: Find the next line that has not been removed.
 * Parameter:   int index                             current line index
 * Return:      int                                   next live line index, or -1
 *-------------------------------------------------------------------------------------------------*/
static int next_live(int index)
{
	++index;
	while (index < line_count && lines[index].removed) ++index;
	return index < line_count ? index : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    line_text
 * Description: Return the replacement text or original line text.
 * Parameter:   int index                             line index
 * Return:      char *                                current line text
 *-------------------------------------------------------------------------------------------------*/
static char *line_text(int index)
{
	return lines[index].replacement != 0 ? lines[index].replacement : lines[index].text;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    trim
 * Description: Remove leading and trailing horizontal whitespace in place.
 * Parameter:   char *text                            text to trim in place
 * Return:      char *                                first non-whitespace character
 *-------------------------------------------------------------------------------------------------*/
static char *trim(char *text)
{
	char *end;
	while (*text == ' ' || *text == '\t') ++text;
	end = text + strlen(text);
	while (end > text && (end[-1] == ' ' || end[-1] == '\t')) --end;
	*end = 0;
	return text;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parse_int32_literal
 * Description: Parse a decimal, octal, or hexadecimal signed 32-bit integer literal.
 * Parameter:   const char *token                     integer literal without whitespace
 *              uint32_t *value                       receives the 32-bit bit pattern
 * Return:      int                                   1 if in signed 32-bit range, otherwise 0
 *-------------------------------------------------------------------------------------------------*/
static int parse_int32_literal(const char *token, uint32_t *value)
{
	const char *p = token;
	int negative = 0;
	uint32_t base = 10u;
	uint32_t limit;
	uint32_t acc = 0u;
	int have_digit = 0;

	if (*p == '-') {
		negative = 1;
		++p;
	} else if (*p == '+') {
		++p;
	}
	if (*p == 0) return 0;
	if (*p == '0') {
		if (p[1] == 'x' || p[1] == 'X') {
			base = 16u;
			p += 2;
			if (*p == 0) return 0;
		} else {
			base = 8u;
			have_digit = 1;
			++p;
		}
	}
	/* Without a signedness tag in PUSH, positive values above INT32_MAX may be
	   unsigned constants. Leave them alone rather than guessing. */
	limit = negative ? U32_SIGN : (uint32_t)S32_MAX;
	while (*p != 0) {
		uint32_t digit;
		if (*p >= '0' && *p <= '9') digit = (uint32_t)(*p - '0');
		else if (*p >= 'a' && *p <= 'f') digit = (uint32_t)(*p - 'a' + 10);
		else if (*p >= 'A' && *p <= 'F') digit = (uint32_t)(*p - 'A' + 10);
		else return 0;
		if (digit >= base) return 0;
		if (acc > (limit - digit) / base) return 0;
		acc = acc * base + digit;
		have_digit = 1;
		++p;
	}
	if (!have_digit) return 0;
	*value = negative ? (0u - acc) : acc;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parse_push
 * Description: Parse a signed 32-bit constant push instruction.
 * Parameter:   char *text                            instruction text, changed in place
 *              uint32_t *value                       receives the constant
 * Return:      int                                   1 if parsed, otherwise 0
 *-------------------------------------------------------------------------------------------------*/
static int parse_push(char *text, uint32_t *value)
{
	char token[64], *p, *end;
	text = trim(text);
	if (strncmp(text, "PUSH", 4) != 0 || (text[4] != ' ' && text[4] != '\t')) return 0;
	p = text + 4;
	while (*p == ' ' || *p == '\t') ++p;
	end = token;
	while (*p != 0 && *p != ' ' && *p != '\t' && end < token + sizeof token - 1) *end++ = *p++;
	*end = 0;
	while (*p == ' ' || *p == '\t') ++p;
	if (*token == 0 || *p != 0) return 0;
	return parse_int32_literal(token, value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    signed32
 * Description: Interpret a 32-bit value as a signed integer.
 * Parameter:   uint32_t value                        32-bit value to interpret
 * Return:      int32_t                               signed value
 *-------------------------------------------------------------------------------------------------*/
static int32_t signed32(uint32_t value)
{
	if (value & U32_SIGN) return -(int32_t)(U32_MASK - value) - 1;
	return (int32_t)value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    binary_result
 * Description: Evaluate a supported binary operation when folding is safe.
 * Parameter:   const char *op                        instruction name
 *              uint32_t a                            first operand
 *              uint32_t b                            second operand
 *              uint32_t *result                      receives the result
 * Return:      int                                   1 if folded, otherwise 0
 *-------------------------------------------------------------------------------------------------*/
static int binary_result(const char *op, uint32_t a, uint32_t b, uint32_t *result)
{
	int32_t sa = signed32(a), sb = signed32(b);
	int32_t sr;
	if (strcmp(op, "ADD") == 0) {
		if ((sb > 0 && sa > S32_MAX - sb) ||
		    (sb < 0 && sa < S32_MIN - sb)) return 0;
		sr = sa + sb;
		*result = (uint32_t)sr;
	}
	else if (strcmp(op, "SUB") == 0) {
		if ((sb < 0 && sa > S32_MAX + sb) ||
		    (sb > 0 && sa < S32_MIN + sb)) return 0;
		sr = sa - sb;
		*result = (uint32_t)sr;
	}
	else if (strcmp(op, "MUL") == 0) {
		uint32_t ma, mb, limit;
		ma = sa < 0 ? (uint32_t)(-(sa + 1)) + 1u : (uint32_t)sa;
		mb = sb < 0 ? (uint32_t)(-(sb + 1)) + 1u : (uint32_t)sb;
		limit = ((sa < 0) != (sb < 0)) ? U32_SIGN : U32_SIGN - 1u;
		if (mb != 0 && ma > limit / mb) return 0;
		ma *= mb;
		*result = ((sa < 0) != (sb < 0)) ? 0u - ma : ma;
	}
	else if (strcmp(op, "BAND") == 0) *result = a & b;
	else if (strcmp(op, "BXOR") == 0) *result = a ^ b;
	else if (strcmp(op, "BOR") == 0) *result = a | b;
	else if (strcmp(op, "CMPEQ") == 0) *result = a == b;
	else if (strcmp(op, "CMPNE") == 0) *result = a != b;
	else if (strcmp(op, "CMPLT") == 0) *result = sa < sb;
	else if (strcmp(op, "CMPGT") == 0) *result = sa > sb;
	else if (strcmp(op, "CMPLE") == 0) *result = sa <= sb;
	else if (strcmp(op, "CMPGE") == 0) *result = sa >= sb;
	else if (strcmp(op, "CMPULT") == 0) *result = a < b;
	else if (strcmp(op, "CMPUGT") == 0) *result = a > b;
	else if (strcmp(op, "CMPULE") == 0) *result = a <= b;
	else if (strcmp(op, "CMPUGE") == 0) *result = a >= b;
	else return 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    unary_result
 * Description: Evaluate a supported unary operation.
 * Parameter:   const char *op                        instruction name
 *              uint32_t a                            operand
 *              uint32_t *result                      receives the result
 * Return:      int                                   1 if folded, otherwise 0
 *-------------------------------------------------------------------------------------------------*/
static int unary_result(const char *op, uint32_t a, uint32_t *result)
{
	if (strcmp(op, "NEG") == 0) *result = 0u - a;
	else if (strcmp(op, "NOT") == 0) *result = a == 0;
	else if (strcmp(op, "NOTBIT") == 0) *result = ~a;
	else if (strcmp(op, "NARROWC") == 0) *result = a & 0xffu;
	else return 0;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    set_push
 * Description: Replace a line with a constant push instruction.
 * Parameter:   int index                             destination line index
 *              uint32_t value                        constant value
 * Return:      void                                  no return
 *-------------------------------------------------------------------------------------------------*/
static void set_push(int index, uint32_t value)
{
	char text[48], digits[16];
	char *out = text;
	int ndigits = 0;
	int32_t number = signed32(value);
	uint32_t magnitude;
	memcpy(out, "PUSH ", 5);
	out += 5;
	if (number < 0) {
		*out++ = '-';
		magnitude = (uint32_t)(-(number + 1)) + 1u;
	} else magnitude = (uint32_t)number;
	do {
		digits[ndigits++] = (char)('0' + magnitude % 10u);
		magnitude /= 10u;
	} while (magnitude != 0);
	while (ndigits > 0) *out++ = digits[--ndigits];
	*out = 0;
	lines[index].replacement = (char *)grow(0, strlen(text) + 1);
	strcpy(lines[index].replacement, text);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    optimize
 * Description: Fold constant operations in the indexed input.
 * Parameter:   void                                  no parameters
 * Return:      int                                   nonzero if a fold was performed
 *-------------------------------------------------------------------------------------------------*/
static int optimize(void)
{
	int i, j, k, changed = 0;
	uint32_t a, b, result;
	for (i = 0; i < line_count; ++i) {
		if (lines[i].removed) continue;
		j = next_live(i);
		if (j < 0) continue;
		if (parse_push(line_text(i), &a)) {
			if (parse_push(line_text(j), &b)) {
				k = next_live(j);
				if (k >= 0 && binary_result(trim(line_text(k)), a, b, &result)) {
					set_push(i, result);
					lines[j].removed = 1;
					lines[k].removed = 1;
					++optimizations; changed = 1;
					--i;
				}
			} else if (unary_result(trim(line_text(j)), a, &result)) {
				set_push(i, result);
				lines[j].removed = 1;
				++optimizations; changed = 1;
				--i;
			}
		}
	}
	return changed;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    write_file
 * Description: Write remaining lines using their recorded line endings.
 * Parameter:   const char *path                      output file path
 * Return:      void                                  no return
 *-------------------------------------------------------------------------------------------------*/
static void write_file(const char *path)
{
	FILE *fp = fopen(path, "wb");
	int i;
	if (fp == 0) fail("cannot open output file");
	for (i = 0; i < line_count; ++i) {
		char *text;
		if (lines[i].removed) continue;
		text = line_text(i);
		if (fwrite(text, 1, strlen(text), fp) != strlen(text)) fail("error writing output file");
		if (lines[i].eol == 1 && fputc('\n', fp) == EOF) fail("error writing output file");
		if (lines[i].eol == 2 && (fputc('\r', fp) == EOF || fputc('\n', fp) == EOF)) fail("error writing output file");
		if (lines[i].eol == 3 && fputc('\r', fp) == EOF) fail("error writing output file");
	}
	if (fclose(fp) != 0) fail("error closing output file");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Read, optimize, and write the requested input file.
 * Parameter:   int argc                              argument count
 *              char **argv                           argument strings
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: qost <input.ir> <output.opt.ir>\n");
		return 2;
	}
	load_file(argv[1]);
	split_lines();
	while (optimize()) { /* Fold newly exposed constant expressions. */ }
	write_file(argv[2]);
	fprintf(stderr, "qost: %d constant folds\n", optimizations);
	return 0;
}
