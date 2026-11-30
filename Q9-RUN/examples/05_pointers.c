/*-------------------------------------------------------------------------------------------------
 * File:        05_pointers.c
 *
 * Description: Demonstrate pointers and pointer arithmetic.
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
struct Node {
    int value;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    add_via_pointer
 * Description: Add two values through pointers.
 * Parameter:   int a                                 first value
 *              int b                                 second value
 * Return:      int                                   sum of the values
 *-------------------------------------------------------------------------------------------------*/
int add_via_pointer(int a, int b) {
    int *pa, *pb;
    pa = &a;
    pb = &b;
    return *pa + *pb;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bump_via_struct_pointer
 * Description: Increment a node value through a pointer.
 * Parameter:   struct Node *n                        node to update
 * Return:      int                                   updated value
 *-------------------------------------------------------------------------------------------------*/
int bump_via_struct_pointer(struct Node *n) {
    n->value = n->value + 1;
    return n->value;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    array_walk
 * Description: Sum an array using pointer arithmetic.
 * Parameter:   int *base                             first element
 *              int count                             number of elements
 * Return:      int                                   sum of the elements
 *-------------------------------------------------------------------------------------------------*/
int array_walk(int *base, int count) {
    int *p, *end, total;
    total = 0;
    p = base;
    end = base + count;
    while (p != end) {
        total = total + *p;
        p = p + 1;
    }
    return total;
}

int numbers[3];

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the example.
 * Parameter:   void                                  no parameters
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main(void) {
    struct Node n;
    n.value = 41;
    putint(add_via_pointer(4, 5));       /* expected: 9 */
    putint(bump_via_struct_pointer(&n)); /* expected: 42 */
    numbers[0] = 1; numbers[1] = 2; numbers[2] = 3;
    putint(array_walk(numbers, 3));      /* expected: 6 */
    return 0;
}
