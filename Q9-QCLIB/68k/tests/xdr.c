/*-------------------------------------------------------------------------------------------------
 * File:        xdr.c
 *
 * Description: Exercise the XDR memory streams: encode ints, a string, opaque data, an int array
 *              (xdr_array with the library function xdr_int as filter, called through a pointer)
 *              and an optional int (xdr_pointer); print the encoded bytes and decode them again.
 *              The encoding is standard, so tests/libc68k.sh compares the CASE lines with the RPC
 *              library of the host.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#ifdef _Q9
#include <RPC/rpc.h>
extern int xdr_int(XDR *stream, int *value);
extern int xdr_string(XDR *stream, char **text, unsigned int maximum);
extern int xdr_array(XDR *stream, char **array, unsigned int *count, unsigned int maximum,
                     unsigned int size, xdrproc_t filter);
extern int xdr_pointer(XDR *stream, char **object, unsigned int size, xdrproc_t filter);
#else
#include <rpc/rpc.h>
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:    dump
 * Description: Print the first n bytes of the buffer.
 * Parameter:   char *tag                             case name
 *              char *buf                             buffer
 *              int n                                 number of bytes
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void dump(char *tag, char *buf, int n)
{
    int i;

    printf("CASE %s %d:", tag, n);
    for (i = 0; i < n; i++)
        printf(" %d", buf[i] & 255);
    printf("\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the encode and decode cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    char buf[128];
    XDR x;
    int a;
    int b;
    char *s;
    char *t;
    char raw[3];
    int arr[3];
    int *ap;
    char *aptr;
    unsigned int n;
    int opt;
    int *op;
    char *optr;
    int i;

    for (i = 0; i < 128; i++)
        buf[i] = 85;
    xdrmem_create(&x, buf, 128, XDR_ENCODE);
    a = -2;
    b = 305419896;
    s = "Q9 rpc";
    raw[0] = 1; raw[1] = 2; raw[2] = 3;
    arr[0] = 7; arr[1] = -1; arr[2] = 65536;
    aptr = (char *) arr;
    n = 3;
    opt = 42;
    optr = (char *) &opt;
    printf("CASE enc %d %d %d %d %d %d\n", xdr_int(&x, &a) != 0, xdr_int(&x, &b) != 0,
           xdr_string(&x, &s, 100) != 0, xdr_opaque(&x, raw, 3) != 0,
           xdr_array(&x, &aptr, &n, 10, sizeof(int), (xdrproc_t) xdr_int) != 0,
           xdr_pointer(&x, &optr, sizeof(int), (xdrproc_t) xdr_int) != 0);
    dump("bytes", buf, (int) xdr_getpos(&x));

    xdrmem_create(&x, buf, 128, XDR_DECODE);
    a = 0;
    b = 0;
    t = 0;
    raw[0] = 0; raw[1] = 0; raw[2] = 0;
    ap = 0;
    aptr = 0;
    n = 0;
    op = 0;
    optr = 0;
    printf("CASE dec %d %d %d %d %d %d\n", xdr_int(&x, &a) != 0, xdr_int(&x, &b) != 0,
           xdr_string(&x, &t, 100) != 0, xdr_opaque(&x, raw, 3) != 0,
           xdr_array(&x, &aptr, &n, 10, sizeof(int), (xdrproc_t) xdr_int) != 0,
           xdr_pointer(&x, &optr, sizeof(int), (xdrproc_t) xdr_int) != 0);
    ap = (int *) aptr;
    op = (int *) optr;
    printf("CASE values %d %d [%s] %d %d %d\n", a, b, t, raw[0], raw[1], raw[2]);
    printf("CASE array %u %d %d %d\n", n, ap[0], ap[1], ap[2]);
    printf("CASE optional %d\n", *op);
    printf("CASE pos %u\n", (unsigned int) xdr_getpos(&x));
    xdrmem_create(&x, buf, 6, XDR_DECODE);
    printf("CASE short %d %d\n", xdr_int(&x, &a) != 0, xdr_int(&x, &b) != 0);
    printf("CASE done\n");
    return 0;
}
