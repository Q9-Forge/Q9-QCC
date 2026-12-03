/*-------------------------------------------------------------------------------------------------
 * File:        net_socket.c
 *
 * Description: BSD socket calls on the network file manager, shared by all CPUs: socket, bind,
 *              connect, listen, accept, shutdown, setsockopt, getsockopt, getsockname,
 *              getpeername, send, recv, sendto, recvfrom, ioctl. A socket is an open path to a
 *              protocol device (/ip0#1/tcp0, ...); the calls are status calls with a parameter
 *              block. The interface (devices, status codes, block layouts, fallbacks for drivers
 *              that do not know a call, error 208) follows the system's socket library.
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
 *
 * Notes:
 *   - Parameter block of the general status code Q9_SS_SPF (0x48): { code, size, param, flags }
 *     (16 bytes; the first byte of flags is the direction, 0 = down the stack). It is kept in
 *     int arrays so that the layout is the same on every CPU.
 *   - Every call stores its result code in errno (0 on success), as the system library does.
 */
#define Q9_SS_SPF        0x48           /* general status code of the network file manager */
#define Q9_SS_BIND       0x6c
#define Q9_SS_LISTEN     0x6d
#define Q9_SS_CONNECT    0x6e
#define Q9_SS_ACCEPT     0x70
#define Q9_SS_SOPT       0x74
#define Q9_SS_GOPT       0x75
#define Q9_SS_SHUT       0x76
#define Q9_SS_SENDTO     0x77
#define Q9_SS_RECVFR     0x78
#define Q9_SS_CONNID     0x66           /* connection id of a new socket (for accept) */
#define Q9_SS_CONNSTAT   0x922          /* connection status block */
#define Q9_SOCK_CREATE   0x01060002     /* socket protocol: create (domain, type, protocol) */
#define Q9_SOCK_TYPE     0x01060080     /* socket protocol: get domain, type, protocol */
#define Q9_SOCK_NAME     0x00ff0006
#define Q9_SOCK_PEER     0x00ff0007
#define Q9_SOCK_IOCTL    0x00ff0001
#define Q9_E_UNKSVC      208            /* the driver does not know the call */
#define Q9_E_NOTRDY      0xf6
#define Q9_EPROTO_TYPE   0x707          /* errno: type not supported for the domain */
#define Q9_EPROTO_DOMAIN 0x70c          /* errno: domain not supported */
#define Q9_ENOTCONN      0x716
#define Q9_EFAMILY       0x706
#define Q9_ETOOLONG      0x71b
#define Q9_FIONBIO       0x667e
#define Q9_FIONREAD      0x667f

extern int _os_open(char *name, int mode, unsigned short *path);
extern int _os_close(int path);
extern int _os_read(int path, char *buf, unsigned int *count);
extern int _os_write(int path, char *buf, unsigned int *count);
extern int _os_getstat(int path, int code, char *pb);
extern int _os_setstat(int path, int code, char *pb);
extern int _os_gs_ready(int path, unsigned int *count);
extern void _q9_seterrno(int e);

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_net_status
 * Description: Run a general status call of the network file manager and store the result code
 *              in errno.
 * Parameter:   int s                                 path
 *              int get                               1 for get status, 0 for set status
 *              int code                              socket code (first field of the block)
 *              int size                              second field
 *              int param                             third field (pointer or value)
 * Return:      int                                   result code (0 on success)
 *-------------------------------------------------------------------------------------------------*/
