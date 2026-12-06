/*-------------------------------------------------------------------------------------------------
 * File:        extra_dir.c
 *
 * Description: Directory stream of dir.h: opendir, readdir and closedir read the 32-byte entries
 *              of a directory file.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-12-02| 0.10| Initial version                                                          | cla
 * 26-12-06| 0.20| Built with -regabi: opendir/readdir/closedir with the prototypes of     | ada
 *         |     | dir.h, extra_dir.a removed                                               |
 *---------+-----+--------------------------------------------------------------------------+------
 *
 * Notes:
 *   - A directory entry is 32 bytes: name in bytes 0..27 (last character with bit 7 set, a 0 in
 *     byte 0 marks a free entry), byte 28 is 0, bytes 29..31 hold the file descriptor address.
 *   - readdir returns the used entries in directory order, "." and ".." included, and gives the
 *     name without bit 7 and with a terminating 0.
 */
#include <types.h>
#include <modes.h>
#include <dir.h>

#define QD_ENTRY 32             /* bytes of one directory entry */
#define QD_NAME  28             /* name bytes in a directory entry */

extern char *malloc(int);
extern void free(char *);

/* Directory stream: the open path and the entry handed out last. The entry is a separate block
   (QCC has no chained member access and no embedded structures). */
struct q9_dir_stream {
	u_int32 path;
	struct direct *entry;
};

/*-------------------------------------------------------------------------------------------------
 * Function:    opendir
 * Description: Open a directory for reading.
 * Parameter:   char *name                            path name of the directory
 * Return:      DIR *                                 directory stream, 0 on error
 *-------------------------------------------------------------------------------------------------*/
DIR *opendir(char *name)
{
	path_id p;
	struct q9_dir_stream *d;
	struct direct *e;

	if (name == 0)
		return 0;
	if (_os_open(name, FAM_READ | FAM_DIR, &p) != 0)
		return 0;
	d = (struct q9_dir_stream *) malloc(sizeof(struct q9_dir_stream));
	e = (struct direct *) malloc(sizeof(struct direct));
	if (d == 0 || e == 0) {
		if (d != 0)
			free((char *) d);
		if (e != 0)
			free((char *) e);
		_os_close(p);
		return 0;
	}
	d->path = p;
	d->entry = e;
	return d;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    readdir
 * Description: Read the next used directory entry.
 * Parameter:   DIR *d                                directory stream
 * Return:      struct direct *                       entry of the stream, 0 at the end
 *-------------------------------------------------------------------------------------------------*/
struct direct *readdir(DIR *d)
{
	struct direct *e;
	unsigned char raw[QD_ENTRY];
	u_int32 cnt;
	int i;
	int c;
	long addr;

	if (d == 0)
		return 0;
	e = d->entry;
	for (;;) {
		cnt = QD_ENTRY;
		if (_os_read(d->path, raw, &cnt) != 0 || cnt != QD_ENTRY)
			return 0;
		if (raw[0] != 0)
			break;
	}
	i = 0;
	while (i < QD_NAME) {
		c = raw[i] & 255;
		e->d_name[i] = c & 127;
		i++;
		if ((c & 128) != 0)
			break;
	}
	e->d_name[i] = 0;
	addr = raw[29] & 255;
	addr = (addr << 8) | (raw[30] & 255);
	addr = (addr << 8) | (raw[31] & 255);
	e->d_addr = addr;
	e->d_namlen = i;
	e->d_reclen = sizeof(struct direct);
	return e;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    closedir
 * Description: Close a directory stream and release it.
 * Parameter:   DIR *d                                directory stream, or 0
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void closedir(DIR *d)
{
	if (d != 0) {
		_os_close(d->path);
		free((char *) d->entry);
		free((char *) d);
	}
}
