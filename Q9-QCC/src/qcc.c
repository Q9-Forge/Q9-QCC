/*-------------------------------------------------------------------------------------------------
 * File:        qcc.c
 *
 * Description: Compiler driver. Runs the preprocessor, the C frontend, the backend, the optional
 *              optimizer, the assembler and the linker as one configurable pipeline, either on a
 *              development host or natively on Q9.
 * Owner:       afoe / cla
 * Version:     0.40
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-11| 0.01| Initial version: portable driver skeleton, dry-run pipeline, config file   | afoe
 * 26-09-11| 0.05| Run qcpp/qcir, backend, optimizer, assembler and linker stages             | afoe
 * 26-09-12| 0.06| Native target tool names, include path and temporary directory handling   | afoe
 * 26-09-27| 0.07| Native build launches every stage directly instead of through system()   | afoe
 * 26-10-03| 0.08| Host SDK configuration path for macOS, Linux and Windows                   | afoe
 * 26-10-13| 0.09| Option -g for source line information                                      | afoe
 * 26-11-11| 0.10| Standalone modules (driver, file manager) link without startup module      | afoe
 * 26-11-25| 0.20| Normalized source header                                                   | afoe
 * 26-11-29| 0.30| Header layout as in all files, comments and messages in English, one      | cla
 *         |     | native-build switch, neutral target names                                |
 * 26-12-02| 0.31| Library path Q9-QCLIB/68k (moved from Q9-BACKEND-68K/q9-qclib)           | cla
 * 26-12-04| 0.32| Native Q9-ARM64 stages (qirarm64/qrarm64/qlarm64 arguments), child       | ada
 *         |     | environment renamed (stdlib.h defines _environ), bridge file copy        |
 * 26-12-04| 0.33| After a qcir error, preprocess once more with #line markers and run qcir  | ada
 *         |     | again, so its messages name the source file and line; the first run's   |
 *         |     | messages are discarded (host, Q9 ARM64). Successful runs are unchanged.  |
 * 26-12-04| 0.34| Without -o the module is output.mod next to the C file (before: the     | ada
 *         |     | tmpdir on the host, the current directory on Q9); -o=FILE as -o FILE    |
 * 26-12-05| 0.35| Configuration key datamodel; with datamodel=LP64 qcc puts #defmodel LP64 | cla
 *         |     | in front of the preprocessed source                                      |
 * 26-12-06| 0.36| --regabi passes -regabi to qir68k (68k register convention, step 2 of    | ada
 *         |     | docs/PLAN_REGISTER_ABI.md); without it the backend call is unchanged     |
 * 26-12-06| 0.37| --regabi removed: the register convention is the only 68k mode of qir68k | cla
 *         |     | (step 8 of docs/PLAN_REGISTER_ABI.md)                                    |
 * 26-12-07| 0.38| -ansi and -std=c89/c90/c99 are passed to qcpp (__STDC_VERSION__)         | ada
 * 26-12-13| 0.39| On Q9 the temporary directory is build/qcc_tmp: '-' ends a name on RBF  | cla
 *         |     | (Q$PrsNam), so build/qcc-tmp/input.i became the file build/qcc on 68k  |
 * 26-12-17| 0.40| --cpu/-mcpu= for the 68k: -cpu=<cpu> to qir68k and -m<n> to qr68k      | cla
 *         |     | (68000 default, 68010 ... 68060, cpu32; from 68020 on long calls)        |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

/* QCC_NATIVE selects the build that runs on Q9 itself. qcc_q9.c defines _Q9OS before including
 * this file; the Q9 preprocessor qcpp predefines it as well. */
#if defined(_Q9OS)
#define QCC_NATIVE 1
#endif

#if !defined(QCC_NATIVE)
#if defined(_WIN32) || defined(_WIN64)
#include <process.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#include <errno.h>
#endif
/*-------------------------------------------------------------------------------------------------
 * Function:    q9_host_exec
 * Description: Run a host program with an explicit argument vector and wait for it.
 * Parameter:   const char *module                    program name, searched in PATH
 *              char **args                           NULL-terminated argument vector
 * Return:      int                                   exit status, -1 if it could not be started
 *-------------------------------------------------------------------------------------------------*/
static int q9_host_exec(const char *module, char **args)
{
#if defined(_WIN32) || defined(_WIN64)
    return (int)_spawnvp(_P_WAIT, module, (const char * const *)args);
#else
    pid_t child, waited;
    int status;
    child = fork();
    if (child < 0) return -1;
    if (child == 0) { execvp(module, args); _exit(127); }
    do { waited = waitpid(child, &status, 0); } while (waited < 0 && errno == EINTR);
    if (waited < 0 || !WIFEXITED(status)) return -1;
    return WEXITSTATUS(status);
#endif
}
#endif


#define QCC_VERSION "0.2.0-dev"
#if defined(_WIN32) || defined(_WIN64)
/* Windows paths run up to 260 characters (MAX_PATH); the command line that
 * chains them needs a correspondingly larger buffer. */
#define TEXT 260
#define COMMAND_SIZE 2048
#else
#define TEXT 128
#define COMMAND_SIZE 512
#endif

/* Error locations. Normal runs preprocess without #line markers: with them the IR grows many
 * times over and the objects change. After a qcir error the driver preprocesses once more with
 * markers into QCC_LINES_INPUT and runs qcir again, so that its messages name the source file and
 * line. The first run's messages only name the preprocessor output; they are discarded where the
 * driver can redirect standard error (host, Q9 ARM64), through QCC_DISCARD_FILE on Q9. */
#define QCC_LINES_INPUT "input_lines.i"
/* Name of the linked module without -o; it is written next to the C file. */
#define QCC_DEFAULT_MODULE "output.mod"
#define QCC_DISCARD_FILE "qcir_first.err"
#if !defined(QCC_NATIVE) || defined(QCC_NATIVE_ARM64)
#define QCC_SYNTAX_RETRY 1
#endif
#if defined(_WIN32) || defined(_WIN64)
#define QCC_DISCARD_STDERR " 2>NUL"
#else
#define QCC_DISCARD_STDERR " 2>/dev/null"
#endif

/* Host and Q9 use different command names for the small file operations
 * needed by the pipeline.  Keep this translation at the driver boundary so
 * the compiler stages themselves remain platform-neutral.  The Q9 makdir
 * command has no "-e" option; "-p" has the same meaning as on the host. */
#if defined(QCC_NATIVE)
#define QCC_MKDIR "makdir -p"
#define QCC_COPY  "copy"
#define QCC_REMOVE "del"
#else
#define QCC_MKDIR "mkdir -p"
#define QCC_COPY  "cp"
#define QCC_REMOVE "rm -f"
#endif

static char target[TEXT] = "Q9-68K";
static char frontend[TEXT] = "c";
static char cpu[TEXT] = "68000";
/* 68k: options for qir68k (-cpu=<cpu>) and qr68k (-m<n>) from --cpu; both empty for the 68000,
   so the default pipeline stays exactly as before (set by m68k_cpu_options()). */
static char m68k_backend_opt[TEXT] = "";
static char m68k_asm_opt[TEXT] = "";
static char optimizer[TEXT] = "qo68k";
static char backend[TEXT] = "qir68k";
static char assembler[TEXT] = "qr68k";
static char linker[TEXT] = "ql68k";
static char startup[TEXT] = "q9_start.r";
static char libraries[TEXT] = "qclib.l";
/* Data model of the target: empty = ILP32 (68k, x86), "LP64" for ARM64. Passed to qcir as the
   directive "#defmodel <model>" in front of the preprocessed source. */
static char datamodel[TEXT] = "";
#if defined(QCC_NATIVE)
static char qcpp[TEXT] = "qcpp";
static char qcir[TEXT] = "qcir";
#else
static char qcpp[TEXT] = "../Q9-FRONTEND-C/q9-qcpp/build/qcpp";
static char qcir[TEXT] = "../Q9-FRONTEND-C/q9-qcir/build/qcir";
#endif
static int dry_run;
static int print_config;
static int emit_ir;
static int source_debug;
static int preprocess_only;
static int assembly_only;
static int object_only;

