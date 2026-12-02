/*-------------------------------------------------------------------------------------------------
 * File:        xdr.c
 *
 * Description: XDR memory streams for the RPC tools (RFC 4506, sections 4.1/4.2, 4.4, 4.9/4.11,
 *              4.13, 4.19): integers in network byte order, opaque data padded to four bytes,
 *              strings, arrays and optional objects with callback and release. Only memory
 *              streams exist; a stream with an operations table (x_ops) is refused.
 * Owner:       afoe / cla
 * Version:     0.21
 *
 * This file is part of the Q9-Forge repository. See https://github.com/Q9-Forge.
 *
 * Edition History
 *---------+-----+--------------------------------------------------------------------------+------
 * Date    | Ver.| Description                                                              | By
 *---------+-----+--------------------------------------------------------------------------+------
 * 26-11-26| 0.10| Initial version                                                          | afoe
 * 26-11-30| 0.20| Migration: English, neutral wording, headers                             | cla
 * 26-12-02| 0.21| Moved to common/ (shared by 68k and x86)                                 | cla
 *---------+-----+--------------------------------------------------------------------------+------
 */
#include <RPC/rpc.h>
#include <stdlib.h>
#include <string.h>

/*-------------------------------------------------------------------------------------------------
 * Function:    xdrmem_create
 * Description: Set up a memory stream. An invalid operation or buffer marks the stream unusable.
 * Parameter:   XDR *stream                           stream to set up
 *              char *buffer                          memory buffer
 *              unsigned int size                     size of the buffer
 *              int operation                         XDR_ENCODE, XDR_DECODE or XDR_FREE
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void xdrmem_create(XDR *stream, char *buffer, unsigned int size, int operation)
{
	stream->x_op = operation;
	stream->x_ops = (struct xdr_ops *)0;
	stream->x_public = (char *)0;
	stream->x_private = buffer;
	stream->x_base = buffer;
	stream->x_handy = size <= 2147483647U ? size : -1;
	if (operation < 0 || operation > 2 || (!buffer && size))
		stream->x_handy = -1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_getpos
 * Description: Return the current position in the buffer.
 * Parameter:   XDR *stream                           stream
 * Return:      unsigned int                          byte offset
 *-------------------------------------------------------------------------------------------------*/
