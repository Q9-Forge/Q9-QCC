/*-------------------------------------------------------------------------------------------------
 * File:        start_c.c
 *
 * Description: Q9-OS ARM64 C startup adapter. Splits the command-line parameter string from
 *              q9a_fork_params into argc/argv (respecting quotes and backslash escapes, matching
 *              Q9-Tools/ports/arm64/start.c) and calls main(argc, argv).
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial C startup adapter for Q9-QCLIB/arm64                             | agy
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stddef.h>
#include <stdio.h>

extern int main(int argc, char **argv);

int q9a_start_c(const char *parameters, void *startup) {
	static char text[4097];
	static char *argv[34];
	int argc;
	int n;
	char *in;
	char *out;

	(void)startup;
	n = 0;
	if (parameters != NULL) {
		while (parameters[n] != '\0' && n < 4096) {
			text[n] = parameters[n];
			n++;
		}
	}
	text[n] = '\0';

	argc = 1;
	argv[0] = "q9";
	in = text;
	out = text;

	while (*in != '\0') {
		int quote;
		while (*in == ' ' || *in == '\t' || *in == '\r' || *in == '\n') in++;
		if (*in == '\0') break;
		if (argc == 33) {
			fputs("Too many arguments\n", stderr);
			return 2;
		}
		argv[argc++] = out;
		quote = 0;
		while (*in != '\0' && (quote != 0 || (*in != ' ' && *in != '\t' && *in != '\r' && *in != '\n'))) {
			int c = (unsigned char)*in++;
			if (quote == 0 && (c == '\'' || c == '"')) {
				quote = c;
			} else if (quote != 0 && c == quote) {
				quote = 0;
			} else if (c == '\\' && *in != '\0') {
				*out++ = *in++;
			} else {
				*out++ = (char)c;
			}
		}
		if (quote != 0) {
			fputs("Unterminated quote\n", stderr);
			return 2;
		}
		while (*in == ' ' || *in == '\t' || *in == '\r' || *in == '\n') in++;
		*out++ = '\0';
	}
	argv[argc] = NULL;
	return main(argc, argv);
}