#if !defined(QCC_NATIVE)
/*-------------------------------------------------------------------------------------------------
 * Function:    q9_system
 * Description: Execute one pipeline command through the host shell. On Windows the three file
 *              operations used by the driver (mkdir -p, cp, rm -f) are translated to cmd.exe
 *              syntax, because cmd.exe knows none of them and reads "/x" as a switch. The native
 *              build never uses this function; it launches every tool directly.
 * Parameter:   const char *command                   shell command line
 * Return:      int                                   command status returned by the runtime
 *-------------------------------------------------------------------------------------------------*/
static int q9_system(const char *command)
{
#if defined(_WIN32) || defined(_WIN64)
	char win[COMMAND_SIZE];
	char out[2 * COMMAND_SIZE + 64];
	char *p;
	if (strlen(command) >= COMMAND_SIZE - 32) return system(command);
	if (strncmp(command, "mkdir -p ", 9) != 0 && strncmp(command, "cp ", 3) != 0 &&
	    strncmp(command, "rm -f ", 6) != 0)
		return system(command);
	strcpy(win, command);
	for (p = win; *p != '\0'; ++p) if (*p == '/') *p = '\\';
	if (strncmp(win, "mkdir -p ", 9) == 0)
		sprintf(out, "if not exist \"%s\" mkdir \"%s\"", win + 9, win + 9);
	else if (strncmp(win, "cp ", 3) == 0)
		sprintf(out, "copy /Y %s >nul", win + 3);
	else
		sprintf(out, "del /Q %s 2>nul", win + 6);
	return system(out);
#else
	return system(command);
#endif
}
#endif
#if defined(QCC_NATIVE)
/*-------------------------------------------------------------------------------------------------
 * Native process interface
 *
 * The process bridge (qcc_native_bridge_q9.c) provides the two launch functions. Only these
 * declarations are needed here; including the system headers would pull in definitions that
 * the Q9 include directory does not provide.
 *-------------------------------------------------------------------------------------------------*/
#ifndef QCC_NATIVE_BRIDGE
extern int q9_exec_module(const char *module, char **argv, char **environment);
extern int q9_exec_module_stdout(const char *module, char **argv,
			     char **environment, const char *path);
#endif
static char *q9_child_path_env[2];
static char q9_child_path[] = "PATH=/dd/CMDS_QCC";
static char **q9_child_environ;

/* The native driver currently supplies only PATH to child modules.  Until
 * environment import is implemented, its configuration and SDK locations
 * come from /dd/SYS and the documented Q9 defaults.  Avoid qclib's getenv
 * placeholder (which always reports "not found") in the Q9 executable. */
#define qcc_getenv(name) 0

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_argv
 * Description: Execute one Q9 module with an explicit argument vector.
 * Parameter:   const char *module                    module name
 *              char **argv                           NULL-terminated argument vector
 * Return:      int                                   child exit status, negative on launch error
 *-------------------------------------------------------------------------------------------------*/
