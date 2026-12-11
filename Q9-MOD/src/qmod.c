/*-------------------------------------------------------------------------------------------------
 * File:        qmod.c
 *
 * Description: qmod: turn a linked ELF file into a Q9 module (header fields, size, parity and
 *              CRC), after checking that it is fit to be one: layout and relocations of the
 *              target's module profile. Also checks finished modules (--check). Portable C89.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version: x86 (replaces objcopy, the relocation check and         | cla
 *         |     | q9x86_modfix of the Q9-OS x86 build scripts)                             |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "elf.h"
#include "module.h"
#include "target.h"

#define QMOD_VERSION "0.10"
#define MAX_FILES 256

typedef enum TargetKind {
    TARGET_NONE,
    TARGET_X86
} TargetKind;

/*-------------------------------------------------------------------------------------------------
 * Function:    usage
 * Description: Print the command-line help.
 * Parameter:   const char *program                   program name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void usage(const char *program)
{
    printf("Usage: %s [-t target] [-q] -o module file.elf\n", program);
    printf("       %s --check [-t target] module ...\n", program);
    printf("Turn a linked ELF file into a Q9 module, or check finished modules.\n");
    printf("  -t, --target NAME  module profile: x86 (default: from the ELF machine)\n");
    printf("  -o FILE            module file to write\n");
    printf("  -q, --quiet        do not print the module summary\n");
    printf("  --check            validate modules: sync, size, name, entry, parity, CRC\n");
    printf("  -?, --help         show this help\n");
    printf("  --version          show the version\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    read_file
 * Description: Read a whole file into memory.
 * Parameter:   const char *path                      file name
 *              unsigned long *size                   receives the size
 * Return:      unsigned char *                       contents (caller frees) or NULL
 *-------------------------------------------------------------------------------------------------*/
