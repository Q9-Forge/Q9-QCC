/*****************************************************************************
 * File:        extra_errno.c
 * Description: strerror and perror: short texts for the system error codes
 *              and the C errno values EDOM/ERANGE; errno itself is the
 *              per-process "errno" of the startup code (extra_perror.a).
 * Owner:       afoe, cla
 * Version:     1.1
 * Date:        2026-12-06
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-18  cla   Created; before, strerror knew three codes and
 *                         perror always printed "Unknown error".
 *   2   2026-12-06  ada   Built with -regabi: strerror and perror with
 *                         ordinary prototypes, extra_strerror.a and the
 *                         perror adapter in extra_perror.a removed.
 *
 * Notes:
 *   - Own short texts, written from the code meanings (no copy of a
 *     reference error-message file).
 *   - Unknown codes give "Error <n>" in a per-process buffer.
 *****************************************************************************/

/* extra_perror.a */
extern int *_q9_errnop(void);
/* file.c */
extern int qf_out(int p, char *buf, int n);

char qe_ebuf[24];               /* "Error <n>" for unknown codes */

/* Function: qe_text
 * Text of an error code.
 * Parameters: n code.
 * Returns: Text, or 0 if the code has none. */
char *qe_text(int n)
{
	switch (n) {
	case 0: return "No error";
	case 1: return "Process aborted";
	case 2: return "Keyboard quit";
	case 3: return "Keyboard interrupt";
	case 4: return "Modem hangup";
	case 33: return "Argument out of domain";
	case 34: return "Result out of range";
	case 102: return "Bus error";
	case 103: return "Address error";
	case 104: return "Illegal instruction";
	case 105: return "Zero divide";
	case 164: return "No permission";
	case 200: return "Path table full";
	case 201: return "Illegal path number";
	case 203: return "Illegal mode";
	case 204: return "Device table full";
	case 205: return "Illegal module header";
	case 206: return "Module directory full";
	case 207: return "Memory full";
	case 208: return "Illegal service request";
	case 209: return "Module busy";
	case 211: return "End of file";
	case 214: return "File not accessible";
	case 215: return "Bad path name";
	case 216: return "Path name not found";
	case 218: return "File already exists";
	case 220: return "Carrier lost";
	case 221: return "Module not found";
	case 224: return "Illegal process number";
	case 226: return "No children";
	case 228: return "Process aborted";
	case 229: return "Process table full";
	case 232: return "Incorrect module CRC";
	case 234: return "Non-executable module";
	case 235: return "Bad name";
	case 237: return "RAM full";
	case 238: return "Directory not empty";
	case 240: return "Illegal drive number";
	case 241: return "Bad sector";
	case 242: return "Write protect";
	case 244: return "Read error";
	case 245: return "Write error";
	case 246: return "Not ready";
	case 247: return "Seek error";
	case 248: return "Media full";
	case 249: return "Wrong type";
	case 250: return "Device busy";
	case 252: return "Record locked";
	case 253: return "File busy";
	case 254: return "I/O deadlock";
	case 255: return "Format protected";
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    strerror
 * Description: Text of a system error code or of a C errno value.
 * Parameter:   int n                                 error code
 * Return:      char *                                the text; "Error <n>" in an own buffer for unknown codes
 *-------------------------------------------------------------------------------------------------*/
char *strerror(int n)
{
	char *t;
	char d[12];
	int k;
	int i;

	t = qe_text(n);
	if (t != 0)
		return t;
	qe_ebuf[0] = 'E';
	qe_ebuf[1] = 'r';
	qe_ebuf[2] = 'r';
	qe_ebuf[3] = 'o';
	qe_ebuf[4] = 'r';
	qe_ebuf[5] = ' ';
	i = 6;
	if (n < 0) {
		qe_ebuf[i] = '-';
		i++;
		n = -n;
	}
	k = 0;
	do {
		d[k] = (char)('0' + n % 10);
		n = n / 10;
		k++;
	} while (n > 0 && k < 11);
	while (k > 0) {
		k--;
		qe_ebuf[i] = d[k];
		i++;
	}
	qe_ebuf[i] = 0;
	return qe_ebuf;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    perror
 * Description: Write "s: text" (or only the text) and a line end to stderr; the text belongs to
 *              errno.
 * Parameter:   char *s                               prefix, or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void perror(char *s)
{
	char line[160];
	char *t;
	int n;

	n = 0;
	if (s != 0 && s[0] != 0) {
		while (*s != 0 && n < 100) {
			line[n] = *s;
			n++;
			s++;
		}
		line[n] = ':';
		line[n + 1] = ' ';
		n = n + 2;
	}
	t = strerror(*_q9_errnop());
	while (*t != 0 && n < 157) {
		line[n] = *t;
		n++;
		t++;
	}
	line[n] = 10;
	n++;
	qf_out(2, line, n);
}
