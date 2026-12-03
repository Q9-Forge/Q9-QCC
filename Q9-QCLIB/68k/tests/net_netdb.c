/*-------------------------------------------------------------------------------------------------
 * File:        net_netdb.c
 *
 * Description: Exercise the host, service and protocol database: gethostbyname (name and dotted
 *              address), gethostbyaddr, getservbyname, getservbyport, getprotobyname (also by an
 *              alias in other case), getprotobynumber, the set/get/end calls and gethostname.
 *              Only entries that the target's network data module and the host's files have in
 *              common are printed, so tests/libc68k.sh can compare the "CASE" lines with the
 *              host. The marker QCLIB_NEEDS_NET makes tests/libc68k.sh load the data modules.
 * Owner:       afoe / ada
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version                                                          | ada
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#ifdef _Q9
#include <SPF/BSD/netdb.h>
#else
#include <netdb.h>
#include <arpa/inet.h>
#include <unistd.h>
#endif

#define T_AF_INET    2
#define T_ADDR_SIZE  4
#define T_NAME_SIZE  64

/*-------------------------------------------------------------------------------------------------
 * Function:    show_host
 * Description: Print one host result: name, address type and length, first address.
 * Parameter:   char *what                            case name
 *              struct hostent *h                     result or 0
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void show_host(char *what, struct hostent *h)
{
	unsigned char *a;

	if (h == 0) {
		printf("CASE %s: none\n", what);
		return;
	}
	a = (unsigned char *) h->h_addr_list[0];
	printf("CASE %s: %s type %d len %d addr %d.%d.%d.%d\n", what, h->h_name, h->h_addrtype,
	       h->h_length, a[0], a[1], a[2], a[3]);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    show_serv
 * Description: Print one service result: name, port (host order) and protocol.
 * Parameter:   char *what                            case name
 *              struct servent *s                     result or 0
 *              int with_proto                        1 to print the protocol
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void show_serv(char *what, struct servent *s, int with_proto)
{
	if (s == 0) {
		printf("CASE %s: none\n", what);
		return;
	}
	if (with_proto)
		printf("CASE %s: %s port %d proto %s\n", what, s->s_name, (int) ntohs(s->s_port),
		       s->s_proto);
	else
		printf("CASE %s: %s port %d\n", what, s->s_name, (int) ntohs(s->s_port));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    show_proto
 * Description: Print one protocol result: name, number and first alias.
 * Parameter:   char *what                            case name
 *              struct protoent *p                    result or 0
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void show_proto(char *what, struct protoent *p)
{
	char *alias;

	if (p == 0) {
		printf("CASE %s: none\n", what);
		return;
	}
	alias = "-";
	if (p->p_aliases[0] != 0)
		alias = p->p_aliases[0];
	printf("CASE %s: %s number %d alias %s\n", what, p->p_name, p->p_proto, alias);
}

int main(void)
{
	unsigned char loop[T_ADDR_SIZE];
	char name[T_NAME_SIZE];
	struct hostent *h;
	int n;
	int r;

	show_host("host localhost", gethostbyname("localhost"));
	h = gethostbyname("127.0.0.1");
	show_host("host dotted", h);
	if (h != 0 && h->h_aliases[0] == 0)
		printf("CASE host dotted aliases: none\n");
	else if (h != 0)
		printf("CASE host dotted aliases: some\n");
	show_host("host unknown", gethostbyname("nosuchhost.invalid"));
	loop[0] = 127;
	loop[1] = 0;
	loop[2] = 0;
	loop[3] = 1;
	show_host("addr loopback", gethostbyaddr((char *) loop, T_ADDR_SIZE, T_AF_INET));

	show_serv("serv telnet/tcp", getservbyname("telnet", "tcp"), 1);
	show_serv("serv echo/udp", getservbyname("echo", "udp"), 1);
	show_serv("serv ftp/any", getservbyname("ftp", 0), 0);
	show_serv("serv telnet/xyz", getservbyname("telnet", "xyz"), 1);
	show_serv("serv unknown", getservbyname("nosuchservice", "tcp"), 1);
	show_serv("port 21/tcp", getservbyport((int) htons(21), "tcp"), 1);
	show_serv("port 69/udp", getservbyport((int) htons(69), "udp"), 1);
	show_serv("port 1/xyz", getservbyport((int) htons(1), "xyz"), 1);

	show_proto("proto tcp", getprotobyname("tcp"));
	show_proto("proto UDP alias", getprotobyname("UDP"));
	show_proto("proto unknown", getprotobyname("nosuchproto"));
	show_proto("proto number 1", getprotobynumber(1));
	show_proto("proto number 6", getprotobynumber(6));
	setprotoent(1);
	show_proto("protoent 1", getprotoent());
	show_proto("protoent 2", getprotoent());
	setprotoent(1);
	show_proto("protoent again", getprotoent());
	endprotoent();

	sethostent(1);
	n = 0;
	h = gethostent();
	if (h != 0) {
		show_host("hostent first", h);
		n = 1;
		while (gethostent() != 0)
			n++;
	}
	if (n > 0)
		printf("CASE hostent some: yes\n");
	else
		printf("CASE hostent some: no\n");
	endhostent();
	setservent(1);
	if (getservent() != 0)
		printf("CASE servent some: yes\n");
	else
		printf("CASE servent some: no\n");
	endservent();

	r = gethostname(name, T_NAME_SIZE);
	if (r == 0 && name[0] != 0)
		printf("CASE gethostname: ok\n");
	else
		printf("CASE gethostname: fail\n");
	printf("CASE done\n");
	/* QCLIB_NEEDS_NET */
	return 0;
}