unsigned int xdr_getpos(XDR *stream)
{
	return stream->x_private - stream->x_base;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_setpos
 * Description: Set the position within the buffer.
 * Parameter:   XDR *stream                           stream
 *              unsigned int position                 new byte offset
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_setpos(XDR *stream, unsigned int position)
{
	unsigned int capacity;

	if (stream->x_ops || stream->x_handy < 0 || stream->x_op == XDR_FREE)
		return 0;
	capacity = xdr_getpos(stream) + stream->x_handy;
	if (position > capacity)
		return 0;
	stream->x_private = stream->x_base + position;
	stream->x_handy = capacity - position;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    q9_xdr_word
 * Description: Encode or decode one 32-bit word in network byte order.
 * Parameter:   XDR *stream                           stream
 *              unsigned int *value                   value to encode, or receives the decoded value
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
static int q9_xdr_word(XDR *stream, unsigned int *value)
{
	unsigned char *p;

	if (!stream || !value || stream->x_ops)
		return 0;
	if (stream->x_op == XDR_FREE)
		return 1;
	if (stream->x_handy < 4 || (stream->x_op != XDR_ENCODE && stream->x_op != XDR_DECODE))
		return 0;
	p = (unsigned char *)stream->x_private;
	if (stream->x_op == XDR_ENCODE) {
		p[0] = *value >> 24;
		p[1] = *value >> 16;
		p[2] = *value >> 8;
		p[3] = *value;
	} else
		*value = ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) | ((unsigned int)p[2] << 8) | p[3];
	stream->x_private += 4;
	stream->x_handy -= 4;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_int
 * Description: Encode or decode an int.
 * Parameter:   XDR *stream                           stream
 *              int *value                            value
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_int(XDR *stream, int *value)
{
	return q9_xdr_word(stream, (unsigned int *)value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_u_int
 * Description: Encode or decode an unsigned int.
 * Parameter:   XDR *stream                           stream
 *              unsigned int *value                   value
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_u_int(XDR *stream, unsigned int *value)
{
	return q9_xdr_word(stream, value);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_opaque
 * Description: Encode or decode fixed-length opaque data, padded with zero bytes to a multiple of
 *              four.
 * Parameter:   XDR *stream                           stream
 *              char *buffer                          data
 *              unsigned int count                    number of bytes
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_opaque(XDR *stream, char *buffer, unsigned int count)
{
	unsigned int padded, i;

	if (!stream || stream->x_ops)
		return 0;
	if (stream->x_op == XDR_FREE)
		return 1;
	if (count > 2147483644U || (!buffer && count))
		return 0;
	padded = (count + 3U) & 0xfffffffcU;
	if (stream->x_handy < 0 || padded > (unsigned int)stream->x_handy)
		return 0;
	if (stream->x_op == XDR_ENCODE) {
		for (i = 0; i < count; ++i)
			stream->x_private[i] = buffer[i];
		while (i < padded)
			stream->x_private[i++] = 0;
	} else if (stream->x_op == XDR_DECODE) {
		for (i = 0; i < count; ++i)
			buffer[i] = stream->x_private[i];
	} else
		return 0;
	stream->x_private += padded;
	stream->x_handy -= padded;
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_string
 * Description: Encode, decode or release a string. Decoding allocates the string if *text is 0.
 * Parameter:   XDR *stream                           stream
 *              char **text                           string
 *              unsigned int maximum                  maximum length
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_string(XDR *stream, char **text, unsigned int maximum)
{
	unsigned int count;
	int allocated = 0;
	char *destination;

	if (!stream || !text || stream->x_ops)
		return 0;
	if (stream->x_op == XDR_FREE) {
		free(*text);
		*text = (char *)0;
		return 1;
	}
	if (stream->x_op == XDR_ENCODE) {
		if (!*text)
			return 0;
		count = strlen(*text);
	} else
		count = 0;
	if (!q9_xdr_word(stream, &count) || count > maximum || count > 2147483646U)
		return 0;
	if (stream->x_op == XDR_DECODE && !*text) {
		*text = malloc(count + 1);
		if (!*text)
			return 0;
		allocated = 1;
	}
	if (!xdr_opaque(stream, *text, count)) {
		if (allocated) {
			free(*text);
			*text = (char *)0;
		}
		return 0;
	}
	if (stream->x_op == XDR_DECODE) {
		destination = *text;
		destination[count] = 0;
	}
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_wrapstring
 * Description: Encode, decode or release a string without length limit.
 * Parameter:   XDR *stream                           stream
 *              char **text                           string
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_wrapstring(XDR *stream, char **text)
{
	return xdr_string(stream, text, 0xffffffffU);
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_array
 * Description: Encode, decode or release a variable-length array; each element is handled by
 *              filter.
 * Parameter:   XDR *stream                           stream
 *              char **array                          array, allocated on decode if 0
 *              unsigned int *count                   number of elements
 *              unsigned int maximum                  maximum number of elements
 *              unsigned int element_size             size of one element
 *              xdrproc_t filter                      element filter
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_array(XDR *stream, char **array, unsigned int *count, unsigned int maximum,
              unsigned int element_size, xdrproc_t filter)
{
	unsigned int i, total;

	if (!stream || !array || !count || !filter || !element_size || stream->x_ops)
		return 0;
	if (!q9_xdr_word(stream, count) || *count > maximum || *count > 2147483647U / element_size)
		return 0;
	total = *count * element_size;
	if (stream->x_op == XDR_DECODE && !*array && total) {
		*array = calloc(*count, element_size);
		if (!*array)
			return 0;
	}
	if (*count && !*array)
		return 0;
	for (i = 0; i < *count; ++i)
		if (!filter(stream, *array + i * element_size))
			return 0;
	if (stream->x_op == XDR_FREE) {
		free(*array);
		*array = (char *)0;
		*count = 0;
	}
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_pointer
 * Description: Encode, decode or release an optional object (present flag followed by the
 *              object).
 * Parameter:   XDR *stream                           stream
 *              char **object                         object, allocated on decode if 0
 *              unsigned int size                     size of the object
 *              xdrproc_t filter                      object filter
 * Return:      int                                   1 on success, 0 otherwise
 *-------------------------------------------------------------------------------------------------*/
int xdr_pointer(XDR *stream, char **object, unsigned int size, xdrproc_t filter)
{
	unsigned int present;

	if (!stream || !object || !filter || !size || size > 2147483647U || stream->x_ops)
		return 0;
	present = *object != 0;
	if (stream->x_op != XDR_FREE && !q9_xdr_word(stream, &present))
		return 0;
	if (present > 1)
		return 0;
	if (!present) {
		*object = (char *)0;
		return 1;
	}
	if (stream->x_op == XDR_DECODE && !*object) {
		*object = calloc(1, size);
		if (!*object)
			return 0;
	}
	if (!filter(stream, *object))
		return 0;
	if (stream->x_op == XDR_FREE) {
		free(*object);
		*object = (char *)0;
	}
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_void
 * Description: Filter for no data.
 * Parameter:   none
 * Return:      int                                   always 1
 *-------------------------------------------------------------------------------------------------*/
int xdr_void(void)
{
	return 1;
}

/*-------------------------------------------------------------------------------------------------
 * Function:    xdr_free
 * Description: Release the memory of an object decoded with filter.
 * Parameter:   xdrproc_t filter                      filter of the object
 *              void *object                          object
 * Return:      void
 *-------------------------------------------------------------------------------------------------*/
void xdr_free(xdrproc_t filter, void *object)
{
	XDR stream;

	if (!filter)
		return;
	xdrmem_create(&stream, (char *)0, 0, XDR_FREE);
	filter(&stream, object);
}
