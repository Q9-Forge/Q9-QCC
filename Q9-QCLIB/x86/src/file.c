/*-------------------------------------------------------------------------------------------------
 * File:        file.c
 *
 * Description: Unbuffered streams for the x86 C library: 16 stream slots with standard paths
 *              0/1/2, short transfers, error and end-of-file state, one pushback character,
 *              positioning and freopen. The path functions q9_x86_path_* are external
 *              (path_native.c or a test adapter); read and write return the bytes transferred or
 *              -1.
 * Owner:       afoe / cla
 * Version:     0.20
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
extern int q9_x86_path_open(const char *, const char *);
extern int q9_x86_path_close(int);
extern int q9_x86_path_read(int, char *, int);
extern int q9_x86_path_write(int, const char *, int);
extern int q9_x86_path_seek(int, int, int);
extern int strlen(const char *);

#define Q9_STREAMS  16
#define Q9_CHAR_LF  10
#define Q9_CHAR_CR  13

/* A stream is a pointer into q9_stream_path; the other tables hold its state. */
int q9_stream_path[Q9_STREAMS];
int q9_stream_used[Q9_STREAMS];
int q9_stream_error[Q9_STREAMS];
int q9_stream_eof[Q9_STREAMS];
int q9_stream_pushback[Q9_STREAMS];
int q9_stream_has_pushback[Q9_STREAMS];

int q9_stream_initialized;

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_standard_stream
 * Description: Return a standard stream; the first call sets up stdin, stdout and stderr.
 * Parameter:   int path                              0, 1 or 2
 * Return:      int *                                 stream, or 0 for another path
 *-------------------------------------------------------------------------------------------------*/
