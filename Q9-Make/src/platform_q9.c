/*-------------------------------------------------------------------------------------------------
 * File:        platform_q9.c
 *
 * Description: qmake platform adapter for native Q9 on 68k. Implements platform.h with the small
 *              _os_* system call wrappers of qclib and forks recipe commands directly instead of
 *              using system().
 * Owner:       afoe / cla
 * Version:     0.21
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-10-02| 0.10| Initial version for the qmake Q9/68k port                                | afoe
 * 26-11-29| 0.20| Header layout as in all files, function headers, comments rewritten      | cla
 * 26-12-02| 0.21| _os_open stores a 16-bit path number                                     | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#include <string.h>
#include "platform.h"

extern int _os_load(char *name, int mode, int color, void **module);
extern int _os_unlink(void *module);
extern int _os_fork(int typelang, long addmem, long paramsize, int numpaths,
		    int priority, char *name, char *params);
extern int _os_wait(int *status);
extern int _os_open(char *name, int mode, unsigned short *path);
extern int _os_close(int path);
extern int _os_gs_fd(int path, int size, char *fdbuf);
extern int _os_chgdir(char *path, int mode);
extern unsigned long _os_ticks(void);

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_default_config_dir
 * Description: On Q9 there is no environment-driven SDK search; the configuration directory is
 *              the fixed /dd/SYS returned by qmake_default_host_config_dir.
 * Parameter:   const char *target_arch               unused
 *              char *out                             unused
 *              size_t capacity                       unused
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
 * Description: Return the fixed configuration directory /dd/SYS, where the image build places the
 *              shared qmake.conf of the SDK.
 * Parameter:   char *out                             receives the directory
 *              size_t capacity                       size of out
 * Return:      int                                   1 when out was set
 *-------------------------------------------------------------------------------------------------*/
