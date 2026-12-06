/* netdb.h -- host, protocol and service database entries, interface and
 * route database calls.
 *
 * Derived from the specification, no template used.
 * Status: struct hostent, protoent, servent, rtreq and the prototypes are
 * belegt; getroutent derived; putroutent see the note at its declaration.
 * Offsets assume 32-bit int and pointers.
 */
#ifndef Q9_SPF_BSD_NETDB_H
#define Q9_SPF_BSD_NETDB_H

#include <types.h>
#include <SPF/BSD/sys/types.h>
#include <SPF/BSD/sys/socket.h>
#include <SPF/BSD/netinet/in.h>   /* struct in_addr is used with h_addr */

/* Database-entry layouts used by the read-only tools. */
struct hostconfent { char *key; char *value; };
struct inetdent {
    char *service_name;
    int socket_type;
    char *protocol;
    int wait_status;
    u_int32 uid;
    char **argv;
};
extern struct hostconfent *gethostconfent(void);
extern error_code endhostconfent(void);
extern struct inetdent *getinetdent(void);

struct hostent {
	char  *h_name;        /* @0  */
	char **h_aliases;     /* @4  */
	int    h_addrtype;    /* @8  */
	int    h_length;      /* @12 */
	char **h_addr_list;   /* @16 */
};
#define h_addr h_addr_list[0]

struct protoent {
	char  *p_name;        /* @0 */
	char **p_aliases;     /* @4 */
	int    p_proto;       /* @8 host byte order */
};

struct servent {
	char  *s_name;        /* @0  */
	char **s_aliases;     /* @4  */
	int    s_port;        /* @8  network byte order */
	char  *s_proto;       /* @12 */
};

struct rtreq {
	int             req;        /* @0  */
	int             flags;      /* @4  route type */
	struct sockaddr dst;        /* @8  */
	struct sockaddr gateway;    /* @24 */
	struct sockaddr netmask;    /* @40 */
};

extern struct hostent  *gethostbyname(const char *name);
extern struct hostent  *gethostbyaddr(const char *addr, int len, int type);
extern struct hostent  *gethostent(void);
extern void             sethostent(int stayopen);
extern void             endhostent(void);
extern struct protoent *getprotobyname(const char *name);
extern struct protoent *getprotobynumber(int proto);
extern struct protoent *getprotoent(void);
extern void             setprotoent(int stayopen);
extern void             endprotoent(void);
extern struct servent  *getservbyname(const char *name, const char *proto);
extern struct servent  *getservbyport(int port, const char *proto);
extern struct servent  *getservent(void);
extern void             setservent(int stayopen);
extern void             endservent(void);
/* host name from the host name entry of the network data module */
extern int              gethostname(char *name, int len);
/* replace the host name in the host name entry of the network data module */
extern int              sethostname(char *name, int len);
extern unsigned long    inet_addr(char *cp);

extern error_code endintent(void);
extern char *getintent(void);

extern error_code endroutent(void);
extern error_code delroutent(const struct rtreq *route_ptr);
/* derived: the documented prototype is written with a stray asterisk in
   the return type; the documented example assigns the result to errno and
   compares with -1, so it is treated as an error code here */
extern error_code putroutent(struct rtreq *route_ptr);
/* derived: the prototype is not documented, only the use in an example
   (no argument, returns a pointer to a route request, NULL on error) */
extern struct rtreq *getroutent(void);

#endif /* Q9_SPF_BSD_NETDB_H */
