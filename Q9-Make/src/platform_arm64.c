/*-------------------------------------------------------------------------------------------------
 * File:        platform_arm64.c
 * Description: qmake platform adapter for native Q9 on ARM64. Implements platform.h with the
 *              ARM64 kernel services: Q$Fork/Q$Wait start recipe commands (one blank-separated
 *              parameter line, as every ARM64 program reads it), I$GetStt SS.FD gives the
 *              modification time, I$ChgDir changes the data directory and Q$Time the clock.
 *              A file manager without SS.FD (the DHF host filesystem) reports no time: qmake
 *              then builds missing targets only.
 * Owner:       afoe / cla
 * Version:     0.10
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-04| 0.10| Initial version for qmake on Q9 ARM64                                    | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
#include "platform.h"

extern int q9a_svc2(int code, int a, int b);
extern int q9a_svc2_pi(int code, const void *a, int b);
extern int q9a_svc2_x1(int code, int a, int b, int *x1out);
extern int q9a_svc4(int code, int a, int b, void *c, int d);

#define Q9A_TIME            28      /* x0 struct q9a_time */
#define Q9A_FORK            40      /* x0 fork request; returns PID */
#define Q9A_WAIT            66      /* x0 PID; returns x0 PID, x1 status */
#define Q9A_I_OPEN          0x84
#define Q9A_I_CHDIR         0x86    /* x0 path, x1 0 = data directory */
#define Q9A_I_GETSTT        0x8D
#define Q9A_I_CLOSE         0x8F
#define Q9A_SS_FD           0x0F    /* x2 buffer, x3 size */
#define Q9A_MODE_READ       1
#define Q9A_CHDIR_DATA      0
#define Q9_STANDARD_PATHS   3
#define Q9_FD_BYTES         8       /* attributes, owner, modification date (5 bytes) */
#define Q9_FD_YEAR          3
#define Q9_MONTHS           13      /* factors that keep the date fields apart */
#define Q9_DAYS             32
#define Q9_HOURS            25
#define Q9_MINUTES          61
#define Q9_MAX_WORDS        64
#define Q9_LINE_MAX         4096    /* Q9A_MAX_PARAMS */
#define Q9_COMMAND_MAX      1024
#define Q9_USECS            1000000.0

