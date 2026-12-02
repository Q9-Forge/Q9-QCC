/*-------------------------------------------------------------------------------------------------
 * File:        ctype.c
 *
 * Description: Character classification and case conversion of ctype.h for ASCII, shared by all
 *              CPUs. Only the low 8 bits of the argument are classified; characters from 128 on
 *              belong to no class.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version, from the x86 ctype.c and the 68k ctype.c and str.c      | cla
 *         |     | (same classes; written without ?: and character escapes)                 |
 *---------+-----+--------------------------------------------------------------------------+------
 */
#define Q9_ISCNTRL   1
#define Q9_ISUPPER   2
#define Q9_ISLOWER   4
#define Q9_ISDIGIT   8
#define Q9_ISSPACE  16
#define Q9_ISPUNCT  32
#define Q9_ISXDIGIT 64

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ctype_mask
 * Description: Class bit mask of a character (only the low 8 bits are used).
 * Parameter:   int ch                                character
 * Return:      int                                   combination of the Q9_IS* bits
 *-------------------------------------------------------------------------------------------------*/
static int q9_ctype_mask(int ch)
{
	int c;
	int m;

	c = ch & 255;
	m = 0;
	if (c < 32 || c == 127)
		m = m | Q9_ISCNTRL;
	if (c >= 'A' && c <= 'Z')
		m = m | Q9_ISUPPER;
	if (c >= 'a' && c <= 'z')
		m = m | Q9_ISLOWER;
	if (c >= '0' && c <= '9')
		m = m | Q9_ISDIGIT;
	if (c == ' ' || (c >= 9 && c <= 13))
		m = m | Q9_ISSPACE;
	if (c >= 33 && c <= 126 && (m & (Q9_ISUPPER | Q9_ISLOWER | Q9_ISDIGIT)) == 0)
		m = m | Q9_ISPUNCT;
	if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))
		m = m | Q9_ISXDIGIT;
	return m;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isalpha
 * Description: Test for a letter.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isalpha(int ch)
{
	return q9_ctype_mask(ch) & (Q9_ISUPPER | Q9_ISLOWER);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isalnum
 * Description: Test for a letter or digit.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isalnum(int ch)
{
	return q9_ctype_mask(ch) & (Q9_ISUPPER | Q9_ISLOWER | Q9_ISDIGIT);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isspace
 * Description: Test for white space (blank, tab, line feed, vertical tab, form feed, return).
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isspace(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISSPACE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isprint
 * Description: Test for a printable character, blank included.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isprint(int ch)
{
	int c;

	c = ch & 255;
	if (c >= 32 && c <= 126)
		return q9_ctype_mask(c);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isdigit
 * Description: Test for a decimal digit.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isdigit(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISDIGIT;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isupper
 * Description: Test for an uppercase letter.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isupper(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISUPPER;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    islower
 * Description: Test for a lowercase letter.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int islower(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISLOWER;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isxdigit
 * Description: Test for a hexadecimal digit.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isxdigit(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISXDIGIT;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    iscntrl
 * Description: Test for a control character (0..31 and 127).
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int iscntrl(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISCNTRL;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isgraph
 * Description: Test for a printable character other than blank.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isgraph(int ch)
{
	return q9_ctype_mask(ch) & (Q9_ISPUNCT | Q9_ISUPPER | Q9_ISLOWER | Q9_ISDIGIT);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ispunct
 * Description: Test for a punctuation character (printable, not blank, letter or digit).
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int ispunct(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISPUNCT;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    tolower
 * Description: Convert an uppercase letter to lowercase; other values are returned unchanged.
 * Parameter:   int ch                                character
 * Return:      int                                   converted character
 *-------------------------------------------------------------------------------------------------*/
int tolower(int ch)
{
	if (ch >= 'A' && ch <= 'Z')
		return ch + 32;
	return ch;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    toupper
 * Description: Convert a lowercase letter to uppercase; other values are returned unchanged.
 * Parameter:   int ch                                character
 * Return:      int                                   converted character
 *-------------------------------------------------------------------------------------------------*/
int toupper(int ch)
{
	if (ch >= 'a' && ch <= 'z')
		return ch - 32;
	return ch;
}
