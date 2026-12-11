/*-------------------------------------------------------------------------------------------------
 * File:        qmod.c
 *
 * Description: qmod: turn a linked ELF file into a Q9 module (header fields, size, parity and
 *              CRC), after checking that it is fit to be one: layout and relocations of the
 *              target's module profile. Also checks finished modules (--check). Portable C89.
 * Owner:       afoe / cla
 * Version:     0.40
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-11| 0.10| Initial version: x86 (replaces objcopy, the relocation check and         | cla
 *         |     | q9x86_modfix of the Q9-OS x86 build scripts)                             |
 * 26-12-11| 0.20| ARM64 and RV64 (replace shared_module.py and shared_program.py); header  | cla
 *         |     | options --stack, --tylan, --attrev, --data-bias; --check finds the       |
 *         |     | target from the sync word                                                |
 * 26-12-11| 0.30| ESP32 (replaces relocations.py, the QXR1 part of modules.py and          | cla
 *         |     | q9x86_modfix/seal.py there); --resident                                  |
 * 26-12-11| 0.40| Header from options: --name, --type, --lang, --attr, --rev, --edition,  | cla
 *         |     | --data, --entry; header written by qmod into 88 reserved zero bytes      |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "elf.h"
#include "header.h"
#include "module.h"
#include "target.h"

#define QMOD_VERSION "0.40"
#define MAX_FILES 256

typedef enum TargetKind {
    TARGET_NONE,
    TARGET_X86,
    TARGET_ARM64,
    TARGET_RV64,
    TARGET_ESP32
} TargetKind;

/*-------------------------------------------------------------------------------------------------
 * Function:    usage
 * Description: Print the command-line help.
 * Parameter:   const char *program                   program name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void usage(const char *program)
{
    printf("Usage: %s [-t target] [options] [-q] -o module file.elf\n", program);
    printf("       %s --check [-t target] module ...\n", program);
    printf("Turn a linked ELF file into a Q9 module, or check finished modules.\n");
    printf("  -t, --target NAME  module profile: x86, arm64, rv64, esp32 (default: ELF machine)\n");
    printf("  -o FILE            module file to write\n");
    printf("Header (all targets; numbers decimal, 0octal or 0xhex):\n");
    printf("  --name NAME        module name, appended to the code part\n");
    printf("  --type T           type: program, subroutine, multi, data, trap, system,\n");
    printf("                     fileman, driver, descriptor or a number\n");
    printf("  --lang L           language: object or a number\n");
    printf("  --attr N           attributes, e.g. 0x80 re-entrant, 0xA0 also system state\n");
    printf("  --rev N            revision\n");
    printf("  --edition N        edition\n");
    printf("  --data N           static data size\n");
    printf("  -s, --stack N      stack size\n");
    printf("  --entry SYMBOL     execution entry\n");
    printf("  --tylan N          type/language word, e.g. 0x0E01 for a driver\n");
    printf("  --attrev N         attribute/revision word, e.g. 0xA000\n");
    printf("  If the code starts with 88 zero bytes, qmod writes the whole header (name from\n");
    printf("  --name or q9a_module_name, entry from --entry or the ELF entry).\n");
    printf("  --data-bias N      rv64: bias of the data window instead of the computed one\n");
    printf("  --resident         esp32: module linked for its flash address, no QXR1 table\n");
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
    if (strcmp(name, "arm64") == 0)
        return TARGET_ARM64;
    if (strcmp(name, "rv64") == 0)
        return TARGET_RV64;
    if (strcmp(name, "esp32") == 0)
        return TARGET_ESP32;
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
    if (machine == ELF_MACHINE_AARCH64)
        return TARGET_ARM64;
    if (machine == ELF_MACHINE_RISCV)
        return TARGET_RV64;
    if (machine == ELF_MACHINE_XTENSA)
        return TARGET_ESP32;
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
    case TARGET_ARM64:
        return TARGET_ARM64_SYNC;
    case TARGET_RV64:
        return TARGET_RV64_SYNC;
    case TARGET_ESP32:
        return TARGET_ESP32_SYNC;
    default:
        return 0;
    }
}

/*-------------------------------------------------------------------------------------------------
 * Function:    target_of_sync
 * Description: Target of a finished module, from its sync word.
 * Parameter:   const unsigned char *data             module contents
 *              unsigned long size                    module size
 * Return:      TargetKind                            target or TARGET_NONE
 *-------------------------------------------------------------------------------------------------*/
