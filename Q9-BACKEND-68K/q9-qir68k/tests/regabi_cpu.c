/*-------------------------------------------------------------------------------------------------
 * File:        regabi_cpu.c
 *
 * Description: Test runner for qir68k output on an emulated 68040 CPU (Musashi core, linked from
 *              the Q9-Flux tree by tests/test_regabi.sh). Loads a flat binary assembled from the
 *              vasm-format output, starts it at its first byte (tc_start) and prints what the
 *              program writes to the output ports. Every CPU exception, a run past the step limit
 *              and a stack pointer that is not back at its start value count as failure.
 * Owner:       cla / afoe
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-06| 0.10| Initial version (register convention tests, step 2)                      | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "m68k.h"

#define MEM_SIZE        0x01000000u  /* 16 MB: the full 24-bit address space */
#define MEM_MASK        (MEM_SIZE - 1u)
#define LOAD_BASE       0x00001000u  /* the test script assembles with "org $1000" */
#define STACK_TOP       0x00800000u  /* initial a7 */
#define EXIT_ADDR       0x00FFE000u  /* return address of tc_start: reaching it ends the run */
#define FAULT_ADDR      0x00FFE100u  /* every exception vector points here */
#define PORT_PUTINT     0x00FFF000u  /* long written here: printed as signed decimal + newline */
#define PORT_PUTUINT    0x00FFF004u  /* long written here: printed as unsigned decimal + newline */
#define PORT_PUTCHAR    0x00FFF008u  /* long written here: low byte printed as a character */
#define VECTOR_COUNT    64           /* exception vectors 2 .. 63 are redirected */
#define VECTOR_FIRST    2            /* 0 and 1 hold the reset stack pointer and PC */
#define SLICE_CYCLES    100000       /* cycles per m68k_execute() call */
#define MAX_SLICES      2000         /* step limit: 200 million cycles */
#define EXIT_OK         0
#define EXIT_FAIL       1
#define EXIT_USAGE      2

static uint8_t* memory;
static int finished;      /* 1 = reached EXIT_ADDR, 2 = reached FAULT_ADDR */
static uint32_t faultPc;  /* PC of the instruction before the fault */
static uint32_t lastPc;

/*-------------------------------------------------------------------------------------------------
 * Function:    m68k_read_memory_8
 * Description: Musashi bus callback: read one byte.
 * Parameter:   unsigned int address                  bus address
 * Return:      unsigned int                          byte value
 *-------------------------------------------------------------------------------------------------*/
