/*-------------------------------------------------------------------------------------------------
 * File:        inet.c
 *
 * Description: Internet address helpers, shared by all CPUs: htonl, htons, ntohl, ntohs,
 *              inet_addr, inet_ntoa. The byte order of the CPU is found at run time, so the same
 *              code is right on big-endian (68k) and little-endian (x86) CPUs.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version, from the x86 inet.c: byte order found at run time,      | cla
 *         |     | inet_ntoa without sprintf and without a static local                     |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#define Q9_INADDR_NONE 4294967295U

struct in_addr {
	unsigned int s_addr;
};

/* Text of the last inet_ntoa call (per process on 68k, where the library is built with
   -remotedata). */
char q9_inet_text[16];

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_big_endian
 * Description: Whether the CPU stores the most significant byte first.
 * Parameter:   none
 * Return:      int                                   1 for big-endian, 0 for little-endian
 *-------------------------------------------------------------------------------------------------*/
static int q9_big_endian(void)
{
	unsigned int one;
	unsigned char *p;

	one = 1;
	p = (unsigned char *) &one;
	if (p[0] == 0)
		return 1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    htonl
 * Description: Host to network byte order (most significant byte first) for 32 bits.
 * Parameter:   unsigned int value                    value in host order
 * Return:      unsigned int                          value in network order
 *-------------------------------------------------------------------------------------------------*/
unsigned int htonl(unsigned int value)
{
	if (q9_big_endian())
		return value;
	return ((value & 255) << 24) | ((value & 65280) << 8) | ((value >> 8) & 65280) |
	       ((value >> 24) & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ntohl
 * Description: Network to host byte order for 32 bits.
 * Parameter:   unsigned int value                    value in network order
 * Return:      unsigned int                          value in host order
 *-------------------------------------------------------------------------------------------------*/
unsigned int ntohl(unsigned int value)
{
	return htonl(value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    htons
 * Description: Host to network byte order for 16 bits.
 * Parameter:   unsigned int value                    value in host order (low 16 bits)
 * Return:      unsigned int                          value in network order
 *-------------------------------------------------------------------------------------------------*/
unsigned int htons(unsigned int value)
{
	value = value & 65535;
	if (q9_big_endian())
		return value;
	return ((value & 255) << 8) | ((value >> 8) & 255);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ntohs
 * Description: Network to host byte order for 16 bits.
 * Parameter:   unsigned int value                    value in network order (low 16 bits)
 * Return:      unsigned int                          value in host order
 *-------------------------------------------------------------------------------------------------*/
unsigned int ntohs(unsigned int value)
{
	return htons(value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_inet_digit
 * Description: Value of a digit in base 8, 10 or 16.
 * Parameter:   int c                                 character
 * Return:      int                                   0..15, or 99 for no digit
 *-------------------------------------------------------------------------------------------------*/
static int q9_inet_digit(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return 99;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    inet_addr
 * Description: Convert dotted notation (a.b.c.d, a.b.c, a.b or a; each part decimal, octal with
 *              0 or hexadecimal with 0x) to an address in network order. Trailing blanks, tabs
 *              and line ends are allowed.
 * Parameter:   char *text                            address text
 * Return:      unsigned int                          address, or 4294967295 on error
 *-------------------------------------------------------------------------------------------------*/
unsigned int inet_addr(char *text)
{
	unsigned int parts[4];
	unsigned int value;
	unsigned int limit;
	int count;
	int base;
	int digit;
	int digits;
	int more;

	if (text == 0)
		return Q9_INADDR_NONE;
	count = 0;
	more = 1;
	value = 0;
	while (more) {
		value = 0;
		base = 10;
		digits = 0;
		if (*text == '0') {
			base = 8;
			digits = 1;
			text++;
			if (*text == 'x' || *text == 'X') {
				base = 16;
				digits = 0;
				text++;
			}
		}
		while (1) {
			digit = q9_inet_digit(*text & 255);
			if (digit >= 99)
				break;
			if (digit >= base)
				return Q9_INADDR_NONE;
			if (value > (Q9_INADDR_NONE - (unsigned int) digit) / (unsigned int) base)
				return Q9_INADDR_NONE;
			value = value * (unsigned int) base + (unsigned int) digit;
			digits++;
			text++;
		}
		if (digits == 0 || count >= 4)
			return Q9_INADDR_NONE;
		parts[count] = value;
		count++;
		if (*text != '.') {
			more = 0;
		} else {
			if (value > 255 || count >= 4)
				return Q9_INADDR_NONE;
			text++;
		}
	}
	while (*text == ' ' || *text == 9 || *text == 13 || *text == 10)
		text++;
	if (*text != 0)
		return Q9_INADDR_NONE;
	limit = 255;
	if (count == 1)
		limit = Q9_INADDR_NONE;
	if (count == 2)
		limit = 16777215;
	if (count == 3)
		limit = 65535;
	if (value > limit)
		return Q9_INADDR_NONE;
	if (count == 2)
		value = value | (parts[0] << 24);
	if (count == 3)
		value = value | (parts[0] << 24) | (parts[1] << 16);
	if (count == 4)
		value = value | (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8);
	return htonl(value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_inet_part
 * Description: Append the decimal text of a number 0..255.
 * Parameter:   char *p                               write position
 *              unsigned int n                        number
 * Return:      char *                                position after the digits
 *-------------------------------------------------------------------------------------------------*/
static char *q9_inet_part(char *p, unsigned int n)
{
	if (n >= 100) {
		*p = '0' + n / 100;
		p++;
	}
	if (n >= 10) {
		*p = '0' + (n / 10) % 10;
		p++;
	}
	*p = '0' + n % 10;
	p++;
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    inet_ntoa
 * Description: Dotted decimal text of an address in network order. The text is overwritten by
 *              the next call.
 * Parameter:   struct in_addr address                address
 * Return:      char *                                text
 *-------------------------------------------------------------------------------------------------*/
char *inet_ntoa(struct in_addr address)
{
	unsigned int value;
	char *p;

	value = ntohl(address.s_addr);
	p = q9_inet_part(q9_inet_text, (value >> 24) & 255);
	*p = '.';
	p = q9_inet_part(p + 1, (value >> 16) & 255);
	*p = '.';
	p = q9_inet_part(p + 1, (value >> 8) & 255);
	*p = '.';
	p = q9_inet_part(p + 1, value & 255);
	*p = 0;
	return q9_inet_text;
}
