/*-------------------------------------------------------------------------------------------------
 * File:        net_netdb.c
 *
 * Description: Host, service and protocol database of the network, shared by all CPUs:
 *              gethostbyname, gethostbyaddr, gethostent, sethostent, endhostent, getservbyname,
 *              getservbyport, getservent, setservent, endservent, getprotobyname,
 *              getprotobynumber, getprotoent, setprotoent, endprotoent, gethostname, sethostname.
 *              The entries are read from the network data modules inetdb, inetdb2, inetdb3 and
 *              inetdb4; the module layout, the search order and the matching rules follow the
 *              system's local database library.
 * Owner:       afoe / ada
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-03| 0.10| Initial version                                                          | ada
 * 26-12-06| 0.20| sethostname: new name in place in the host name entry, then Q$SetCRC     | cla
 *---------+-----+--------------------------------------------------------------------------+------
 *
 * Notes:
 *   - Data module: the long at module offset Q9_NDB_DB_FIELD gives the database position (bits
 *     0..23). The database starts with a long { version (bits 24..31), number of offsets }
 *     followed by one module offset per kind of entry (hosts, hosts.equiv, networks, protocols,
 *     services, inetd.conf, resolv.conf, host.conf, interfaces, host name, routes, rpc); a
 *     newer module ends the table with the offset of its end.
 *   - One kind of entry: a 16-bit count of the records in use, then the records. A record
 *     starts with its 16-bit total length; kinds from Q9_NDB_FIRST_FLAGGED on follow with a
 *     32-bit in-use flag. Records of the older kinds are free when their first field is 0
 *     (-1 for protocols and inetd.conf, an empty first string for hosts.equiv and resolv.conf).
 *   - Hosts: { address, name, aliases }, services: { port, name, protocol, aliases },
 *     protocols: { number, name, aliases }; the strings end with 0, the list ends at the end of
 *     the record. Strings that start with '#', ';' or '*' are comments.
 *   - All linked modules are searched; the last one linked (inetdb4 before inetdb) comes first.
 *     The modules stay linked while one kind is open (set...ent or a lookup) until its
 *     end...ent; names are compared without regard to case.
 *   - The results are globals (one static result per kind, as in C89); on 68k the globals are
 *     per process.
 */
#define Q9_NDB_MAX_MODS      4          /* inetdb, inetdb2, inetdb3, inetdb4 */
#define Q9_NDB_NAME_SIZE     8          /* "inetdbN" and the terminator */
#define Q9_NDB_DB_FIELD      0x30       /* module header field with the database position */
#define Q9_NDB_DB_MIN        0x28       /* positions up to this: database follows the field */
#define Q9_NDB_SIZE_FIELD    4          /* module header field with the module size */
#define Q9_NDB_CRC_SIZE      3          /* module check sum at the end */
#define Q9_NDB_COUNT_MASK    0xffffff   /* number of offsets / database position */
#define Q9_NDB_VERSION_SHIFT 24
#define Q9_NDB_VERSION_MAX   1
#define Q9_NDB_OFFSET_SIZE   4          /* one entry of the offset table */
#define Q9_NDB_LEN_SIZE      2          /* record length, entry count */
#define Q9_NDB_FLAG_SIZE     4          /* in-use flag of the newer kinds */
#define Q9_NDB_VALUE_SIZE    4          /* address, port or protocol number of a record */
#define Q9_NDB_FIRST_FLAGGED 7          /* kinds from here on carry the in-use flag */
#define Q9_NDB_LOAD_MODE     3          /* access mode when a module has to be loaded */
#define Q9_NDB_KINDS         16         /* room for the kinds of entries */
#define Q9_NDB_HOSTS         0
#define Q9_NDB_HOSTS_EQUIV   1
#define Q9_NDB_PROTOCOLS     3
#define Q9_NDB_SERVICES      4
#define Q9_NDB_INETD         5
#define Q9_NDB_RESOLV        6
#define Q9_NDB_HOSTNAME      9
#define Q9_NDB_NO_NUMBER     0xffffffff /* free protocol or inetd.conf record */
#define Q9_NDB_MAX_ALIASES   35
#define Q9_NDB_TEXT_SIZE     386        /* strings of one result */
#define Q9_NDB_AF_INET       2
#define Q9_NDB_INADDR_SIZE   4
#define Q9_NDB_INADDR_NONE   0xffffffff
#define Q9_E_PNNF            216        /* no host name entry */
#define Q9_E_MNF             221        /* no data module found */
#define Q9_E_PARAM           225        /* empty name, or a name longer than the entry */