static unsigned char *read_file(const char *path, unsigned long *size)
{
    FILE *file = fopen(path, "rb");
    unsigned char *data;
    long length;

    if (file == NULL) {
        fprintf(stderr, "qmod: cannot open %s\n", path);
        return NULL;
    }
    if (fseek(file, 0L, SEEK_END) != 0 || (length = ftell(file)) < 0 ||
        fseek(file, 0L, SEEK_SET) != 0) {
        fprintf(stderr, "qmod: cannot read %s\n", path);
        fclose(file);
        return NULL;
    }
    data = (unsigned char *)malloc(length > 0 ? (size_t)length : 1U);
    if (data == NULL || fread(data, 1, (size_t)length, file) != (size_t)length) {
        fprintf(stderr, "qmod: cannot read %s\n", path);
        free(data);
        fclose(file);
        return NULL;
    }
    fclose(file);
    *size = (unsigned long)length;
    return data;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    write_file
 * Description: Write a module file.
 * Parameter:   const char *path                      file name
 *              const unsigned char *data             contents
 *              unsigned long size                    size
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int write_file(const char *path, const unsigned char *data, unsigned long size)
{
    FILE *file = fopen(path, "wb");
    int ok;
    if (file == NULL) {
        fprintf(stderr, "qmod: cannot create %s\n", path);
        return 0;
    }
    ok = fwrite(data, 1, (size_t)size, file) == (size_t)size;
    if (fclose(file) != 0)
        ok = 0;
    if (!ok) {
        fprintf(stderr, "qmod: cannot write %s\n", path);
        remove(path);
    }
    return ok;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parse_target
 * Description: Map a target name to its converter.
 * Parameter:   const char *name                      target name
 * Return:      TargetKind                            converter or TARGET_NONE
 *-------------------------------------------------------------------------------------------------*/
static TargetKind parse_target(const char *name)
{
    if (strcmp(name, "x86") == 0)
        return TARGET_X86;
    return TARGET_NONE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    target_of_machine
 * Description: Default target of an ELF machine.
 * Parameter:   unsigned int machine                  e_machine
 * Return:      TargetKind                            converter or TARGET_NONE
 *-------------------------------------------------------------------------------------------------*/
static TargetKind target_of_machine(unsigned int machine)
{
    if (machine == ELF_MACHINE_386)
        return TARGET_X86;
    return TARGET_NONE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    target_sync
 * Description: Sync word of a target's modules.
 * Parameter:   TargetKind target                     target
 * Return:      unsigned long                         sync word
 *-------------------------------------------------------------------------------------------------*/
static unsigned long target_sync(TargetKind target)
{
    switch (target) {
    case TARGET_X86:
        return TARGET_X86_SYNC;
    default:
        return 0;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:    print_summary
 * Description: One line per module, as the former build scripts printed it.
 * Parameter:   const ModuleInfo *info                module summary
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void print_summary(const ModuleInfo *info)
{
    printf("%-10s size %5lu  type %02x/%02x  exec %04lx  parity %04lx\n", info->name, info->size,
           info->type, info->language, info->exec, info->parity);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    check_modules
 * Description: Validate finished module files.
 * Parameter:   TargetKind target                     target (TARGET_NONE: x86)
 *              int count                             number of files
 *              char **paths                          file names
 *              int quiet                             1 to print errors only
 * Return:      int                                   exit status
 *-------------------------------------------------------------------------------------------------*/
static int check_modules(TargetKind target, int count, char **paths, int quiet)
{
    int status = 0;
    int i;
    if (target == TARGET_NONE)
        target = TARGET_X86;
    for (i = 0; i < count; ++i) {
        unsigned long size = 0;
        unsigned char *data = read_file(paths[i], &size);
        ModuleInfo info;
        const char *problem;
        if (data == NULL) {
            status = 1;
            continue;
        }
        problem = module_validate(data, size, target_sync(target), &info);
        if (problem != NULL) {
            fprintf(stderr, "qmod: %s: %s\n", paths[i], problem);
            status = 1;
        } else if (!quiet) {
            print_summary(&info);
        }
        free(data);
    }
    return status;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    convert
 * Description: Convert one linked ELF file into a module file.
 * Parameter:   TargetKind target                     target or TARGET_NONE for the default
 *              const char *input                     ELF file
 *              const char *output                    module file
 *              int quiet                             1 to suppress the summary
 * Return:      int                                   exit status
 *-------------------------------------------------------------------------------------------------*/
static int convert(TargetKind target, const char *input, const char *output, int quiet)
{
    unsigned long size = 0;
    unsigned char *raw = read_file(input, &size);
    ElfFile elf;
    ModuleImage image;
    ModuleInfo info;
    const char *problem;
    int ok = 0;

    if (raw == NULL)
        return 1;
    image.bytes = NULL;
    image.size = 0;
    if (!elf_open(&elf, raw, size)) {
        fprintf(stderr, "qmod: %s: %s\n", input, elf.error);
        elf_close(&elf);
        free(raw);
        return 1;
    }
    if (target == TARGET_NONE)
        target = target_of_machine(elf.machine);
    switch (target) {
    case TARGET_X86:
        ok = x86_convert(&elf, &image);
        break;
    default:
        fprintf(stderr, "qmod: %s: no module profile for ELF machine %u; use -t\n", input,
                elf.machine);
        break;
    }
    if (ok) {
        module_finalize(image.bytes, image.size);
        problem = module_validate(image.bytes, image.size, target_sync(target), &info);
        if (problem != NULL) {
            fprintf(stderr, "qmod: %s: not a valid module: %s\n", input, problem);
            ok = 0;
        }
    }
    if (ok)
        ok = write_file(output, image.bytes, image.size);
    if (ok && !quiet)
        print_summary(&info);
    free(image.bytes);
    elf_close(&elf);
    free(raw);
    return ok ? 0 : 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Parse the command line and convert or check.
 * Parameter:   int argc                              number of arguments
 *              char **argv                           arguments
 * Return:      int                                   0 on success, 1 on error, 2 on bad usage
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
    TargetKind target = TARGET_NONE;
    const char *output = NULL;
    char *files[MAX_FILES];
    int count = 0;
    int quiet = 0;
    int check = 0;
    int i;

    for (i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "-?") == 0 || strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(argv[0]);
            return 0;
        } else if (strcmp(arg, "--version") == 0) {
            printf("qmod %s\n", QMOD_VERSION);
            return 0;
        } else if (strcmp(arg, "-t") == 0 || strcmp(arg, "--target") == 0) {
            if (++i == argc || (target = parse_target(argv[i])) == TARGET_NONE) {
                fprintf(stderr, "qmod: -t needs a target: x86\n");
                return 2;
            }
        } else if (strcmp(arg, "-o") == 0) {
            if (++i == argc) {
                fprintf(stderr, "qmod: -o needs a file name\n");
                return 2;
            }
            output = argv[i];
        } else if (strcmp(arg, "-q") == 0 || strcmp(arg, "--quiet") == 0) {
            quiet = 1;
        } else if (strcmp(arg, "--check") == 0) {
            check = 1;
        } else if (arg[0] == '-' && arg[1] != '\0') {
            fprintf(stderr, "qmod: unknown option %s\n", arg);
            return 2;
        } else if (count == MAX_FILES) {
            fprintf(stderr, "qmod: too many files\n");
            return 2;
        } else {
            files[count++] = argv[i];
        }
    }
    if (check) {
        if (count == 0) {
            fprintf(stderr, "qmod: --check needs module files\n");
            return 2;
        }
        return check_modules(target, count, files, quiet);
    }
    if (count != 1 || output == NULL) {
        usage(argv[0]);
        return 2;
    }
    return convert(target, files[0], output, quiet);
}
