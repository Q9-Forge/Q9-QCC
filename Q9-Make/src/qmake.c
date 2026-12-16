/*-------------------------------------------------------------------------------------------------
 * File:        qmake.c
 *
 * Description: Portable C89 build tool. Reads a q9makefile with configuration sections and a
 *              shared toolchain profile qmake.conf (explicit sections or blocks composed from
 *              [host:], [target:] and [letters:] sections), expands variables, recurses into
 *              SUBDIRS and rebuilds outdated targets. A q9makefile may describe several
 *              configurations with one [target: COMPILER OS CPU] section.
 * Owner:       afoe / cla
 * Version:     0.31
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-29| 0.10| Initial version: portable build tool with named configurations           | afoe
 * 26-10-02| 0.11| Three-letter configuration scheme, platform adapters                     | afoe
 * 26-11-25| 0.12| Shared configuration Q9/SYS/qmake.conf; EXPORT passes variables to       | afoe
 *         |     | SUBDIRS                                                                  |
 * 26-11-29| 0.20| Header layout as in all files, function headers                          | cla
 * 26-12-02| 0.21| Configurations composed from [host:], [target:] and [letters:] blocks;   | cla
 *         |     | --dump-config                                                            |
 * 26-12-04| 0.22| Compilable by QCC for Q9 ARM64: typedefs after their structs, free cast  | ada
 *         |     | (KNOWN_BUGS 9, 23, 26); on Q9 the configuration's HOST_ARCH must match   |
 *         |     | the CPU qmake was built for (68k, x86, arm64)                            |
 * 26-12-11| 0.30| [target: COMPILER OS CPU] sections in q9makefiles, selected through the  | cla
 *         |     | letters of the toolchain; up to 48 configurations; --dump-rules; a       |
 *         |     | prerequisite variable may expand to several files or to none             |
 * 26-12-16| 0.31| Targets listed in INTERACTIVE run on the terminal without capture        | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "platform.h"
#define MAX_RULES 192
#define MAX_DEPS 24
#define MAX_NAME 128
#define MAX_COMMAND 1024
#define MAX_LINE 1024
#define MAX_VARS 64
#define MAX_BLOCK_SECTIONS 8
#define MAX_VAR_NAME 64
#define MAX_SUBDIRS 16
#define MAX_DEPTH 16
#define MAX_CONFIGS 48
#define MAX_LETTERS 32

/* Each typedef follows its struct: QCC cannot yet use a typedef of a struct that is defined
   later (KNOWN_BUGS 9) or a self-reference through it (KNOWN_BUGS 23). */
struct Variable { char name[MAX_VAR_NAME]; char value[MAX_COMMAND]; int command_line;
                  int layer; char source[MAX_NAME]; int conflict; char other[MAX_NAME]; };
typedef struct Variable Variable;

struct Recipe {
    struct Recipe *next;
    char command[1];
};
typedef struct Recipe Recipe;

struct Rule {
    char target[MAX_NAME];
    char deps[MAX_DEPS][MAX_NAME];
    Recipe *recipes, *last_recipe;
    int dep_count, command_count, state, global_rule, explicit_global_rule;
};
typedef struct Rule Rule;

static Rule rules[MAX_RULES];
static int rule_count, verbosity, dry_run, errors;
static Variable variables[MAX_VARS];
static int variable_count;
static Variable overrides[MAX_VARS];
static int override_count;
/* Values a parent q9makefile passes to its SUBDIRS through EXPORT. */
static Variable inherited[MAX_VARS];
static int inherited_count;
static char config_dir_override[MAX_COMMAND];
static char project_file[MAX_COMMAND] = "q9makefile";
static int config_dir_is_set;
static char active_section[MAX_NAME] = "global";
static char selected_section[MAX_NAME];
static char configuration_names[MAX_CONFIGS][MAX_NAME];
static int configuration_count;
static int section_matched_target;
static int block_mode;                 /* 1: only the sections in block_sections apply */
static char block_sections[MAX_BLOCK_SECTIONS][MAX_NAME];
static int block_section_count;
static int loading_layer = -1;         /* >= 0 while a composed layer is loaded */
static char loading_source[MAX_NAME];  /* section that is being read */
static int dump_config;
static int dump_rules;
/* [target: COMPILER OS CPU] sections of a q9makefile (2026-12-11): project_pass is 1 while the
   project file is read, project_pattern names the section that applies to the active
   configuration when the project has no section of its exact name. */
static int project_pass;
static int project_has_patterns;
static char project_pattern[MAX_NAME];
static char toolchain_path[MAX_COMMAND];   /* toolchain profile of the last load, "" if none */
static char reported_toolchain_profiles[MAX_CONFIGS][MAX_COMMAND];
static int reported_toolchain_profile_count;
static FILE *failed_command_output;
static int failed_command_status;

static int implicit_object(const char *target);
static int run_command(const char *raw_command, const char *target);
static int load_project_description(void);
static void reset_description(void);
static int valid_path_component(const char *component);
static char *trim(char *s);
static int should_report_target(const char *target);
static int is_interactive_target(const char *target);
static int is_cross_profile_host_helper(const char *target);
static void report_target_start(const char *target);
static void report_target_finish(int success, int up_to_date, double elapsed);
static void report_recipe_failure(const char *target);
static void replay_output(FILE *input, FILE *output);

/*-------------------------------------------------------------------------------------------------
 * Function:    usage
 * Description: Print the command-line help.
 * Parameter:   const char *program                   program name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void usage(const char *program)
{
    printf("Usage: %s [-n] [-v|-vv] [-f makefile] [-C profile-dir] [-P configuration] [-DNAME=value] [target]\n", program);
    printf("Build targets from ./q9makefile, or from the file selected with -f.\n");
    printf("With no target, qmake runs the global default target, or each profile's first target.\n");
    printf("  -? -h --help       show this command-line help\n");
    printf("  -n --dry-run       print commands without running them\n");
    printf("  -v / -vv           show target status / commands and detailed checks\n");
    printf("  -f FILE             use FILE instead of ./q9makefile\n");
    printf("  -C DIR              read DIR/qmake.conf for toolchain settings\n");
    printf("  -P NAME             run only configuration NAME; otherwise matching profiles run\n");
    printf("  -DNAME=value        override a make variable\n");
    printf("  --list-configs      list configuration sections in the project file\n");
    printf("  --dump-config       print the variables of the configuration selected with -P\n");
    printf("  --dump-rules        print the rules and commands of the configuration selected with -P\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    section_matches
 * Description: Check whether a file section applies to the active configuration: [global] always
 *              applies, otherwise the section of the configuration's name and, in the project
 *              file, the [target: ...] section selected for it.
 * Parameter:   const char *name                      section name
 * Return:      int                                   1 if the section applies
 *-------------------------------------------------------------------------------------------------*/