struct hostent {
	char  *h_name;
	char **h_aliases;
	int    h_addrtype;
	int    h_length;
	char **h_addr_list;
};

struct servent {
	char  *s_name;
	char **s_aliases;
	int    s_port;
	char  *s_proto;
};

struct protoent {
	char  *p_name;
	char **p_aliases;
	int    p_proto;
};

extern int _os_link(char **name, char **head, char **entry, unsigned short *type_lang,
                    unsigned short *attr_rev);
extern int _os_load(char *name, char **head, char **entry, unsigned int mode,
                    unsigned short *type_lang, unsigned short *attr_rev, unsigned int color);
extern int _os_unlink(char *head);
extern int _os_setcrc(char *head);
extern unsigned int inet_addr(char *text);
extern void _q9_seterrno(int e);

char *q9_ndb_mods[Q9_NDB_MAX_MODS];    /* linked modules in search order */
int q9_ndb_nmods;                       /* number of linked modules, 0 = not linked */
int q9_ndb_open;                        /* one bit per open kind */
int q9_ndb_mod_at[Q9_NDB_KINDS];        /* cursor: module */
char *q9_ndb_pos[Q9_NDB_KINDS];         /* cursor: current record, 0 = before the first */
int q9_ndb_seen[Q9_NDB_KINDS];          /* cursor: records in use passed in this module */
char *q9_ndb_end;                       /* end of the record returned by q9_ndb_next */
char *q9_ndb_src;                       /* string copy: read position */
char *q9_ndb_src_end;                   /* string copy: end of the record */
char *q9_ndb_dst;                       /* string copy: write position */
char *q9_ndb_dst_end;                   /* string copy: end of the result buffer */

struct hostent q9_ndb_host;
char *q9_ndb_host_alias[Q9_NDB_MAX_ALIASES + 1];
char *q9_ndb_host_list[2];
unsigned int q9_ndb_host_addr;
char q9_ndb_host_text[Q9_NDB_TEXT_SIZE];

struct servent q9_ndb_serv;
char *q9_ndb_serv_alias[Q9_NDB_MAX_ALIASES + 1];
char q9_ndb_serv_text[Q9_NDB_TEXT_SIZE];

struct protoent q9_ndb_proto;
char *q9_ndb_proto_alias[Q9_NDB_MAX_ALIASES + 1];
char q9_ndb_proto_text[Q9_NDB_TEXT_SIZE];

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_u32
 * Description: Read a 32-bit value of the data module.
 * Parameter:   char *p                               position (even)
 * Return:      unsigned int                          value
 *-------------------------------------------------------------------------------------------------*/
