/*-------------------------------------------------------------------------------------------------
 * File:        06_strings.c
 *
 * Description: Demonstrate string literals and character access.
 * Owner:       Q9-Forge
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Document the example and its functions                                   | codex
 *---------+-----+--------------------------------------------------------------------------+------
 */
/*-------------------------------------------------------------------------------------------------
 * Function:    first_char
 * Description: Return the first character of a literal.
 * Parameter:   void                                  no parameters
 * Return:      int                                   character value
 *-------------------------------------------------------------------------------------------------*/
int first_char(void) {
    return "Hallo"[0];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    greeting
 * Description: Return the example greeting.
 * Parameter:   void                                  no parameters
 * Return:      char *                                greeting string
 *-------------------------------------------------------------------------------------------------*/
char *greeting(void) {
    return "Hallo, Q9!";
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the example.
 * Parameter:   void                                  no parameters
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(void) {
    char *s;
    putint(first_char()); /* expected: 72 ('H') */
    s = greeting();
    while (*s) {
        putchar(*s);
        s = s + 1;
    }
    putchar(10); /* line break */
    return 0;
}
