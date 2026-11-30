/*-------------------------------------------------------------------------------------------------
 * File:        qrun_main.c
 *
 * Description: Provide the command-line entry point for the IR interpreter.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-29| 0.10| Document the source and name the native interface                       | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include "qrun_vm.h"
#ifndef QRUN_NATIVE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#endif

/* Parse architecture JSON file and set globals */
/*-------------------------------------------------------------------------------------------------
 * Function:    qrun_load_arch_file
 * Description: Load architecture globals from a configuration file.
 * Parameter:   qrun_vm_t *vm: interpreter; const char *arch_file: input path
 * Return:      int: zero on success, -1 on failure
 *-------------------------------------------------------------------------------------------------*/
static int qrun_load_arch_file(qrun_vm_t* vm, const char* arch_file)
{
    qrun_global_t* named_globals = vm->named_globals;
    FILE* f = fopen(arch_file, "r");
    if (!f) {
        fprintf(stderr, "Failed to open architecture file: %s\n", arch_file);
        return -1;
    }
    
    /* Simple JSON parser for { "__ptrsize": N } format */
    char line[256];
    while (fgets(line, 256, f)) {
        /* Look for "__ptrsize": N pattern */
        const char* ptr = strstr(line, "__ptrsize");
        if (!ptr) continue;
        
        ptr = strchr(ptr, ':');
        if (!ptr) continue;
        
        int value = atoi(ptr + 1);
        
        /* Add global __ptrsize */
        if (vm->state[QRUN_NGLOBALS] < vm->state[QRUN_NGLOBALS_CAPACITY]) {
            named_globals[vm->state[QRUN_NGLOBALS]].name = "__ptrsize";
            named_globals[vm->state[QRUN_NGLOBALS]].value = value;
            vm->state[QRUN_NGLOBALS]++;
            fprintf(stderr, "Architecture: __ptrsize = %d\n", value);
        }
    }
    
    fclose(f);
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Parse arguments, load IR, and run the interpreter.
 * Parameter:   int argc: argument count; char *argv[]: argument strings
 * Return:      int: process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char* argv[])
{
    const char* ir_file = NULL;
    const char* arch_file = NULL;
    
    /* Parse arguments: [--arch=FILE] IR_FILE */
    { int i;
        for (i = 1; i < argc; i++) {
        if (strncmp(argv[i], "--arch=", 7) == 0) {
            arch_file = argv[i] + 7;
        } else {
            ir_file = argv[i];
        }
    }
        }
    
    if (!ir_file) {
        fprintf(stderr, "Usage: %s [--arch=ARCH_FILE] <ir_file>\n", argv[0]);
        return 1;
    }
    
    qrun_vm_t* vm = qrun_vm_create();
    if (!vm) {
        fprintf(stderr, "Failed to create VM\n");
        return 1;
    }
    
    /* Load architecture globals before IR */
    if (arch_file) {
        if (qrun_load_arch_file(vm, arch_file) != 0) {
            qrun_vm_destroy(vm);
            return 1;
        }
    }
    
    if (qrun_vm_load_ir(vm, ir_file) != 0) {
        fprintf(stderr, "Failed to load IR from %s\n", ir_file);
        qrun_vm_destroy(vm);
        return 1;
    }
    
    int exit_code = qrun_vm_run(vm);
    
    qrun_vm_destroy(vm);
    return exit_code;
}
