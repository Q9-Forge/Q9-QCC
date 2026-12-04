/*-------------------------------------------------------------------------------------------------
 * File:        qcc_native_bridge_arm64.c
 *
 * Description: Process bridge for the compiler driver running on Q9 ARM64. Starts a command
 *              with Q$Fork (the kernel takes a resident module or loads it from the execution
 *              directory), waits for it with Q$Wait and optionally redirects its standard output
 *              into a file with I$Create/I$Dup, as the ARM64 shell does. Every ARM64 program reads
 *              its arguments from one blank-separated parameter line (start_c.c), so all stages
 *              get the same form. Also copies files with stdio, because the image has no copy
 *              command, and makes a linked module executable.
 * Owner:       afoe / cla
 * Version:     0.12
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-04| 0.10| Initial version: Q$Fork/Q$Wait bridge, stdout redirect, stdio file copy  | ada
 * 26-12-04| 0.11| chmod takes the attribute byte of modes.h, as on 68k                     | ada
 * 26-12-04| 0.12| q9_exec_module_quiet: standard error into a file that is removed again   | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
#include <modes.h>

extern int q9a_svc2(int code, int a, int b);
extern int q9a_svc2_pi(int code, const void *a, int b);
extern int q9a_svc2_x1(int code, int a, int b, int *x1out);
extern int q9a_svc4(int code, const void *a, int b, int c, int d);
extern int chmod(const char *name, int mode);

#define Q9A_FORK             40      /* x0 fork request; returns PID or negative error */
#define Q9A_WAIT             66      /* x0 PID, x1 timeout (0 = indefinite); x0 PID, x1 status */
#define Q9A_I_DUP            0x82    /* x0 path; returns new path */
#define Q9A_I_CREATE         0x83    /* x0 name, x1 mode, x2 permissions, x3 size */
#define Q9A_I_CLOSE          0x8F    /* x0 path */
#define Q9A_MODE_WRITE       2
#define Q9A_PERM_DEFAULT     0x113   /* owner read/write, group/public read */
#define Q9_STDOUT_PATH       1
#define Q9_STDERR_PATH       2
#define Q9_STANDARD_PATHS    3       /* stdin, stdout, stderr go to the child */
#define BRIDGE_PARAMS_MAX    4096    /* Q9A_MAX_PARAMS */
#define BRIDGE_COPY_CHUNK    4096
#define BRIDGE_EXEC_MODE     (S_IREAD | S_IWRITE | S_IEXEC | S_IOREAD | S_IOEXEC)  /* linked module */