/* struct q9a_fork_request and struct q9a_time of the ARM64 kernel ABI (abi.h). */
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
struct q9_time {
	unsigned int seconds;
	unsigned int ticks;
	unsigned int usecs;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_default_config_dir
 * Description: No environment-driven SDK search on Q9.
 * Parameter:   const char *target_arch / char *out / size_t capacity   unused
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
int qmake_default_config_dir(const char *target_arch, char *out, size_t capacity)
{
	(void)target_arch;
	(void)out;
	(void)capacity;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_default_host_config_dir
 * Description: The configuration directory is /dd/SYS.
 * Parameter:   char *out                             receives the path
 *              size_t capacity                       size of out
 * Return:      int                                   1 when out was set
 *-------------------------------------------------------------------------------------------------*/
int qmake_default_host_config_dir(char *out, size_t capacity)
{
	if (capacity < sizeof("/dd/SYS")) return 0;
	strcpy(out, "/dd/SYS");
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_stdout_is_terminal
 * Description: No ANSI handling on the Q9 console yet: report a plain stream.
 * Parameter:   void
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
int qmake_stdout_is_terminal(void)
{
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_time_seconds
 * Description: Current time from Q$Time, for the build duration.
 * Parameter:   void
 * Return:      double                                seconds
 *-------------------------------------------------------------------------------------------------*/
double qmake_time_seconds(void)
{
	struct q9_time t;
	double seconds;
	memset(&t, 0, sizeof(t));
	if (q9a_svc2_pi(Q9A_TIME, &t, 0) < 0) return 0.0;
	seconds = t.seconds;
	return seconds + t.usecs / Q9_USECS;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_change_directory
 * Description: Change the data directory.
 * Parameter:   const char *path                      directory
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int qmake_change_directory(const char *path)
{
	return q9a_svc2_pi(Q9A_I_CHDIR, path, Q9A_CHDIR_DATA) >= 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_file_info
 * Description: Report whether a file exists and a comparable modification value from the
 *              file descriptor date (year, month, day, hour, minute). 0 if the file manager
 *              has no SS.FD.
 * Parameter:   const char *path                      file
 *              long *modified                        comparable modification value
 * Return:      int                                   1 if the file exists
 *-------------------------------------------------------------------------------------------------*/
int qmake_file_info(const char *path, long *modified)
{
	unsigned char fd[Q9_FD_BYTES];
	long value = 0;
	int p;
	p = q9a_svc2_pi(Q9A_I_OPEN, path, Q9A_MODE_READ);
	if (p < 0) return 0;
	if (q9a_svc4(Q9A_I_GETSTT, p, Q9A_SS_FD, fd, Q9_FD_BYTES) >= 0) {
		value = fd[Q9_FD_YEAR];
		value = value * Q9_MONTHS + fd[Q9_FD_YEAR + 1];
		value = value * Q9_DAYS + fd[Q9_FD_YEAR + 2];
		value = value * Q9_HOURS + fd[Q9_FD_YEAR + 3];
		value = value * Q9_MINUTES + fd[Q9_FD_YEAR + 4];
	}
	q9a_svc2(Q9A_I_CLOSE, p, 0);
	*modified = value;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_split_words
 * Description: Split one recipe line into words in place; one level of double quotes.
 * Parameter:   char *command                         line, changed in place
 *              char **words                          receives the words
 * Return:      int                                   word count, -1 if there are too many
 *-------------------------------------------------------------------------------------------------*/
static int q9_split_words(char *command, char **words)
{
	int n = 0;
	char *p = command;
	while (*p != '\0') {
		while (*p == ' ' || *p == '\t') p++;
		if (*p == '\0') break;
		if (n >= Q9_MAX_WORDS) return -1;
		if (*p == '"') {
			p++;
			words[n] = p;
			n = n + 1;
			while (*p != '\0' && *p != '"') p++;
		} else {
			words[n] = p;
			n = n + 1;
			while (*p != '\0' && *p != ' ' && *p != '\t') p++;
		}
		if (*p != '\0') {
			*p = '\0';
			p++;
		}
	}
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_words
 * Description: Start one split command with Q$Fork (the kernel finds a resident module or
 *              loads it from the execution directory) and wait for it.
 * Parameter:   char **argv                           command and arguments
 *              int argc                              number of words
 * Return:      int                                   exit status, -1 on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_exec_words(char **argv, int argc)
{
	static char line[Q9_LINE_MAX];
	struct q9_fork_request request;
	int used = 0;
	int quote;
	int i;
	int j;
	int pid;
	int done;
	int status = 0;
	if (argc < 1) return -1;
	for (i = 1; i < argc; i++) {
		quote = 0;
		for (j = 0; argv[i][j] != '\0'; j++) {
			if (argv[i][j] == ' ' || argv[i][j] == '\t') quote = 1;
		}
		if (used + (int)strlen(argv[i]) + 4 >= Q9_LINE_MAX) return -1;
		if (i > 1) line[used++] = ' ';
		if (quote != 0) line[used++] = '"';
		for (j = 0; argv[i][j] != '\0'; j++) line[used++] = argv[i][j];
		if (quote != 0) line[used++] = '"';
	}
	line[used] = '\0';
	memset(&request, 0, sizeof(request));
	request.mod_name = argv[0];
	request.params = line;
	request.param_size = (unsigned int)(used + 1);
	request.path_count = Q9_STANDARD_PATHS;
	pid = q9a_svc2_pi(Q9A_FORK, &request, 0);
	if (pid < 0) return -1;
	do {
		done = q9a_svc2_x1(Q9A_WAIT, pid, 0, &status);
	} while (done != pid && done >= 0);
	if (done < 0) return -1;
	return status;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_run
 * Description: Run one recipe line. Only "&&" chaining is understood (no pipes, redirection or
 *              ';'), as on Q9/68k.
 * Parameter:   const char *command                   recipe line
 * Return:      int                                   status of the first failing command, 0 on success
 *-------------------------------------------------------------------------------------------------*/
int qmake_run(const char *command)
{
	static char buffer[Q9_COMMAND_MAX];
	char *words[Q9_MAX_WORDS];
	int count;
	int start;
	int end;
	int status;
	strncpy(buffer, command, Q9_COMMAND_MAX - 1);
	buffer[Q9_COMMAND_MAX - 1] = '\0';
	count = q9_split_words(buffer, words);
	if (count < 0) return -1;
	start = 0;
	while (start < count) {
		end = start;
		while (end < count && strcmp(words[end], "&&") != 0) end++;
		if (end == start) return -1;
		status = q9_exec_words(words + start, end - start);
		if (status != 0) return status;
		start = end + 1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_run_capture
 * Description: No capture on Q9 (tmpfile is not available); run the command.
 * Parameter:   const char *command                   recipe line
 *              FILE *output                          unused
 * Return:      int                                   exit status of the command
 *-------------------------------------------------------------------------------------------------*/
int qmake_run_capture(const char *command, FILE *output)
{
	(void)output;
	return qmake_run(command);
}