static int q9_exec_argv(const char *module, char **argv)
{
	return q9_exec_module(module, argv, q9_child_environ);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_stdout
 * Description: Run a child with its standard output connected to a file. qcir has no "-o"
 *              option and always writes to standard output, so its output path is redirected
 *              before the child is started; the child inherits the redirected path 1.
 * Parameter:   const char *module                    module name
 *              char **argv                           NULL-terminated argument vector
 *              const char *path                      file that receives standard output
 * Return:      int                                   child exit status, negative on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_exec_stdout(const char *module, char **argv, const char *path)
{
	return q9_exec_module_stdout(module, argv, q9_child_environ, path);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_remove_files
 * Description: Remove up to five temporary files with the del command. NULL entries are
 *              skipped, so the file of a stage that did not run (for example output.opt.s68k
 *              without optimizer) is never passed to del and cannot make it fail.
 * Parameter:   int quiet                             1: no message for a missing file (del -q)
 *              const char *f1 .. f5                  file names or NULL
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void q9_remove_files(int quiet, const char *f1, const char *f2, const char *f3, const char *f4, const char *f5)
{
	char *del_argv[8];
	const char *files[5];
	int i;
	int n;
	files[0] = f1; files[1] = f2; files[2] = f3; files[3] = f4; files[4] = f5;
	del_argv[0] = "del";
	n = 1;
	if (quiet != 0) del_argv[n++] = "-q";
	for (i = 0; i < 5; i++) {
		if (files[i] != NULL)
			del_argv[n++] = (char *)files[i];
	}
	del_argv[n] = NULL;
	if (n > 1 + quiet)
		q9_exec_argv("del", del_argv);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_copy_file
 * Description: Copy a file by launching the copy command directly. Going through system() fails
 *              to open otherwise readable object files from the driver's process context.
 * Parameter:   const char *source                    source file
 *              const char *destination               destination file
 * Return:      int                                   copy exit status
 *-------------------------------------------------------------------------------------------------*/
static int q9_copy_file(const char *source, const char *destination)
{
#if defined(QCC_NATIVE_FILE_COPY)
	return q9_native_copy(source, destination);
#else
	char *copy_argv[4];
	copy_argv[0] = "copy";
	copy_argv[1] = (char *)source;
	copy_argv[2] = (char *)destination;
	copy_argv[3] = NULL;
	return q9_exec_argv("copy", copy_argv);
#endif
}
#else
/*-------------------------------------------------------------------------------------------------
 * Function:    qcc_getenv
 * Description: Look up an environment variable through the host C runtime.
 * Parameter:   const char *name                      variable name
 * Return:      char *                                value or NULL
 *-------------------------------------------------------------------------------------------------*/
static char *qcc_getenv(const char *name)
{
	return getenv(name);
}
#endif
static int keep_files;
static int large_data;
/* A Q9 module needs stack space even for a small C program. 8K is the
 * default; --stack can override it for larger tools. */
static char stack_size[TEXT] = "8K";
#if defined(QCC_NATIVE)
/* A valid Q9 file name: on RBF volumes '-' ends a name (Q$PrsNam). */
static char tmpdir[TEXT] = "build/qcc_tmp";
#else
static char tmpdir[TEXT] = "build/qcc-tmp";
#endif
static char output[TEXT] = "";
static int tmpdir_set;
static char config_section[TEXT] = "global";
/* Set during the early option scan so [global] cannot overwrite an explicit
 * --target before its matching [target.NAME] section is loaded. */
static int target_requested;

/*-------------------------------------------------------------------------------------------------
 * Function:    fwd_slashes
 * Description: Convert backslashes to forward slashes. Windows accepts "/" in every path, but
 *              the pipeline stages derive names from the path text and only know "/" as
 *              separator. No-op on other hosts.
 * Parameter:   char *s                               path text, changed in place
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void fwd_slashes(char *s)
{
#if defined(_WIN32) || defined(_WIN64)
	for (; *s != '\0'; ++s) if (*s == '\\') *s = '/';
#else
	(void)s;
#endif
}

/*-------------------------------------------------------------------------------------------------
 * Function:    copy_text
 * Description: Copy bounded configuration text and always terminate it.
 * Parameter:   char *dst                             destination buffer of TEXT bytes
 *              const char *src                       source string
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void copy_text(char *dst, const char *src) { strncpy(dst, src, TEXT - 1); dst[TEXT - 1] = '\0'; }

/*-------------------------------------------------------------------------------------------------
 * Function:    default_module_path
 * Description: Path of the linked module without -o: QCC_DEFAULT_MODULE in the directory of the
 *              C file (the current directory when the file name has no directory part).
 * Parameter:   const char *input                     C source path
 *              char *out                             result, TEXT bytes
 * Return:      int                                   0, or -1 when the path is too long
 *-------------------------------------------------------------------------------------------------*/
static int default_module_path(const char *input, char *out)
{
	int i;
	int dir_len = -1;
	for (i = 0; input[i] != '\0'; i++)
		if (input[i] == '/' || input[i] == '\\') dir_len = i;
	if (dir_len + 1 + (int)strlen(QCC_DEFAULT_MODULE) >= TEXT) return -1;
	for (i = 0; i <= dir_len; i++) out[i] = input[i];
	strcpy(out + dir_len + 1, QCC_DEFAULT_MODULE);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    is_standalone_module
 * Description: Check whether the generated IR defines a standalone module (device driver or
 *              file manager) that has its own root psect and must not be linked with the
 *              application startup module q9_start.r.
 * Parameter:   const char *dir                       temporary directory containing output.ir
 * Return:      int                                   1 for DRIVER or MANAGER, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int is_standalone_module(const char *dir)
{
	char path[TEXT * 2];
	FILE *fp;
	char line[256];
	sprintf(path, "%s/output.ir", dir);
	fp = fopen(path, "r");
	if (!fp) return 0;
	while (fgets(line, sizeof(line), fp)) {
		if (strncmp(line, "MODHEADER", 9) == 0) {
			if (strstr(line, "type=DRIVER") || strstr(line, "type=driver") ||
			    strstr(line, "type=MANAGER") || strstr(line, "type=manager")) {
				fclose(fp);
				return 1;
			}
			break;
		}
		if (line[0] != ';' && line[0] != '#' && line[0] != '\n' && line[0] != '\r')
			break;
	}
	fclose(fp);
	return 0;
}
/*-------------------------------------------------------------------------------------------------
 * Function:    usage
 * Description: Print the command-line usage.
 * Parameter:   const char *name                      program name
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
/*-------------------------------------------------------------------------------------------------
 * Function:    m68k_cpu_options
 * Description: Check the CPU type of a 68k target and set the options for qir68k and qr68k: none
 *              for the 68000, else -cpu=<cpu> and -m<n> (from the 68020 on and for CPU32 calls to
 *              other files become bsr.l, see q9-qir68k/README.md).
 * Parameter:   none
 * Return:      int                                   0 = ok, 2 = unknown CPU type
 *-------------------------------------------------------------------------------------------------*/
static int m68k_cpu_options(void)
{
	int level;

	m68k_backend_opt[0] = '\0';
	m68k_asm_opt[0] = '\0';
	if (strcmp(target, "Q9-ARM64") == 0) return 0;
	level = -1;
	if (strcmp(cpu, "68000") == 0) level = 0;
	if (strcmp(cpu, "68010") == 0) level = 1;
	if (strcmp(cpu, "68020") == 0) level = 2;
	if (strcmp(cpu, "cpu32") == 0 || strcmp(cpu, "CPU32") == 0) level = 2;
	if (strcmp(cpu, "68030") == 0) level = 3;
	if (strcmp(cpu, "68040") == 0) level = 4;
	if (strcmp(cpu, "68060") == 0) level = 6;
	if (level < 0) {
		fprintf(stderr, "qcc: unknown 68k CPU type %s (68000, 68010, 68020, 68030, 68040, 68060, cpu32)\n", cpu);
		return 2;
	}
	if (level == 0) return 0;
	sprintf(m68k_backend_opt, "-cpu=%s", cpu);
	sprintf(m68k_asm_opt, "-m%d", level);
	return 0;
}

static void usage(const char *name)
{
	printf("Usage: %s [options] input...\n", name);
	printf("  --target NAME    target profile\n  --frontend NAME  frontend (default: c)\n");
	printf("  --cpu TYPE       pass the CPU type to the matching tools\n");
	printf("  -mcpu=TYPE       alias for --cpu TYPE (e.g. cortex-a72, apple-silicon)\n");
	printf("                   68k: 68000 (default), 68010, 68020, 68030, 68040, 68060, cpu32\n");
	printf("  --dry-run        show the pipeline only\n  --print-config   show the configuration\n");
	printf("  --emit-ir        stop after Q9 stack IR\n  --tmpdir DIR     intermediate directory\n");
	printf("  -g               emit source line information\n");
	printf("  --keep           keep intermediate files\n");
	printf("  -o FILE, -o=FILE output file (module default: output.mod next to the C file)\n");
	printf("  --stack SIZE     module stack size (default: 8K), e.g. 512K\n");
	printf("  --largedata      large data model for big programs\n");
	printf("  -ansi, -std=c89  set __STDC__ in the preprocessor\n");
	printf("  -std=c99         also set __STDC_VERSION__ to 199901L\n");
	printf("  -E               preprocess only\n  -S               generate assembly only\n  -c               generate object file only\n");
	printf("  --no-optimizer   skip the optimizer\n");
	printf("  -?, -h, --help, --version\n");
}
/*-------------------------------------------------------------------------------------------------
 * Function:    config_space
 * Description: Identify whitespace accepted around configuration syntax.
 * Parameter:   char c                                character to inspect
 * Return:      int                                   non-zero for space, tab, CR or LF
 *-------------------------------------------------------------------------------------------------*/
static int config_space(char c)
{
	return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
/*-------------------------------------------------------------------------------------------------
 * Function:    config_line
 * Description: Parse one configuration line. "[name]" selects a section; "key = value" lines
 *              apply in [global] and in the [target.NAME] section of the active target.
 * Parameter:   char *line                            mutable configuration line
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void config_line(char *line)
{
	char key[TEXT], value[TEXT], section[TEXT];
	char *p;
	int n;

	p = line;
	while (config_space(*p)) ++p;
	if (*p == '\0' || *p == '#' || *p == ';') return;
	if (*p == '[') {
		++p;
		n = 0;
		while (*p != '\0' && *p != ']' && n < TEXT - 1)
			section[n++] = *p++;
		if (*p != ']') return;
		section[n] = '\0';
		copy_text(config_section, section);
		return;
	}

	n = 0;
	while (*p != '\0' && *p != '=' && !config_space(*p) && n < TEXT - 1)
		key[n++] = *p++;
	key[n] = '\0';
	while (config_space(*p)) ++p;
	if (*p != '=') return;
	++p;
	while (config_space(*p)) ++p;
	n = 0;
	while (*p != '\0' && !config_space(*p) && *p != '#' && n < TEXT - 1)
		value[n++] = *p++;
	value[n] = '\0';
	if (key[0] == '\0' || value[0] == '\0') return;
	if (strcmp(config_section, "global") != 0) {
		char target_section[TEXT + 8];
		sprintf(target_section, "target.%s", target);
		if (strcmp(config_section, target_section) != 0) return;
	}
	if (strcmp(key, "target") == 0) {
		if (!target_requested) copy_text(target, value);
	}
	else if (strcmp(key, "frontend") == 0) copy_text(frontend, value);
	else if (strcmp(key, "cpu") == 0) copy_text(cpu, value);
	else if (strcmp(key, "backend") == 0) copy_text(backend, value);
	else if (strcmp(key, "optimizer") == 0) {
		if (strcmp(value, "none") == 0) optimizer[0] = '\0';
		else copy_text(optimizer, value);
	}
	else if (strcmp(key, "assembler") == 0) copy_text(assembler, value);
	else if (strcmp(key, "linker") == 0) copy_text(linker, value);
	else if (strcmp(key, "startup") == 0) copy_text(startup, value);
	else if (strcmp(key, "libraries") == 0) copy_text(libraries, value);
	else if (strcmp(key, "datamodel") == 0) copy_text(datamodel, value);
	else if (strcmp(key, "qcpp") == 0) copy_text(qcpp, value);
	else if (strcmp(key, "qcir") == 0) copy_text(qcir, value);
}
/*-------------------------------------------------------------------------------------------------
 * Function:    load_config
 * Description: Load the first available configuration file. Search order: $QCC_CONFIG, the
 *              current source tree, the installed host SDK ($Q9SDK/<host>/SYS/qcc.conf), the
 *              parent source tree and finally /dd/SYS/qcc.conf on Q9.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void load_config(void)
{
	FILE *f; char line[256];
	char config_path[512];
	const char *config_env;
	const char *sdk_env;
	const char *host_dir;
	f = NULL;
	config_env = qcc_getenv("QCC_CONFIG");
	if (config_env != NULL && config_env[0] != '\0')
		f = fopen(config_env, "r");
	/* A configuration checked into the current source tree must win over an
	 * installed SDK selected through Q9SDK.  This makes target profiles under
	 * active development reproducible without changing the caller's
	 * environment. */
	if (f == NULL) f = fopen("config/qcc.conf", "r");
	if (f == NULL) f = fopen("Q9-QCC/config/qcc.conf", "r");
	if (f == NULL) {
		sdk_env = qcc_getenv("Q9SDK");
#if defined(__APPLE__) && (defined(__arm64__) || defined(__aarch64__))
		host_dir = "macOS/ARM64";
#elif defined(__APPLE__) && defined(__x86_64__)
		host_dir = "macOS/x86_64";
#elif defined(__linux__)
		host_dir = "Linux";
#elif defined(_WIN32) || defined(_WIN64)
		host_dir = "Windows";
#else
		host_dir = NULL;
#endif
		/* The SDK layout matches qmake: macOS uses an architecture
		 * subdirectory (macOS/ARM64/SYS, macOS/x86_64/SYS); Linux and
		 * Windows are flat (Linux/SYS, Windows/SYS). Without this lookup an
		 * installed qcc started outside its source tree would always fall
		 * back to the built-in relative development paths. */
		if (sdk_env != NULL && sdk_env[0] != '\0' && host_dir != NULL &&
		    strlen(sdk_env) + sizeof("//SYS/qcc.conf") + strlen(host_dir) <= sizeof(config_path)) {
			sprintf(config_path, "%s/%s/SYS/qcc.conf", sdk_env, host_dir);
			f = fopen(config_path, "r");
		}
	}
	/* Source-tree invocation from Q9-QCC/Q9-QCC: the shared configuration
	 * lives one directory above the driver source and its relative tool paths
	 * are deliberately based on this working directory. */
	if (f == NULL) f = fopen("../Q9-QCC/config/qcc.conf", "r");
	if (f == NULL) f = fopen("/dd/SYS/qcc.conf", "r");
	if (f == NULL) return;
	while (fgets(line, 256, f) != NULL) config_line(line);
	fclose(f);
}
/*-------------------------------------------------------------------------------------------------
 * Function:    resolve_tmpdir
 * Description: Select the temporary directory: --tmpdir wins, otherwise $TMP/qcc or $TEMP/qcc,
 *              otherwise the built-in default.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void resolve_tmpdir(void)
{
	const char *base;
	if (tmpdir_set) return;
	base = qcc_getenv("TMP");
	if (base == NULL || base[0] == '\0') base = qcc_getenv("TEMP");
	if (base != NULL && base[0] != '\0') {
		sprintf(tmpdir, "%s/qcc", base);
		fwd_slashes(tmpdir);
	}
}
/*-------------------------------------------------------------------------------------------------
 * Function:    prepend_datamodel
 * Description: Put the directive "#defmodel <model>" in front of the preprocessed source, so that
 *              qcir translates for the data model of the target. Does nothing for the default
 *              data model (ILP32). The line ends with a newline: without line markers the line
 *              numbers of the preprocessed file do not match the source anyway, and with them
 *              (-lines) the first marker sets the numbering again.
 * Parameter:   const char *path                      preprocessed file, rewritten in place
 * Return:      int                                   0 on success, 4 on an I/O error
 *-------------------------------------------------------------------------------------------------*/
static int prepend_datamodel(const char *path)
{
	FILE *fp;
	char *text;
	int32_t size;
	if (datamodel[0] == '\0') return 0;
	fp = fopen(path, "rb");
	if (fp == NULL) { fprintf(stderr, "qcc: cannot read %s\n", path); return 4; }
	fseek(fp, 0, SEEK_END);
	size = (int32_t)ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (size < 0) { fclose(fp); fprintf(stderr, "qcc: cannot read %s\n", path); return 4; }
	text = (char *)malloc((size_t)size + 1);
	if (text == NULL) { fclose(fp); fprintf(stderr, "qcc: out of memory\n"); return 4; }
	if (size > 0 && fread(text, 1, (size_t)size, fp) != (size_t)size) {
		fclose(fp); free(text); fprintf(stderr, "qcc: cannot read %s\n", path); return 4;
	}
	fclose(fp);
	fp = fopen(path, "wb");
	if (fp == NULL) { free(text); fprintf(stderr, "qcc: cannot write %s\n", path); return 4; }
	fprintf(fp, "#defmodel %s\n", datamodel);
	if (size > 0) fwrite(text, 1, (size_t)size, fp);
	fclose(fp);
	free(text);
	return 0;
}
/*-------------------------------------------------------------------------------------------------
 * Function:    show_config
 * Description: Print the effective driver configuration.
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
static void show_config(void)
{
	printf("target=%s\nfrontend=%s\ncpu=%s\nbackend=%s\noptimizer=%s\n", target, frontend, cpu, backend, optimizer);
	printf("assembler=%s\nlinker=%s\nstartup=%s\nlibraries=%s\nqcpp=%s\nqcir=%s\n", assembler, linker, startup, libraries, qcpp, qcir);
	if (datamodel[0] != '\0') printf("datamodel=%s\n", datamodel);
}
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Parse the options and execute the configured compiler pipeline:
 *              qcpp -> qcir -> backend -> optimizer -> assembler -> linker.
 *              -E, --emit-ir, -S and -c stop after the corresponding stage.
 * Parameter:   int argc                              argument count
 *              char **argv                           argument vector
 * Return:      int                                   0 on success, 2 usage error, 3 unsupported
 *                                                    input, 4 stage failure
 *-------------------------------------------------------------------------------------------------*/
int main(int argc, char **argv)
{
	int i, inputs = 0;
    char *cpp_options[64];
    int cpp_count = 0;
	#if defined(QCC_NATIVE)
	q9_child_path_env[0] = q9_child_path;
	q9_child_path_env[1] = NULL;
	q9_child_environ = q9_child_path_env;
	#endif
	/* Select the target before reading configuration: the target block is
	 * applied while the file is parsed.  The normal option loop below still
	 * validates all command-line options. */
	for (i = 1; i + 1 < argc; ++i) {
		if (strcmp(argv[i], "--target") == 0) {
			copy_text(target, argv[i + 1]);
			target_requested = 1;
			break;
		}
	}
	load_config();
	/*--- option parsing ---------------------------------------------------------------------*/
	for (i = 1; i < argc; ++i) {
        if (strncmp(argv[i], "-I", 2) == 0 || strncmp(argv[i], "-D", 2) == 0 || strncmp(argv[i], "-U", 2) == 0) {
            if (cpp_count >= 62) { fprintf(stderr, "qcc: too many preprocessor options\n"); return 2; }
            cpp_options[cpp_count++] = argv[i];
            if (argv[i][2] == 0) {
                if (i + 1 >= argc) { fprintf(stderr, "qcc: preprocessor option needs a value\n"); return 2; }
                cpp_options[cpp_count++] = argv[++i];
            }
            continue;
        }
        /* Language level: qcpp sets __STDC__ and, with c99, __STDC_VERSION__. */
        if (strcmp(argv[i], "-ansi") == 0 || strcmp(argv[i], "-std=c89") == 0 ||
            strcmp(argv[i], "-std=c90") == 0 || strcmp(argv[i], "-std=c99") == 0) {
            if (cpp_count >= 62) { fprintf(stderr, "qcc: too many preprocessor options\n"); return 2; }
            cpp_options[cpp_count++] = argv[i];
            continue;
        }
		if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "-?") == 0) { usage(argv[0]); return 0; }
		if (strcmp(argv[i], "--version") == 0) { printf("qcc %s\n", QCC_VERSION); return 0; }
		if (strcmp(argv[i], "--dry-run") == 0) { dry_run = 1; continue; }
		if (strcmp(argv[i], "--emit-ir") == 0) { emit_ir = 1; continue; }
		if (strcmp(argv[i], "-g") == 0) { source_debug = 1; continue; }
		if (strcmp(argv[i], "-E") == 0) { preprocess_only = 1; continue; }
		if (strcmp(argv[i], "-S") == 0) { assembly_only = 1; continue; }
		if (strcmp(argv[i], "-c") == 0) { object_only = 1; continue; }
		if (strcmp(argv[i], "--no-optimizer") == 0) { optimizer[0] = '\0'; continue; }
		if (strcmp(argv[i], "--keep") == 0) { keep_files = 1; continue; }
		/* qir68k warns when global data grows too large for 16-bit offsets
		 * and suggests -largedata. The switch is never automatic: it changes
		 * the code generation model (an extra indirection table per module),
		 * so it is applied only on request. */
		if (strcmp(argv[i], "--largedata") == 0) { large_data = 1; continue; }
		if (strcmp(argv[i], "--stack") == 0) {
			if (i + 1 >= argc) { fprintf(stderr, "qcc: --stack needs a size\n"); return 2; }
			copy_text(stack_size, argv[++i]);
			continue;
		}
		if (strcmp(argv[i], "--print-config") == 0) { print_config = 1; continue; }
		if (strcmp(argv[i], "--tmpdir") == 0 || strcmp(argv[i], "-o") == 0) {
			if (i + 1 >= argc) { fprintf(stderr, "qcc: option needs a value\n"); return 2; }
			if (strcmp(argv[i], "--tmpdir") == 0) { copy_text(tmpdir, argv[++i]); fwd_slashes(tmpdir); tmpdir_set = 1; }
			else { copy_text(output, argv[++i]); fwd_slashes(output); }
			continue;
		}
		if (strncmp(argv[i], "-o=", 3) == 0) { copy_text(output, argv[i] + 3); fwd_slashes(output); continue; }
		if (strncmp(argv[i], "-mcpu=", 6) == 0) {
			copy_text(cpu, argv[i] + 6);
			continue;
		}
		if (strcmp(argv[i], "--target") == 0 || strcmp(argv[i], "--frontend") == 0 || strcmp(argv[i], "--cpu") == 0) {
			if (i + 1 >= argc) { fprintf(stderr, "qcc: option needs a value\n"); return 2; }
			if (strcmp(argv[i], "--target") == 0) copy_text(target, argv[++i]);
			else if (strcmp(argv[i], "--frontend") == 0) copy_text(frontend, argv[++i]);
			else copy_text(cpu, argv[++i]);
			continue;
		}
		if (argv[i][0] == '-') { fprintf(stderr, "qcc: unknown option: %s\n", argv[i]); return 2; }
		++inputs;
	}
	if (m68k_cpu_options() != 0) return 2;
	if (print_config) show_config();
	if (inputs == 0 && !print_config) { fprintf(stderr, "qcc: no input file (see --help)\n"); return 2; }
	if (inputs == 0) return 0;
	resolve_tmpdir();
	if (dry_run) {
		printf("qcc: %d input(s), frontend %s, target %s, CPU %s\n", inputs, frontend, target, cpu);
		printf("  1. qcpp -> .i\n  2. qcir -> .ir\n  3. %s\n", backend);
		if (optimizer[0] != '\0') printf("  4. %s (optional)\n", optimizer);
		printf("  5. %s -> .r\n  6. %s (%s; %s)\n", assembler, linker, startup, libraries);
		return 0;
	}
	if (inputs != 1 || strstr(argv[argc - 1], ".c") == NULL) {
		fprintf(stderr, "qcc: currently exactly one .c input is supported\n");
		return 3;
	}
	{
		#if !defined(QCC_NATIVE)
		char command[COMMAND_SIZE];
		#endif
		const char *input = argv[argc - 1];
		/* 1 after a qcir error: preprocess again with #line markers into QCC_LINES_INPUT. */
		int lines_retry = 0;
		const char *cpp_name;
		if (output[0] == '\0' && !preprocess_only && !emit_ir && !assembly_only && !object_only &&
		    default_module_path(input, output) != 0) {
			fprintf(stderr, "qcc: path of the C file too long for %s\n", QCC_DEFAULT_MODULE);
			return 2;
		}
		#if defined(QCC_NATIVE)
		{
			char input_i[TEXT]; char output_ir[TEXT];
			char output_s[TEXT]; char output_opt[TEXT]; char output_r[TEXT];
			/* I$Create/fopen("w") in the target runtime does not reliably
			 * replace an existing file. Clear stale products first so a second
			 * build in the same tmpdir behaves like the first. --keep preserves
			 * this run's outputs; it must not make stale inputs observable. */
			sprintf(input_i, "%s/input.i", tmpdir);
			sprintf(output_ir, "%s/output.ir", tmpdir);
			sprintf(output_s, "%s/output.s68k", tmpdir);
			sprintf(output_opt, "%s/output.opt.s68k", tmpdir);
			sprintf(output_r, "%s/output.r", tmpdir);
			q9_remove_files(1, input_i, output_ir, output_s, output_opt, output_r);   /* usually absent */
		}
		#endif
		/*--- create the temporary directory -----------------------------------------------*/
		if (strcmp(tmpdir, "/dd") != 0 && strcmp(tmpdir, "/dd/CMDS") != 0 && strcmp(tmpdir, ".") != 0) {
			#if defined(QCC_NATIVE)
			{
				/* makdir is launched directly like every other stage. Its "-p"
				 * suppresses only errors about missing parent directories, not
				 * "already exists", so every second run with the same tmpdir
				 * reports a failure. The result is therefore not fatal; a really
				 * missing or read-only tmpdir shows up at the next step, when
				 * qcpp cannot create input.i. */
				char *mkdir_argv[4];
				mkdir_argv[0] = "makdir";
				mkdir_argv[1] = "-p";
				mkdir_argv[2] = (char *)tmpdir;
				mkdir_argv[3] = 0;
				q9_exec_argv("makdir", mkdir_argv);
			}
			#else
			sprintf(command, "%s %s", QCC_MKDIR, tmpdir);
			if (q9_system(command) != 0) return 4;
			#endif
		}
		/*--- stage 1: preprocessor --------------------------------------------------------*/
		#if defined(QCC_SYNTAX_RETRY)
preprocess:
		#endif
		if (lines_retry) cpp_name = QCC_LINES_INPUT;
		else cpp_name = "input.i";
		#if defined(QCC_NATIVE)
		{
			char *qcpp_argv[72];
            int cpp_i, cpp_n;
			char qcpp_output[TEXT];
			char qcpp_include[TEXT];
			const char *qcpp_module = qcpp;
			const char *inc_base;
			/* The include directory defaults to the SDK location /dd/DEFS/Q9;
			 * QCC_INCLUDE (like TMP/TEMP for the tmpdir) selects another one. */
			inc_base = qcc_getenv("QCC_INCLUDE");
			if (inc_base == NULL || inc_base[0] == '\0')
				inc_base = "/dd/DEFS/Q9";
			sprintf(qcpp_include, "-I%s", inc_base);
			sprintf(qcpp_output, "%s/%s", tmpdir, cpp_name);
			qcpp_argv[0] = (char *)qcpp_module;
			cpp_n = 1;
			if (!lines_retry) qcpp_argv[cpp_n++] = "-v";
			if (source_debug || lines_retry) qcpp_argv[cpp_n++] = "-lines";
			qcpp_argv[cpp_n++] = qcpp_include;
			if (strcmp(target, "Q9-ARM64") == 0) qcpp_argv[cpp_n++] = "-D__Q9_ARM64__=1";
            for (cpp_i = 0; cpp_i < cpp_count; cpp_i++) qcpp_argv[cpp_n++] = cpp_options[cpp_i];
            qcpp_argv[cpp_n++] = (char *)input;
            qcpp_argv[cpp_n++] = qcpp_output;
            qcpp_argv[cpp_n] = NULL;
			if (q9_exec_argv(qcpp_module, qcpp_argv) != 0) {
				fprintf(stderr, "qcc: qcpp failed\n");
				return 4;
			}
			if (prepend_datamodel(qcpp_output) != 0) return 4;
		}
        #else
        {
            const char *inc_base = qcc_getenv("QCC_INCLUDE");
            char *cpp_argv[72];
            char cpp_include[2 * TEXT], cpp_output[2 * TEXT];
            int cpp_i, cpp_n = 0;
            if (!inc_base || !inc_base[0]) inc_base = "../Q9-DEFS/include";
            if (strlen(inc_base) >= sizeof(cpp_include) - 3) { fprintf(stderr, "qcc: include path too long\n"); return 2; }
            sprintf(cpp_include, "-I%s", inc_base);
            sprintf(cpp_output, "%s/%s", tmpdir, cpp_name);
            cpp_argv[cpp_n++] = qcpp;
            if (source_debug || lines_retry) cpp_argv[cpp_n++] = "-lines";
            for (cpp_i = 0; cpp_i < cpp_count; cpp_i++) cpp_argv[cpp_n++] = cpp_options[cpp_i];
            cpp_argv[cpp_n++] = cpp_include;
            cpp_argv[cpp_n++] = "-I../Q9-DEFS/include";
            if (strcmp(target, "Q9-x86") == 0) cpp_argv[cpp_n++] = "-D__Q9_X86__=1";
            if (strcmp(target, "Q9-ARM64") == 0) cpp_argv[cpp_n++] = "-D__Q9_ARM64__=1";
            cpp_argv[cpp_n++] = (char *)input;
            cpp_argv[cpp_n++] = cpp_output;
            cpp_argv[cpp_n] = NULL;
            if (q9_host_exec(qcpp, cpp_argv) != 0) { fprintf(stderr, "qcc: qcpp failed\n"); return 4; }
            if (prepend_datamodel(cpp_output) != 0) return 4;
        }
        #endif
		if (preprocess_only) {
			if (output[0] != '\0') {
				#if defined(QCC_NATIVE)
				{
					char copy_source[TEXT];
					sprintf(copy_source, "%s/input.i", tmpdir);
					if (q9_copy_file(copy_source, output) != 0) return 4;
				}
				#else
				sprintf(command, "%s %s/input.i %s", QCC_COPY, tmpdir, output);
				if (q9_system(command) != 0) return 4;
				#endif
				printf("%s\n", output);
			} else printf("%s/input.i\n", tmpdir);
			if (!keep_files) {
				#if defined(QCC_NATIVE)
				{
					char input_i[TEXT];
					sprintf(input_i, "%s/input.i", tmpdir);
					q9_remove_files(0, input_i, NULL, NULL, NULL, NULL);
				}
				#else
				sprintf(command, "%s %s/input.i", QCC_REMOVE, tmpdir); q9_system(command);
				#endif
			}
			return 0;
		}
		/*--- stage 2: C frontend ----------------------------------------------------------*/
		#if defined(QCC_NATIVE)
		{
			char *qcir_argv[3];
			char qcir_input[TEXT];
			char qcir_response[TEXT];
			char qcir_output[TEXT];
			int qcir_status;
			sprintf(qcir_input, "%s/%s", tmpdir, cpp_name);
			sprintf(qcir_response, "@%s", qcir_input);
			if (emit_ir && output[0] != '\0') sprintf(qcir_output, "%s", output);
			else sprintf(qcir_output, "%s/output.ir", tmpdir);
			/* qcir is found through the configurable name and PATH. It reads
			 * only argv[1] and always writes to standard output, so its output
			 * is redirected into the IR file. The -o name belongs to the IR file
			 * only with --emit-ir; otherwise the final link step would later
			 * overwrite it with the finished module. */
			qcir_argv[0] = (char *)qcir;
			qcir_argv[1] = qcir_response;
			qcir_argv[2] = NULL;
			#if defined(QCC_NATIVE_ARM64)
			if (!source_debug && !lines_retry) {
				char qcir_errors[TEXT];
				sprintf(qcir_errors, "%s/%s", tmpdir, QCC_DISCARD_FILE);
				qcir_status = q9_exec_module_quiet(qcir, qcir_argv, q9_child_environ, qcir_output,
								   qcir_errors);
			} else
			#endif
			qcir_status = q9_exec_stdout(qcir, qcir_argv, qcir_output);
			if (qcir_status != 0 || lines_retry) {
				#if defined(QCC_SYNTAX_RETRY)
				if (!source_debug && !lines_retry) { lines_retry = 1; goto preprocess; }
				#endif
				fprintf(stderr, "qcc: qcir failed\n");
				return 4;
			}
		}
		#else
		sprintf(command, "%s @%s/%s > %s/output.ir%s", qcir, tmpdir, cpp_name, tmpdir,
			(!source_debug && !lines_retry) ? QCC_DISCARD_STDERR : "");
		#endif
		#if !defined(QCC_NATIVE)
		if (q9_system(command) != 0 || lines_retry) {
			if (!source_debug && !lines_retry) { lines_retry = 1; goto preprocess; }
			fprintf(stderr, "qcc: qcir failed\n");
			return 4;
		}
		#endif
		if (emit_ir) {
			if (output[0] != '\0') {
				#if defined(QCC_NATIVE)
				{
					char copy_source[TEXT];
					sprintf(copy_source, "%s/output.ir", tmpdir);
					if (q9_copy_file(copy_source, output) != 0) return 4;
				}
				#else
				sprintf(command, "%s %s/output.ir %s", QCC_COPY, tmpdir, output);
				if (q9_system(command) != 0) return 4;
				#endif
				printf("%s\n", output);
			} else printf("%s/output.ir\n", tmpdir);
			if (!keep_files) {
				#if defined(QCC_NATIVE)
				{
					char input_i[TEXT];
					sprintf(input_i, "%s/input.i", tmpdir);
					q9_remove_files(0, input_i, NULL, NULL, NULL, NULL);
				}
				#else
				sprintf(command, "%s %s/input.i", QCC_REMOVE, tmpdir); q9_system(command);
				#endif
			}
			return 0;
		}
		/*--- partial pipeline: -S and -c ----------------------------------------------------*/
		if (assembly_only || object_only) {
			#if defined(QCC_NATIVE)
			{
				char *stage_argv[8];
				char stage_in[TEXT]; char stage_out[TEXT]; char cpu_arg[TEXT];
				int sa;
				sprintf(stage_in, "%s/output.ir", tmpdir);
				sprintf(stage_out, "%s/output.s68k", tmpdir);
				stage_argv[0] = (char *)backend; stage_argv[1] = stage_in;
				stage_argv[2] = stage_out; stage_argv[3] = "-native";
				sa = 4;
				if (strcmp(target, "Q9-ARM64") == 0) {
					sprintf(cpu_arg, "-mcpu=%s", cpu);
					stage_argv[3] = "-target=q9";
					stage_argv[sa++] = cpu_arg;
					stage_argv[sa++] = "-part";
				} else {
					if (large_data) {
						stage_argv[sa++] = "-largedata";
						stage_argv[sa++] = "-remotedata";
					}
					if (m68k_backend_opt[0] != '\0') stage_argv[sa++] = m68k_backend_opt;
				}
				stage_argv[sa] = NULL;
				if (q9_exec_argv(backend, stage_argv) != 0) { fprintf(stderr, "qcc: backend failed\n"); return 4; }
			}
			#else
			if (strcmp(target, "Q9-ARM64") == 0)
				sprintf(command, "%s %s/output.ir %s/output.s68k -target=q9 -mcpu=%s -part", backend, tmpdir, tmpdir, cpu);
			else
				sprintf(command, "%s %s/output.ir %s/output.s68k -native%s %s", backend, tmpdir, tmpdir,
					large_data ? " -largedata -remotedata" : "", m68k_backend_opt);
			if (q9_system(command) != 0) { fprintf(stderr, "qcc: backend failed\n"); return 4; }
			#endif
			if (optimizer[0] != '\0') {
				#if defined(QCC_NATIVE)
				{
					char *stage_argv[4];
					char stage_in[TEXT]; char stage_out[TEXT];
					sprintf(stage_in, "%s/output.s68k", tmpdir);
					sprintf(stage_out, "%s/output.opt.s68k", tmpdir);
					stage_argv[0] = (char *)optimizer; stage_argv[1] = stage_in;
					stage_argv[2] = stage_out; stage_argv[3] = NULL;
					if (q9_exec_argv(optimizer, stage_argv) != 0) { fprintf(stderr, "qcc: qo68k failed\n"); return 4; }
				}
				#else
				sprintf(command, "%s %s/output.s68k %s/output.opt.s68k", optimizer, tmpdir, tmpdir);
				if (q9_system(command) != 0) { fprintf(stderr, "qcc: qo68k failed\n"); return 4; }
				#endif
			}
			if (object_only) {
				#if defined(QCC_NATIVE)
				{
					char *stage_argv[6];
					char stage_in[TEXT]; char stage_out[TEXT]; char cpu_arg[TEXT];
					int stage_status;
					sprintf(stage_in, "%s/%s", tmpdir, optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k");
					sprintf(stage_out, "%s/output.r", tmpdir);
					stage_argv[0] = (char *)assembler; stage_argv[1] = stage_in;
					stage_argv[2] = stage_out; stage_argv[3] = NULL;
					if (strcmp(target, "Q9-ARM64") == 0) {
						sprintf(cpu_arg, "-mcpu=%s", cpu);
						stage_argv[3] = cpu_arg;
						stage_argv[4] = NULL;
					} else if (m68k_asm_opt[0] != '\0') {
						stage_argv[3] = m68k_asm_opt;
						stage_argv[4] = NULL;
					}
					stage_status = q9_exec_argv(assembler, stage_argv);
					if (stage_status != 0) {
						if (stage_status < 0)
							fprintf(stderr, "qcc: qr68k fork failed (error %d)\n", -stage_status);
						else
							fprintf(stderr, "qcc: qr68k exited with status %d\n", stage_status);
						return 4;
					}
				}
				#else
				if (strcmp(target, "Q9-ARM64") == 0)
					sprintf(command, "%s %s/%s %s/output.r -mcpu=%s", assembler, tmpdir, optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k", tmpdir, cpu);
				else
					sprintf(command, "%s %s %s/%s %s/output.r", assembler, m68k_asm_opt, tmpdir, optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k", tmpdir);
				if (q9_system(command) != 0) { fprintf(stderr, "qcc: assembler failed\n"); return 4; }
				#endif
			}
			if (output[0] != '\0') {
				#if defined(QCC_NATIVE)
				{
					char copy_source[TEXT];
					sprintf(copy_source, "%s/%s", tmpdir,
						object_only ? "output.r" : (optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k"));
					if (q9_copy_file(copy_source, output) != 0) return 4;
				}
				#else
				sprintf(command, "%s %s/%s %s", QCC_COPY, tmpdir, object_only ? "output.r" : (optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k"), output);
				if (q9_system(command) != 0) return 4;
				#endif
			}
			if (!keep_files) {
				#if defined(QCC_NATIVE)
				{
					char input_i[TEXT]; char output_ir[TEXT];
					sprintf(input_i, "%s/input.i", tmpdir);
					sprintf(output_ir, "%s/output.ir", tmpdir);
					q9_remove_files(0, input_i, output_ir, NULL, NULL, NULL);
				}
				#else
				sprintf(command, "%s %s/input.i %s/output.ir", QCC_REMOVE, tmpdir, tmpdir); q9_system(command);
				#endif
			}
			return 0;
		}
		/*--- stage 3: backend ---------------------------------------------------------------*/
		#if defined(QCC_NATIVE)
		{
			char *stage_argv[8]; char stage_in[TEXT]; char stage_out[TEXT]; char cpu_arg[TEXT];
			int sa;
			sprintf(stage_in, "%s/output.ir", tmpdir); sprintf(stage_out, "%s/output.s68k", tmpdir);
			stage_argv[0] = (char *)backend; stage_argv[1] = stage_in; stage_argv[2] = stage_out; stage_argv[3] = "-native";
			sa = 4;
			if (strcmp(target, "Q9-ARM64") == 0) {
				sprintf(cpu_arg, "-mcpu=%s", cpu);
				stage_argv[3] = "-target=q9";
				stage_argv[sa++] = cpu_arg;
			} else {
				if (large_data) {
					stage_argv[sa++] = "-largedata";
					stage_argv[sa++] = "-remotedata";
				}
				if (m68k_backend_opt[0] != '\0') stage_argv[sa++] = m68k_backend_opt;
			}
			stage_argv[sa] = NULL;
			if (q9_exec_argv(backend, stage_argv) != 0) { fprintf(stderr, "qcc: backend failed\n"); return 4; }
		}
		#else
		if (strcmp(target, "Q9-ARM64") == 0)
			sprintf(command, "%s %s/output.ir %s/output.s68k -target=q9 -mcpu=%s", backend, tmpdir, tmpdir, cpu);
		else
			sprintf(command, "%s %s/output.ir %s/output.s68k -native%s %s", backend, tmpdir, tmpdir,
				large_data ? " -largedata -remotedata" : "", m68k_backend_opt);
		if (q9_system(command) != 0) { fprintf(stderr, "qcc: backend failed\n"); return 4; }
		#endif
		/*--- stage 4: optimizer (optional) --------------------------------------------------*/
		if (optimizer[0] != '\0') {
			#if defined(QCC_NATIVE)
			{
				char *stage_argv[4]; char stage_in[TEXT]; char stage_out[TEXT];
				sprintf(stage_in, "%s/output.s68k", tmpdir); sprintf(stage_out, "%s/output.opt.s68k", tmpdir);
				stage_argv[0] = (char *)optimizer; stage_argv[1] = stage_in; stage_argv[2] = stage_out; stage_argv[3] = NULL;
				if (q9_exec_argv(optimizer, stage_argv) != 0) { fprintf(stderr, "qcc: qo68k failed\n"); return 4; }
			}
			#else
			sprintf(command, "%s %s/output.s68k %s/output.opt.s68k", optimizer, tmpdir, tmpdir);
			if (q9_system(command) != 0) { fprintf(stderr, "qcc: qo68k failed\n"); return 4; }
			#endif
		}
		/*--- stage 5: assembler -------------------------------------------------------------*/
		#if defined(QCC_NATIVE)
		{
			char *stage_argv[6]; char stage_in[TEXT]; char stage_out[TEXT]; char cpu_arg[TEXT];
			sprintf(stage_in, "%s/%s", tmpdir, optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k"); sprintf(stage_out, "%s/output.r", tmpdir);
			stage_argv[0] = (char *)assembler; stage_argv[1] = stage_in; stage_argv[2] = stage_out; stage_argv[3] = NULL;
			if (strcmp(target, "Q9-ARM64") == 0) {
				sprintf(cpu_arg, "-mcpu=%s", cpu);
				stage_argv[3] = cpu_arg;
				stage_argv[4] = NULL;
			} else if (m68k_asm_opt[0] != '\0') {
				stage_argv[3] = m68k_asm_opt;
				stage_argv[4] = NULL;
			}
			if (q9_exec_argv(assembler, stage_argv) != 0) { fprintf(stderr, "qcc: qr68k failed\n"); return 4; }
		}
		#else
		if (strcmp(target, "Q9-ARM64") == 0)
			sprintf(command, "%s %s/%s %s/output.r -mcpu=%s", assembler, tmpdir, optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k", tmpdir, cpu);
		else
			sprintf(command, "%s %s %s/%s %s/output.r", assembler, m68k_asm_opt, tmpdir, optimizer[0] != '\0' ? "output.opt.s68k" : "output.s68k", tmpdir);
		if (q9_system(command) != 0) { fprintf(stderr, "qcc: assembler failed\n"); return 4; }
		#endif
		/*--- stage 6: linker ----------------------------------------------------------------*/
		#if defined(QCC_NATIVE)
		{
			/* The linker is an executable module and is found through PATH.
			 * q9_start.r and qclib.l are plain data files that ql68k opens with
			 * fopen(), which resolves relative names against the current data
			 * directory, so both are passed as absolute paths below QCC_LIBDIR
			 * (default: the SDK location /dd/LIBS/Q9). */
			char *stage_argv[9]; char stage_in[TEXT]; char stage_out[TEXT]; char stack_arg[TEXT];
			char cstart_path[TEXT]; char qclib_arg[TEXT];
			const char *libdir;
			int standalone = is_standalone_module(tmpdir);
			int sidx = 0;
			libdir = qcc_getenv("QCC_LIBDIR");
			if (libdir == NULL || libdir[0] == '\0') libdir = "/dd/LIBS/Q9";
			sprintf(cstart_path, "%s/q9_start.r", libdir);
			sprintf(qclib_arg, "-l=%s/qclib.l", libdir);
			sprintf(stage_in, "%s/output.r", tmpdir);
			sprintf(stage_out, "-O=%s", output[0] != '\0' ? output : "output.mod");
			if (strcmp(target, "Q9-ARM64") == 0) {
				/* qlarm64 [-s stack] -o out [q9_start.r] output.r -l qclib.l */
				sprintf(qclib_arg, "%s/qclib.l", libdir);
				stage_argv[sidx++] = (char *)linker;
				if (stack_size[0] != '\0') {
					stage_argv[sidx++] = "-s";
					stage_argv[sidx++] = stack_size;
				}
				stage_argv[sidx++] = "-o";
				stage_argv[sidx++] = output[0] != '\0' ? output : "output.mod";
				if (!standalone) stage_argv[sidx++] = cstart_path;
				stage_argv[sidx++] = stage_in;
				stage_argv[sidx++] = "-l";
				stage_argv[sidx++] = qclib_arg;
				stage_argv[sidx] = NULL;
				if (q9_exec_argv(linker, stage_argv) != 0) {
					fprintf(stderr, "qcc: qlarm64 failed\n");
					return 4;
				}
				#if defined(QCC_NATIVE_ARM64)
				q9_native_executable(output[0] != '\0' ? output : "output.mod");
				#endif
			} else {
			stage_argv[sidx++] = (char *)linker;
			if (!standalone) stage_argv[sidx++] = cstart_path;
			stage_argv[sidx++] = stage_in;
			stage_argv[sidx++] = qclib_arg;
			stage_argv[sidx++] = stage_out;
			/* Once a program grows large enough, a 16-bit branch no longer
			 * reaches the qir68k runtime helpers (tc_div_i32 and others). -a
			 * enables ql68k's jump table for exactly this case; it has no
			 * visible cost for small modules, so it is always passed. */
			stage_argv[sidx++] = "-a";
			if (source_debug) stage_argv[sidx++] = "-g";
			if (stack_size[0] != '\0') {
				sprintf(stack_arg, "-M=%s", stack_size);
				stage_argv[sidx++] = stack_arg;
			}
			stage_argv[sidx] = NULL;
			if (q9_exec_argv(linker, stage_argv) != 0) {
				fprintf(stderr, "qcc: ql68k failed\n");
				return 4;
			}
			}
		}
		#else
		if (strcmp(target, "Q9-ARM64") == 0) {
			const char *libdir;
			const char *sdk_base;
			char libdir_default[TEXT * 2];
			char start_path[TEXT * 2];
			char lib_path[TEXT * 2];
			char opt_start[TEXT * 2];
			char opt_lib[TEXT * 2];
			char opt_stack[TEXT];
			FILE *probe;
			int standalone = is_standalone_module(tmpdir);
			libdir = qcc_getenv("QCC_LIBDIR");
			if (libdir == NULL || libdir[0] == '\0') {
				sdk_base = qcc_getenv("Q9SDK");
				if (sdk_base != NULL && sdk_base[0] != '\0') {
					sprintf(libdir_default, "%s/Q9/arm64/LIBS", sdk_base);
					sprintf(lib_path, "%s/qclib.l", libdir_default);
					probe = fopen(lib_path, "rb");
					if (probe != NULL) { fclose(probe); libdir = libdir_default; }
					else libdir = "../Q9-QCLIB/arm64/build";
				} else libdir = "../Q9-QCLIB/arm64/build";
			}
			opt_start[0] = '\0';
			opt_lib[0] = '\0';
			opt_stack[0] = '\0';
			if (!standalone) {
				sprintf(start_path, "%s/q9_start.r", libdir);
				probe = fopen(start_path, "rb");
				if (probe != NULL) { fclose(probe); sprintf(opt_start, " %s", start_path); }
			}
			sprintf(lib_path, "%s/qclib.l", libdir);
			probe = fopen(lib_path, "rb");
			if (probe != NULL) { fclose(probe); sprintf(opt_lib, " -l %s", lib_path); }
			if (stack_size[0] != '\0') sprintf(opt_stack, " -s %s", stack_size);
			sprintf(command, "%s%s -o %s%s %s/output.r%s",
				linker, opt_stack,
				output[0] != '\0' ? output : "build/qcc-tmp/output.mod",
				opt_start, tmpdir, opt_lib);
			if (q9_system(command) != 0) { fprintf(stderr, "qcc: qlarm64 failed\n"); return 4; }
		} else {
			const char *libdir;
			const char *sdk_base;
			char libdir_default[TEXT * 2];
			int standalone = is_standalone_module(tmpdir);
			libdir = qcc_getenv("QCC_LIBDIR");
			if (libdir == NULL || libdir[0] == '\0') {
				sdk_base = qcc_getenv("Q9SDK");
				if (sdk_base != NULL && sdk_base[0] != '\0') {
					sprintf(libdir_default, "%s/Q9/68k/LIBS", sdk_base);
					libdir = libdir_default;
				} else libdir = "../Q9-QCLIB/68k/build";
			}
			if (standalone) {
				if (stack_size[0] != '\0')
					sprintf(command, "%s %s/output.r -l=%s/qclib.l -a %s -M=%s -O=%s", linker, tmpdir, libdir, source_debug ? "-g" : "", stack_size, output[0] != '\0' ? output : "build/qcc-tmp/output.mod");
				else
					sprintf(command, "%s %s/output.r -l=%s/qclib.l -a %s -O=%s", linker, tmpdir, libdir, source_debug ? "-g" : "", output[0] != '\0' ? output : "build/qcc-tmp/output.mod");
			} else {
				if (stack_size[0] != '\0')
					sprintf(command, "%s %s/q9_start.r %s/output.r -l=%s/qclib.l -a %s -M=%s -O=%s", linker, libdir, tmpdir, libdir, source_debug ? "-g" : "", stack_size, output[0] != '\0' ? output : "build/qcc-tmp/output.mod");
				else
					sprintf(command, "%s %s/q9_start.r %s/output.r -l=%s/qclib.l -a %s -O=%s", linker, libdir, tmpdir, libdir, source_debug ? "-g" : "", output[0] != '\0' ? output : "build/qcc-tmp/output.mod");
			}
			if (q9_system(command) != 0) { fprintf(stderr, "qcc: ql68k failed\n"); return 4; }
		}
		#endif
		/*--- cleanup ------------------------------------------------------------------------*/
		if (!keep_files) {
			#if defined(QCC_NATIVE)
			{
				char input_i[TEXT]; char output_ir[TEXT]; char output_s68k[TEXT];
				char output_opt[TEXT]; char output_r[TEXT];
				sprintf(input_i, "%s/input.i", tmpdir);
				sprintf(output_ir, "%s/output.ir", tmpdir);
				sprintf(output_s68k, "%s/output.s68k", tmpdir);
				sprintf(output_r, "%s/output.r", tmpdir);
				/* output.opt.s68k only exists when the optimizer actually ran;
				 * passing a nonexistent name would make del fail. */
				if (optimizer[0] != '\0') {
					sprintf(output_opt, "%s/output.opt.s68k", tmpdir);
					q9_remove_files(0, input_i, output_ir, output_s68k, output_opt, output_r);
				} else {
					q9_remove_files(0, input_i, output_ir, output_s68k, output_r, NULL);
				}
			}
			#else
			sprintf(command, "%s %s/input.i %s/output.ir %s/output.s68k %s/output.opt.s68k %s/output.r", QCC_REMOVE, tmpdir, tmpdir, tmpdir, tmpdir, tmpdir);
			q9_system(command);
			#endif
		}
		if (output[0] != '\0') {
			printf("%s\n", output);
		} else {
			printf("%s/output.mod\n", tmpdir);
		}
	}
	return 0;
}
