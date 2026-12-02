/*-------------------------------------------------------------------------------------------------
 * File:        strerror.c
 *
 * Description: strerror of the x86 C library (one common text for now). The other string
 *              functions are in ../../common/string.c and string_more.c.
 * Owner:       afoe / cla
 * Version:     0.30
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version (as part of string.c)                                    | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 * 26-12-02| 0.30| Split from string.c; the string functions moved to ../../common          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */

/*-------------------------------------------------------------------------------------------------
 * Function:    strerror
 * Description: Text for an error number (one common text for now).
 * Parameter:   int err                               error number
 * Return:      char *                                error text
 *-------------------------------------------------------------------------------------------------*/
char *strerror(int err)
{
	(void)err;
	return "Q9 error";
}
