/*-------------------------------------------------------------------------------------------------
 * File:        inet.c
 *
 * Description: Byte order conversion (host is little endian, network big endian) and IPv4 text
 *              conversion for the x86 C library. No system service is needed.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

#define Q9_INADDR_NONE 0xffffffffU

/*-------------------------------------------------------------------------------------------------
 * Function:    htonl
 * Description: Convert a 32-bit value from host to network byte order.
 * Parameter:   unsigned int value                    host value
 * Return:      unsigned int                          network value
 *-------------------------------------------------------------------------------------------------*/
unsigned int htonl(unsigned int value)
{
	return ((value & 255U) << 24) | ((value & 65280U) << 8) |
	       ((value >> 8) & 65280U) | ((value >> 24) & 255U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    htons
 * Description: Convert a 16-bit value from host to network byte order.
 * Parameter:   unsigned short value                  host value
 * Return:      unsigned short                        network value
 *-------------------------------------------------------------------------------------------------*/
unsigned short htons(unsigned short value)
{
	return ((value & 255U) << 8) | ((value >> 8) & 255U);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ntohl
 * Description: Convert a 32-bit value from network to host byte order.
 * Parameter:   unsigned int value                    network value
 * Return:      unsigned int                          host value
 *-------------------------------------------------------------------------------------------------*/
unsigned int ntohl(unsigned int value)
{
	return htonl(value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ntohs
 * Description: Convert a 16-bit value from network to host byte order.
 * Parameter:   unsigned short value                  network value
 * Return:      unsigned short                        host value
 *-------------------------------------------------------------------------------------------------*/
unsigned short ntohs(unsigned short value)
{
	return htons(value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    inet_addr
 * Description: Convert IPv4 dotted notation with one to four parts (a, a.b, a.b.c, a.b.c.d); each
 *              part may
 *              be decimal, octal (0) or hexadecimal (0x). Overflow is refused before it happens.
 * Parameter:   const char *text                      address text, trailing white space allowed
 * Return:      unsigned int                          address in network byte order, or 0xffffffff on error
 *-------------------------------------------------------------------------------------------------*/
unsigned int inet_addr(const char *text)
{
	unsigned int parts[4], value, limit;
	int count = 0, base, digit, digits;

	if (!text)
		return Q9_INADDR_NONE;
	for (;;) {
		value = 0;
		base = 10;
		digits = 0;
		if (*text == '0') {
			base = 8;
			digits = 1;
			++text;
			if (*text == 'x' || *text == 'X') {
				base = 16;
				digits = 0;
				++text;
			}
		}
		for (;;) {
			if (*text >= '0' && *text <= '9')
				digit = *text - '0';
			else if (*text >= 'a' && *text <= 'f')
				digit = *text - 'a' + 10;
			else if (*text >= 'A' && *text <= 'F')
				digit = *text - 'A' + 10;
			else
				break;
			if (digit >= base || value > (Q9_INADDR_NONE - (unsigned int)digit) / (unsigned int)base)
				return Q9_INADDR_NONE;
			value = value * base + digit;
			++digits;
			++text;
		}
		if (!digits || count >= 4)
			return Q9_INADDR_NONE;
		parts[count++] = value;
		if (*text != '.')
			break;
		if (value > 255U || count >= 4)
			return Q9_INADDR_NONE;
		++text;
	}
	while (*text == ' ' || *text == '\t' || *text == 13 || *text == 10)
		++text;
	if (*text)
		return Q9_INADDR_NONE;
	limit = count == 1 ? 0xffffffffU : (count == 2 ? 0xffffffU : (count == 3 ? 65535U : 255U));
	if (value > limit)
		return Q9_INADDR_NONE;
	if (count == 2)
		value |= parts[0] << 24;
	else if (count == 3)
		value |= (parts[0] << 24) | (parts[1] << 16);
	else if (count == 4)
		value |= (parts[0] << 24) | (parts[1] << 16) | (parts[2] << 8);
	return htonl(value);
}

struct in_addr { unsigned int s_addr; };
extern int sprintf(char *, const char *, ...);

/*-------------------------------------------------------------------------------------------------
 * Function:    inet_ntoa
 * Description: Convert an IPv4 address to dotted decimal text.
 * Parameter:   struct in_addr address                address in network byte order
 * Return:      char *                                static text buffer
 *-------------------------------------------------------------------------------------------------*/
char *inet_ntoa(struct in_addr address)
{
	static char text[16];
	unsigned int value = ntohl(address.s_addr);

	sprintf(text, "%u.%u.%u.%u", value >> 24, (value >> 16) & 255U, (value >> 8) & 255U, value & 255U);
	return text;
}