/* struct q9a_fork_request of the ARM64 kernel ABI (abi.h): 32 bytes. */
struct q9_fork_request {
	const char *mod_name;
	const char *params;
	unsigned int mem_size;
	unsigned int param_size;
	unsigned short priority;
	unsigned short path_count;
	unsigned short type_lang;
	unsigned short orphan;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_bridge_put
 * Description: Append one argument to the parameter line, in double quotes when it contains a
 *              blank or a quote (start_c.c removes them again).
 * Parameter:   char *line                            parameter line
 *              int used                              bytes already used
 *              const char *arg                       argument
 * Return:      int                                   new length, -1 if the line is full
 *-------------------------------------------------------------------------------------------------*/
static int q9_bridge_put(char *line, int used, const char *arg)
{
	int quote = 0;
	int i;
	for (i = 0; arg[i] != '\0'; i++) {
		if (arg[i] == ' ' || arg[i] == '\t' || arg[i] == '"') quote = 1;
	}
	if (quote != 0) {
		if (used >= BRIDGE_PARAMS_MAX - 1) return -1;
		line[used] = '"';
		used = used + 1;
	}
	for (i = 0; arg[i] != '\0'; i++) {
		if (used >= BRIDGE_PARAMS_MAX - 2) return -1;
		if (arg[i] == '"' || arg[i] == '\\') {
			line[used] = '\\';
			used = used + 1;
		}
		line[used] = arg[i];
		used = used + 1;
	}
	if (quote != 0) {
		if (used >= BRIDGE_PARAMS_MAX - 1) return -1;
		line[used] = '"';
		used = used + 1;
	}
	return used;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_module
 * Description: Start a command with its arguments and wait for it.
 * Parameter:   const char *module                    module name or path
 *              char **argv                           NULL-terminated argument vector (argv[0]
 *                                                    is the name and is not passed)
 *              char **environment                    unused; no environment yet
 * Return:      int                                   child exit status, negative on error
 *-------------------------------------------------------------------------------------------------*/
int q9_exec_module(const char *module, char **argv, char **environment)
{
	static char line[BRIDGE_PARAMS_MAX];
	struct q9_fork_request request;
	int used = 0;
	int i;
	int pid;
	int done;
	int status = 0;
	(void)environment;
	if (module == NULL || argv == NULL) return -1;
	for (i = 1; argv[i] != NULL; i++) {
		if (i > 1) {
			if (used >= BRIDGE_PARAMS_MAX - 1) return -1;
			line[used] = ' ';
			used = used + 1;
		}
		used = q9_bridge_put(line, used, argv[i]);
		if (used < 0) return -1;
	}
	line[used] = '\0';
	memset(&request, 0, sizeof(request));
	request.mod_name = module;
	request.params = line;
	request.param_size = (unsigned int)(used + 1);
	request.path_count = Q9_STANDARD_PATHS;
	pid = q9a_svc2_pi(Q9A_FORK, &request, 0);
	if (pid < 0) return pid;
	do {
		done = q9a_svc2_x1(Q9A_WAIT, pid, 0, &status);
	} while (done != pid && done >= 0);
	if (done < 0) return done;
	return status;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_bridge_redirect
 * Description: Connect a standard path to a new file. I$Dup returns the lowest free path, so the
 *              standard path is closed first and the duplicate of the file takes its number.
 * Parameter:   int std_path                          standard path (stdout or stderr)
 *              const char *path                      file to create
 * Return:      int                                   duplicate of the former standard path for
 *                                                    q9_bridge_restore, or -1 on an error
 *-------------------------------------------------------------------------------------------------*/
static int q9_bridge_redirect(int std_path, const char *path)
{
	int file;
	int saved;
	int installed;
	file = q9a_svc4(Q9A_I_CREATE, path, Q9A_MODE_WRITE, Q9A_PERM_DEFAULT, 0);
	if (file < 0) return -1;
	saved = q9a_svc2(Q9A_I_DUP, std_path, 0);
	if (saved < 0) {
		q9a_svc2(Q9A_I_CLOSE, file, 0);
		return -1;
	}
	q9a_svc2(Q9A_I_CLOSE, std_path, 0);
	installed = q9a_svc2(Q9A_I_DUP, file, 0);
	q9a_svc2(Q9A_I_CLOSE, file, 0);
	if (installed != std_path) {
		if (installed >= 0) q9a_svc2(Q9A_I_CLOSE, installed, 0);
		q9a_svc2(Q9A_I_DUP, saved, 0);
		q9a_svc2(Q9A_I_CLOSE, saved, 0);
		return -1;
	}
	return saved;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_bridge_restore
 * Description: Give a standard path back its former target after q9_bridge_redirect.
 * Parameter:   int std_path                          standard path
 *              int saved                             duplicate from q9_bridge_redirect
 * Return:      int                                   0, or -1 on an error
 *-------------------------------------------------------------------------------------------------*/
static int q9_bridge_restore(int std_path, int saved)
{
	int installed;
	q9a_svc2(Q9A_I_CLOSE, std_path, 0);
	installed = q9a_svc2(Q9A_I_DUP, saved, 0);
	q9a_svc2(Q9A_I_CLOSE, saved, 0);
	return installed == std_path ? 0 : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_module_outputs
 * Description: Like q9_exec_module, with standard output and optionally standard error
 *              redirected into new files.
 * Parameter:   const char *module                    module name or path
 *              char **argv                           NULL-terminated argument vector
 *              char **environment                    passed on to q9_exec_module
 *              const char *out_path                  file that receives standard output
 *              const char *err_path                  file that receives standard error, or NULL
 * Return:      int                                   child exit status, negative on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_exec_module_outputs(const char *module, char **argv, char **environment,
				  const char *out_path, const char *err_path)
{
	int saved_out;
	int saved_err = -1;
	int result;
	if (out_path == NULL) return -1;
	fflush(stdout);
	fflush(stderr);
	saved_out = q9_bridge_redirect(Q9_STDOUT_PATH, out_path);
	if (saved_out < 0) return -1;
	if (err_path != NULL) {
		saved_err = q9_bridge_redirect(Q9_STDERR_PATH, err_path);
		if (saved_err < 0) {
			q9_bridge_restore(Q9_STDOUT_PATH, saved_out);
			return -1;
		}
	}
	result = q9_exec_module(module, argv, environment);
	if (err_path != NULL && q9_bridge_restore(Q9_STDERR_PATH, saved_err) != 0) result = -1;
	if (q9_bridge_restore(Q9_STDOUT_PATH, saved_out) != 0) result = -1;
	return result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_module_stdout
 * Description: Like q9_exec_module, with standard output redirected into a new file.
 * Parameter:   const char *module                    module name or path
 *              char **argv                           NULL-terminated argument vector
 *              char **environment                    passed on to q9_exec_module
 *              const char *path                      file that receives standard output
 * Return:      int                                   child exit status, negative on error
 *-------------------------------------------------------------------------------------------------*/
int q9_exec_module_stdout(const char *module, char **argv, char **environment, const char *path)
{
	return q9_exec_module_outputs(module, argv, environment, path, NULL);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_module_quiet
 * Description: Like q9_exec_module_stdout, but standard error is discarded: it goes into
 *              err_path, which is removed afterwards (the system has no null device).
 * Parameter:   const char *module                    module name or path
 *              char **argv                           NULL-terminated argument vector
 *              char **environment                    passed on to q9_exec_module
 *              const char *out_path                  file that receives standard output
 *              const char *err_path                  temporary file for standard error
 * Return:      int                                   child exit status, negative on error
 *-------------------------------------------------------------------------------------------------*/
int q9_exec_module_quiet(const char *module, char **argv, char **environment,
			 const char *out_path, const char *err_path)
{
	int result = q9_exec_module_outputs(module, argv, environment, out_path, err_path);
	remove(err_path);
	return result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_native_copy
 * Description: Copy a file with stdio (the ARM64 image has no copy command).
 * Parameter:   const char *source                    source file
 *              const char *destination               destination file
 * Return:      int                                   0 on success, 1 on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_native_copy(const char *source, const char *destination)
{
	static char buffer[BRIDGE_COPY_CHUNK];
	FILE *in;
	FILE *out;
	int n;
	int failed = 0;
	in = fopen(source, "r");
	if (in == NULL) return 1;
	out = fopen(destination, "w");
	if (out == NULL) {
		fclose(in);
		return 1;
	}
	n = (int)fread(buffer, 1, BRIDGE_COPY_CHUNK, in);
	while (n > 0) {
		if ((int)fwrite(buffer, 1, n, out) != n) failed = 1;
		n = (int)fread(buffer, 1, BRIDGE_COPY_CHUNK, in);
	}
	fclose(in);
	fclose(out);
	return failed;
}
#define QCC_NATIVE_FILE_COPY 1

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_native_executable
 * Description: Make a linked module executable (the linker creates it with fopen, which grants
 *              read and write only).
 * Parameter:   const char *path                      module file
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_native_executable(const char *path)
{
	return chmod(path, BRIDGE_EXEC_MODE);
}