static int section_matches(const char *name)
{
    int i;
    if (block_mode) {
        for (i = 0; i < block_section_count; ++i)
            if (strcmp(block_sections[i], name) == 0) return 1;
        return 0;
    }
    return strcmp(name, "global") == 0 || strcmp(name, active_section) == 0 ||
           (project_pass && project_pattern[0] != '\0' && strcmp(name, project_pattern) == 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    add_configuration
 * Description: Add a configuration name to the list of known sections, ignoring duplicates.
 * Parameter:   const char *name                      section name
 * Return:      int                                   1 on success, 0 if invalid or the list is full
 *-------------------------------------------------------------------------------------------------*/
static int add_configuration(const char *name)
{
    int i;
    if (!valid_path_component(name) || strlen(name) >= MAX_NAME) return 0;
    for (i = 0; i < configuration_count; ++i)
        if (strcmp(configuration_names[i], name) == 0) return 1;
    if (configuration_count >= MAX_CONFIGS) return 0;
    strcpy(configuration_names[configuration_count++], name);
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    discover_configurations
 * Description: Scan the project file for [section] headers and collect every configuration name;
 *              [global] is always first.
 * Parameter:   none
 * Return:      int                                   1 on success, 0 on error
 *-------------------------------------------------------------------------------------------------*/
static int discover_configurations(void)
{
    FILE *file;
    char line[MAX_LINE];
    configuration_count = 0;
    project_has_patterns = 0;
    if (!add_configuration("global")) return 0;
    file = fopen(project_file, "r");
    if (file == (FILE *)0) {
        fprintf(stderr, "qmake: cannot open '%s'\n", project_file);
        return 0;
    }
    while (fgets(line, sizeof(line), file) != (char *)0) {
        char *p = trim(line);
        size_t length = strlen(p);
        if (length >= 3 && p[0] == '[' && p[length - 1] == ']') {
            p[length - 1] = '\0';
            if (strncmp(p + 1, "target:", 7) == 0) {
                /* a pattern, not a configuration name; expand_pattern_configurations() */
                project_has_patterns = 1;
                continue;
            }
            if (!add_configuration(p + 1)) {
                fprintf(stderr, "qmake: invalid or too many configuration sections\n");
                fclose(file);
                return 0;
            }
        }
    }
    fclose(file);
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    trim
 * Description: Strip leading and trailing blanks, tabs and line ends in place.
 * Parameter:   char *s                               text to trim
 * Return:      char *                                first non-blank character of s
 *-------------------------------------------------------------------------------------------------*/
static char *trim(char *s)
{
    char *end;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') ++s;
    end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' ||
                       end[-1] == '\r' || end[-1] == '\n')) --end;
    *end = '\0';
    return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    host_platform
 * Description: Name the platform qmake was built for; compared with HOST_PLATFORM of a
 *              configuration.
 * Parameter:   none
 * Return:      const char *                          "q9", "windows", "macos", "linux" or "unknown"
 *-------------------------------------------------------------------------------------------------*/
static const char *host_platform(void)
{
#if defined(_Q9OS)
    return "q9";
#elif defined(_WIN32) || defined(_WIN64)
    return "windows";
#elif defined(__APPLE__)
    return "macos";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

/*-------------------------------------------------------------------------------------------------
 * Function:    host_arch
 * Description: On Q9, name the CPU qmake was built for; Q9 runs on exactly this (emulated) CPU.
 *              The preprocessor defines __Q9_ARM64__ or __Q9_X86__ for those targets.
 * Parameter:   none
 * Return:      const char *                          "arm64", "x86" or "68k"; "" off Q9
 *-------------------------------------------------------------------------------------------------*/
static const char *host_arch(void)
{
#if defined(_Q9OS) && defined(__Q9_ARM64__)
    return "arm64";
#elif defined(_Q9OS) && defined(__Q9_X86__)
    return "x86";
#elif defined(_Q9OS)
    return "68k";
#else
    return "";
#endif
}

/*-------------------------------------------------------------------------------------------------
 * Function:    find_rule
 * Description: Find a rule by its literal target name.
 * Parameter:   const char *target                    target name
 * Return:      Rule *                                rule or NULL
 *-------------------------------------------------------------------------------------------------*/
static Rule *find_rule(const char *target)
{
    int i;
    for (i = 0; i < rule_count; ++i)
        if (strcmp(rules[i].target, target) == 0) return &rules[i];
    return (Rule *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    valid_name
 * Description: Check that a variable name consists of letters, digits and underscores and does
 *              not start with a digit.
 * Parameter:   const char *name                      variable name
 * Return:      int                                   1 if valid
 *-------------------------------------------------------------------------------------------------*/
static int valid_name(const char *name)
{
    const char *p = name;
    if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || *p == '_'))
        return 0;
    while (*p != '\0') {
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
              (*p >= '0' && *p <= '9') || *p == '_')) return 0;
        ++p;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    valid_path_component
 * Description: Check that a configuration or architecture name is one safe path component
 *              (letters, digits, '_' and '-', not '.' or '..').
 * Parameter:   const char *component                 name to check
 * Return:      int                                   1 if valid
 *-------------------------------------------------------------------------------------------------*/
static int valid_path_component(const char *component)
{
    const char *p = component;
    if (*p == '\0' || strcmp(p, ".") == 0 || strcmp(p, "..") == 0) return 0;
    while (*p != '\0') {
        if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
              (*p >= '0' && *p <= '9') || *p == '_' || *p == '-')) return 0;
        ++p;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    find_variable
 * Description: Find a variable defined in the loaded description files.
 * Parameter:   const char *name                      variable name
 * Return:      Variable *                            variable or NULL
 *-------------------------------------------------------------------------------------------------*/
static Variable *find_variable(const char *name)
{
    int i;
    for (i = 0; i < variable_count; ++i)
        if (strcmp(variables[i].name, name) == 0) return &variables[i];
    return (Variable *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    find_override
 * Description: Find a variable set on the command line with -DNAME=value.
 * Parameter:   const char *name                      variable name
 * Return:      Variable *                            variable or NULL
 *-------------------------------------------------------------------------------------------------*/
static Variable *find_override(const char *name)
{
    int i;
    for (i = 0; i < override_count; ++i)
        if (strcmp(overrides[i].name, name) == 0) return &overrides[i];
    return (Variable *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    set_override
 * Description: Create or replace a command-line variable.
 * Parameter:   const char *name                      variable name
 *              const char *value                     value
 * Return:      int                                   1 on success, 0 if invalid or the table is full
 *-------------------------------------------------------------------------------------------------*/
static int set_override(const char *name, const char *value)
{
    Variable *var = find_override(name);
    if (!valid_name(name) || strlen(name) >= MAX_VAR_NAME || strlen(value) >= MAX_COMMAND)
        return 0;
    if (var == (Variable *)0) {
        if (override_count >= MAX_VARS) return 0;
        var = &overrides[override_count++];
        memset(var, 0, sizeof(*var));
        strcpy(var->name, name);
    }
    strcpy(var->value, value);
    var->command_line = 1;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    set_variable
 * Description: Create or replace a description variable. A value that came from the command line
 *              is not overwritten by a file assignment.
 * Parameter:   const char *name                      variable name
 *              const char *value                     value
 *              int command_line                      1 if the value comes from the command line
 * Return:      int                                   1 on success, 0 if invalid or the table is full
 *-------------------------------------------------------------------------------------------------*/
static int set_variable(const char *name, const char *value, int command_line)
{
    Variable *var = find_variable(name);
    if (!valid_name(name) || strlen(name) >= MAX_VAR_NAME || strlen(value) >= MAX_COMMAND)
        return 0;
    if (var == (Variable *)0) {
        if (variable_count >= MAX_VARS) return 0;
        var = &variables[variable_count++];
        memset(var, 0, sizeof(*var));
        strcpy(var->name, name);
    }
    /* Two equally specific sections that set one variable differently are a conflict, unless a
       more specific section sets it again later; see load_composed_configuration. */
    if (loading_layer >= 0 && var->layer == loading_layer &&
        strcmp(var->source, loading_source) != 0 && strcmp(var->value, value) != 0) {
        var->conflict = 1;
        strcpy(var->other, var->source);
    } else if (loading_layer >= 0 && var->layer != loading_layer) {
        var->conflict = 0;
    }
    if (command_line || !var->command_line) {
        strcpy(var->value, value);
        var->command_line = command_line;
        var->layer = loading_layer;
        strcpy(var->source, loading_layer >= 0 ? loading_source : "");
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    find_inherited
 * Description: Find a variable exported by a parent directory. The search starts at the newest
 *              entry; an outer export already fixed the value that an inner directory exports
 *              again, so the outermost one decides.
 * Parameter:   const char *name                      variable name
 * Return:      Variable *                            variable or NULL
 *-------------------------------------------------------------------------------------------------*/
static Variable *find_inherited(const char *name)
{
    int i;
    for (i = inherited_count - 1; i >= 0; --i)
        if (strcmp(inherited[i].name, name) == 0) return &inherited[i];
    return (Variable *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    variable_value
 * Description: Return the effective value of a variable. Precedence: -D on the command line,
 *              environment, value exported by a parent directory, this description.
 * Parameter:   const char *name                      variable name
 * Return:      const char *                          value, empty string if undefined
 *-------------------------------------------------------------------------------------------------*/
static const char *variable_value(const char *name)
{
    Variable *var = find_variable(name);
    Variable *override = find_override(name);
    Variable *parent = find_inherited(name);
    const char *environment = getenv(name);
    if (override != (Variable *)0) return override->value;
    if (environment != (const char *)0) return environment;
    if (parent != (Variable *)0) return parent->value;
    return var == (Variable *)0 ? "" : var->value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    append_text
 * Description: Append text to a bounded output buffer and keep it terminated.
 * Parameter:   char *out                             output buffer
 *              size_t capacity                       buffer size
 *              size_t *used                          current length, updated
 *              const char *text                      text to append
 * Return:      int                                   1 on success, 0 if the buffer is too small
 *-------------------------------------------------------------------------------------------------*/
static int append_text(char *out, size_t capacity, size_t *used, const char *text)
{
    size_t length = strlen(text);
    if (*used + length >= capacity) return 0;
    memcpy(out + *used, text, length);
    *used += length;
    out[*used] = '\0';
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    expand_implicit_fields
 * Description: Replace @SOURCE@ and @TARGET@ in a C_TO_R_COMMAND or ASM_TO_R_COMMAND template.
 * Parameter:   const char *input                     template
 *              const char *source                    source file name
 *              const char *target                    target file name
 *              char *out                             output buffer
 *              size_t capacity                       buffer size
 * Return:      int                                   1 on success, 0 on overflow
 *-------------------------------------------------------------------------------------------------*/
static int expand_implicit_fields(const char *input, const char *source,
                                  const char *target, char *out, size_t capacity)
{
    size_t used = 0;
    const char *p = input;
    out[0] = '\0';
    while (*p != '\0') {
        const char *value = (const char *)0;
        if (strncmp(p, "@SOURCE@", 8) == 0) {
            value = source;
            p += 8;
        } else if (strncmp(p, "@TARGET@", 8) == 0) {
            value = target;
            p += 8;
        } else {
            char one[2];
            one[0] = *p++;
            one[1] = '\0';
            if (!append_text(out, capacity, &used, one)) return 0;
        }
        if (value != (const char *)0 &&
            !append_text(out, capacity, &used, value)) return 0;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    expand_text
 * Description: Expand $(NAME) references recursively; nesting deeper than eight levels is treated
 *              as a cycle.
 * Parameter:   const char *input                     text to expand
 *              char *out                             output buffer
 *              size_t capacity                       buffer size
 *              int depth                             current nesting depth
 * Return:      int                                   1 on success, 0 on overflow, bad name or cycle
 *-------------------------------------------------------------------------------------------------*/
static int expand_text(const char *input, char *out, size_t capacity, int depth)
{
    size_t used = 0;
    const char *p = input;
    if (depth > 8 || capacity == 0) return 0;
    out[0] = '\0';
    while (*p != '\0') {
        if (p[0] == '$' && p[1] == '(') {
            const char *end = strchr(p + 2, ')');
            if (end != (const char *)0) {
                char name[MAX_VAR_NAME];
                char expanded[MAX_COMMAND];
                size_t length = (size_t)(end - (p + 2));
                if (length == 0 || length >= sizeof(name)) return 0;
                memcpy(name, p + 2, length);
                name[length] = '\0';
                if (!valid_name(name) ||
                    !expand_text(variable_value(name), expanded, sizeof(expanded), depth + 1) ||
                    !append_text(out, capacity, &used, expanded)) return 0;
                p = end + 1;
                continue;
            }
        }
        if (used + 1 >= capacity) return 0;
        out[used++] = *p++;
        out[used] = '\0';
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    find_expanded_rule
 * Description: Find a rule whose target name matches after variable expansion, for targets such
 *              as $(Q9SDK)/DEVTOOLS/MACOS_ARM64/BIN/qcc.
 * Parameter:   const char *target                    expanded target name
 *              char *resolved_target                 receives the expanded name
 *              size_t capacity                       size of resolved_target
 * Return:      Rule *                                rule or NULL
 *-------------------------------------------------------------------------------------------------*/
static Rule *find_expanded_rule(const char *target, char *resolved_target,
                                size_t capacity)
{
    int i;
    for (i = 0; i < rule_count; ++i) {
        char candidate[MAX_COMMAND];
        if (!expand_text(rules[i].target, candidate, sizeof(candidate), 0))
            continue;
        if (strcmp(candidate, target) == 0) {
            if (strlen(candidate) >= capacity) return (Rule *)0;
            strcpy(resolved_target, candidate);
            return &rules[i];
        }
    }
    return (Rule *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    add_dependency
 * Description: Append one prerequisite to a rule.
 * Parameter:   Rule *rule                            rule
 *              const char *name                      prerequisite
 * Return:      int                                   1 on success, 0 if there are too many or it is too long
 *-------------------------------------------------------------------------------------------------*/
static int add_dependency(Rule *rule, const char *name)
{
    if (rule->dep_count >= MAX_DEPS || strlen(name) >= MAX_NAME) return 0;
    strcpy(rule->deps[rule->dep_count++], name);
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    add_recipe
 * Description: Append one recipe command line to a rule.
 * Parameter:   Rule *rule                            rule
 *              const char *command                   command line
 * Return:      int                                   1 on success, 0 if too long or out of memory
 *-------------------------------------------------------------------------------------------------*/
static int add_recipe(Rule *rule, const char *command)
{
    size_t length = strlen(command);
    Recipe *recipe;
    if (length >= MAX_COMMAND) return 0;
    recipe = (Recipe *)malloc(sizeof(*recipe) + length);
    if (recipe == (Recipe *)0) return 0;
    recipe->next = (Recipe *)0;
    strcpy(recipe->command, command);
    if (rule->last_recipe == (Recipe *)0)
        rule->recipes = recipe;
    else
        rule->last_recipe->next = recipe;
    rule->last_recipe = recipe;
    ++rule->command_count;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    load_description
 * Description: Read one description file (project q9makefile or toolchain qmake.conf). Only
 *              [global] and the active section are used; lines are variable assignments, 'target:
 *              prerequisites' rules or indented recipe lines.
 * Parameter:   const char *path                      file to read
 * Return:      int                                   1 if the file was read without errors and defines something
 *-------------------------------------------------------------------------------------------------*/
static int load_description(const char *path)
{
    FILE *file;
    char line[MAX_LINE];
    char file_section[MAX_NAME] = "global";
    Rule *current = (Rule *)0;
    int line_number = 0, explicit_global_section = 0;
    file = fopen(path, "r");
    if (file == (FILE *)0) {
        fprintf(stderr, "qmake: cannot open %s\n", path);
        return 0;
    }
    while (fgets(line, sizeof(line), file) != (char *)0) {
        char *p, *colon, *equal;
        ++line_number;
        p = trim(line);
        if (*p == '[') {
            size_t length = strlen(p);
            if (length < 3 || p[length - 1] != ']') {
                fprintf(stderr, "qmake: malformed configuration section at %s:%d\n",
                        path, line_number);
                ++errors;
                current = (Rule *)0;
                continue;
            }
            p[length - 1] = '\0';
            if (strchr(p + 1, ':') != (char *)0 ? strlen(p + 1) >= MAX_NAME :
                !valid_path_component(p + 1)) {
                fprintf(stderr, "qmake: invalid configuration name at %s:%d\n",
                        path, line_number);
                ++errors;
                current = (Rule *)0;
                continue;
            }
            strcpy(file_section, p + 1);
            strcpy(loading_source, file_section);
            explicit_global_section = strcmp(file_section, "global") == 0;
            current = (Rule *)0;
            continue;
        }
        if (!section_matches(file_section)) {
            current = (Rule *)0;
            continue;
        }
        if (line[0] == '\t' || line[0] == ' ') {
            if (*p == '\0' || *p == '#') continue;
            if (current == (Rule *)0 || !add_recipe(current, p)) {
                fprintf(stderr, "qmake: invalid recipe at %s:%d\n", path, line_number);
                ++errors;
                continue;
            }
            continue;
        }
        if (*p == '\0' || *p == '#') continue;
        equal = strchr(p, '=');
        colon = strchr(p, ':');
        if (equal != (char *)0 && (colon == (char *)0 || equal < colon)) {
            char *name_end = equal;
            char *value;
            char name[MAX_VAR_NAME];
            while (name_end > p && (name_end[-1] == ' ' || name_end[-1] == '\t'))
                --name_end;
            if ((size_t)(name_end - p) >= sizeof(name)) {
                fprintf(stderr, "qmake: variable name too long at %s:%d\n", path, line_number);
                ++errors;
                continue;
            }
            memcpy(name, p, (size_t)(name_end - p));
            name[name_end - p] = '\0';
            value = trim(equal + 1);
            if (!set_variable(name, value, 0)) {
                fprintf(stderr, "qmake: invalid/too many variables at %s:%d\n",
                        path, line_number);
                ++errors;
            }
            current = (Rule *)0;
            continue;
        }
        if (colon == (char *)0) {
            fprintf(stderr, "qmake: expected target ':' prerequisites at %s:%d\n",
                    path, line_number);
            ++errors;
            current = (Rule *)0;
            continue;
        }
        *colon++ = '\0';
        p = trim(p);
        colon = trim(colon);
        if (*p == '\0' || strlen(p) >= MAX_NAME || rule_count >= MAX_RULES ||
            find_rule(p) != (Rule *)0) {
            fprintf(stderr, "qmake: invalid or duplicate target at %s:%d\n",
                    path, line_number);
            ++errors;
            current = (Rule *)0;
            continue;
        }
        current = &rules[rule_count++];
        memset(current, 0, sizeof(*current));
        strcpy(current->target, p);
        current->global_rule = strcmp(file_section, "global") == 0;
        current->explicit_global_rule = current->global_rule && explicit_global_section;
        while (*colon != '\0') {
            char *end;
            while (*colon == ' ' || *colon == '\t') ++colon;
            if (*colon == '\0') break;
            end = colon;
            while (*end != '\0' && *end != ' ' && *end != '\t' &&
                   *end != '\r' && *end != '\n') ++end;
            if (*end != '\0') *end++ = '\0';
            if (!add_dependency(current, colon)) {
                fprintf(stderr, "qmake: too many/long prerequisites at %s:%d\n",
                        path, line_number);
                ++errors;
                break;
            }
            colon = end;
        }
    }
    fclose(file);
    return errors == 0 && (rule_count > 0 || variable_count > 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    same_token
 * Description: Compare one token of a block header with a value; '*' in the header matches any
 *              value, otherwise the comparison ignores case.
 * Parameter:   const char *pattern                   token of the section header
 *              const char *value                     value to test
 * Return:      int                                   1 if they match
 *-------------------------------------------------------------------------------------------------*/
static int same_token(const char *pattern, const char *value)
{
    if (strcmp(pattern, "*") == 0) return 1;
    while (*pattern != '\0' && *value != '\0') {
        char a = *pattern, b = *value;
        if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
        if (b >= 'a' && b <= 'z') b = (char)(b - 'a' + 'A');
        if (a != b) return 0;
        ++pattern;
        ++value;
    }
    return *pattern == '\0' && *value == '\0';
}

/*-------------------------------------------------------------------------------------------------
 * Function:    file_has_section
 * Description: Check whether a description file has a section header with exactly this name.
 * Parameter:   const char *path                      file to scan
 *              const char *name                      section name without brackets
 * Return:      int                                   1 if the section exists
 *-------------------------------------------------------------------------------------------------*/
static int file_has_section(const char *path, const char *name)
{
    FILE *file = fopen(path, "r");
    char line[MAX_LINE];
    int found = 0;
    if (file == (FILE *)0) return 0;
    while (!found && fgets(line, sizeof(line), file) != (char *)0) {
        char *p = trim(line);
        size_t length = strlen(p);
        if (length >= 3 && p[0] == '[' && p[length - 1] == ']') {
            p[length - 1] = '\0';
            if (strcmp(p + 1, name) == 0) found = 1;
        }
    }
    fclose(file);
    return found;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    read_letter
 * Description: Look up one letter in a [letters: kind] section of a description file ("A = macOS
 *              ARM64").
 * Parameter:   const char *path                      file to scan
 *              const char *kind                      "system" or "compiler"
 *              char letter                           letter to find
 *              char *out                             receives the value
 *              size_t capacity                       size of out
 * Return:      int                                   1 if found
 *-------------------------------------------------------------------------------------------------*/
static int read_letter(const char *path, const char *kind, char letter, char *out, size_t capacity)
{
    FILE *file = fopen(path, "r");
    char line[MAX_LINE];
    char wanted[MAX_NAME];
    int in_section = 0, found = 0;
    if (file == (FILE *)0) return 0;
    sprintf(wanted, "letters: %s", kind);
    while (!found && fgets(line, sizeof(line), file) != (char *)0) {
        char *p = trim(line);
        size_t length = strlen(p);
        if (*p == '[') {
            in_section = length >= 3 && p[length - 1] == ']' &&
                         strncmp(p + 1, wanted, length - 2) == 0 && strlen(wanted) == length - 2;
            continue;
        }
        if (in_section && p[0] == letter && p[1] != '\0') {
            char *equal = strchr(p, '=');
            char *key_end = p + 1;
            while (*key_end == ' ' || *key_end == '\t') ++key_end;
            if (equal == key_end) {
                equal = trim(equal + 1);
                if (strlen(equal) < capacity) {
                    strcpy(out, equal);
                    found = 1;
                }
            }
        }
    }
    fclose(file);
    return found;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    split_system
 * Description: Split a system name such as "macOS ARM64" into its OS and CPU word.
 * Parameter:   const char *system                    system name
 *              char *os                              receives the first word
 *              char *cpu                             receives the rest
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
static int split_system(const char *system, char *os, char *cpu)
{
    const char *space = strchr(system, ' ');
    if (space == (const char *)0 || (size_t)(space - system) >= MAX_VAR_NAME ||
        strlen(space + 1) >= MAX_VAR_NAME) return 0;
    memcpy(os, system, (size_t)(space - system));
    os[space - system] = '\0';
    strcpy(cpu, space + 1);
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    collect_blocks
 * Description: Collect the block sections of one kind ("host" or "target") whose header tokens
 *              match the given values and have exactly the given number of non-'*' tokens.
 * Parameter:   const char *path                      file to scan
 *              const char *kind                      "host" or "target"
 *              const char *values[3]                 values to match (unused ones are NULL)
 *              int count                             number of tokens in a header of this kind
 *              int specificity                       required number of tokens that are not '*'
 * Return:      int                                   number of sections now in block_sections
 *-------------------------------------------------------------------------------------------------*/
static int collect_blocks(const char *path, const char *kind, const char *values[3], int count,
                          int specificity)
{
    FILE *file = fopen(path, "r");
    char line[MAX_LINE];
    size_t kind_length = strlen(kind);
    block_section_count = 0;
    if (file == (FILE *)0) return 0;
    while (fgets(line, sizeof(line), file) != (char *)0) {
        char *p = trim(line);
        size_t length = strlen(p);
        char name[MAX_NAME];
        char *token[3];
        int tokens = 0, i, ok = 1, explicit_tokens = 0;
        char *cursor;
        if (length < 3 || p[0] != '[' || p[length - 1] != ']') continue;
        p[length - 1] = '\0';
        if (strncmp(p + 1, kind, kind_length) != 0 || p[1 + kind_length] != ':') continue;
        if (strlen(p + 1) >= MAX_NAME) continue;
        strcpy(name, p + 1);
        cursor = name + kind_length + 1;
        while (*cursor != '\0' && tokens < 4) {
            while (*cursor == ' ' || *cursor == '\t') ++cursor;
            if (*cursor == '\0') break;
            if (tokens < 3) token[tokens] = cursor;
            ++tokens;
            while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') ++cursor;
            if (*cursor != '\0') *cursor++ = '\0';
        }
        if (tokens != count) continue;
        for (i = 0; i < count; ++i) {
            if (!same_token(token[i], values[i])) ok = 0;
            if (strcmp(token[i], "*") != 0) ++explicit_tokens;
        }
        if (ok && explicit_tokens == specificity && block_section_count < MAX_BLOCK_SECTIONS) {
            strcpy(block_sections[block_section_count++], p + 1);
        }
    }
    fclose(file);
    return block_section_count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    load_composed_configuration
 * Description: Build a configuration from blocks when the toolchain file has no section of that
 *              name: the three letters select the host system, the compiler and the target system
 *              from the [letters: ...] sections; the matching [host: OS CPU] and
 *              [target: COMPILER OS CPU] sections are loaded from the most general to the most
 *              specific, and two sections of the same specificity must not set one variable to
 *              different values.
 * Parameter:   const char *toolchain_file            toolchain profile
 * Return:      int                                   1 on success or when not applicable, 0 on error
 *-------------------------------------------------------------------------------------------------*/
static int load_composed_configuration(const char *toolchain_file)
{
    char host_system[MAX_NAME], compiler[MAX_NAME], target_system[MAX_NAME];
    char host_os[MAX_VAR_NAME], host_cpu[MAX_VAR_NAME], target_os[MAX_VAR_NAME], target_cpu[MAX_VAR_NAME];
    const char *host_values[3];
    const char *target_values[3];
    int specificity, status = 1;
    if (strlen(active_section) != 3 || file_has_section(toolchain_file, active_section)) return 1;
    if (!read_letter(toolchain_file, "system", active_section[0], host_system, sizeof(host_system)) ||
        !read_letter(toolchain_file, "compiler", active_section[1], compiler, sizeof(compiler)) ||
        !read_letter(toolchain_file, "system", active_section[2], target_system, sizeof(target_system)))
        return 1;
    if (!split_system(host_system, host_os, host_cpu) ||
        !split_system(target_system, target_os, target_cpu)) {
        fprintf(stderr, "qmake: system names in [letters: system] need an OS and a CPU word\\n");
        return 0;
    }
    set_variable("CONFIG", active_section, 0);
    set_variable("HOST_SYSTEM", host_system, 0);
    set_variable("TARGET_COMPILER", compiler, 0);
    set_variable("TARGET_SYSTEM", target_system, 0);
    host_values[0] = host_os;
    host_values[1] = host_cpu;
    target_values[0] = compiler;
    target_values[1] = target_os;
    target_values[2] = target_cpu;
    block_mode = 1;
    for (specificity = 0; specificity <= 5 && status; ++specificity) {
        int host_layer = specificity <= 2;
        int found = host_layer ? collect_blocks(toolchain_file, "host", host_values, 2, specificity) : 0;
        if (found) {
            loading_layer = specificity;
            if (!load_description(toolchain_file)) status = 0;
        }
        if (specificity <= 3) {
            found = collect_blocks(toolchain_file, "target", target_values, 3, specificity);
            if (found) {
                loading_layer = 10 + specificity;
                if (!load_description(toolchain_file)) status = 0;
            }
        }
    }
    block_mode = 0;
    loading_layer = -1;
    block_section_count = 0;
    {
        int i;
        for (i = 0; i < variable_count; ++i) {
            if (variables[i].conflict) {
                fprintf(stderr, "qmake: conflicting values for %s in [%s] and [%s]; "
                        "decide it in a more specific section\n", variables[i].name,
                        variables[i].other, variables[i].source);
                status = 0;
            }
        }
    }
    return status;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    configuration_values
 * Description: Look up the compiler and the target system of a three-letter configuration name in
 *              the [letters: ...] sections of a toolchain file.
 * Parameter:   const char *toolchain_file            toolchain profile
 *              const char *name                      configuration name such as AQQ
 *              char *compiler                        receives the compiler (MAX_NAME bytes)
 *              char *os                              receives the target OS (MAX_VAR_NAME bytes)
 *              char *cpu                             receives the target CPU (MAX_VAR_NAME bytes)
 * Return:      int                                   1 if all three were found
 *-------------------------------------------------------------------------------------------------*/
static int configuration_values(const char *toolchain_file, const char *name, char *compiler,
                                char *os, char *cpu)
{
    char system[MAX_NAME];
    if (strlen(name) != 3) return 0;
    return read_letter(toolchain_file, "compiler", name[1], compiler, MAX_NAME) &&
           read_letter(toolchain_file, "system", name[2], system, sizeof(system)) &&
           split_system(system, os, cpu);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    find_project_pattern
 * Description: Find the [target: COMPILER OS CPU] section of the project file for a compiler and
 *              a target system: the one with the most words that are not '*'. Two such sections
 *              of the same rank are an error.
 * Parameter:   const char *compiler                  compiler name
 *              const char *os                        target OS
 *              const char *cpu                       target CPU
 *              char *out                             receives the section name (MAX_NAME bytes)
 * Return:      int                                   1 found, 0 none, -1 ambiguous
 *-------------------------------------------------------------------------------------------------*/
static int find_project_pattern(const char *compiler, const char *os, const char *cpu, char *out)
{
    const char *values[3];
    int specificity, found = 0;
    values[0] = compiler;
    values[1] = os;
    values[2] = cpu;
    out[0] = '\0';
    for (specificity = 3; specificity >= 0 && !found; --specificity) {
        int count = collect_blocks(project_file, "target", values, 3, specificity);
        if (count > 1) {
            fprintf(stderr, "qmake: [%s] and [%s] in %s both apply to %s %s %s\n",
                    block_sections[0], block_sections[1], project_file, compiler, os, cpu);
            block_section_count = 0;
            return -1;
        }
        if (count == 1) {
            strcpy(out, block_sections[0]);
            found = 1;
        }
    }
    block_section_count = 0;
    return found;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    select_project_pattern
 * Description: Decide which [target: ...] section of the project file applies to the active
 *              configuration: none if the project has a section of the configuration's exact
 *              name, otherwise the best match for the configuration's compiler and target system.
 * Parameter:   const char *toolchain_file            toolchain profile with the letter tables
 * Return:      int                                   1 on success, 0 if two sections are ambiguous
 *-------------------------------------------------------------------------------------------------*/
static int select_project_pattern(const char *toolchain_file)
{
    char compiler[MAX_NAME], os[MAX_VAR_NAME], cpu[MAX_VAR_NAME];
    project_pattern[0] = '\0';
    if (!project_has_patterns || strcmp(active_section, "global") == 0 ||
        file_has_section(project_file, active_section) ||
        !configuration_values(toolchain_file, active_section, compiler, os, cpu)) return 1;
    return find_project_pattern(compiler, os, cpu, project_pattern) >= 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    read_letters
 * Description: Collect the letters defined in one [letters: kind] section.
 * Parameter:   const char *path                      toolchain file
 *              const char *kind                      "system" or "compiler"
 *              char *out                             receives the letters (MAX_LETTERS + 1 bytes)
 * Return:      int                                   number of letters
 *-------------------------------------------------------------------------------------------------*/
static int read_letters(const char *path, const char *kind, char *out)
{
    FILE *file = fopen(path, "r");
    char line[MAX_LINE];
    char wanted[MAX_NAME];
    int in_section = 0, count = 0;
    out[0] = '\0';
    if (file == (FILE *)0) return 0;
    sprintf(wanted, "letters: %s", kind);
    while (fgets(line, sizeof(line), file) != (char *)0) {
        char *p = trim(line);
        size_t length = strlen(p);
        if (*p == '[') {
            in_section = length >= 3 && p[length - 1] == ']' &&
                         strncmp(p + 1, wanted, length - 2) == 0 && strlen(wanted) == length - 2;
            continue;
        }
        if (in_section && *p != '\0' && *p != '#' && count < MAX_LETTERS) {
            char *key_end = p + 1;
            while (*key_end == ' ' || *key_end == '\t') ++key_end;
            if (*key_end == '=') {
                out[count++] = p[0];
                out[count] = '\0';
            }
        }
    }
    fclose(file);
    return count;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    toolchain_defines
 * Description: Check whether the toolchain file describes a configuration completely: a section
 *              of its name, or a [host: OS CPU] block for its workstation and a
 *              [target: COMPILER OS CPU] block for its compiler and target system, both without
 *              '*'. Only such configurations are generated from [target: ...] sections.
 * Parameter:   const char *toolchain_file            toolchain profile
 *              const char *name                      configuration name
 * Return:      int                                   1 if defined
 *-------------------------------------------------------------------------------------------------*/
static int toolchain_defines(const char *toolchain_file, const char *name)
{
    char host[MAX_NAME], host_os[MAX_VAR_NAME], host_cpu[MAX_VAR_NAME];
    char compiler[MAX_NAME], os[MAX_VAR_NAME], cpu[MAX_VAR_NAME];
    const char *values[3];
    int defined;
    if (file_has_section(toolchain_file, name)) return 1;
    if (!read_letter(toolchain_file, "system", name[0], host, sizeof(host)) ||
        !split_system(host, host_os, host_cpu) ||
        !configuration_values(toolchain_file, name, compiler, os, cpu)) return 0;
    values[0] = host_os;
    values[1] = host_cpu;
    values[2] = (const char *)0;
    defined = collect_blocks(toolchain_file, "host", values, 2, 2) > 0;
    values[0] = compiler;
    values[1] = os;
    values[2] = cpu;
    defined = defined && collect_blocks(toolchain_file, "target", values, 3, 3) > 0;
    block_section_count = 0;
    return defined;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    expand_pattern_configurations
 * Description: Add the configurations that the [target: ...] sections of the project file cover
 *              to the list of configurations: every combination of the toolchain's letters whose
 *              compiler and target system match a section and that the toolchain defines
 *              completely. Without -P, qmake runs them like named sections; configurations for
 *              another workstation are skipped there by their HOST_PLATFORM.
 * Parameter:   none
 * Return:      int                                   1 on success, 0 on error
 *-------------------------------------------------------------------------------------------------*/
static int expand_pattern_configurations(void)
{
    char systems[MAX_LETTERS + 1], compilers[MAX_LETTERS + 1];
    int h, c, t;
    if (!project_has_patterns) return 1;
    strcpy(active_section, "global");
    if (!load_project_description()) return 0;
    if (toolchain_path[0] == '\0') return 1;
    read_letters(toolchain_path, "system", systems);
    read_letters(toolchain_path, "compiler", compilers);
    for (h = 0; systems[h] != '\0'; ++h) {
        for (c = 0; compilers[c] != '\0'; ++c) {
            for (t = 0; systems[t] != '\0'; ++t) {
                char name[4], compiler[MAX_NAME], os[MAX_VAR_NAME], cpu[MAX_VAR_NAME];
                char section[MAX_NAME];
                name[0] = systems[h];
                name[1] = compilers[c];
                name[2] = systems[t];
                name[3] = '\0';
                if (!configuration_values(toolchain_path, name, compiler, os, cpu)) continue;
                if (find_project_pattern(compiler, os, cpu, section) <= 0) continue;
                if (!toolchain_defines(toolchain_path, name)) continue;
                if (!add_configuration(name)) {
                    fprintf(stderr, "qmake: too many configurations\n");
                    return 0;
                }
            }
        }
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    load_project_description
 * Description: Load the toolchain profile and the project file. The profile is located by -C, the
 *              host SDK configuration directory, TOOLCHAIN_FILE or the TARGET_ARCH default; it is
 *              loaded first so that the project can override its defaults.
 * Parameter:   none
 * Return:      int                                   1 on success, 0 on error
 *-------------------------------------------------------------------------------------------------*/
static int load_project_description(void)
{
    char toolchain_file[MAX_COMMAND];
    char config_dir[MAX_COMMAND];
    char expanded[MAX_COMMAND];
    const char *selection;
    const char *target_arch;
    long ignored_time;
    int explicit_profile = 0, profile_index, profile_reported = 0;

    reset_description();
    toolchain_path[0] = '\0';
    project_pattern[0] = '\0';
    project_pass = 1;
    if (!load_description(project_file)) {
        project_pass = 0;
        return 0;
    }
    project_pass = 0;
    selection = variable_value("TOOLCHAIN_FILE");
    toolchain_file[0] = '\0';
    if (config_dir_is_set) {
        if (strlen(config_dir_override) + sizeof("/qmake.conf") >
            sizeof(toolchain_file)) {
            fprintf(stderr, "qmake: config directory path too long\n");
            return 0;
        }
        sprintf(toolchain_file, "%s/qmake.conf", config_dir_override);
    } else if (qmake_default_host_config_dir(config_dir, sizeof(config_dir)) &&
               strlen(config_dir) + sizeof("/qmake.conf") <= sizeof(toolchain_file)) {
        sprintf(toolchain_file, "%s/qmake.conf", config_dir);
        if (!qmake_file_info(toolchain_file, &ignored_time))
            toolchain_file[0] = '\0';
    }
    if (toolchain_file[0] == '\0' && selection[0] != '\0') {
        explicit_profile = 1;
        if (!expand_text(selection, expanded, sizeof(expanded), 0) ||
            expanded[0] == '\0') {
            fprintf(stderr, "qmake: invalid TOOLCHAIN_FILE value\n");
            return 0;
        }
        if (strlen(expanded) >= sizeof(toolchain_file)) {
            fprintf(stderr, "qmake: toolchain profile path too long\n");
            return 0;
        }
        strcpy(toolchain_file, expanded);
    }
    if (toolchain_file[0] == '\0' && strcmp(active_section, "global") != 0) {
        target_arch = variable_value("TARGET_ARCH");
        if (target_arch[0] != '\0' && valid_path_component(target_arch) &&
            qmake_default_config_dir(target_arch, config_dir, sizeof(config_dir)) &&
            strlen(config_dir) + sizeof("/qmake.conf") <= sizeof(toolchain_file)) {
            sprintf(toolchain_file, "%s/qmake.conf", config_dir);
        } else {
            toolchain_file[0] = '\0';
        }
        if (toolchain_file[0] == '\0' ||
            !qmake_file_info(toolchain_file, &ignored_time)) {
            if (selection[0] == '\0')
                strcpy(toolchain_file, "toolchains/qmake.conf");
        }
    } else if (toolchain_file[0] == '\0') {
        target_arch = variable_value("TARGET_ARCH");
        if (target_arch[0] == '\0') return 1;
        if (!valid_path_component(target_arch)) {
            fprintf(stderr, "qmake: invalid TARGET_ARCH '%s'\n", target_arch);
            return 0;
        }
        if (!qmake_default_config_dir(target_arch, config_dir,
                                     sizeof(config_dir))) return 1;
        if (strlen(config_dir) + sizeof("/qmake.conf") >
            sizeof(toolchain_file)) {
            fprintf(stderr, "qmake: default config path too long\n");
            return 0;
        }
        sprintf(toolchain_file, "%s/qmake.conf", config_dir);
    }

    if (!explicit_profile && !qmake_file_info(toolchain_file, &ignored_time))
        return 1;

    reset_description();
    if (verbosity > 0) {
        for (profile_index = 0; profile_index < reported_toolchain_profile_count;
             ++profile_index) {
            if (strcmp(reported_toolchain_profiles[profile_index], toolchain_file) == 0) {
                profile_reported = 1;
                break;
            }
        }
        if (!profile_reported) {
            printf("qmake: loading toolchain profile '%s'\n", toolchain_file);
            if (reported_toolchain_profile_count < MAX_CONFIGS) {
                strcpy(reported_toolchain_profiles[reported_toolchain_profile_count++],
                       toolchain_file);
            }
        }
    }
    if (!load_description(toolchain_file)) return 0;
    if (!load_composed_configuration(toolchain_file)) return 0;
    strcpy(toolchain_path, toolchain_file);
    if (!select_project_pattern(toolchain_file)) return 0;
    project_pass = 1;
    if (!load_description(project_file)) {
        project_pass = 0;
        return 0;
    }
    project_pass = 0;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    build
 * Description: Bring a target up to date: build its prerequisites recursively, compare
 *              modification times and run the recipe if needed. Targets without a rule are built
 *              by the implicit .c/.a to .o/.r rules or must exist as files.
 * Parameter:   const char *target                    target name
 * Return:      int                                   1 on success, 0 on failure or dependency cycle
 *-------------------------------------------------------------------------------------------------*/
static int build(const char *target)
{
    char resolved_target[MAX_COMMAND];
    Rule *rule = find_rule(target);
    Recipe *recipe;
    long newest = -1L, target_time;
    int exists, i, needs_build = 0, implicit_status, report_status;
    double build_started = 0.0;
    if (rule == (Rule *)0)
        rule = find_expanded_rule(target, resolved_target, sizeof(resolved_target));
    else if (!expand_text(rule->target, resolved_target, sizeof(resolved_target), 0)) {
        fprintf(stderr, "qmake: target name expansion failed for '%s'\n", target);
        return 0;
    }
    if (rule == (Rule *)0) {
        implicit_status = implicit_object(target);
        if (implicit_status > 0) return 1;
        if (implicit_status < 0) return 0;
        if (!qmake_file_info(target, &target_time)) {
            fprintf(stderr, "qmake: no rule to make target '%s'\n", target);
            return 0;
        }
        return 1;
    }
    target = resolved_target;
    if (rule->state == 1) {
        fprintf(stderr, "qmake: dependency cycle involving '%s'\n", target);
        return 0;
    }
    if (rule->state == 2) return 1;
    rule->state = 1;
    for (i = 0; i < rule->dep_count; ++i) {
        char expanded[MAX_COMMAND];
        char *word;
        if (!expand_text(rule->deps[i], expanded, sizeof(expanded), 0)) {
            fprintf(stderr, "qmake: prerequisite expansion failed for '%s'\n",
                    rule->deps[i]);
            return 0;
        }
        /* A variable may expand to several prerequisites or to none (for example
           $(TARGET_TOOL_DEPS), which is empty on some workstations). */
        word = expanded;
        while (*word != '\0') {
            char dependency[MAX_COMMAND];
            long dependency_time;
            size_t length;
            while (*word == ' ' || *word == '\t') ++word;
            if (*word == '\0') break;
            length = 0;
            while (word[length] != '\0' && word[length] != ' ' && word[length] != '\t') ++length;
            memcpy(dependency, word, length);
            dependency[length] = '\0';
            word += length;
            if (verbosity > 1)
                printf("qmake: checking prerequisite '%s' of '%s'\n",
                       dependency, target);
            if (!build(dependency)) {
                return 0;
            }
            if (qmake_file_info(dependency, &dependency_time) &&
                dependency_time > newest) newest = dependency_time;
        }
    }
    exists = qmake_file_info(target, &target_time);
    if (!exists || (newest >= 0L && newest > target_time)) needs_build = 1;
    report_status = !dry_run && rule->command_count > 0 &&
                    should_report_target(target);
    if (report_status && !needs_build &&
        is_cross_profile_host_helper(target)) report_status = 0;
    if (verbosity > 1)
        printf("qmake: %s '%s'\n", needs_build ? "building" : "up to date:", target);
    if (report_status) {
        if (needs_build) {
            report_target_start(target);
            build_started = qmake_time_seconds();
        } else {
            report_target_start(target);
            report_target_finish(1, 1, 0.0);
        }
    }
    for (recipe = rule->recipes; needs_build && recipe != (Recipe *)0;
         recipe = recipe->next) {
        if (!run_command(recipe->command, target)) {
            if (report_status)
                report_target_finish(0, 0,
                    qmake_time_seconds() - build_started);
            report_recipe_failure(target);
            return 0;
        }
    }
    if (report_status && needs_build)
        report_target_finish(1, 0, qmake_time_seconds() - build_started);
    rule->state = 2;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    reset_description
 * Description: Discard all rules and variables and install the built-in variable defaults.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void reset_description(void)
{
    int i;
    for (i = 0; i < rule_count; ++i) {
        Recipe *recipe = rules[i].recipes;
        while (recipe != (Recipe *)0) {
            Recipe *next = recipe->next;
            free((char *)recipe);   /* stdlib.h: free(char *) (KNOWN_BUGS 26) */
            recipe = next;
        }
    }
    rule_count = 0;
    variable_count = 0;
    errors = 0;
    memset(rules, 0, sizeof(rules));
    memset(variables, 0, sizeof(variables));
    set_variable("HOST_CC", "cc", 0);
    set_variable("HOST_CFLAGS", "-std=c89", 0);
    set_variable("TARGET_CPPFLAGS", "", 0);
    set_variable("TARGET_CFLAGS", "", 0);
    set_variable("TARGET_ASFLAGS", "", 0);
    set_variable("C_TO_R_COMMAND", "", 0);
    set_variable("ASM_TO_R_COMMAND", "", 0);
    set_variable("TARGET_LD", "", 0);
    set_variable("TARGET_LDFLAGS", "", 0);
    set_variable("DEFS", "", 0);
    set_variable("LIBS", "", 0);
    set_variable("STARTUP", "", 0);
    set_variable("TARGET_CPU", "", 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    is_interactive_target
 * Description: Tell whether the variable INTERACTIVE lists the target. Such a target talks to the
 *              user (for example an emulator start): its recipe runs on the terminal without
 *              capture and without a status line.
 * Parameter:   const char *target                    target name
 * Return:      int                                   1 if the target is interactive
 *-------------------------------------------------------------------------------------------------*/
static int is_interactive_target(const char *target)
{
    char names[MAX_LINE];
    const char *p;
    const char *start;
    size_t length = strlen(target);
    if (length == 0) return 0;
    if (!expand_text(variable_value("INTERACTIVE"), names, sizeof(names), 0)) return 0;
    p = names;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') p++;
        start = p;
        while (*p != '\0' && *p != ' ' && *p != '\t') p++;
        if ((size_t)(p - start) == length && strncmp(start, target, length) == 0) return 1;
    }
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    should_report_target
 * Description: Decide whether a target gets a status line; phony targets and object files do not.
 * Parameter:   const char *target                    target name
 * Return:      int                                   1 if the target is reported
 *-------------------------------------------------------------------------------------------------*/
static int should_report_target(const char *target)
{
    const char *base = target;
    const char *slash;
    const char *backslash;
    size_t length;
    if (strcmp(target, "check-sdk") == 0 || strcmp(target, "help") == 0 ||
        strcmp(target, "all") == 0 || strcmp(target, "clean") == 0 ||
        strcmp(target, "test") == 0) return 0;
    if (is_interactive_target(target)) return 0;
    slash = strrchr(base, '/');
    backslash = strrchr(base, '\\');
    if (slash != (const char *)0 && slash + 1 > base) base = slash + 1;
    if (backslash != (const char *)0 && backslash + 1 > base) base = backslash + 1;
    length = strlen(base);
    if ((length > 2 && strcmp(base + length - 2, ".o") == 0) ||
        (length > 2 && strcmp(base + length - 2, ".r") == 0)) return 0;
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    is_cross_profile_host_helper
 * Description: Recognize host tools that a cross-build profile builds only as helpers, so they
 *              are labelled as host builds and not reported when up to date.
 * Parameter:   const char *target                    target name
 * Return:      int                                   1 for a host helper of a cross profile
 *-------------------------------------------------------------------------------------------------*/
static int is_cross_profile_host_helper(const char *target)
{
    int cross_profile = strcmp(active_section, "mac-cross-68k") == 0 ||
                        strcmp(active_section, "mac-xqcc-68k") == 0;
    return cross_profile &&
           (strstr(target, "/DEVTOOLS/MACOS_ARM64/BIN/") != (const char *)0 ||
            strstr(target, "/DEVTOOLS/MACOS_X86_64/BIN/") != (const char *)0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    report_target_start
 * Description: Print the first part of a status line: target base name and configuration.
 * Parameter:   const char *target                    target name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void report_target_start(const char *target)
{
    const char *base = target;
    const char *slash = strrchr(base, '/');
    const char *backslash = strrchr(base, '\\');
    char label[MAX_NAME + MAX_NAME + 8];
    if (slash != (const char *)0 && slash + 1 > base) base = slash + 1;
    if (backslash != (const char *)0 && backslash + 1 > base) base = backslash + 1;
    if (is_cross_profile_host_helper(target))
        sprintf(label, "%s (host) [%s]", base, active_section);
    else
        sprintf(label, "%s [%s]", base, active_section);
    printf("%-34s", label);
    fflush(stdout);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    report_target_finish
 * Description: Finish a status line with elapsed time and a check mark, cross or dot; colored
 *              when standard output is a terminal.
 * Parameter:   int success                           1 if the recipe succeeded
 *              int up_to_date                        1 if nothing had to be built
 *              double elapsed                        build time in seconds
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void report_target_finish(int success, int up_to_date, double elapsed)
{
    const char *mark = success ?
        (up_to_date ? "\342\227\217" : "\342\234\223") : "\342\234\227";
    const char *color = success ? "\033[32m" : "\033[31m";
    const char *reset = "\033[0m";
    if (up_to_date)
        printf("           %s%s%s\n", qmake_stdout_is_terminal() ? color : "",
               mark, qmake_stdout_is_terminal() ? reset : "");
    else if (qmake_stdout_is_terminal())
        printf(" %7.2f s %s%s%s\n", elapsed, color, mark, reset);
    else
        printf(" %7.2f s %s\n", elapsed, mark);
    fflush(stdout);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    report_recipe_failure
 * Description: Show the captured output of a failed recipe and its exit status.
 * Parameter:   const char *target                    target whose recipe failed
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void report_recipe_failure(const char *target)
{
    if (failed_command_output != (FILE *)0) {
        replay_output(failed_command_output, stderr);
        fclose(failed_command_output);
        failed_command_output = (FILE *)0;
    }
    if (failed_command_status != 0)
        fprintf(stderr, "qmake: recipe failed for '%s' (status %d)\n",
                target, failed_command_status);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    replay_output
 * Description: Copy captured command output from a temporary file to a stream.
 * Parameter:   FILE *input                           capture file
 *              FILE *output                          destination stream
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void replay_output(FILE *input, FILE *output)
{
    char buffer[512];
    size_t count;
    if (input == (FILE *)0 || output == (FILE *)0) return;
    fflush(input);
    rewind(input);
    while ((count = fread(buffer, 1, sizeof(buffer), input)) > 0)
        fwrite(buffer, 1, count, output);
    fflush(output);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    run_command
 * Description: Expand and execute one recipe line. Output is captured in a temporary file and
 *              shown only on failure or in verbose mode; without a temporary file, and for the
 *              targets listed in INTERACTIVE, the command runs visibly on the terminal.
 * Parameter:   const char *raw_command               recipe line before expansion
 *              const char *target                    target the recipe belongs to
 * Return:      int                                   1 on success, 0 on failure
 *-------------------------------------------------------------------------------------------------*/
static int run_command(const char *raw_command, const char *target)
{
    char command[MAX_LINE];
    char capture_command[MAX_LINE + 8];
    FILE *output;
    int status;
    failed_command_output = (FILE *)0;
    failed_command_status = 0;
    if (!expand_text(raw_command, command, sizeof(command), 0)) {
        fprintf(stderr, "qmake: variable expansion overflow/cycle in target '%s'\n", target);
        return 0;
    }
    if (verbosity > 1 || dry_run) printf("%s\n", command);
    if (dry_run) return 1;
    if (is_interactive_target(target)) {
        status = qmake_run(command);
        failed_command_status = status;
        return status == 0;
    }
    if (strlen(command) + sizeof(" 2>&1") > sizeof(capture_command)) {
        fprintf(stderr, "qmake: command too long to capture output for '%s'\n", target);
        return 0;
    }
    strcpy(capture_command, command);
    strcat(capture_command, " 2>&1");
    output = tmpfile();
    if (output == (FILE *)0) {
        fprintf(stderr, "qmake: cannot create output capture for '%s'; running visibly\n",
                target);
        status = qmake_run(command);
    } else {
        status = qmake_run_capture(capture_command, output);
    }
    if (status != 0) {
        failed_command_output = output;
        failed_command_status = status;
        return 0;
    }
    if (output != (FILE *)0) {
        if (verbosity > 1 || !should_report_target(target))
            replay_output(output, stdout);
        fclose(output);
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    implicit_object
 * Description: Implicit rules: NAME.o from NAME.c with HOST_CC, NAME.r from NAME.c with TARGET_CC
 *              or C_TO_R_COMMAND, NAME.r from NAME.a with TARGET_AS or ASM_TO_R_COMMAND.
 * Parameter:   const char *target                    object file name
 * Return:      int                                   1 built or up to date, 0 no implicit rule, -1 error
 *-------------------------------------------------------------------------------------------------*/
static int implicit_object(const char *target)
{
    const char *suffix = strrchr(target, '.');
    char source[MAX_NAME];
    char command[MAX_LINE];
    long source_time, target_time;
    size_t stem_length;
    int is_c_source, is_host_object;
    if (suffix == (const char *)0) return 0;
    is_host_object = strcmp(suffix, ".o") == 0;
    if (!is_host_object && strcmp(suffix, ".r") != 0) return 0;
    stem_length = (size_t)(suffix - target);
    if (stem_length + 3 >= sizeof(source)) return 0;
    memcpy(source, target, stem_length);
    source[stem_length] = '\0';
    strcat(source, ".c");
    is_c_source = qmake_file_info(source, &source_time);
    if (!is_c_source && !is_host_object) {
        source[stem_length] = '\0';
        strcat(source, ".a");
        if (!qmake_file_info(source, &source_time)) return 0;
    }
    if (!is_c_source && is_host_object) return 0;
    if (qmake_file_info(target, &target_time) && target_time >= source_time) {
        if (verbosity > 0) printf("qmake: '%s' is up to date\n", target);
        return 1;
    }
    if (is_host_object)
        sprintf(command, "$(HOST_CC) $(HOST_CFLAGS) -c -o \"%s\" \"%s\"", target, source);
    else if (is_c_source) {
        const char *template = variable_value("C_TO_R_COMMAND");
        if (variable_value("TARGET_CC")[0] == '\0') {
            fprintf(stderr, "qmake: TARGET_CC is not configured for '%s'\n", target);
            return -1;
        }
        if (template[0] != '\0') {
            if (!expand_implicit_fields(template, source, target, command, sizeof(command))) {
                fprintf(stderr, "qmake: command template too long for '%s'\n", target);
                return -1;
            }
        } else {
            sprintf(command, "$(TARGET_CC) $(TARGET_CPPFLAGS) $(TARGET_CFLAGS) -c -o \"%s\" \"%s\"", target, source);
        }
    } else {
        const char *template = variable_value("ASM_TO_R_COMMAND");
        if (variable_value("TARGET_AS")[0] == '\0') {
            fprintf(stderr, "qmake: TARGET_AS is not configured for '%s'\n", target);
            return -1;
        }
        if (template[0] != '\0') {
            if (!expand_implicit_fields(template, source, target, command, sizeof(command))) {
                fprintf(stderr, "qmake: command template too long for '%s'\n", target);
                return -1;
            }
        } else {
            sprintf(command, "$(TARGET_AS) $(TARGET_ASFLAGS) \"%s\" \"%s\"", source, target);
        }
    }
    return run_command(command, target) ? 1 : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    implicit_source_exists
 * Description: Check whether an implicit rule could build the target, i.e. whether its .c (or for
 *              .r also .a) source exists.
 * Parameter:   const char *target                    object file name
 * Return:      int                                   1 if a source exists
 *-------------------------------------------------------------------------------------------------*/
static int implicit_source_exists(const char *target)
{
    const char *suffix = strrchr(target, '.');
    char source[MAX_NAME];
    size_t stem_length;
    long ignored_time;
    if (suffix == (const char *)0 ||
        (strcmp(suffix, ".o") != 0 && strcmp(suffix, ".r") != 0)) return 0;
    stem_length = (size_t)(suffix - target);
    if (stem_length + 3 >= sizeof(source)) return 0;
    memcpy(source, target, stem_length);
    source[stem_length] = '\0';
    strcat(source, ".c");
    if (qmake_file_info(source, &ignored_time)) return 1;
    if (strcmp(suffix, ".r") != 0) return 0;
    source[stem_length] = '\0';
    strcat(source, ".a");
    return qmake_file_info(source, &ignored_time);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    export_variables
 * Description: Pass the variables named in EXPORT, expanded in this directory, down to the
 *              SUBDIRS.
 * Parameter:   none
 * Return:      int                                   1 on success, 0 on error
 *-------------------------------------------------------------------------------------------------*/
static int export_variables(void)
{
    char names[MAX_COMMAND];
    char *cursor;
    if (variable_value("EXPORT")[0] == '\0') return 1;
    if (!expand_text(variable_value("EXPORT"), names, sizeof(names), 0)) {
        fprintf(stderr, "qmake: EXPORT expansion failed\n");
        return 0;
    }
    cursor = names;
    while (*cursor != '\0') {
        char *end;
        Variable *var;
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (*cursor == '\0') break;
        end = cursor;
        while (*end != '\0' && *end != ' ' && *end != '\t') ++end;
        if (*end != '\0') *end++ = '\0';
        if (!valid_name(cursor) || strlen(cursor) >= MAX_VAR_NAME) {
            fprintf(stderr, "qmake: invalid EXPORT name '%s'\n", cursor);
            return 0;
        }
        if (inherited_count >= MAX_VARS) {
            fprintf(stderr, "qmake: too many exported variables\n");
            return 0;
        }
        var = &inherited[inherited_count];
        memset(var, 0, sizeof(*var));
        strcpy(var->name, cursor);
        if (!expand_text(variable_value(cursor), var->value, sizeof(var->value), 0)) {
            fprintf(stderr, "qmake: cannot expand exported variable '%s'\n", cursor);
            return 0;
        }
        ++inherited_count;
        cursor = end;
    }
    return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    process_directory
 * Description: Process the current directory for the active configuration: load the description,
 *              check HOST_PLATFORM, recurse into SUBDIRS with the exported variables and finally
 *              build the requested or default target.
 * Parameter:   const char *requested_target          target name or NULL for the default
 *              int depth                             subdirectory nesting depth
 * Return:      int                                   1 on success or skip, 0 on error
 *-------------------------------------------------------------------------------------------------*/
static int process_directory(const char *requested_target, int depth)
{
    int saved_inherited;
    char target[MAX_NAME];
    char subdirs[MAX_COMMAND];
    char *cursor;
    Variable *subdir_var;
    long ignored_time;
    int has_target = requested_target != (const char *)0;
    if (depth >= MAX_DEPTH) {
        fprintf(stderr, "qmake: subdirectory nesting exceeds %d\n", MAX_DEPTH);
        return 0;
    }
    if (has_target) {
        if (strlen(requested_target) >= sizeof(target)) {
            fprintf(stderr, "qmake: target name too long\n");
            return 0;
        }
        strcpy(target, requested_target);
    }
    if (!load_project_description()) return 0;
    {
        const char *required_host = variable_value("HOST_PLATFORM");
        if (required_host[0] != '\0' && strcmp(required_host, host_platform()) != 0) {
            if (selected_section[0] != '\0') {
                fprintf(stderr,
                        "qmake: configuration '%s' requires host '%s' (current host: '%s')\n",
                        active_section, required_host, host_platform());
                return 0;
            }
            if (verbosity > 0)
                printf("qmake: skipping configuration '%s' (requires host %s; current host: %s)\n",
                       active_section, required_host, host_platform());
            return 1;
        }
    }
    {
        /* On Q9 the CPU decides too: a Q9/68k configuration must not run on Q9/ARM64. Other
           hosts keep comparing the platform only. */
        const char *required_arch = variable_value("HOST_ARCH");
        if (host_arch()[0] != '\0' && required_arch[0] != '\0' &&
            strcmp(required_arch, host_arch()) != 0) {
            if (selected_section[0] != '\0') {
                fprintf(stderr,
                        "qmake: configuration '%s' requires host CPU '%s' (current host CPU: '%s')\n",
                        active_section, required_arch, host_arch());
                return 0;
            }
            if (verbosity > 0)
                printf("qmake: skipping configuration '%s' (requires host CPU %s; current host CPU: %s)\n",
                       active_section, required_arch, host_arch());
            return 1;
        }
    }
    /* Help is local to the directory from which qmake was invoked.  Walking
       SUBDIRS for this target makes every nested project's help recipe print
       too, overwhelming the concise top-level overview. */
    subdir_var = has_target && strcmp(target, "help") == 0 ?
                 (Variable *)0 : find_variable("SUBDIRS");
    subdirs[0] = '\0';
    if (subdir_var != (Variable *)0 &&
        !expand_text(variable_value("SUBDIRS"), subdirs, sizeof(subdirs), 0)) {
        fprintf(stderr, "qmake: SUBDIRS expansion failed\n");
        return 0;
    }
    saved_inherited = inherited_count;
    if (subdirs[0] != '\0' && !export_variables()) {
        inherited_count = saved_inherited;
        return 0;
    }
    cursor = subdirs;
    while (*cursor != '\0') {
        char child[MAX_NAME];
        char *end;
        size_t length;
        int child_ok;
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (*cursor == '\0') break;
        end = cursor;
        while (*end != '\0' && *end != ' ' && *end != '\t') ++end;
        length = (size_t)(end - cursor);
        if (length >= sizeof(child) || length == 0 ||
            (length == 1 && cursor[0] == '.') ||
            (length == 2 && cursor[0] == '.' && cursor[1] == '.') ||
            memchr(cursor, '/', length) != (void *)0 ||
            memchr(cursor, '\\', length) != (void *)0) {
            fprintf(stderr, "qmake: SUBDIRS entries must be direct child directory names\n");
            inherited_count = saved_inherited;
            return 0;
        }
        memcpy(child, cursor, length);
        child[length] = '\0';
        cursor = end;
        if (verbosity > 0) printf("qmake: entering subdirectory '%s'\n", child);
        if (!qmake_change_directory(child)) {
            fprintf(stderr, "qmake: cannot enter subdirectory '%s'\n", child);
            inherited_count = saved_inherited;
            return 0;
        }
        child_ok = process_directory(has_target ? target : (const char *)0, depth + 1);
        if (!qmake_change_directory("..")) {
            fprintf(stderr, "qmake: cannot return from subdirectory '%s'\n", child);
            inherited_count = saved_inherited;
            return 0;
        }
        if (!child_ok) {
            inherited_count = saved_inherited;
            return 0;
        }
    }
    inherited_count = saved_inherited;
    if (!load_project_description()) return 0;
    if (!has_target) {
        if (rule_count == 0) {
            if (section_matched_target) return 1;
            if (depth > 0) return 1;
            fprintf(stderr, "qmake: no default target in configuration '%s'\n",
                    active_section);
            return 0;
        }
        {
            int i, selected = 0;
            for (i = 0; i < rule_count; ++i) {
                if (!rules[i].global_rule) {
                    selected = i;
                    break;
                }
            }
            strcpy(target, rules[selected].target);
        }
        section_matched_target = 1;
    }
    if (has_target) {
        if (find_rule(target) != (Rule *)0 || implicit_source_exists(target) ||
            qmake_file_info(target, &ignored_time)) section_matched_target = 1;
        else return 1;
    }
    return build(target);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Parse the options and run qmake. Explicit [global] targets run once; otherwise the
 *              target is built for the selected configuration (-P) or for every configuration of
 *              the project file.
 * Parameter:   int argc                              argument count
 *              char **argv                           argument vector
 * Return:      int                                   0 on success, 1 build failure, 2 usage error
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
    const char *target = (const char *)0;
    char global_default_target[MAX_NAME];
    int i, list_configs = 0, attempted = 0, succeeded = 1;
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-?") == 0 || strcmp(argv[i], "-h") == 0 ||
            strcmp(argv[i], "--help") == 0) {
            usage(argv[0]); return 0;
        } else if (strcmp(argv[i], "-n") == 0 || strcmp(argv[i], "--dry-run") == 0)
            dry_run = 1;
        else if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--file") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == '\0' ||
                strlen(argv[i + 1]) >= sizeof(project_file)) {
                fprintf(stderr, "qmake: %s requires a makefile path shorter than %lu characters\n",
                        argv[i], (unsigned long)sizeof(project_file));
                return 2;
            }
            strcpy(project_file, argv[++i]);
        }
        else if (strcmp(argv[i], "-C") == 0 || strcmp(argv[i], "--config-dir") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == '\0' ||
                strlen(argv[i + 1]) >= sizeof(config_dir_override)) {
                fprintf(stderr, "qmake: %s requires a config directory\n", argv[i]);
                return 2;
            }
            strcpy(config_dir_override, argv[++i]);
            config_dir_is_set = 1;
        }
        else if (strcmp(argv[i], "-P") == 0 || strcmp(argv[i], "--profile") == 0) {
            if (i + 1 >= argc || !valid_path_component(argv[i + 1]) ||
                strlen(argv[i + 1]) >= sizeof(selected_section)) {
                fprintf(stderr, "qmake: %s requires a valid configuration section\n", argv[i]);
                return 2;
            }
            strcpy(selected_section, argv[i + 1]);
            ++i;
        }
        else if (strcmp(argv[i], "--list-configs") == 0) list_configs = 1;
        else if (strcmp(argv[i], "--dump-config") == 0) dump_config = 1;
        else if (strcmp(argv[i], "--dump-rules") == 0) dump_rules = 1;
        else if (strcmp(argv[i], "-v") == 0) verbosity = 1;
        else if (strcmp(argv[i], "-vv") == 0) verbosity = 2;
        else if (strncmp(argv[i], "-D", 2) == 0) {
            char definition[MAX_LINE];
            char *equal;
            if (strlen(argv[i] + 2) >= sizeof(definition)) {
                fprintf(stderr, "qmake: definition too long\n"); return 2;
            }
            strcpy(definition, argv[i] + 2);
            equal = strchr(definition, '=');
            if (equal == (char *)0) {
                fprintf(stderr, "qmake: expected -DNAME=value\n"); return 2;
            }
            *equal++ = '\0';
            if (!set_override(definition, equal)) {
                fprintf(stderr, "qmake: invalid/too many command-line variables\n"); return 2;
            }
        }
        else if (argv[i][0] == '-') {
            fprintf(stderr, "qmake: unknown option '%s'\n", argv[i]);
            usage(argv[0]); return 2;
        } else if (target == (const char *)0) target = argv[i];
        else { fprintf(stderr, "qmake: only one target is supported in this version\n"); return 2; }
    }
    if (!discover_configurations()) return 1;
    if (selected_section[0] == '\0' && !expand_pattern_configurations()) return 1;
    if (list_configs) {
        for (i = 0; i < configuration_count; ++i)
            printf("%s\n", configuration_names[i]);
        return 0;
    }
    if (dump_config) {
        int order[MAX_VARS], j, k;
        if (selected_section[0] == '\0') {
            fprintf(stderr, "qmake: --dump-config needs -P configuration\n");
            return 2;
        }
        strcpy(active_section, selected_section);
        if (!load_project_description()) return 1;
        for (j = 0; j < variable_count; ++j) {
            for (k = j; k > 0 && strcmp(variables[order[k - 1]].name, variables[j].name) > 0; --k)
                order[k] = order[k - 1];
            order[k] = j;
        }
        for (j = 0; j < variable_count; ++j) {
            char expanded[MAX_COMMAND];
            if (!expand_text(variables[order[j]].value, expanded, sizeof(expanded), 0))
                strcpy(expanded, variables[order[j]].value);
            printf("%s = %s\n", variables[order[j]].name, expanded);
        }
        return 0;
    }
    if (dump_rules) {
        int j;
        if (selected_section[0] == '\0') {
            fprintf(stderr, "qmake: --dump-rules needs -P configuration\n");
            return 2;
        }
        strcpy(active_section, selected_section);
        if (!load_project_description()) return 1;
        if (project_pattern[0] != '\0') printf("# section [%s]\n", project_pattern);
        for (j = 0; j < rule_count; ++j) {
            char expanded[MAX_COMMAND];
            Rule *rule = &rules[j];   /* through a pointer: QCC cannot index rules[j].deps[d] */
            Recipe *recipe;
            int d;
            if (!expand_text(rule->target, expanded, sizeof(expanded), 0))
                strcpy(expanded, rule->target);
            printf("%s:", expanded);
            for (d = 0; d < rule->dep_count; ++d) {
                if (!expand_text(rule->deps[d], expanded, sizeof(expanded), 0))
                    strcpy(expanded, rule->deps[d]);
                printf(" %s", expanded);
            }
            printf("\n");
            for (recipe = rule->recipes; recipe != (Recipe *)0; recipe = recipe->next) {
                if (!expand_text(recipe->command, expanded, sizeof(expanded), 0))
                    strcpy(expanded, recipe->command);
                printf("\t%s\n", expanded);
            }
        }
        return 0;
    }
    /* Explicit [global] targets (especially the default help target) run once,
       not once for every selected toolchain section. Section targets still fan out. */
    if (selected_section[0] == '\0') {
        Rule *global_rule;
        active_section[0] = '\0';
        strcpy(active_section, "global");
        if (!load_project_description()) return 1;
        if (target == (const char *)0) {
            for (i = 0; i < rule_count; ++i) {
                if (rules[i].explicit_global_rule) {
                    strcpy(global_default_target, rules[i].target);
                    target = global_default_target;
                    break;
                }
            }
        }
        global_rule = target == (const char *)0 ? (Rule *)0 : find_rule(target);
        if (global_rule != (Rule *)0 && global_rule->explicit_global_rule) {
            section_matched_target = 0;
            if (!process_directory(target, 0)) return 1;
            return section_matched_target ? 0 : 1;
        }
    }
    if (selected_section[0] != '\0') {
        int found = 0;
        for (i = 0; i < configuration_count; ++i)
            if (strcmp(configuration_names[i], selected_section) == 0) found = 1;
        /* A [target: ...] section may cover the name; process_directory() then reports a
           configuration that defines no target. */
        if (!found && !project_has_patterns) {
            fprintf(stderr, "qmake: unknown configuration '%s'\n", selected_section);
            return 2;
        }
        active_section[0] = '\0';
        strcpy(active_section, selected_section);
        section_matched_target = 0;
        if (!process_directory(target, 0)) return 1;
        if (!section_matched_target) {
            fprintf(stderr, "qmake: target '%s' is not defined in configuration '%s'\n",
                    target == (const char *)0 ? "(default)" : target, active_section);
            return 1;
        }
        return 0;
    }
    for (i = 0; i < configuration_count; ++i) {
        if (configuration_count > 1 && strcmp(configuration_names[i], "global") == 0)
            continue;
        strcpy(active_section, configuration_names[i]);
        section_matched_target = 0;
        if (!process_directory(target, 0)) succeeded = 0;
        else if (section_matched_target) ++attempted;
    }
    if (!succeeded) return 1;
    if (attempted == 0) {
        fprintf(stderr, "qmake: target '%s' is not defined by any configuration\n",
                target == (const char *)0 ? "(default)" : target);
        return 1;
    }
    return 0;
}
