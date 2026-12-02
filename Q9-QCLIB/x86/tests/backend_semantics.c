/*-------------------------------------------------------------------------------------------------
 * File:        backend_semantics.c
 *
 * Description: Code generator test for the x86 backend: runs under QEMU through
 *              run_backend_semantics.py (needs external_pair from an assembler file).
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
 * 26-11-30| 0.20| Migration: English, neutral wording, headers, named constants            | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int declared_pair(int, int);
extern int declared_pair(int, int);
/*-------------------------------------------------------------------------------------------------
 * Function:    call_before_definition
 * Description: Call a function that is declared before it is defined.
 * Parameter:   none
 * Return:      int                                   89
 *-------------------------------------------------------------------------------------------------*/
int call_before_definition(void)
{
	return declared_pair(8, 9);
}
/*-------------------------------------------------------------------------------------------------
 * Function:    declared_pair
 * Description: Combine two digits.
 * Parameter:   int a                                 tens
 *              int b                                 units
 * Return:      int                                   a * 10 + b
 *-------------------------------------------------------------------------------------------------*/
int declared_pair(int a, int b)
{
	return a * 10 + b;
}
extern int external_pair(int, int);
/*-------------------------------------------------------------------------------------------------
 * Function:    pair
 * Description: Combine two digits (target for direct and indirect calls).
 * Parameter:   int a                                 tens
 *              int b                                 units
 * Return:      int                                   a * 10 + b
 *-------------------------------------------------------------------------------------------------*/
int pair(int a, int b)
{
	return a * 10 + b;
}
/*-------------------------------------------------------------------------------------------------
 * Function:    pass
 * Description: Return a pointer unchanged.
 * Parameter:   int *p                                pointer
 * Return:      int *                                 p
 *-------------------------------------------------------------------------------------------------*/
int *pass(int *p)
{
	return p;
}
/*-------------------------------------------------------------------------------------------------
 * Function:    static_pair
 * Description: Combine two numbers (static callback target).
 * Parameter:   int a                                 hundreds
 *              int b                                 units
 * Return:      int                                   a * 100 + b
 *-------------------------------------------------------------------------------------------------*/
static int static_pair(int a, int b)
{
	return a * 100 + b;
}
struct inner {
	int padding;
	int value;
};
struct outer {
	int padding;
	struct inner nested;
};
unsigned char global_byte;
unsigned short global_half;
/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Check calling convention, stack cleanup, callbacks, pointer returns, field
 *              addresses, local arrays and byte/word stores of the x86 code generator.
 * Parameter:   none
 * Return:      int                                   0 if all checks pass, else the number of the failed check
 *-------------------------------------------------------------------------------------------------*/
int main(void)
{
	int a[4];
	int *p;
	unsigned short h;
	unsigned char c;
	int (*old_callback)();
	int (*callback)(int, int);
	int *(*pointer_callback)(int *);
	struct outer object;
	struct outer *object_pointer;
	struct outer records[2];
	struct outer *record_pointers[2];
	a[0] = 7;
	a[1] = 11;
	a[2] = 13;
	a[3] = 17;
	p = a;
	if (pair(2, 3) != 23)
		return 1;
	if (call_before_definition() != 89 || declared_pair(7, 8) != 78)
		return 20;
	if (external_pair(4, 5) != 45)
		return 2;
	if (*(p + 2) != 13)
		return 3;
	if (p[2] != 13)
		return 8;
	if (*(2 + p) != 13)
		return 4;
	if ((p + 3) - p != 3)
		return 5;
	if (pass(p) != p)
		return 6;
	h = 65535;
	if (h != 65535)
		return 7;
	old_callback = pair;
	if (old_callback(4, 6) != 46)
		return 18;
	callback = pair;
	if (callback(6, 7) != 67)
		return 9;
	callback = static_pair;
	if (callback(3, 5) != 305)
		return 10;
	callback = external_pair;
	if (callback(7, 8) != 78)
		return 11;
	pointer_callback = pass;
	if (pointer_callback(p) != p)
		return 12;
	object_pointer = &object;
	p = &object.nested.value;
	*p = 1234;
	if (object.nested.value != 1234)
		return 13;
	if (&object_pointer->nested.value != p)
		return 14;
	c = 511;
	if (c != 255)
		return 15;
	global_byte = 513;
	if (global_byte != 1)
		return 16;
	global_half = 65539;
	if (global_half != 3)
		return 17;
	object_pointer = &records[1];
	object_pointer->nested.value = 987;
	record_pointers[0] = &object;
	record_pointers[1] = &records[1];
	object_pointer = record_pointers[1];
	if (object_pointer->nested.value != 987)
		return 19;
	return 0;
}