static TargetKind target_of_sync(const unsigned char *data, unsigned long size)
{
    unsigned long sync;
    if (size < 2)
        return TARGET_NONE;
    sync = module_get16(data);
    if (sync == TARGET_X86_SYNC)
        return TARGET_X86;
    if (sync == TARGET_ARM64_SYNC)
        return TARGET_ARM64;
    if (sync == TARGET_RV64_SYNC)
        return TARGET_RV64;
    if (sync == TARGET_ESP32_SYNC)
        return TARGET_ESP32;
    return TARGET_NONE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parse_number
 * Description: Parse a decimal, octal (leading 0) or hexadecimal (0x) number.
 * Parameter:   const char *text                      argument
 *              unsigned long limit                   largest value allowed
 *              unsigned long *value                  receives the value
 * Return:      int                                   1 if the whole argument is a valid number
 *-------------------------------------------------------------------------------------------------*/
static int parse_number(const char *text, unsigned long limit, unsigned long *value)
{
    char *end;
    if (text == NULL || *text == '\0' || *text == '-')
        return 0;
    *value = strtoul(text, &end, 0);
    return *end == '\0' && *value <= limit;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    parse_type
 * Description: Parse a module type: an OS-9 type name or a number up to 255.
 * Parameter:   const char *text                      argument
 *              unsigned long *value                  receives the type
 * Return:      int                                   1 if valid
 *-------------------------------------------------------------------------------------------------*/
static int parse_type(const char *text, unsigned long *value)
{
    static const char *const names[] = {
        "program", "subroutine", "multi", "data", "trap", "system", "fileman", "driver",
        "descriptor"
    };
    static const unsigned long types[] = { 1, 2, 3, 4, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F };
    unsigned int i;
    if (text == NULL)
        return 0;
    for (i = 0; i < sizeof(types) / sizeof(types[0]); ++i) {
        if (strcmp(text, names[i]) == 0) {
            *value = types[i];
            return 1;
        }
    }
    return parse_number(text, 0xFFUL, value);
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
 * Parameter:   TargetKind target                     target (TARGET_NONE: from the sync word)
 *              int count                             number of files
 *              char **paths                          file names
 *              int quiet                             1 to print errors only
 * Return:      int                                   exit status
 *-------------------------------------------------------------------------------------------------*/
static int check_modules(TargetKind target, int count, char **paths, int quiet)
{
    int status = 0;
    int i;
    for (i = 0; i < count; ++i) {
        unsigned long size = 0;
        unsigned char *data = read_file(paths[i], &size);
        ModuleInfo info;
        const char *problem;
        if (data == NULL) {
            status = 1;
            continue;
        }
        problem = module_validate(data, size,
                                  target_sync(target != TARGET_NONE ? target :
                                              target_of_sync(data, size)), &info);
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
 *              const ModuleOptions *options          header values from the command line
 *              int quiet                             1 to suppress the summary
 * Return:      int                                   exit status
 *-------------------------------------------------------------------------------------------------*/
static int convert(TargetKind target, const char *input, const char *output,
                   const ModuleOptions *options, int quiet)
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
    memset(&image, 0, sizeof(image));
    if (!elf_open(&elf, raw, size)) {
        fprintf(stderr, "qmod: %s: %s\n", input, elf.error);
        elf_close(&elf);
        free(raw);
        return 1;
    }
    if (target == TARGET_NONE)
        target = target_of_machine(elf.machine);
    if (options->data_bias_set && target != TARGET_RV64) {
        fprintf(stderr, "qmod: --data-bias is only for rv64\n");
        target = TARGET_NONE;
    } else if (options->resident && target != TARGET_ESP32) {
        fprintf(stderr, "qmod: --resident is only for esp32\n");
        target = TARGET_NONE;
    }
    switch (target) {
    case TARGET_X86:
        ok = x86_convert(&elf, options, &image);
        break;
    case TARGET_ARM64:
        ok = arm64_convert(&elf, options, &image);
        break;
    case TARGET_RV64:
        ok = rv64_convert(&elf, options, &image);
        break;
    case TARGET_ESP32:
        ok = esp32_convert(&elf, options, &image);
        break;
    default:
        if (!options->data_bias_set && !options->resident)
            fprintf(stderr, "qmod: %s: no module profile for ELF machine %u; use -t\n", input,
                    elf.machine);
        break;
    }
    if (ok)
        ok = header_finish(&elf, &image, options, target_sync(target));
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
    ModuleOptions options;
    const char *output = NULL;
    char *files[MAX_FILES];
    int count = 0;
    int quiet = 0;
    int check = 0;
    int i;

    memset(&options, 0, sizeof(options));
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
                fprintf(stderr, "qmod: -t needs a target: x86, arm64, rv64, esp32\n");
                return 2;
            }
        } else if (strcmp(arg, "-s") == 0 || strcmp(arg, "--stack") == 0) {
            if (!parse_number(++i < argc ? argv[i] : NULL, 0xFFFFFFFFUL, &options.stack)) {
                fprintf(stderr, "qmod: %s needs a size\n", arg);
                return 2;
            }
            options.stack_set = 1;
        } else if (strcmp(arg, "--name") == 0) {
            if (++i == argc) {
                fprintf(stderr, "qmod: --name needs a module name\n");
                return 2;
            }
            options.name = argv[i];
        } else if (strcmp(arg, "--entry") == 0) {
            if (++i == argc) {
                fprintf(stderr, "qmod: --entry needs a symbol\n");
                return 2;
            }
            options.entry = argv[i];
        } else if (strcmp(arg, "--type") == 0) {
            if (!parse_type(++i < argc ? argv[i] : NULL, &options.type)) {
                fprintf(stderr, "qmod: --type needs a type name or a number up to 255\n");
                return 2;
            }
            options.type_set = 1;
        } else if (strcmp(arg, "--lang") == 0) {
            const char *text = ++i < argc ? argv[i] : NULL;
            if (text != NULL && strcmp(text, "object") == 0) {
                options.language = 1;
            } else if (!parse_number(text, 0xFFUL, &options.language)) {
                fprintf(stderr, "qmod: --lang needs object or a number up to 255\n");
                return 2;
            }
            options.language_set = 1;
        } else if (strcmp(arg, "--attr") == 0 || strcmp(arg, "--rev") == 0) {
            unsigned long value;
            if (!parse_number(++i < argc ? argv[i] : NULL, 0xFFUL, &value)) {
                fprintf(stderr, "qmod: %s needs a number up to 255\n", arg);
                return 2;
            }
            if (arg[2] == 'a') {
                options.attributes = value;
                options.attributes_set = 1;
            } else {
                options.revision = value;
                options.revision_set = 1;
            }
        } else if (strcmp(arg, "--edition") == 0) {
            if (!parse_number(++i < argc ? argv[i] : NULL, 0xFFFFUL, &options.edition)) {
                fprintf(stderr, "qmod: --edition needs a number up to 65535\n");
                return 2;
            }
            options.edition_set = 1;
        } else if (strcmp(arg, "--data") == 0) {
            if (!parse_number(++i < argc ? argv[i] : NULL, 0xFFFFFFFFUL, &options.data)) {
                fprintf(stderr, "qmod: --data needs a size\n");
                return 2;
            }
            options.data_set = 1;
        } else if (strcmp(arg, "--tylan") == 0) {
            if (!parse_number(++i < argc ? argv[i] : NULL, 0xFFFFUL, &options.tylan)) {
                fprintf(stderr, "qmod: --tylan needs a 16-bit value\n");
                return 2;
            }
            options.tylan_set = 1;
        } else if (strcmp(arg, "--attrev") == 0) {
            if (!parse_number(++i < argc ? argv[i] : NULL, 0xFFFFUL, &options.attrev)) {
                fprintf(stderr, "qmod: --attrev needs a 16-bit value\n");
                return 2;
            }
            options.attrev_set = 1;
        } else if (strcmp(arg, "--data-bias") == 0) {
            if (!parse_number(++i < argc ? argv[i] : NULL, 0xFFFFFFFFUL, &options.data_bias)) {
                fprintf(stderr, "qmod: --data-bias needs a value\n");
                return 2;
            }
            options.data_bias_set = 1;
        } else if (strcmp(arg, "-o") == 0) {
            if (++i == argc) {
                fprintf(stderr, "qmod: -o needs a file name\n");
                return 2;
            }
            output = argv[i];
        } else if (strcmp(arg, "--resident") == 0) {
            options.resident = 1;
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
    return convert(target, files[0], output, &options, quiet);
}