unsigned int m68k_read_memory_8(unsigned int address) {
	return memory[address & MEM_MASK];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    m68k_read_memory_16
 * Description: Musashi bus callback: read one big-endian word.
 * Parameter:   unsigned int address                  bus address
 * Return:      unsigned int                          word value
 *-------------------------------------------------------------------------------------------------*/
unsigned int m68k_read_memory_16(unsigned int address) {
	return (m68k_read_memory_8(address) << 8) | m68k_read_memory_8(address + 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    m68k_read_memory_32
 * Description: Musashi bus callback: read one big-endian long word.
 * Parameter:   unsigned int address                  bus address
 * Return:      unsigned int                          long value
 *-------------------------------------------------------------------------------------------------*/
unsigned int m68k_read_memory_32(unsigned int address) {
	return (m68k_read_memory_16(address) << 16) | m68k_read_memory_16(address + 2);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    m68k_write_memory_8
 * Description: Musashi bus callback: write one byte.
 * Parameter:   unsigned int address                  bus address
 *              unsigned int value                    byte value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void m68k_write_memory_8(unsigned int address, unsigned int value) {
	memory[address & MEM_MASK] = (uint8_t)value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    m68k_write_memory_16
 * Description: Musashi bus callback: write one big-endian word.
 * Parameter:   unsigned int address                  bus address
 *              unsigned int value                    word value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void m68k_write_memory_16(unsigned int address, unsigned int value) {
	m68k_write_memory_8(address, (value >> 8) & 0xFF);
	m68k_write_memory_8(address + 1, value & 0xFF);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    m68k_write_memory_32
 * Description: Musashi bus callback: write one big-endian long word; the output ports print the
 *              value instead of storing it.
 * Parameter:   unsigned int address                  bus address
 *              unsigned int value                    long value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void m68k_write_memory_32(unsigned int address, unsigned int value) {
	uint32_t a = address & MEM_MASK;
	if (a == PORT_PUTINT) { printf("%d\n", (int)(int32_t)value); return; }
	if (a == PORT_PUTUINT) { printf("%u\n", (unsigned int)value); return; }
	if (a == PORT_PUTCHAR) { putchar((int)(value & 0xFF)); return; }
	m68k_write_memory_16(address, value >> 16);
	m68k_write_memory_16(address + 2, value & 0xFFFF);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    instructionHook
 * Description: Called by Musashi before every instruction: stops the run at the exit address or
 *              at the common exception target.
 * Parameter:   unsigned int pc                       address of the next instruction
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void instructionHook(unsigned int pc) {
	if (pc == EXIT_ADDR) { finished = 1; m68k_end_timeslice(); return; }
	if (pc == FAULT_ADDR) { finished = 2; faultPc = lastPc; m68k_end_timeslice(); return; }
	lastPc = pc;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    put32
 * Description: Store a big-endian long word into the emulated memory before the run.
 * Parameter:   uint32_t address                      address
 *              uint32_t value                        value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void put32(uint32_t address, uint32_t value) {
	memory[address] = (uint8_t)(value >> 24);
	memory[address + 1] = (uint8_t)(value >> 16);
	memory[address + 2] = (uint8_t)(value >> 8);
	memory[address + 3] = (uint8_t)value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: regabi_cpu <program.bin>: run the program and report faults on stderr.
 * Parameter:   int argc                              argument count
 *              char* argv[]                          arguments
 * Return:      int                                   0 on a clean run, 1 on a fault, 2 on usage
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char* argv[]) {
	FILE* fp;
	size_t size;
	int v;
	int slice;
	uint32_t sp;
	if (argc != 2) { fprintf(stderr, "usage: %s <program.bin>\n", argv[0]); return EXIT_USAGE; }
	memory = (uint8_t*)calloc(MEM_SIZE, 1);
	if (!memory) { fprintf(stderr, "regabi_cpu: out of memory\n"); return EXIT_FAIL; }
	fp = fopen(argv[1], "rb");
	if (!fp) { fprintf(stderr, "regabi_cpu: cannot read %s\n", argv[1]); return EXIT_FAIL; }
	size = fread(memory + LOAD_BASE, 1, STACK_TOP / 2 - LOAD_BASE, fp);
	fclose(fp);
	if (size == 0) { fprintf(stderr, "regabi_cpu: empty program\n"); return EXIT_FAIL; }
	put32(0, STACK_TOP - 4);       /* reset stack pointer: room for the return address */
	put32(4, LOAD_BASE);           /* reset PC: tc_start */
	put32(STACK_TOP - 4, EXIT_ADDR);
	for (v = VECTOR_FIRST; v < VECTOR_COUNT; v++) put32((uint32_t)v * 4, FAULT_ADDR);
	m68k_init();
	m68k_set_cpu_type(M68K_CPU_TYPE_68040);
	m68k_set_instr_hook_callback(instructionHook);
	m68k_pulse_reset();
	for (slice = 0; slice < MAX_SLICES && !finished; slice++) m68k_execute(SLICE_CYCLES);
	fflush(stdout);
	if (finished == 2) {
		fprintf(stderr, "regabi_cpu: CPU exception after the instruction at $%06X\n", (unsigned int)faultPc);
		return EXIT_FAIL;
	}
	if (!finished) { fprintf(stderr, "regabi_cpu: step limit reached\n"); return EXIT_FAIL; }
	sp = m68k_get_reg(NULL, M68K_REG_A7);
	if (sp != STACK_TOP) {
		fprintf(stderr, "regabi_cpu: stack pointer $%06X at the end, expected $%06X\n",
			(unsigned int)sp, (unsigned int)STACK_TOP);
		return EXIT_FAIL;
	}
	return EXIT_OK;
}
