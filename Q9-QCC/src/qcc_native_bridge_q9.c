/*-------------------------------------------------------------------------------------------------
 * File:        qcc_native_bridge_q9.c
 *
 * Description: Process bridge for the Q9-native compiler driver. Loads a command module, builds
 *              its parameter block, forks it, waits for it and optionally redirects its standard
 *              output into a file. Uses only the _os_* system call interface of qclib.
 * Owner:       afoe / cla
 * Version:     0.32
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-29| 0.10| Initial version: native process bridge for the driver                      | afoe
 * 26-11-25| 0.20| Normalized source header                                                   | afoe
 * 26-11-29| 0.30| Header layout as in all files, function headers, English comments,       | cla
 *         |     | renamed to qcc_native_bridge_q9.c, entry points to q9_exec_module*       |
 * 26-12-02| 0.31| _os_create stores a 16-bit path number                                   | cla
 * 26-12-13| 0.32| _os_load with the qclib signature (name, &head, &entry, mode, &type_lang, | cla
 *         |     | &attr_rev, color): the old one gave no header, so every stage "failed"   |
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int _os_load(const char *name, void **head, void **entry, unsigned long mode,
		    unsigned short *type_lang, unsigned short *attr_rev, unsigned long color);
extern int _os_unlink(void *module);

#define Q9_LOAD_MODE 1               /* Q$Load access mode: read */
extern int _os_fork(int typelang, long addmem, long paramsize, int numpaths,
		    int priority, char *name, char *params);
extern int _os_wait(int *status);
extern int _os_create(char *name, int mode, unsigned short *path, int perms);
extern int _os_close(int path);
extern int _os_dup(int path);

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_append
 * Description: Append a string to a 255-byte path buffer.
 * Parameter:   char *dst                             destination buffer
 *              int used                              bytes already used
 *              const char *src                       string to append
 * Return:      int                                   new length, -1 if the buffer overflows
 *-------------------------------------------------------------------------------------------------*/