int qmake_default_host_config_dir(char *out, size_t capacity)
{
	if (capacity < sizeof("/dd/SYS"))
		return 0;
	strcpy(out, "/dd/SYS");
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_stdout_is_terminal
 * Description: The Q9 console port has no ANSI escape handling yet; always report a plain stream
 *              so qmake skips color codes.
 * Parameter:   none
 * Return:      int                                   always 0
 *-------------------------------------------------------------------------------------------------*/
int qmake_stdout_is_terminal(void)
{
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_time_seconds
 * Description: Convert the F$Time tick counter at 100 Hz to seconds. Only used for build-duration
 *              output, never for build decisions, so an unconfirmed tick rate is an accepted
 *              risk.
 * Parameter:   none
 * Return:      double                                time in seconds
 *-------------------------------------------------------------------------------------------------*/
double qmake_time_seconds(void)
{
	return (double) _os_ticks() / 100.0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_change_directory
 * Description: Change the data directory (chd, mode 0); qmake never needs the execution
 *              directory.
 * Parameter:   const char *path                      directory
 * Return:      int                                   1 on success
 *-------------------------------------------------------------------------------------------------*/
int qmake_change_directory(const char *path)
{
	return _os_chgdir((char *) path, 0) == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_file_info
 * Description: Equivalent of stat(): report whether the file exists and build a comparable value
 *              from the date field of its file descriptor sector (year, month, day, hour, minute
 *              at offset 3), read with I$GetStt SS_FD. Generous radixes keep different dates
 *              apart; the value is never decoded into a calendar date.
 * Parameter:   const char *path                      file name
 *              long *modified                        receives the comparable date value
 * Return:      int                                   1 if the file exists
 *-------------------------------------------------------------------------------------------------*/
int qmake_file_info(const char *path, long *modified)
{
	unsigned short p;                /* path number as _os_open stores it (16 bits) */
	char fdbuf[8];
	long value;

	if (_os_open((char *) path, 1, &p) != 0) return 0;
	value = 0;
	if (_os_gs_fd(p, 8, fdbuf) == 0) {
		value = (unsigned char) fdbuf[3];
		value = value * 13 + (unsigned char) fdbuf[4];
		value = value * 32 + (unsigned char) fdbuf[5];
		value = value * 25 + (unsigned char) fdbuf[6];
		value = value * 61 + (unsigned char) fdbuf[7];
	}
	_os_close(p);
	*modified = value;
	return 1;
}

#define Q9_MAX_WORDS 64
#define Q9_MAX_PARAMS 480

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_split_words
 * Description: Split one recipe line into words in place. Handles one level of double-quoted
 *              words without escapes, the only quoting the q9makefiles use, and keeps "&&" as an
 *              ordinary word so the caller can treat it as a chain separator.
 * Parameter:   char *command                         recipe line, modified
 *              char **words                          receives up to Q9_MAX_WORDS word pointers
 * Return:      int                                   word count, -1 if there are too many words
 *-------------------------------------------------------------------------------------------------*/
static int q9_split_words(char *command, char **words)
{
	int n;
	char *p;

	n = 0;
	p = command;
	while (*p != '\0') {
		while (*p == ' ' || *p == '\t') p++;
		if (*p == '\0') break;
		if (n >= Q9_MAX_WORDS) return -1;
		if (*p == '"') {
			p++;
			words[n++] = p;
			while (*p != '\0' && *p != '"') p++;
			if (*p == '"') {
				*p = '\0';
				p++;
			}
		} else {
			words[n++] = p;
			while (*p != '\0' && *p != ' ' && *p != '\t') p++;
			if (*p != '\0') {
				*p = '\0';
				p++;
			}
		}
	}
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_words
 * Description: Load, fork and wait for one split command. The parameter encoding depends on the
 *              startup code of the module, which its header does not reveal: the project's own
 *              tools in /dd/CMDS_QCC (linked with q9_start) expect the structured argv offset
 *              table, system utilities in /dd/CMDS a single blank-separated, CR-terminated
 *              parameter line. The bare name is therefore tried in /dd/CMDS_QCC first and then in
 *              /dd/CMDS, as in qcc_native_bridge_q9.c. An absolute path always uses the plain
 *              parameter line.
 * Parameter:   char **argv                           argv[0] module name, argv[1..] parameters
 *              int argc                              number of words
 * Return:      int                                   exit status of the child, -1 on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_exec_words(char **argv, int argc)
{
	char load_path[256];
	char parameters[Q9_MAX_PARAMS + 32];
	int arg_offsets[32];
	void *header;
	int i;
	int j;
	int arg_count;
	int used;
	int param_size;
	int pid;
	int status;
	int rc;
	int legacy_params;

	if (argc < 1) return -1;
	used = 0;
	j = 0;
	while (argv[0][j] != '\0' && used < 254) {
		load_path[used++] = argv[0][j];
		j++;
	}
	load_path[used] = '\0';
	legacy_params = (argv[0][0] == '/');
	header = 0;
	rc = -1;
	if (!legacy_params) {
		strcpy(load_path, "/dd/CMDS_QCC/");
		j = 0;
		used = (int) strlen(load_path);
		while (argv[0][j] != '\0' && used < 254) {
			load_path[used++] = argv[0][j];
			j++;
		}
		load_path[used] = '\0';
		rc = _os_load(load_path, 1, 0, &header);
	}
	if (rc != 0 || header == 0) {
		legacy_params = 1;
		if (argv[0][0] == '/') {
			strcpy(load_path, argv[0]);
		} else {
			strcpy(load_path, "/dd/CMDS/");
			j = 0;
			used = (int) strlen(load_path);
			while (argv[0][j] != '\0' && used < 254) {
				load_path[used++] = argv[0][j];
				j++;
			}
			load_path[used] = '\0';
		}
		header = 0;
		rc = _os_load(load_path, 1, 0, &header);
		if (rc != 0 || header == 0) return -1;
	}

	if (!legacy_params) {
		used = 0;
		arg_count = 0;
		for (i = 1; i < argc; ++i) {
			if (arg_count >= 32 || used >= Q9_MAX_PARAMS) return -1;
			arg_offsets[arg_count++] = used;
			for (j = 0; argv[i][j] != '\0'; ++j) {
				if (used >= Q9_MAX_PARAMS) return -1;
				parameters[used++] = argv[i][j];
			}
			if (used >= Q9_MAX_PARAMS) return -1;
			parameters[used++] = '\0';
		}
		if (used & 1) parameters[used++] = '\0';
		for (j = 0; j < 4; ++j) parameters[used++] = '\0';
		for (i = 0; i < arg_count; ++i) {
			if (used > Q9_MAX_PARAMS + 24 || arg_offsets[i] < 0 ||
			    arg_offsets[i] > 65535) return -1;
			parameters[used++] = 0;
			parameters[used++] = 0;
			parameters[used++] = (char) ((arg_offsets[i] >> 8) & 255);
			parameters[used++] = (char) (arg_offsets[i] & 255);
		}
		for (i = 0; i < 8; ++i) parameters[used++] = '\0';
		param_size = used;
	} else {
		used = 0;
		for (i = 1; i < argc; ++i) {
			if (i != 1) parameters[used++] = ' ';
			for (j = 0; argv[i][j] != '\0'; ++j)
				parameters[used++] = argv[i][j];
		}
		parameters[used++] = 13;
		param_size = used;
	}

	pid = _os_fork(0, 0L, (long) param_size, 3, 0, argv[0], parameters);
	if (pid < 0) {
		_os_unlink(header);
		return -1;
	}
	status = 0;
	pid = _os_wait(&status);
	_os_unlink(header);
	if (pid < 0) return -1;
	return status;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_run
 * Description: Run one recipe line. Only "&&" chaining is understood (no pipes, redirection, ';'
 *              or background jobs); every Q9 recipe written so far is a single command or such a
 *              chain. The line is not handed to a shell because the system() of the target
 *              runtime may silently start nothing.
 * Parameter:   const char *command                   command line
 * Return:      int                                   exit status of the first failing command, 0 on success
 *-------------------------------------------------------------------------------------------------*/
int qmake_run(const char *command)
{
	char buffer[1024];
	char *words[Q9_MAX_WORDS];
	int count;
	int i;
	int start;
	int end;
	int status;

	i = 0;
	while (command[i] != '\0' && i < 1023) {
		buffer[i] = command[i];
		++i;
	}
	buffer[i] = '\0';

	count = q9_split_words(buffer, words);
	if (count < 0) return -1;
	if (count == 0) return 0;

	start = 0;
	while (start < count) {
		end = start;
		while (end < count && strcmp(words[end], "&&") != 0) ++end;
		if (end == start) return -1;
		status = q9_exec_words(words + start, end - start);
		if (status != 0) return status;
		start = end + 1;
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    qmake_run_capture
 * Description: qclib's tmpfile() is a placeholder that always returns NULL, so qmake.c never
 *              reaches this function and falls back to qmake_run(). Kept as a safe equivalent in
 *              case tmpfile() is implemented later.
 * Parameter:   const char *command                   command line
 *              FILE *output                          unused
 * Return:      int                                   exit status of the command
 *-------------------------------------------------------------------------------------------------*/
int qmake_run_capture(const char *command, FILE *output)
{
	(void) output;
	return qmake_run(command);
}
