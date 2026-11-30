/*-------------------------------------------------------------------------------------------------
 * File:        ctype.c
 *
 * Description: ASCII character classification.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-09-14| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/* The classification functions return the bit mask of the class instead of a plain boolean; any
 * nonzero value means true. The bits are
 *    1   ISCNTRL
 *    2   ISUPPER
 *    4   ISLOWER
 *    8   ISDIGIT
 *   16   ISSPACE
 *   32   ISPUNCT
 *   64   ISXDIGIT
 * Each function returns the corresponding mask when the class applies, otherwise 0.
 */

#define C_ISCNTRL  1
#define C_ISUPPER  2
#define C_ISLOWER  4
#define C_ISDIGIT  8
#define C_ISSPACE  16
#define C_ISPUNCT  32
#define C_ISXDIGIT 64

static int ctype_mask_of(int ch);

/* Direct C entries for the classification tests. */
static int ctype_mask_of(int ch);

/*-------------------------------------------------------------------------------------------------
 * Function:    iscntrl_c
 * Description: Test whether a character is a control character (direct C entry).
 * Parameter:   int ch                                character
 * Return:      int                                   mask of C_ISCNTRL, or 0
 *-------------------------------------------------------------------------------------------------*/
int iscntrl_c(int ch) { return ctype_mask_of(ch) & C_ISCNTRL; }

/*-------------------------------------------------------------------------------------------------
 * Function:    isupper_c
 * Description: Test whether a character is an uppercase letter (direct C entry).
 * Parameter:   int ch                                character
 * Return:      int                                   mask of C_ISUPPER, or 0
 *-------------------------------------------------------------------------------------------------*/
int isupper_c(int ch) { return ctype_mask_of(ch) & C_ISUPPER; }

/*-------------------------------------------------------------------------------------------------
 * Function:    islower_c
 * Description: Test whether a character is a lowercase letter (direct C entry).
 * Parameter:   int ch                                character
 * Return:      int                                   mask of C_ISLOWER, or 0
 *-------------------------------------------------------------------------------------------------*/
int islower_c(int ch) { return ctype_mask_of(ch) & C_ISLOWER; }

/*-------------------------------------------------------------------------------------------------
 * Function:    isdigit_c
 * Description: Test whether a character is a decimal digit (direct C entry).
 * Parameter:   int ch                                character
 * Return:      int                                   mask of C_ISDIGIT, or 0
 *-------------------------------------------------------------------------------------------------*/
int isdigit_c(int ch) { return ctype_mask_of(ch) & C_ISDIGIT; }

/*-------------------------------------------------------------------------------------------------
 * Function:    isgraph_c
 * Description: Test whether a character is a printable character except space (direct C entry).
 * Parameter:   int ch                                character
 * Return:      int                                   mask of the graphic classes, or 0
 *-------------------------------------------------------------------------------------------------*/
int isgraph_c(int ch) { return ctype_mask_of(ch) & (C_ISPUNCT|C_ISUPPER|C_ISLOWER|C_ISDIGIT); }

/*-------------------------------------------------------------------------------------------------
 * Function:    ispunct_c
 * Description: Test whether a character is a punctuation character (direct C entry).
 * Parameter:   int ch                                character
 * Return:      int                                   mask of C_ISPUNCT, or 0
 *-------------------------------------------------------------------------------------------------*/
int ispunct_c(int ch) { return ctype_mask_of(ch) & C_ISPUNCT; }

/*-------------------------------------------------------------------------------------------------
 * Function:    ctype_mask_of
 * Description: Compute the class bit mask of a character (ASCII only).
 * Parameter:   int ch                                character; only the low byte is used
 * Return:      int                                   class bit mask
 *-------------------------------------------------------------------------------------------------*/
static int ctype_mask_of(int ch)
{
    int c = ch & 255;
    int m = 0;

    if (c < 32 || c == 127)
        m |= C_ISCNTRL;
    if (c >= 'A' && c <= 'Z')
        m |= C_ISUPPER;
    if (c >= 'a' && c <= 'z')
        m |= C_ISLOWER;
    if (c >= '0' && c <= '9')
        m |= C_ISDIGIT;
    if (c == ' ' || (c >= 9 && c <= 13))
        m |= C_ISSPACE;
    if ((c >= 33 && c <= 126) && !( (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ))
        m |= C_ISPUNCT;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') || (c >= 'a' && c <= 'f'))
        m |= C_ISXDIGIT;
    return m;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isalpha
 * Description: Test whether a character is a letter (body of the isalpha adapter in ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISUPPER | C_ISLOWER if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int isalpha(int *a)
{
    return ctype_mask_of(a[0]) & (C_ISUPPER | C_ISLOWER);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isalnum
 * Description: Test whether a character is a letter or digit (body of the isalnum adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   letter and digit bits if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int isalnum(int *a)
{
    return ctype_mask_of(a[0]) & (C_ISUPPER | C_ISLOWER | C_ISDIGIT);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isspace
 * Description: Test whether a character is white space (body of the isspace adapter in ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISSPACE if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int isspace(int *a)
{
    return ctype_mask_of(a[0]) & C_ISSPACE;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isprint
 * Description: Test whether a character is printable, including space (body of the isprint adapter
 *              in ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   full mask of the character if it applies,
 *                                                    else 0
 *-------------------------------------------------------------------------------------------------*/
int isprint(int *a)
{
    int c = a[0] & 255;
    if (c >= 32 && c <= 126)
        return ctype_mask_of(c);
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isdigit
 * Description: Test whether a character is a decimal digit (body of the isdigit adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISDIGIT if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int isdigit(int *a)
{
    return ctype_mask_of(a[0]) & C_ISDIGIT;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isupper
 * Description: Test whether a character is an uppercase letter (body of the isupper adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISUPPER if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int isupper(int *a)
{
    return ctype_mask_of(a[0]) & C_ISUPPER;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    islower
 * Description: Test whether a character is a lowercase letter (body of the islower adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISLOWER if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int islower(int *a)
{
    return ctype_mask_of(a[0]) & C_ISLOWER;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isxdigit
 * Description: Test whether a character is a hexadecimal digit (body of the isxdigit adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISXDIGIT if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int isxdigit(int *a)
{
    return ctype_mask_of(a[0]) & C_ISXDIGIT;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    iscntrl
 * Description: Test whether a character is a control character (body of the iscntrl adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISCNTRL if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int iscntrl(int *a)
{
    return ctype_mask_of(a[0]) & C_ISCNTRL;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    isgraph
 * Description: Test whether a character is printable, except space (body of the isgraph adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   graphic class bits if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int isgraph(int *a)
{
    int c = a[0] & 255;
    if (c > 32 && c <= 126)
        return ctype_mask_of(c) & (C_ISPUNCT | C_ISUPPER | C_ISLOWER | C_ISDIGIT);
    return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ispunct
 * Description: Test whether a character is a punctuation character (body of the ispunct adapter in
 *              ctype.a).
 * Parameter:   int *a                                argument frame: a[0] = character
 * Return:      int                                   C_ISPUNCT if it applies, else 0
 *-------------------------------------------------------------------------------------------------*/
int ispunct(int *a)
{
    return ctype_mask_of(a[0]) & C_ISPUNCT;
}
