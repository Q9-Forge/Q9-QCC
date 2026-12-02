/*-------------------------------------------------------------------------------------------------
 * File:        inet.c
 *
 * Description: Exercise htonl, htons, ntohl, ntohs, inet_addr and inet_ntoa. Byte order is shown
 *              through the bytes in memory, so the output is the same on any CPU. The output lines
 *              start with "CASE" so that tests/libc68k.sh can compare them with the host libc.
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
#include <SPF/BSD/netinet/in.h>   /* also declares htonl, htons, ntohl, ntohs */
extern unsigned int inet_addr(char *text);
#else
#include <arpa/inet.h>
#endif

/*-------------------------------------------------------------------------------------------------
 * Function:    bytes
 * Description: Print the four bytes of a 32-bit value in memory order.
 * Parameter:   char *tag                             case name
 *              unsigned int v                        value
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void bytes(char *tag, unsigned int v)
{
    unsigned char *p;

    p = (unsigned char *) &v;
    printf("CASE %s %d %d %d %d\n", tag, p[0], p[1], p[2], p[3]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    addr
 * Description: Convert an address text and print the bytes and the text form.
 * Parameter:   char *text                            address text
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void addr(char *text)
{
    unsigned int a;
    struct in_addr in;

    a = (unsigned int) inet_addr(text);
    printf("CASE inet_addr [%s]", text);
    if (a == 4294967295U) {
        printf(" none\n");
        return;
    }
    bytes("  ->", a);
    in.s_addr = a;
    printf("CASE inet_ntoa %s\n", inet_ntoa(in));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    main
 * Description: Run the address cases.
 * Parameter:   none
 * Return:      int                                   process exit status
 *-------------------------------------------------------------------------------------------------*/
int main()
{
    unsigned int s;
    unsigned char *p;

    bytes("htonl", htonl(16909060));
    printf("CASE ntohl %u\n", (unsigned int) ntohl(htonl(305419896)));
    s = (unsigned int) htons(4660);
    p = (unsigned char *) &s;
    printf("CASE htons %u\n", (unsigned int) ntohs(s) == 4660);
    addr("192.168.1.10");
    addr("10.0.0.1");
    addr("127.1");
    addr("0x7f.0.0.1");
    addr("012.1.2.3");
    addr("1.2.3");
    addr("255.255.255.254");
    addr("1.2.3.4.5");
    addr("256.1.1.1");
    addr("1.2.3.x");
    addr("");
    printf("CASE done\n");
    return 0;
}