int *q9_standard_stream(int path)
{
	int i;

	if (!q9_stream_initialized) {
		for (i = 0; i < 3; ++i) {
			q9_stream_path[i] = i;
			q9_stream_used[i] = 1;
		}
		q9_stream_initialized = 1;
	}
	if (path < 0 || path > 2)
		return (int *)0;
	return &q9_stream_path[path];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_stream_slot
 * Description: Find the slot of an open stream.
 * Parameter:   int *stream                           stream
 * Return:      int                                   slot index, or -1
 *-------------------------------------------------------------------------------------------------*/
static int q9_stream_slot(int *stream)
{
	int i;

	for (i = 0; i < Q9_STREAMS; ++i)
		if (stream == &q9_stream_path[i] && q9_stream_used[i])
			return i;
	return -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fopen
 * Description: Open a file as a stream.
 * Parameter:   const char *name                      path name
 *              const char *mode                      C mode string
 * Return:      int *                                 stream, or 0
 *-------------------------------------------------------------------------------------------------*/
int *fopen(const char *name, const char *mode)
{
	int i, path;

	q9_standard_stream(0);
	if (!name || !mode)
		return (int *)0;
	for (i = 0; i < Q9_STREAMS; ++i)
		if (!q9_stream_used[i])
			break;
	if (i == Q9_STREAMS)
		return (int *)0;
	path = q9_x86_path_open(name, mode);
	if (path < 0)
		return (int *)0;
	q9_stream_path[i] = path;
	q9_stream_used[i] = 1;
	q9_stream_error[i] = 0;
	q9_stream_eof[i] = 0;
	q9_stream_has_pushback[i] = 0;
	return &q9_stream_path[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fclose
 * Description: Close a stream.
 * Parameter:   int *stream                           stream
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fclose(int *stream)
{
	int i = q9_stream_slot(stream), rc;

	if (i < 0)
		return -1;
	rc = q9_x86_path_close(q9_stream_path[i]);
	q9_stream_used[i] = 0;
	return rc < 0 ? -1 : 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fread
 * Description: Read elements; repeats short reads until done, end of file or error.
 * Parameter:   char *buffer                          destination
 *              unsigned int size                     size of one element
 *              unsigned int count                    number of elements
 *              int *stream                           stream
 * Return:      int                                   number of complete elements read
 *-------------------------------------------------------------------------------------------------*/
int fread(char *buffer, unsigned int size, unsigned int count, int *stream)
{
	int i = q9_stream_slot(stream), got;
	unsigned int total, done = 0;

	if (i < 0 || !buffer || !size || !count)
		return 0;
	total = size * count;
	if (total / size != count || total > 2147483647U) {
		q9_stream_error[i] = 1;
		return 0;
	}
	if (q9_stream_has_pushback[i]) {
		buffer[done++] = q9_stream_pushback[i];
		q9_stream_has_pushback[i] = 0;
	}
	while (done < total) {
		got = q9_x86_path_read(q9_stream_path[i], buffer + done, total - done);
		if (got < 0) {
			q9_stream_error[i] = 1;
			break;
		}
		if (!got) {
			q9_stream_eof[i] = 1;
			break;
		}
		if ((unsigned int)got > total - done) {
			q9_stream_error[i] = 1;
			break;
		}
		done += got;
	}
	return done / size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fwrite
 * Description: Write elements; repeats short writes until done or error.
 * Parameter:   const char *buffer                    source
 *              unsigned int size                     size of one element
 *              unsigned int count                    number of elements
 *              int *stream                           stream
 * Return:      int                                   number of complete elements written
 *-------------------------------------------------------------------------------------------------*/
int fwrite(const char *buffer, unsigned int size, unsigned int count, int *stream)
{
	int i = q9_stream_slot(stream), put;
	unsigned int total, done = 0;

	if (i < 0 || !buffer || !size || !count)
		return 0;
	total = size * count;
	if (total / size != count || total > 2147483647U) {
		q9_stream_error[i] = 1;
		return 0;
	}
	while (done < total) {
		put = q9_x86_path_write(q9_stream_path[i], buffer + done, total - done);
		if (put <= 0 || (unsigned int)put > total - done) {
			q9_stream_error[i] = 1;
			break;
		}
		done += put;
	}
	return done / size;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fgetc
 * Description: Read one character.
 * Parameter:   int *stream                           stream
 * Return:      int                                   character (0..255), or -1
 *-------------------------------------------------------------------------------------------------*/
int fgetc(int *stream)
{
	unsigned char c;

	return fread((char *)&c, 1, 1, stream) == 1 ? c : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getc
 * Description: Read one character.
 * Parameter:   int *stream                           stream
 * Return:      int                                   character (0..255), or -1
 *-------------------------------------------------------------------------------------------------*/
int getc(int *stream)
{
	return fgetc(stream);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fputc
 * Description: Write one character.
 * Parameter:   int c                                 character
 *              int *stream                           stream
 * Return:      int                                   character written (0..255), or -1
 *-------------------------------------------------------------------------------------------------*/
int fputc(int c, int *stream)
{
	char byte = c;

	return fwrite(&byte, 1, 1, stream) == 1 ? (c & 255) : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    putc
 * Description: Write one character.
 * Parameter:   int c                                 character
 *              int *stream                           stream
 * Return:      int                                   character written (0..255), or -1
 *-------------------------------------------------------------------------------------------------*/
int putc(int c, int *stream)
{
	return fputc(c, stream);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fputs
 * Description: Write a string without adding a line end.
 * Parameter:   const char *text                      string
 *              int *stream                           stream
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fputs(const char *text, int *stream)
{
	int len;

	if (!text)
		return -1;
	len = strlen(text);
	return fwrite(text, 1, len, stream) == len ? 0 : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fgets
 * Description: Read a line; stops after CR or LF, which is kept.
 * Parameter:   char *buffer                          destination
 *              int capacity                          size of buffer
 *              int *stream                           stream
 * Return:      char *                                buffer, or 0 if nothing was read
 *-------------------------------------------------------------------------------------------------*/
char *fgets(char *buffer, int capacity, int *stream)
{
	int n = 0, c;

	if (!buffer || capacity <= 1)
		return (char *)0;
	while (n < capacity - 1) {
		c = fgetc(stream);
		if (c < 0)
			break;
		buffer[n++] = c;
		if (c == Q9_CHAR_CR || c == Q9_CHAR_LF)
			break;
	}
	buffer[n] = 0;
	return n ? buffer : (char *)0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ferror
 * Description: Test the error state.
 * Parameter:   int *stream                           stream
 * Return:      int                                   nonzero after an error (1 for an unknown stream)
 *-------------------------------------------------------------------------------------------------*/
int ferror(int *stream)
{
	int i = q9_stream_slot(stream);

	return i < 0 ? 1 : q9_stream_error[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    feof
 * Description: Test the end-of-file state.
 * Parameter:   int *stream                           stream
 * Return:      int                                   nonzero at end of file (1 for an unknown stream)
 *-------------------------------------------------------------------------------------------------*/
int feof(int *stream)
{
	int i = q9_stream_slot(stream);

	return i < 0 ? 1 : q9_stream_eof[i];
}

/*-------------------------------------------------------------------------------------------------
 * Function:    clearerr
 * Description: Clear the error and end-of-file state.
 * Parameter:   int *stream                           stream
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void clearerr(int *stream)
{
	int i = q9_stream_slot(stream);

	if (i >= 0) {
		q9_stream_error[i] = 0;
		q9_stream_eof[i] = 0;
	}
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ungetc
 * Description: Push one character back (one per stream).
 * Parameter:   int c                                 character
 *              int *stream                           stream
 * Return:      int                                   character (0..255), or -1
 *-------------------------------------------------------------------------------------------------*/
int ungetc(int c, int *stream)
{
	int i = q9_stream_slot(stream);

	if (i < 0 || c < 0 || q9_stream_has_pushback[i])
		return -1;
	q9_stream_pushback[i] = c & 255;
	q9_stream_has_pushback[i] = 1;
	q9_stream_eof[i] = 0;
	return c & 255;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fflush
 * Description: Flush a stream (streams are unbuffered, nothing to do).
 * Parameter:   int *stream                           stream, or 0 for all
 * Return:      int                                   0, or -1 for an unknown stream
 *-------------------------------------------------------------------------------------------------*/
int fflush(int *stream)
{
	return !stream || q9_stream_slot(stream) >= 0 ? 0 : -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    getchar
 * Description: Read one character from standard input.
 * Parameter:   none
 * Return:      int                                   character (0..255), or -1
 *-------------------------------------------------------------------------------------------------*/
int getchar(void)
{
	return fgetc(q9_standard_stream(0));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    putchar
 * Description: Write one character to standard output.
 * Parameter:   int c                                 character
 * Return:      int                                   character written, or -1
 *-------------------------------------------------------------------------------------------------*/
int putchar(int c)
{
	return fputc(c, q9_standard_stream(1));
}

/*-------------------------------------------------------------------------------------------------
 * Function:    puts
 * Description: Write a string and a CR line end to standard output.
 * Parameter:   const char *text                      string
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int puts(const char *text)
{
	int *output = q9_standard_stream(1);

	if (fputs(text, output) < 0)
		return -1;
	return fputc(Q9_CHAR_CR, output) < 0 ? -1 : 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    fseek
 * Description: Set the stream position; a pushed-back character is taken into account and
 *              dropped.
 * Parameter:   int *stream                           stream
 *              long offset                           offset
 *              int origin                            0 = start, 1 = current, 2 = end
 * Return:      int                                   0, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
int fseek(int *stream, long offset, int origin)
{
	int i = q9_stream_slot(stream), result;

	if (i < 0 || origin < 0 || origin > 2)
		return -1;
	if (origin == 1 && q9_stream_has_pushback[i]) {
		if (offset == (long)0x80000000U)
			return -1;
		--offset;
	}
	result = q9_x86_path_seek(q9_stream_path[i], offset, origin);
	if (result < 0) {
		q9_stream_error[i] = 1;
		return -1;
	}
	q9_stream_has_pushback[i] = 0;
	q9_stream_eof[i] = 0;
	return 0;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    ftell
 * Description: Return the stream position.
 * Parameter:   int *stream                           stream
 * Return:      long                                  position, or -1 on error
 *-------------------------------------------------------------------------------------------------*/
long ftell(int *stream)
{
	int i = q9_stream_slot(stream), result;

	if (i < 0)
		return -1;
	result = q9_x86_path_seek(q9_stream_path[i], 0, 1);
	if (result < 0) {
		q9_stream_error[i] = 1;
		return -1;
	}
	return q9_stream_has_pushback[i] ? result - 1 : result;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    rewind
 * Description: Set the position to the start and clear the error state.
 * Parameter:   int *stream                           stream
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void rewind(int *stream)
{
	if (fseek(stream, 0, 0) == 0)
		clearerr(stream);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    freopen
 * Description: Close a stream and open another file in the same slot.
 * Parameter:   const char *name                      path name
 *              const char *mode                      C mode string
 *              int *stream                           stream to reuse
 * Return:      int *                                 stream, or 0
 *-------------------------------------------------------------------------------------------------*/
int *freopen(const char *name, const char *mode, int *stream)
{
	int i = q9_stream_slot(stream), path;

	if (i < 0 || !name || !mode)
		return (int *)0;
	q9_x86_path_close(q9_stream_path[i]);
	q9_stream_used[i] = 0;
	path = q9_x86_path_open(name, mode);
	if (path < 0)
		return (int *)0;
	q9_stream_path[i] = path;
	q9_stream_used[i] = 1;
	q9_stream_error[i] = 0;
	q9_stream_eof[i] = 0;
	q9_stream_has_pushback[i] = 0;
	return stream;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_x86_close_all_streams
 * Description: Close all open streams (called by exit).
 * Parameter:   none
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void q9_x86_close_all_streams(void)
{
	int i;

	q9_standard_stream(0);
	for (i = 0; i < Q9_STREAMS; ++i)
		if (q9_stream_used[i])
			fclose(&q9_stream_path[i]);
}