static int q9_append(char *dst, int used, const char *src)
{
	int i;
	i = 0;
	while (src[i] != '\0') {
		if (used >= 254) return -1;
		dst[used] = src[i];
		++used;
		++i;
	}
	return used;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_append_offset
 * Description: Append one big-endian 32-bit argument offset to the parameter block. The startup
 *              module q9_start expects a string area followed by a table of 32-bit offsets
 *              (argv[1..n], argv[0] sentinel, envp sentinel, final sentinel); it walks that table
 *              backwards and turns the offsets into argv pointers in place.
 * Parameter:   char *dst                             parameter block
 *              int used                              bytes already used
 *              int offset                            offset of the argument string
 * Return:      int                                   new length, -1 on overflow or bad offset
 *-------------------------------------------------------------------------------------------------*/
static int q9_append_offset(char *dst, int used, int offset)
{
	if (used > 508 || offset < 0 || offset > 65535) return -1;
	dst[used++] = 0;
	dst[used++] = 0;
	dst[used++] = (char)((offset >> 8) & 255);
	dst[used++] = (char)(offset & 255);
	return used;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_module
 * Description: Load a command module, fork it with the given arguments and wait for it. The
 *              kernel's F$Load service lets the I/O manager load and validate the module; F$Fork
 *              then starts its resident module-directory entry. Compiler stages are searched in
 *              /dd/CMDS_QCC and receive the structured argv block of the startup module; system
 *              commands from /dd/CMDS receive a classic blank-separated, CR-terminated
 *              parameter line instead.
 * Parameter:   const char *module                    module name or absolute path
 *              char **argv                           NULL-terminated argument vector
 *              char **environment                    unused; the child gets no environment yet
 * Return:      int                                   child exit status, negative on error
 *-------------------------------------------------------------------------------------------------*/
int q9_exec_module(const char *module, char **argv, char **environment)
{
	char load_path[256];
	char parameters[512];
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
	(void)environment;

	if (module == 0 || argv == 0) return -1;
	used = 0;
	if (module[0] == '/') {
		used = q9_append(load_path, used, module);
	} else {
		used = q9_append(load_path, used, "/dd/CMDS_QCC/");
		if (used >= 0) used = q9_append(load_path, used, module);
	}
	if (used < 0) return -1;
	load_path[used] = '\0';

	used = 0;
	arg_count = 0;
	for (i = 1; argv[i] != 0; ++i) {
		if (arg_count >= 32 || used >= 480) return -1;
		arg_offsets[arg_count++] = used;
		for (j = 0; argv[i][j] != '\0'; ++j) {
			if (used >= 480) return -1;
			parameters[used++] = argv[i][j];
		}
		if (used >= 480) return -1;
		parameters[used++] = '\0';
	}
	if (used & 1) parameters[used++] = '\0';
	/* the startup module scans the environment terminator first, then walks the argv
	 * offsets backwards.  Therefore argv's zero sentinel belongs before the
	 * offsets in memory; the other two zero longwords follow them. */
	if (used > 508) return -1;
	for (j = 0; j < 4; ++j) parameters[used++] = '\0';
	for (i = 0; i < arg_count; ++i) {
		used = q9_append_offset(parameters, used, arg_offsets[i]);
		if (used < 0) return -1;
	}
	if (used > 504) return -1;
	for (i = 0; i < 8; ++i) parameters[used++] = '\0';
	param_size = used;
	header = 0;
	legacy_params = 0;
	rc = _os_load(load_path, &header, 0, Q9_LOAD_MODE, 0, 0, 0);
	if (rc != 0 || header == 0) {
		/* Compiler stages live in CMDS_QCC; system utilities such as
		 * makdir, copy and del live in the normal command directory. */
		if (module[0] == '/') return -1;
		used = 0;
		used = q9_append(load_path, used, "/dd/CMDS/");
		if (used < 0) return -1;
		used = q9_append(load_path, used, module);
		if (used < 0) return -1;
		load_path[used] = '\0';
		header = 0;
		rc = _os_load(load_path, &header, 0, Q9_LOAD_MODE, 0, 0, 0);
		if (rc != 0 || header == 0) return -1;
		legacy_params = 1;
	}
	if (legacy_params) {
		/* System commands consume a CR-terminated raw parameter line;
		 * unlike C tools using the startup module they do not use the
		 * structured argv table. */
		used = 0;
		for (i = 1; argv[i] != 0; ++i) {
			if (i != 1) {
				if (used >= 510) return -1;
				parameters[used++] = ' ';
			}
			for (j = 0; argv[i][j] != '\0'; ++j) {
				if (used >= 510) return -1;
				parameters[used++] = argv[i][j];
			}
		}
		parameters[used++] = 13;
		param_size = used;
	}

	/* Fork's name lookup uses the resident module name, so pass the configured
	 * command name (not the filesystem path used for F$Load). */
	pid = _os_fork(0, 0L, (long)param_size, 3, 0, (char *)module,
		       parameters);
	if (pid < 0) {
		_os_unlink(header);
		return pid;
	}
	status = 0;
	pid = _os_wait(&status);
	_os_unlink(header);
	if (pid < 0) return -1;
	return status;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_exec_module_stdout
 * Description: Run a module with its standard output redirected into a file, without relying
 *              on qclib's freopen. The caller's stdout is duplicated, the destination is created,
 *              and I$Dup's lowest-free-path rule installs it as path 1 for the child. Afterwards
 *              the original stdout is restored.
 * Parameter:   const char *module                    module name or absolute path
 *              char **argv                           NULL-terminated argument vector
 *              char **environment                    passed on to q9_exec_module
 *              const char *path                      file that receives standard output
 * Return:      int                                   child exit status, negative on error
 *-------------------------------------------------------------------------------------------------*/
int q9_exec_module_stdout(const char *module, char **argv, char **environment,
		      const char *path)
{
	int saved_stdout;
	unsigned short created;          /* path number as _os_create stores it (16 bits) */
	int output_path;
	int installed;
	int result;

	if (path == 0) return -1;
	saved_stdout = _os_dup(1);
	if (saved_stdout < 0) return -1;
	created = 0;
	if (_os_create((char *)path, 2, &created, 0x03) != 0 || created == 0) {
		_os_close(saved_stdout);
		return -1;
	}
	output_path = created;
	if (_os_close(1) != 0) {
		_os_close(output_path);
		_os_dup(saved_stdout);
		_os_close(saved_stdout);
		return -1;
	}
	installed = _os_dup(output_path);
	_os_close(output_path);
	if (installed != 1) {
		if (installed >= 0) _os_close(installed);
		_os_dup(saved_stdout);
		_os_close(saved_stdout);
		return -1;
	}
	result = q9_exec_module(module, argv, environment);
	_os_close(1);
	installed = _os_dup(saved_stdout);
	_os_close(saved_stdout);
	if (installed != 1) return -1;
	return result;
}
