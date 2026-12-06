/*****************************************************************************
 * File:        extra_rename.c
 * Description: rename(3) for RBF: rewrites the name in the parent directory
 *              entry (the system has no rename call).
 * Owner:       afoe, cla
 * Version:     1.1
 * Date:        2026-12-06
 *
 * Edition History:
 *   Ed  Date        By    Comment
 *   1   2026-11-16  cla   Created; before, rename trapped I$ChgDir.
 *   2   2026-12-06  ada   Built with -regabi: rename with an ordinary
 *                         prototype, extra_rename.a removed.
 *
 * Notes:
 *   - A directory entry is 32 bytes: name in bytes 0..27 (last character
 *     with bit 7 set, a 0 in byte 0 marks a free entry), FD address in
 *     bytes 29..31. Only the name bytes are written.
 *   - The new name must be in the same directory (a path in the new name
 *     must repeat the old directory); moving between directories needs a
 *     copy, as with the rename utility.
 *   - An existing file with the new name is deleted first (C89: "it is
 *     overwritten"). Names compare without regard to case, as on RBF.
 *   - Needs a directory opened for update (Q9 RBF edition 6).
 *****************************************************************************/
#include <types.h>
#include <modes.h>

#define QR_NAME 28              /* name bytes in a directory entry */
#define QR_PATH 256             /* longest directory part handled */

/* Function: qr_lower
 * Lower-case form of an ASCII letter (bit 7 removed).
 * Parameters: c character.
 * Returns: The character without bit 7, letters in lower case. */
int qr_lower(int c)
{
	c = c & 127;
	if (c >= 65 && c <= 90)
		c = c + 32;
	return c;
}

/* Function: qr_same
 * Compares a directory entry name with a plain name.
 * Parameters: ent entry (at least QR_NAME bytes); s name; n its length.
 * Returns: 1 if equal (case-insensitive), else 0. */
int qr_same(char *ent, char *s, int n)
{
	int i;
	int c;

	for (i = 0; i < n; i++) {
		c = ent[i] & 255;
		if (qr_lower(c) != qr_lower(s[i] & 255))
			return 0;
		if ((c & 128) != 0)
			return i == n - 1;
	}
	return 0;
}

/* Function: qr_find
 * Searches a directory for a name.
 * Parameters: dir directory path; s name; n length; pos result: byte
 *             offset of the entry.
 * Returns: 1 found, 0 not found, -1 when the directory cannot be read. */
int qr_find(char *dir, char *s, int n, u_int32 *pos)
{
	path_id p;
	char ent[32];
	u_int32 cnt;
	u_int32 off;
	int found;

	if (_os_open(dir, FAM_READ | FAM_DIR, &p) != 0)
		return -1;
	off = 0;
	found = 0;
	while (found == 0) {
		cnt = 32;
		if (_os_read(p, ent, &cnt) != 0 || cnt != 32)
			break;
		if (ent[0] != 0 && qr_same(ent, s, n)) {
			*pos = off;
			found = 1;
		}
		off = off + 32;
	}
	_os_close(p);
	return found;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rename
 * Description: Rename a file within its directory; an existing file with the new name is deleted
 *              first.
 * Parameter:   char *old                             old path
 *              char *nw                              new name, or a path in the same directory
 * Return:      int                                   0, or -1 when the file was not renamed
 *-------------------------------------------------------------------------------------------------*/
int rename(char *old, char *nw)
{
	char dir[QR_PATH];
	char full[QR_PATH + QR_NAME + 2];
	char ent[QR_NAME];
	char *ob;
	char *nb;
	int dl;
	int nbi;
	int ol;
	int nl;
	int i;
	int r;
	u_int32 pos;
	u_int32 pos2;
	u_int32 cnt;
	path_id p;

	if (old == 0 || nw == 0)
		return -1;
	/* directory part and base name of the old path */
	dl = -1;
	for (i = 0; old[i] != 0; i++)
		if (old[i] == 47)               /* / */
			dl = i;
	ob = old + dl + 1;
	if (dl >= QR_PATH - 1)
		return -1;
	if (dl < 0) {
		dir[0] = 46;                    /* . */
		dir[1] = 0;
	} else if (dl == 0) {
		dir[0] = 47;
		dir[1] = 0;
	} else {
		for (i = 0; i < dl; i++)
			dir[i] = old[i];
		dir[dl] = 0;
	}
	/* new name: a path must name the same directory */
	nbi = 0;
	for (i = 0; nw[i] != 0; i++)
		if (nw[i] == 47)
			nbi = i + 1;
	nb = nw + nbi;
	if (nbi != 0) {
		if (nbi - 1 != dl)
			return -1;
		for (i = 0; i < dl; i++)
			if (qr_lower(nw[i]) != qr_lower(old[i]))
				return -1;
	}
	ol = 0;
	while (ob[ol] != 0)
		ol++;
	nl = 0;
	while (nb[nl] != 0)
		nl++;
	if (ol == 0 || nl == 0 || nl > QR_NAME)
		return -1;
	if (nb[0] == 46 && (nl == 1 || (nl == 2 && nb[1] == 46)))
		return -1;                      /* "." and ".." */
	for (i = 0; i < nl; i++)
		if ((nb[i] & 255) <= 32 || (nb[i] & 128) != 0)
			return -1;
	r = qr_find(dir, ob, ol, &pos);
	if (r != 1)
		return -1;
	/* an existing other file with the new name is replaced */
	r = qr_find(dir, nb, nl, &pos2);
	if (r == 1 && pos2 != pos) {
		i = 0;
		while (dir[i] != 0) {
			full[i] = dir[i];
			i++;
		}
		full[i] = 47;
		i++;
		for (r = 0; r < nl; r++)
			full[i + r] = nb[r];
		full[i + nl] = 0;
		if (_os_delete(full, FAM_WRITE) != 0)
			return -1;
	}
	for (i = 0; i < QR_NAME; i++)
		ent[i] = 0;
	for (i = 0; i < nl; i++)
		ent[i] = nb[i];
	ent[nl - 1] = ent[nl - 1] | 128;
	if (_os_open(dir, FAM_READ | FAM_WRITE | FAM_DIR, &p) != 0)
		return -1;
	r = -1;
	if (_os_seek(p, pos) == 0) {
		cnt = QR_NAME;
		if (_os_write(p, ent, &cnt) == 0 && cnt == QR_NAME)
			r = 0;
	}
	_os_close(p);
	return r;
}