static unsigned int q9_ndb_u32(char *p)
{
	return *(unsigned int *) p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_u16
 * Description: Read a 16-bit value of the data module.
 * Parameter:   char *p                               position (even)
 * Return:      int                                   value
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_u16(char *p)
{
	return *(unsigned short *) p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_db
 * Description: Start of the database in a data module.
 * Parameter:   char *mod                             module header
 * Return:      char *                                database (version and offset table)
 *-------------------------------------------------------------------------------------------------*/
static char *q9_ndb_db(char *mod)
{
	unsigned int off;

	off = q9_ndb_u32(mod + Q9_NDB_DB_FIELD) & Q9_NDB_COUNT_MASK;
	if (off > Q9_NDB_DB_MIN)
		return mod + off;
	return mod + Q9_NDB_DB_FIELD;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_link
 * Description: Link the data modules inetdb, inetdb2, inetdb3 and inetdb4 (a module that is not
 *              in memory is loaded); modules of a newer database version are left out. The
 *              last one linked is searched first.
 * Parameter:   none
 * Return:      int                                   0, or Q9_E_MNF when no module was found
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_link(void)
{
	char name[Q9_NDB_NAME_SIZE];
	char *linked[Q9_NDB_MAX_MODS];
	char *np;
	char *head;
	char *entry;
	unsigned short type_lang;
	unsigned short attr_rev;
	int n;
	int k;
	int err;

	name[0] = 'i';
	name[1] = 'n';
	name[2] = 'e';
	name[3] = 't';
	name[4] = 'd';
	name[5] = 'b';
	name[6] = 0;
	name[7] = 0;
	n = 0;
	for (k = 1; k <= Q9_NDB_MAX_MODS; k++) {
		if (k > 1)
			name[6] = '0' + k;
		np = name;
		head = 0;
		err = _os_link(&np, &head, &entry, &type_lang, &attr_rev);
		if (err != 0)
			err = _os_load(name, &head, &entry, Q9_NDB_LOAD_MODE, &type_lang, &attr_rev, 0);
		if (err == 0) {
			if ((q9_ndb_u32(q9_ndb_db(head)) >> Q9_NDB_VERSION_SHIFT) > Q9_NDB_VERSION_MAX) {
				_os_unlink(head);
			} else {
				linked[n] = head;
				n++;
			}
		}
	}
	if (n == 0)
		return Q9_E_MNF;
	for (k = 0; k < n; k++)
		q9_ndb_mods[k] = linked[n - 1 - k];
	q9_ndb_nmods = n;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_rewind
 * Description: Put the cursor of one kind before its first record.
 * Parameter:   int kind                              kind of entry
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void q9_ndb_rewind(int kind)
{
	q9_ndb_mod_at[kind] = 0;
	q9_ndb_pos[kind] = 0;
	q9_ndb_seen[kind] = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_unlink
 * Description: Unlink all data modules and reset every cursor.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void q9_ndb_unlink(void)
{
	int k;

	for (k = 0; k < q9_ndb_nmods; k++)
		_os_unlink(q9_ndb_mods[k]);
	q9_ndb_nmods = 0;
	for (k = 0; k < Q9_NDB_KINDS; k++)
		q9_ndb_rewind(k);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_begin
 * Description: Open one kind of entry: link the modules if no kind is open yet.
 * Parameter:   int kind                              kind of entry
 * Return:      int                                   0, or the error code of the link
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_begin(int kind)
{
	int err;

	if (q9_ndb_nmods == 0) {
		err = q9_ndb_link();
		if (err != 0)
			return err;
	}
	q9_ndb_open = q9_ndb_open | (1 << kind);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_finish
 * Description: Close one kind of entry; the modules are unlinked when no kind is open any more.
 * Parameter:   int kind                              kind of entry
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void q9_ndb_finish(int kind)
{
	q9_ndb_open = q9_ndb_open & ~(1 << kind);
	if (q9_ndb_open == 0 && q9_ndb_nmods != 0)
		q9_ndb_unlink();
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_region
 * Description: Find the entries of one kind in one module.
 * Parameter:   int m                                 module (search order)
 *              int kind                              kind of entry
 * Return:      char *                                count field of the entries, or 0 if the
 *                                                    module has none; q9_ndb_end is set to their
 *                                                    end
 *-------------------------------------------------------------------------------------------------*/
static char *q9_ndb_region(int m, int kind)
{
	char *mod;
	char *db;
	int n;

	mod = q9_ndb_mods[m];
	db = q9_ndb_db(mod);
	n = q9_ndb_u32(db) & Q9_NDB_COUNT_MASK;
	if (kind >= n)
		return 0;
	if (kind + 1 < n)
		q9_ndb_end = mod + q9_ndb_u32(db + Q9_NDB_OFFSET_SIZE * (kind + 2));
	else
		q9_ndb_end = mod + q9_ndb_u32(mod + Q9_NDB_SIZE_FIELD) - Q9_NDB_CRC_SIZE;
	return mod + q9_ndb_u32(db + Q9_NDB_OFFSET_SIZE * (kind + 1));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_free
 * Description: Tell whether a record is free.
 * Parameter:   char *rec                             record (length field)
 *              int kind                              kind of entry
 * Return:      int                                   1 if free, 0 if in use
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_free(char *rec, int kind)
{
	if (kind == Q9_NDB_HOSTS_EQUIV || kind == Q9_NDB_RESOLV)
		return rec[Q9_NDB_LEN_SIZE] == 0;
	if (kind == Q9_NDB_PROTOCOLS || kind == Q9_NDB_INETD)
		return q9_ndb_u32(rec + Q9_NDB_LEN_SIZE) == Q9_NDB_NO_NUMBER;
	return q9_ndb_u32(rec + Q9_NDB_LEN_SIZE) == 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_next
 * Description: Move the cursor of one kind to the next record in use, through all modules.
 * Parameter:   int kind                              kind of entry
 * Return:      char *                                data of the record, or 0 at the end;
 *                                                    q9_ndb_end is set to the record end
 *-------------------------------------------------------------------------------------------------*/
static char *q9_ndb_next(int kind)
{
	char *p;
	char *start;
	char *end;
	int m;
	int len;

	m = q9_ndb_mod_at[kind];
	p = q9_ndb_pos[kind];
	if (p != 0 && m < q9_ndb_nmods)
		p = p + q9_ndb_u16(p);
	while (m < q9_ndb_nmods) {
		start = q9_ndb_region(m, kind);
		end = q9_ndb_end;
		if (start != 0 && p == 0) {
			p = start + Q9_NDB_LEN_SIZE;
			q9_ndb_seen[kind] = 0;
		}
		len = 0;
		if (start != 0 && p < end && q9_ndb_seen[kind] < q9_ndb_u16(start))
			len = q9_ndb_u16(p);
		if (len <= Q9_NDB_LEN_SIZE) {
			m++;
			p = 0;
		} else if (q9_ndb_free(p, kind)) {
			p = p + len;
		} else {
			q9_ndb_seen[kind] = q9_ndb_seen[kind] + 1;
			q9_ndb_mod_at[kind] = m;
			q9_ndb_pos[kind] = p;
			q9_ndb_end = p + len;
			if (kind >= Q9_NDB_FIRST_FLAGGED)
				return p + Q9_NDB_LEN_SIZE + Q9_NDB_FLAG_SIZE;
			return p + Q9_NDB_LEN_SIZE;
		}
	}
	q9_ndb_mod_at[kind] = m;
	q9_ndb_pos[kind] = 0;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_skip
 * Description: Step over one string of a record and the zero bytes after it.
 * Parameter:   char *p                               string
 *              char *end                             end of the record
 * Return:      char *                                next string, or end
 *-------------------------------------------------------------------------------------------------*/
static char *q9_ndb_skip(char *p, char *end)
{
	while (p < end && *p != 0)
		p++;
	while (p < end && *p == 0)
		p++;
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_comment
 * Description: Tell whether a string of a record is a comment.
 * Parameter:   int c                                 first character
 * Return:      int                                   1 for a comment, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_comment(int c)
{
	return c == '#' || c == ';' || c == '*';
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_lower
 * Description: Lower case of an ASCII letter.
 * Parameter:   int c                                 character (0..255)
 * Return:      int                                   character
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_lower(int c)
{
	if (c >= 'A' && c <= 'Z')
		return c - 'A' + 'a';
	return c;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_same
 * Description: Compare two names without regard to case.
 * Parameter:   char *a                               first name
 *              char *b                               second name
 * Return:      int                                   1 if equal, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_same(char *a, char *b)
{
	int ca;
	int cb;

	while (1) {
		ca = q9_ndb_lower(*a & 255);
		cb = q9_ndb_lower(*b & 255);
		if (ca != cb)
			return 0;
		if (ca == 0)
			return 1;
		a++;
		b++;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_has_name
 * Description: Search a name in the string list of a record (comments are left out).
 * Parameter:   char *p                               first string
 *              char *end                             end of the record
 *              char *name                            name
 * Return:      int                                   1 if found, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_has_name(char *p, char *end, char *name)
{
	while (p < end) {
		if (!q9_ndb_comment(*p & 255) && q9_ndb_same(name, p))
			return 1;
		p = q9_ndb_skip(p, end);
	}
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_take
 * Description: Copy the string at q9_ndb_src into the result buffer and step over it.
 * Parameter:   none (q9_ndb_src, q9_ndb_src_end, q9_ndb_dst, q9_ndb_dst_end)
 * Return:      char *                                copy (shortened if the buffer is full), or
 *                                                    0 when the buffer has no room left
 *-------------------------------------------------------------------------------------------------*/
static char *q9_ndb_take(void)
{
	char *s;
	char *p;

	if (q9_ndb_dst >= q9_ndb_dst_end)
		return 0;
	s = q9_ndb_dst;
	p = q9_ndb_src;
	while (p < q9_ndb_src_end && *p != 0 && q9_ndb_dst < q9_ndb_dst_end - 1) {
		*q9_ndb_dst = *p;
		q9_ndb_dst++;
		p++;
	}
	*q9_ndb_dst = 0;
	q9_ndb_dst++;
	q9_ndb_src = q9_ndb_skip(q9_ndb_src, q9_ndb_src_end);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_aliases
 * Description: Copy the remaining strings of a record into an alias list (up to the first
 *              comment), ended with a null pointer.
 * Parameter:   char **list                           alias list (Q9_NDB_MAX_ALIASES + 1 entries)
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
static void q9_ndb_aliases(char **list)
{
	char *s;
	int n;

	n = 0;
	while (q9_ndb_src < q9_ndb_src_end && n < Q9_NDB_MAX_ALIASES) {
		if (q9_ndb_comment(*q9_ndb_src & 255))
			break;
		s = q9_ndb_take();
		if (s == 0)
			break;
		list[n] = s;
		n++;
	}
	list[n] = 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_host_fill
 * Description: Fill the host result from a host record.
 * Parameter:   char *d                               record data { address, name, aliases }
 *              char *end                             end of the record
 * Return:      struct hostent *                      host result
 *-------------------------------------------------------------------------------------------------*/
static struct hostent *q9_ndb_host_fill(char *d, char *end)
{
	struct hostent *h;
	char *a;
	int i;

	h = &q9_ndb_host;
	a = (char *) &q9_ndb_host_addr;
	for (i = 0; i < Q9_NDB_INADDR_SIZE; i++)
		a[i] = d[i];
	q9_ndb_host_list[0] = a;
	q9_ndb_host_list[1] = 0;
	h->h_addrtype = Q9_NDB_AF_INET;
	h->h_length = Q9_NDB_INADDR_SIZE;
	h->h_addr_list = q9_ndb_host_list;
	h->h_aliases = q9_ndb_host_alias;
	q9_ndb_src = d + Q9_NDB_VALUE_SIZE;
	q9_ndb_src_end = end;
	q9_ndb_dst = q9_ndb_host_text;
	q9_ndb_dst_end = q9_ndb_host_text + Q9_NDB_TEXT_SIZE;
	h->h_name = q9_ndb_take();
	q9_ndb_aliases(q9_ndb_host_alias);
	return h;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_numeric
 * Description: Tell whether a host name is an address in dotted notation: it starts with a
 *              digit, has only digits and dots and does not end with a dot.
 * Parameter:   char *name                            host name
 * Return:      int                                   1 for an address, 0 for a name
 *-------------------------------------------------------------------------------------------------*/
static int q9_ndb_numeric(char *name)
{
	char *p;

	if (*name < '0' || *name > '9')
		return 0;
	p = name;
	while (*p != 0) {
		if ((*p < '0' || *p > '9') && *p != '.')
			return 0;
		p++;
	}
	return *(p - 1) != '.';
}

/*-------------------------------------------------------------------------------------------------
 * Function:    gethostbyname
 * Description: Find a host by its name or one of its aliases; an address in dotted notation is
 *              converted without a search.
 * Parameter:   char *name                            host name or address text
 * Return:      struct hostent *                      host, or 0 if unknown
 *-------------------------------------------------------------------------------------------------*/
struct hostent *gethostbyname(char *name)
{
	struct hostent *h;
	unsigned int a;
	char *d;

	if (name == 0)
		return 0;
	if (q9_ndb_numeric(name)) {
		a = inet_addr(name);
		if (a == Q9_NDB_INADDR_NONE)
			return 0;
		h = &q9_ndb_host;
		q9_ndb_host_addr = a;
		q9_ndb_host_list[0] = (char *) &q9_ndb_host_addr;
		q9_ndb_host_list[1] = 0;
		q9_ndb_host_alias[0] = 0;
		h->h_name = name;
		h->h_aliases = q9_ndb_host_alias;
		h->h_addrtype = Q9_NDB_AF_INET;
		h->h_length = Q9_NDB_INADDR_SIZE;
		h->h_addr_list = q9_ndb_host_list;
		return h;
	}
	if (q9_ndb_begin(Q9_NDB_HOSTS) != 0)
		return 0;
	q9_ndb_rewind(Q9_NDB_HOSTS);
	h = 0;
	d = q9_ndb_next(Q9_NDB_HOSTS);
	while (d != 0 && h == 0) {
		if (q9_ndb_has_name(d + Q9_NDB_VALUE_SIZE, q9_ndb_end, name))
			h = q9_ndb_host_fill(d, q9_ndb_end);
		else
			d = q9_ndb_next(Q9_NDB_HOSTS);
	}
	q9_ndb_rewind(Q9_NDB_HOSTS);
	return h;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    gethostbyaddr
 * Description: Find a host by its Internet address.
 * Parameter:   char *addr                            address (network order)
 *              int len                               length of the address (4)
 *              int type                              address type (2, Internet)
 * Return:      struct hostent *                      host, or 0 if unknown
 *-------------------------------------------------------------------------------------------------*/
struct hostent *gethostbyaddr(char *addr, int len, int type)
{
	struct hostent *h;
	char *d;
	int i;
	int same;

	if (addr == 0 || len != Q9_NDB_INADDR_SIZE || type != Q9_NDB_AF_INET)
		return 0;
	if (q9_ndb_begin(Q9_NDB_HOSTS) != 0)
		return 0;
	q9_ndb_rewind(Q9_NDB_HOSTS);
	h = 0;
	d = q9_ndb_next(Q9_NDB_HOSTS);
	while (d != 0 && h == 0) {
		same = 1;
		for (i = 0; i < Q9_NDB_INADDR_SIZE; i++)
			if (d[i] != addr[i])
				same = 0;
		if (same)
			h = q9_ndb_host_fill(d, q9_ndb_end);
		else
			d = q9_ndb_next(Q9_NDB_HOSTS);
	}
	q9_ndb_rewind(Q9_NDB_HOSTS);
	return h;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    gethostent
 * Description: Read the next host entry.
 * Parameter:   none
 * Return:      struct hostent *                      host, or 0 at the end
 *-------------------------------------------------------------------------------------------------*/
struct hostent *gethostent(void)
{
	char *d;

	if (q9_ndb_begin(Q9_NDB_HOSTS) != 0)
		return 0;
	d = q9_ndb_next(Q9_NDB_HOSTS);
	if (d == 0)
		return 0;
	return q9_ndb_host_fill(d, q9_ndb_end);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sethostent
 * Description: Open the host entries and start again with the first one.
 * Parameter:   int stayopen                          ignored (the entries stay open anyway)
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void sethostent(int stayopen)
{
	if (q9_ndb_begin(Q9_NDB_HOSTS) == 0)
		q9_ndb_rewind(Q9_NDB_HOSTS);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    endhostent
 * Description: Close the host entries.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void endhostent(void)
{
	q9_ndb_finish(Q9_NDB_HOSTS);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_serv_fill
 * Description: Fill the service result from a service record.
 * Parameter:   char *d                               record data { port, name, protocol, aliases }
 *              char *end                             end of the record
 * Return:      struct servent *                      service result
 *-------------------------------------------------------------------------------------------------*/
static struct servent *q9_ndb_serv_fill(char *d, char *end)
{
	struct servent *s;

	s = &q9_ndb_serv;
	s->s_port = q9_ndb_u32(d);
	s->s_aliases = q9_ndb_serv_alias;
	q9_ndb_src = d + Q9_NDB_VALUE_SIZE;
	q9_ndb_src_end = end;
	q9_ndb_dst = q9_ndb_serv_text;
	q9_ndb_dst_end = q9_ndb_serv_text + Q9_NDB_TEXT_SIZE;
	s->s_name = q9_ndb_take();
	s->s_proto = q9_ndb_take();
	q9_ndb_aliases(q9_ndb_serv_alias);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getservbyname
 * Description: Find a service by its name or one of its aliases.
 * Parameter:   char *name                            service name
 *              char *proto                           protocol name, or 0 for any
 * Return:      struct servent *                      service, or 0 if unknown
 *-------------------------------------------------------------------------------------------------*/
struct servent *getservbyname(char *name, char *proto)
{
	struct servent *s;
	char *d;
	char *p;
	char *end;
	int hit;

	if (name == 0)
		return 0;
	if (q9_ndb_begin(Q9_NDB_SERVICES) != 0)
		return 0;
	q9_ndb_rewind(Q9_NDB_SERVICES);
	s = 0;
	d = q9_ndb_next(Q9_NDB_SERVICES);
	while (d != 0 && s == 0) {
		end = q9_ndb_end;
		p = d + Q9_NDB_VALUE_SIZE;
		hit = q9_ndb_same(name, p);
		p = q9_ndb_skip(p, end);
		if (proto != 0 && !q9_ndb_same(proto, p))
			hit = -1;
		if (hit == 0)
			hit = q9_ndb_has_name(q9_ndb_skip(p, end), end, name);
		if (hit == 1)
			s = q9_ndb_serv_fill(d, end);
		else
			d = q9_ndb_next(Q9_NDB_SERVICES);
	}
	q9_ndb_rewind(Q9_NDB_SERVICES);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getservbyport
 * Description: Find a service by its port.
 * Parameter:   int port                              port (network order)
 *              char *proto                           protocol name, or 0 for any
 * Return:      struct servent *                      service, or 0 if unknown
 *-------------------------------------------------------------------------------------------------*/
struct servent *getservbyport(int port, char *proto)
{
	struct servent *s;
	char *d;
	char *p;

	if (q9_ndb_begin(Q9_NDB_SERVICES) != 0)
		return 0;
	q9_ndb_rewind(Q9_NDB_SERVICES);
	s = 0;
	d = q9_ndb_next(Q9_NDB_SERVICES);
	while (d != 0 && s == 0) {
		p = 0;
		if ((int) q9_ndb_u32(d) == port)
			p = q9_ndb_skip(d + Q9_NDB_VALUE_SIZE, q9_ndb_end);
		if (p != 0 && (proto == 0 || q9_ndb_same(proto, p)))
			s = q9_ndb_serv_fill(d, q9_ndb_end);
		else
			d = q9_ndb_next(Q9_NDB_SERVICES);
	}
	q9_ndb_rewind(Q9_NDB_SERVICES);
	return s;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getservent
 * Description: Read the next service entry.
 * Parameter:   none
 * Return:      struct servent *                      service, or 0 at the end
 *-------------------------------------------------------------------------------------------------*/
struct servent *getservent(void)
{
	char *d;

	if (q9_ndb_begin(Q9_NDB_SERVICES) != 0)
		return 0;
	d = q9_ndb_next(Q9_NDB_SERVICES);
	if (d == 0)
		return 0;
	return q9_ndb_serv_fill(d, q9_ndb_end);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    setservent
 * Description: Open the service entries and start again with the first one.
 * Parameter:   int stayopen                          ignored (the entries stay open anyway)
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void setservent(int stayopen)
{
	if (q9_ndb_begin(Q9_NDB_SERVICES) == 0)
		q9_ndb_rewind(Q9_NDB_SERVICES);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    endservent
 * Description: Close the service entries.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void endservent(void)
{
	q9_ndb_finish(Q9_NDB_SERVICES);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_ndb_proto_fill
 * Description: Fill the protocol result from a protocol record.
 * Parameter:   char *d                               record data { number, name, aliases }
 *              char *end                             end of the record
 * Return:      struct protoent *                     protocol result
 *-------------------------------------------------------------------------------------------------*/
static struct protoent *q9_ndb_proto_fill(char *d, char *end)
{
	struct protoent *p;

	p = &q9_ndb_proto;
	p->p_proto = q9_ndb_u32(d);
	p->p_aliases = q9_ndb_proto_alias;
	q9_ndb_src = d + Q9_NDB_VALUE_SIZE;
	q9_ndb_src_end = end;
	q9_ndb_dst = q9_ndb_proto_text;
	q9_ndb_dst_end = q9_ndb_proto_text + Q9_NDB_TEXT_SIZE;
	p->p_name = q9_ndb_take();
	q9_ndb_aliases(q9_ndb_proto_alias);
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getprotobyname
 * Description: Find a protocol by its name or one of its aliases.
 * Parameter:   char *name                            protocol name
 * Return:      struct protoent *                     protocol, or 0 if unknown
 *-------------------------------------------------------------------------------------------------*/
struct protoent *getprotobyname(char *name)
{
	struct protoent *p;
	char *d;

	if (name == 0)
		return 0;
	if (q9_ndb_begin(Q9_NDB_PROTOCOLS) != 0)
		return 0;
	q9_ndb_rewind(Q9_NDB_PROTOCOLS);
	p = 0;
	d = q9_ndb_next(Q9_NDB_PROTOCOLS);
	while (d != 0 && p == 0) {
		if (q9_ndb_has_name(d + Q9_NDB_VALUE_SIZE, q9_ndb_end, name))
			p = q9_ndb_proto_fill(d, q9_ndb_end);
		else
			d = q9_ndb_next(Q9_NDB_PROTOCOLS);
	}
	q9_ndb_rewind(Q9_NDB_PROTOCOLS);
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getprotobynumber
 * Description: Find a protocol by its number.
 * Parameter:   int proto                             protocol number
 * Return:      struct protoent *                     protocol, or 0 if unknown
 *-------------------------------------------------------------------------------------------------*/
struct protoent *getprotobynumber(int proto)
{
	struct protoent *p;
	char *d;

	if (q9_ndb_begin(Q9_NDB_PROTOCOLS) != 0)
		return 0;
	q9_ndb_rewind(Q9_NDB_PROTOCOLS);
	p = 0;
	d = q9_ndb_next(Q9_NDB_PROTOCOLS);
	while (d != 0 && p == 0) {
		if ((int) q9_ndb_u32(d) == proto)
			p = q9_ndb_proto_fill(d, q9_ndb_end);
		else
			d = q9_ndb_next(Q9_NDB_PROTOCOLS);
	}
	q9_ndb_rewind(Q9_NDB_PROTOCOLS);
	return p;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getprotoent
 * Description: Read the next protocol entry.
 * Parameter:   none
 * Return:      struct protoent *                     protocol, or 0 at the end
 *-------------------------------------------------------------------------------------------------*/
struct protoent *getprotoent(void)
{
	char *d;

	if (q9_ndb_begin(Q9_NDB_PROTOCOLS) != 0)
		return 0;
	d = q9_ndb_next(Q9_NDB_PROTOCOLS);
	if (d == 0)
		return 0;
	return q9_ndb_proto_fill(d, q9_ndb_end);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    setprotoent
 * Description: Open the protocol entries and start again with the first one.
 * Parameter:   int stayopen                          ignored (the entries stay open anyway)
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void setprotoent(int stayopen)
{
	if (q9_ndb_begin(Q9_NDB_PROTOCOLS) == 0)
		q9_ndb_rewind(Q9_NDB_PROTOCOLS);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    endprotoent
 * Description: Close the protocol entries.
 * Parameter:   none
 * Return:      none
 *-------------------------------------------------------------------------------------------------*/
void endprotoent(void)
{
	q9_ndb_finish(Q9_NDB_PROTOCOLS);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    gethostname
 * Description: Copy the host name of the host name entry (like strncpy: at most len bytes, the
 *              rest filled with zero bytes; a name of len bytes or more is not terminated).
 * Parameter:   char *name                            buffer
 *              int len                               size of the buffer
 * Return:      int                                   0, or -1 with errno set (no data module,
 *                                                    or Q9_E_PNNF without a host name entry)
 *-------------------------------------------------------------------------------------------------*/
int gethostname(char *name, int len)
{
	char *d;
	int err;
	int i;
	int c;

	if (len > 0)
		name[0] = 0;
	err = q9_ndb_begin(Q9_NDB_HOSTNAME);
	if (err != 0) {
		_q9_seterrno(err);
		return -1;
	}
	q9_ndb_rewind(Q9_NDB_HOSTNAME);
	d = q9_ndb_next(Q9_NDB_HOSTNAME);
	if (d == 0) {
		q9_ndb_finish(Q9_NDB_HOSTNAME);
		_q9_seterrno(Q9_E_PNNF);
		return -1;
	}
	c = 1;
	for (i = 0; i < len; i++) {
		if (c != 0 && d + i < q9_ndb_end)
			c = d[i];
		else
			c = 0;
		name[i] = c;
	}
	q9_ndb_finish(Q9_NDB_HOSTNAME);
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    sethostname
 * Description: Replace the host name in the host name entry that gethostname reads (the first
 *              one in use in the search order). As in the system's database library the record
 *              stays where it is: the new name is written into it, the rest of the record is
 *              filled with zero bytes and the check sum of the data module is computed again
 *              (Q$SetCRC). A name that does not fit into the record together with its zero byte
 *              is refused; the record is not moved or enlarged.
 * Parameter:   char *name                            new name; it ends at a zero byte or after
 *                                                    len characters
 *              int len                               length of the name
 * Return:      int                                   0, or -1 with errno set (Q9_E_PARAM for an
 *                                                    empty or too long name, Q9_E_MNF without
 *                                                    data module, Q9_E_PNNF without a host name
 *                                                    entry, or the error of Q$SetCRC)
 *-------------------------------------------------------------------------------------------------*/
int sethostname(char *name, int len)
{
	char *d;
	int size;
	int n;
	int i;
	int err;

	n = 0;
	if (name != 0)
		while (n < len && name[n] != 0)
			n++;
	if (n == 0) {
		_q9_seterrno(Q9_E_PARAM);
		return -1;
	}
	err = q9_ndb_begin(Q9_NDB_HOSTNAME);
	if (err != 0) {
		_q9_seterrno(err);
		return -1;
	}
	q9_ndb_rewind(Q9_NDB_HOSTNAME);
	d = q9_ndb_next(Q9_NDB_HOSTNAME);
	if (d == 0) {
		q9_ndb_finish(Q9_NDB_HOSTNAME);
		_q9_seterrno(Q9_E_PNNF);
		return -1;
	}
	size = q9_ndb_end - d;
	if (n >= size) {
		q9_ndb_finish(Q9_NDB_HOSTNAME);
		_q9_seterrno(Q9_E_PARAM);
		return -1;
	}
	for (i = 0; i < size; i++) {
		if (i < n)
			d[i] = name[i];
		else
			d[i] = 0;
	}
	err = _os_setcrc(q9_ndb_mods[q9_ndb_mod_at[Q9_NDB_HOSTNAME]]);
	q9_ndb_finish(Q9_NDB_HOSTNAME);
	if (err != 0) {
		_q9_seterrno(err);
		return -1;
	}
	return 0;
}
