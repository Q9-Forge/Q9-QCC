/*-------------------------------------------------------------------------------------------------
 * File:        net_socket.c
 *
 * Description: Exercise the socket calls over the loopback interface in one process: a UDP
 *              datagram (bind, sendto, ioctl FIONREAD, recvfrom, getsockname) and a TCP connection
 *              (listen, connect, accept, send, recv, getpeername, setsockopt/getsockopt, shutdown).
 *              Only values that are the same on every system are printed (no ephemeral ports, no
 *              errno values), so tests/libc68k.sh can compare the "CASE" lines with the host.
 *              The marker QCLIB_NEEDS_NET makes tests/libc68k.sh start the network on the target.
 * Owner:       afoe / cla
 * Version:     0.10
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version                                                          | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <stdio.h>
#ifdef _Q9
#include <SPF/BSD/sys/socket.h>
extern int ioctl(unsigned int fd, unsigned int request, char *arg);
extern int getsockname(int s, struct sockaddr *name, int *namelen);
extern int getpeername(int s, struct sockaddr *name, int *namelen);
extern int getsockopt(int s, int level, int optname, void *optval, int *optlen);
extern int shutdown(int s, int how);
extern int _os_close(int path);
#define close(fd) _os_close(fd)
#define T_FIONREAD 0x667f
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <unistd.h>
#define T_FIONREAD FIONREAD
#endif

#define T_SOL_SOCKET  0xffff
#define T_SO_REUSEADDR 4

/*-------------------------------------------------------------------------------------------------
 * Function:    loop_addr
 * Description: Fill a 16-byte Internet socket address for 127.0.0.1 and a port.
 * Parameter:   char *a                               16-byte buffer
 *              int port                              port number
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void loop_addr(char *a, int port)
{
	int i;

	for (i = 0; i < 16; i++)
		a[i] = 0;
	a[0] = 16;
	a[1] = 2;
	a[2] = (port >> 8) & 255;
	a[3] = port & 255;
	a[4] = 127;
	a[7] = 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    show_addr
 * Description: Print family, address bytes and (if wanted) the port of a socket address.
 * Parameter:   char *tag                             case name
 *              char *a                               socket address
 *              int port                              1 to print the port
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void show_addr(char *tag, char *a, int port)
{
	printf("CASE %s family=%d addr=%d.%d.%d.%d", tag, a[1] & 255, a[4] & 255, a[5] & 255,
	       a[6] & 255, a[7] & 255);
	if (port)
		printf(" port=%d", ((a[2] & 255) << 8) | (a[3] & 255));
	printf("\n");
}

/*-------------------------------------------------------------------------------------------------
 * Function:    udp_case
 * Description: One datagram from one UDP socket to another.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void udp_case(void)
{
	char a[16];
	char from[16];
	char buf[64];
	int s;
	int t;
	int n;
	int len;
	int ready;

	s = socket(2, 2, 0);
	t = socket(2, 2, 0);
	printf("CASE udp socket %d %d\n", s >= 0, t >= 0);
	loop_addr(a, 5301);
	printf("CASE udp bind %d\n", bind(s, (struct sockaddr *) a, 16));
	n = sendto(t, "hallo", 5, 0, (struct sockaddr *) a, 16);
	printf("CASE udp sendto %d\n", n);
	ready = -1;
	n = ioctl(s, T_FIONREAD, (char *) &ready);
	printf("CASE udp fionread %d %d\n", n, ready > 0);
	for (n = 0; n < 64; n++)
		buf[n] = 0;
	len = 16;
	n = recvfrom(s, buf, 64, 0, (struct sockaddr *) from, &len);
	printf("CASE udp recvfrom %d '%s' len=%d\n", n, buf, len);
	show_addr("udp from", from, 0);
	len = 16;
	n = getsockname(s, (struct sockaddr *) from, &len);
	printf("CASE udp getsockname %d len=%d\n", n, len);
	show_addr("udp name", from, 1);
	close(t);
	close(s);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    tcp_case
 * Description: A TCP connection to a listening socket of the same process.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void tcp_case(void)
{
	char a[16];
	char peer[16];
	char buf[64];
	int l;
	int c;
	int s;
	int n;
	int len;
	int on;

	l = socket(2, 1, 0);
	c = socket(2, 1, 0);
	printf("CASE tcp socket %d %d\n", l >= 0, c >= 0);
	on = 1;
	printf("CASE tcp setsockopt %d\n", setsockopt(l, T_SOL_SOCKET, T_SO_REUSEADDR, &on, 4));
	on = 0;
	len = 4;
	n = getsockopt(l, T_SOL_SOCKET, T_SO_REUSEADDR, &on, &len);
	printf("CASE tcp getsockopt %d %d len=%d\n", n, on != 0, len);
	loop_addr(a, 5302);
	printf("CASE tcp bind %d\n", bind(l, (struct sockaddr *) a, 16));
	printf("CASE tcp listen %d\n", listen(l, 2));
	printf("CASE tcp connect %d\n", connect(c, (struct sockaddr *) a, 16));
	len = 16;
	s = accept(l, (struct sockaddr *) peer, &len);
	printf("CASE tcp accept %d len=%d\n", s >= 0, len);
	show_addr("tcp accept peer", peer, 0);
	printf("CASE tcp send %d\n", send(c, "ping", 4, 0));
	for (n = 0; n < 64; n++)
		buf[n] = 0;
	n = recv(s, buf, 64, 0);
	printf("CASE tcp recv %d '%s'\n", n, buf);
	printf("CASE tcp send back %d\n", send(s, "pong!", 5, 0));
	for (n = 0; n < 64; n++)
		buf[n] = 0;
	n = recv(c, buf, 64, 0);
	printf("CASE tcp recv back %d '%s'\n", n, buf);
	len = 16;
	n = getpeername(c, (struct sockaddr *) peer, &len);
	printf("CASE tcp getpeername %d len=%d\n", n, len);
	show_addr("tcp peer", peer, 1);
	printf("CASE tcp shutdown %d\n", shutdown(c, 1));
	n = recv(s, buf, 64, 0);
	printf("CASE tcp recv after shutdown %d\n", n);
	close(s);
	close(c);
	close(l);
}

int main(void)
{
	udp_case();
	tcp_case();
	printf("CASE done\n");
	return 0;
}
