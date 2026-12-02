/*-------------------------------------------------------------------------------------------------
 * File:        ctype.c
 *
 * Description: ASCII character classification for the x86 C library, same rules as the 68k qclib,
 *              normal i386 C calling convention. The tests return the class bit mask; any nonzero
 *              value means true.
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
#define Q9_ISCNTRL  1
#define Q9_ISUPPER  2
#define Q9_ISLOWER  4
#define Q9_ISDIGIT  8
#define Q9_ISSPACE 16
#define Q9_ISPUNCT 32
#define Q9_ISXDIGIT 64

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ctype_mask
 * Description: Compute the class bit mask of a character (only the low 8 bits are used).
 * Parameter:   int ch                                character
 * Return:      int                                   combination of the Q9_IS* bits
 *-------------------------------------------------------------------------------------------------*/
static int q9_ctype_mask(int ch)
{
	int c = ch & 255;
	int mask = 0;

	if (c < 32 || c == 127)
		mask |= Q9_ISCNTRL;
	if (c >= 'A' && c <= 'Z')
		mask |= Q9_ISUPPER;
	if (c >= 'a' && c <= 'z')
		mask |= Q9_ISLOWER;
	if (c >= '0' && c <= '9')
		mask |= Q9_ISDIGIT;
	if (c == ' ' || (c >= '\t' && c <= '\r'))
		mask |= Q9_ISSPACE;
	if (c >= 33 && c <= 126 && !(mask & (Q9_ISUPPER | Q9_ISLOWER | Q9_ISDIGIT)))
		mask |= Q9_ISPUNCT;
	if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))
		mask |= Q9_ISXDIGIT;
	return mask;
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
 * Description: Test for white space (blank, tab, newline, vertical tab, form feed, carriage
 *              return).
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isspace(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISSPACE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isprint
 * Description: Test for a printable character including blank.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int isprint(int ch)
{
	return (ch & 255) >= 32 && (ch & 255) <= 126 ? q9_ctype_mask(ch) : 0;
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
 * Description: Test for a control character.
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
 * Description: Test for a punctuation character.
 * Parameter:   int ch                                character
 * Return:      int                                   nonzero if true
 *-------------------------------------------------------------------------------------------------*/
int ispunct(int ch)
{
	return q9_ctype_mask(ch) & Q9_ISPUNCT;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    tolower
 * Description: Convert an uppercase letter to lowercase.
 * Parameter:   int ch                                character
 * Return:      int                                   converted character
 *-------------------------------------------------------------------------------------------------*/
int tolower(int ch)
{
	return ch >= 'A' && ch <= 'Z' ? ch + ('a' - 'A') : ch;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    toupper
 * Description: Convert a lowercase letter to uppercase.
 * Parameter:   int ch                                character
 * Return:      int                                   converted character
 *-------------------------------------------------------------------------------------------------*/
int toupper(int ch)
{
	return ch >= 'a' && ch <= 'z' ? ch - ('a' - 'A') : ch;
}