static int q9_net_status(int s, int get, int code, int size, int param)
{
	int pb[4];
	int err;

	pb[0] = code;
	pb[1] = size;
	pb[2] = param;
	pb[3] = 0;
	if (get)
		err = _os_getstat(s, Q9_SS_SPF, (char *) pb);
	else
		err = _os_setstat(s, Q9_SS_SPF, (char *) pb);
	_q9_seterrno(err);
	return err;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_net_result
 * Description: Map a result code to the return value of the simple socket calls.
 * Parameter:   int err                               result code
 * Return:      int                                   0 on success, -1 on error
 *-------------------------------------------------------------------------------------------------*/
static int q9_net_result(int err)
{
	if (err != 0)
		return -1;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    socket
 * Description: Create a socket: open the protocol device of domain and type and tell it the
 *              domain, type and protocol (a driver that does not know this call is accepted).
 * Parameter:   int af                                domain (2 Internet, 1 local, 17 routing)
 *              int type                              1 stream, 2 datagram, 3 raw
 *              int protocol                          protocol
 * Return:      int                                   path number, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int socket(int af, int type, int protocol)
{
	char *dev;
	unsigned short p;
	int args[3];
	int err;

	dev = 0;
	if (af == 2) {
		if (type == 1)
			dev = "/ip0#1/tcp0";
		else if (type == 2)
			dev = "/ip0#1/udp0";
		else if (type == 3)
			dev = "/ip0#1/raw0";
		else {
			_q9_seterrno(Q9_EPROTO_TYPE);
			return -1;
		}
	} else if (af == 1) {
		dev = "/ip0#1/local0";
	} else if (af == 17) {
		dev = "/ip0#1/route0";
	}
	if (dev == 0) {
		_q9_seterrno(Q9_EPROTO_DOMAIN);
		return -1;
	}
	err = _os_open(dev, 3, &p);
	_q9_seterrno(err);
	if (err != 0)
		return -1;
	args[0] = af;
	args[1] = type;
	args[2] = protocol;
	err = q9_net_status(p, 0, Q9_SOCK_CREATE, 12, (int) args);
	if (err == Q9_E_UNKSVC) {
		_q9_seterrno(0);
	} else if (err != 0) {
		_os_close(p);
		_q9_seterrno(err);
		return -1;
	}
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    bind
 * Description: Give a socket its local address.
 * Parameter:   int s                                 socket
 *              char *name                            address
 *              int namelen                           its length
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int bind(int s, char *name, int namelen)
{
	return q9_net_result(q9_net_status(s, 0, Q9_SS_BIND, namelen, (int) name));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    connect
 * Description: Connect a socket to a peer address.
 * Parameter:   int s                                 socket
 *              char *name                            peer address
 *              int namelen                           its length
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int connect(int s, char *name, int namelen)
{
	return q9_net_result(q9_net_status(s, 0, Q9_SS_CONNECT, namelen, (int) name));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    listen
 * Description: Let a stream socket accept connections.
 * Parameter:   int s                                 socket
 *              int backlog                           length of the queue of pending connections
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int listen(int s, int backlog)
{
	return q9_net_result(q9_net_status(s, 0, Q9_SS_LISTEN, 4, (int) &backlog));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    shutdown
 * Description: Shut down receiving, sending or both on a socket.
 * Parameter:   int s                                 socket
 *              int how                               0 receive, 1 send, 2 both
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int shutdown(int s, int how)
{
	return q9_net_result(q9_net_status(s, 0, Q9_SS_SHUT, 4, (int) &how));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    setsockopt
 * Description: Set a socket option.
 * Parameter:   int s                                 socket
 *              int level                             option level
 *              int optname                           option
 *              char *optval                          value
 *              int optlen                            its length
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int setsockopt(int s, int level, int optname, char *optval, int optlen)
{
	int blk[5];

	blk[0] = 0;
	blk[1] = level;
	blk[2] = optname;
	blk[3] = (int) optval;
	blk[4] = optlen;
	return q9_net_result(q9_net_status(s, 0, Q9_SS_SOPT, 20, (int) blk));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getsockopt
 * Description: Read a socket option.
 * Parameter:   int s                                 socket
 *              int level                             option level
 *              int optname                           option
 *              char *optval                          receives the value
 *              int *optlen                           in: room, out: length
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int getsockopt(int s, int level, int optname, char *optval, int *optlen)
{
	int blk[5];

	blk[0] = 0;
	blk[1] = level;
	blk[2] = optname;
	blk[3] = (int) optval;
	blk[4] = (int) optlen;
	return q9_net_result(q9_net_status(s, 1, Q9_SS_GOPT, 20, (int) blk));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_net_name
 * Description: getsockname/getpeername. Drivers that do not know the name call (error 208) are
 *              asked for their connection status block, which holds the local address at 0x0c
 *              and the peer address at 0x30 (type byte 3, length byte at 3, address from 4).
 * Parameter:   int s                                 socket
 *              char *name                            receives the address
 *              int *namelen                          in: room, out: length
 *              int peer                              1 for the peer address, 0 for the own
 * Return:      int                                   result code, also stored in errno (0 on success)
 *-------------------------------------------------------------------------------------------------*/
static int q9_net_name(int s, char *name, int *namelen, int peer)
{
	int st[32];
	char *blk;
	char *addr;
	int len;
	int state;
	int err;
	int i;

	if (peer)
		err = q9_net_status(s, 1, Q9_SOCK_PEER, (int) namelen, (int) name);
	else
		err = q9_net_status(s, 1, Q9_SOCK_NAME, (int) namelen, (int) name);
	if (err != Q9_E_UNKSVC)
		return err;
	err = q9_net_status(s, 1, Q9_SS_CONNSTAT, 128, (int) st);
	if (err != 0)
		return err;
	blk = (char *) st;
	if (peer) {
		state = ((blk[4] & 255) << 8) | (blk[5] & 255);
		if (state != 8 && state != 32) {
			_q9_seterrno(Q9_ENOTCONN);
			return Q9_ENOTCONN;
		}
		addr = blk + 48;
	} else {
		addr = blk + 12;
	}
	if ((addr[0] & 255) != 3) {
		_q9_seterrno(Q9_EFAMILY);
		return Q9_EFAMILY;
	}
	len = addr[3] & 255;
	if (len > *namelen) {
		_q9_seterrno(Q9_ETOOLONG);
		return Q9_ETOOLONG;
	}
	*namelen = len;
	for (i = 0; i < len; i++)
		name[i] = addr[4 + i];
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getsockname
 * Description: Local address of a socket.
 * Parameter:   int s                                 socket
 *              char *name                            receives the address
 *              int *namelen                          in: room, out: length
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int getsockname(int s, char *name, int *namelen)
{
	return q9_net_result(q9_net_name(s, name, namelen, 0));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getpeername
 * Description: Peer address of a connected socket.
 * Parameter:   int s                                 socket
 *              char *name                            receives the address
 *              int *namelen                          in: room, out: length
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int getpeername(int s, char *name, int *namelen)
{
	return q9_net_result(q9_net_name(s, name, namelen, 1));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    accept
 * Description: Take a pending connection of a listening socket: a new socket of the same kind
 *              gets the path options of the listening one and is joined to the connection.
 * Parameter:   int s                                 listening socket
 *              char *addr                            receives the peer address (may be 0)
 *              int *addrlen                          in: room, out: length
 * Return:      int                                   new socket, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int accept(int s, char *addr, int *addrlen)
{
	int kind[3];
	int opt[32];
	int id;
	int n;
	int err;

	err = q9_net_status(s, 1, Q9_SOCK_TYPE, 12, (int) kind);
	if (err == Q9_E_UNKSVC) {
		kind[0] = 2;
		kind[1] = 1;
		kind[2] = 0;
	} else if (err != 0) {
		return -1;
	}
	n = socket(kind[0], kind[1], kind[2]);
	if (n == -1)
		return -1;
	err = _os_getstat(s, 0, (char *) opt);
	if (err == 0)
		err = _os_setstat(n, 0, (char *) opt);
	_q9_seterrno(err);
	if (err == 0)
		err = q9_net_status(n, 1, Q9_SS_CONNID, 4, (int) &id);
	if (err == 0)
		err = q9_net_status(s, 0, Q9_SS_ACCEPT, 4, id);
	if (err != 0) {
		_os_close(n);
		return -1;
	}
	if (addr != 0 && addrlen != 0) {
		err = q9_net_name(n, addr, addrlen, 1);
		if (err != 0 && err != Q9_ENOTCONN) {
			_os_close(n);
			return -1;
		}
	}
	return n;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_net_xfer
 * Description: send/recv/sendto/recvfrom. First the direct call with a 44-byte transfer block
 *              (+16 buffer, +20 length, +24 flags, +28 and +32 address fields, +36 kind: 2 without,
 *              3 with address); a driver that does not know it (error 208) gets the general status
 *              call, or plain read/write for a call without address.
 * Parameter:   int s                                 socket
 *              char *buf                             data
 *              int len                               length
 *              int flags                             flags
 *              char *addr                            address (0 for none)
 *              int addrlen                           sendto: its length
 *              int *addrlenp                         recvfrom: in room, out length (0 for none)
 *              int in                                1 receive, 0 send
 * Return:      int                                   bytes transferred, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
static int q9_net_xfer(int s, char *buf, int len, int flags, char *addr, int addrlen,
		       int *addrlenp, int in)
{
	int b[11];
	int a[9];
	int pb[8];
	char *ab;
	unsigned int count;
	int err;
	int i;

	for (i = 0; i < 11; i++)
		b[i] = 0;
	b[4] = (int) buf;
	b[5] = len;
	b[6] = flags;
	b[9] = 2;
	if (!in && addr != 0) {
		if (addrlen > 16) {
			_q9_seterrno(Q9_ETOOLONG);
			return -1;
		}
		for (i = 0; i < 9; i++)
			a[i] = 0;
		a[0] = 36;
		ab = (char *) a;
		ab[4] = 3;
		ab[7] = addrlen;
		for (i = 0; i < 16; i++)
			ab[8 + i] = addr[i];
		b[7] = (int) a;
		b[8] = (int) (ab + 4);
		b[9] = 3;
	}
	if (in && addr != 0) {
		b[7] = (int) addrlenp;
		b[8] = (int) addr;
		b[9] = 3;
	}
	if (in)
		err = _os_getstat(s, Q9_SS_RECVFR, (char *) b);
	else
		err = _os_setstat(s, Q9_SS_SENDTO, (char *) b);
	_q9_seterrno(err);
	if (err == 0)
		return b[5];
	if (err != Q9_E_UNKSVC)
		return -1;
	if (addr == 0) {
		count = len;
		if (in)
			err = _os_read(s, buf, &count);
		else
			err = _os_write(s, buf, &count);
		_q9_seterrno(err);
		if (err != 0)
			return -1;
		return count;
	}
	if (in) {
		err = q9_net_status(s, 1, Q9_SS_RECVFR, 40, (int) b);
		if (err != 0)
			return -1;
		return b[5];
	}
	for (i = 0; i < 8; i++)
		pb[i] = 0;
	pb[0] = Q9_SS_SENDTO;
	pb[1] = len;
	pb[2] = (int) buf;
	pb[7] = (int) (ab + 4);
	err = _os_setstat(s, Q9_SS_SPF, (char *) pb);
	_q9_seterrno(err);
	if (err != 0)
		return -1;
	return pb[1];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    send
 * Description: Send data on a connected socket.
 * Parameter:   int s                                 socket
 *              char *msg                             data
 *              int len                               length
 *              int flags                             flags
 * Return:      int                                   bytes sent, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int send(int s, char *msg, int len, int flags)
{
	return q9_net_xfer(s, msg, len, flags, (char *) 0, 0, (int *) 0, 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    recv
 * Description: Receive data on a connected socket.
 * Parameter:   int s                                 socket
 *              char *buf                             buffer
 *              int len                               its size
 *              int flags                             flags
 * Return:      int                                   bytes received, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int recv(int s, char *buf, int len, int flags)
{
	return q9_net_xfer(s, buf, len, flags, (char *) 0, 0, (int *) 0, 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sendto
 * Description: Send a datagram to an address.
 * Parameter:   int s                                 socket
 *              char *msg                             data
 *              int len                               length
 *              int flags                             flags
 *              char *to                              destination
 *              int tolen                             its length (at most 16)
 * Return:      int                                   bytes sent, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int sendto(int s, char *msg, int len, int flags, char *to, int tolen)
{
	return q9_net_xfer(s, msg, len, flags, (char *) to, tolen, (int *) 0, 0);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    recvfrom
 * Description: Receive a datagram and the address of its sender.
 * Parameter:   int s                                 socket
 *              char *buf                             buffer
 *              int len                               its size
 *              int flags                             flags
 *              char *from                            receives the sender address (may be 0)
 *              int *fromlen                          in: room, out: length
 * Return:      int                                   bytes received, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int recvfrom(int s, char *buf, int len, int flags, char *from, int *fromlen)
{
	return q9_net_xfer(s, buf, len, flags, (char *) from, 0, fromlen, 1);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ioctl
 * Description: Device control on a socket: FIONREAD (bytes ready), FIONBIO (non-blocking mode
 *              in the path options), other requests go to the protocol as a general status call.
 * Parameter:   unsigned int fd                       path
 *              unsigned int request                  request code
 *              char *arg                             argument (pointer)
 * Return:      int                                   0, or -1 with errno set
 *-------------------------------------------------------------------------------------------------*/
int ioctl(unsigned int fd, unsigned int request, char *arg)
{
	int *ip;
	unsigned char opt[128];
	int blk[2];
	unsigned int count;
	int err;
	int cls;

	ip = (int *) arg;
	if (request == Q9_FIONREAD) {
		err = _os_gs_ready(fd, &count);
		if (err == Q9_E_NOTRDY) {
			_q9_seterrno(0);
			*ip = 0;
			return 0;
		}
		_q9_seterrno(err);
		if (err != 0)
			return -1;
		*ip = count;
		return 0;
	}
	if (request == Q9_FIONBIO) {
		if (*ip < 0 || *ip > 1)
			return -1;
		err = _os_getstat(fd, 0, (char *) opt);
		_q9_seterrno(err);
		if (err != 0)
			return -1;
		cls = opt[0];
		if (cls != 7 && cls != 8 && cls != 15)
			return -1;
		if (cls == 15)
			opt[6] = *ip;
		else
			opt[1] = *ip;
		err = _os_setstat(fd, 0, (char *) opt);
		_q9_seterrno(err);
		if (err != 0)
			return -1;
		return 0;
	}
	blk[0] = request;
	blk[1] = (int) arg;
	return q9_net_result(q9_net_status(fd, 0, Q9_SOCK_IOCTL, 8, (int) blk));
}
