/* zutil.c -- target dependent utility functions for the compression library
 * Copyright (C) 1995-1998 Jean-loup Gailly.
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* Modified for PC/GEOS. */

#include "zutil.h"


/* Error texts in fixed data: the returned pointers can escape a movable */
/* code resource. The texts are characters in one struct, not a table of */
/* far pointers: the offsets are constants and need no relocations. */
static struct ZErrorStrings {
    char dict[sizeof("need dictionary")];
    char end[sizeof("stream end")];
    char empty[sizeof("")];
    char file[sizeof("file error")];
    char stream[sizeof("stream error")];
    char data[sizeof("data error")];
    char memory[sizeof("insufficient memory")];
    char buffer[sizeof("buffer error")];
    char version[sizeof("incompatible version")];
} zmessages = {
    "need dictionary",
    "stream end",
    "",
    "file error",
    "stream error",
    "data error",
    "insufficient memory",
    "buffer error",
    "incompatible version",
};

/* Version string in fixed data, for the same reason */
static char zversion[] = ZLIB_VERSION;

/* Offset of each error text in zmessages, by index Z_NEED_DICT - err */
static const unsigned char zmsg_offsets[10] = {
    offsetof(struct ZErrorStrings, dict),
    offsetof(struct ZErrorStrings, end),
    offsetof(struct ZErrorStrings, empty),
    offsetof(struct ZErrorStrings, file),
    offsetof(struct ZErrorStrings, stream),
    offsetof(struct ZErrorStrings, data),
    offsetof(struct ZErrorStrings, memory),
    offsetof(struct ZErrorStrings, buffer),
    offsetof(struct ZErrorStrings, version),
    offsetof(struct ZErrorStrings, empty)
};

/* The offsets must fit in one byte */
typedef char ZErrorOffsetFits[(sizeof(struct ZErrorStrings) <= 256) ? 1 : -1];

/* Return the zlib version string */
const char * ZEXPORT zlibVersion(void)
{
    return zversion;
}

#ifdef DEBUG

#  ifndef verbose
#    define verbose 0
#  endif
int z_verbose = verbose;

/* Write a debug message and stop the program (host DEBUG build only) */
void z_error(char *m)
{
    fprintf(stderr, "%s\n", m);
    exit(1);
}
#endif

/* Convert an error code to a text, e.g. for the result of compress() and */
/* uncompress(). An unknown code gives an empty text. */
const char * ZEXPORT zError(int err)
{
    unsigned index;
    if (err < Z_VERSION_ERROR || err > Z_NEED_DICT) index = 9;
    else index = Z_NEED_DICT - err;
    return (const char *)&zmessages + zmsg_offsets[index];
}


#ifndef HAVE_MEMCPY

/* Copy len bytes (only without HAVE_MEMCPY) */
void zmemcpy(Bytef *dest, const Bytef *source, uInt len)
{
    if (len == 0) return;
    do {
        *dest++ = *source++;
    } while (--len != 0);
}

/* Compare len bytes: 0 if equal, else -1 or 1 */
int zmemcmp(const Bytef *s1, const Bytef *s2, uInt len)
{
    uInt j;

    for (j = 0; j < len; ++j) {
        if (s1[j] != s2[j]) return 2*(s1[j] > s2[j])-1;
    }
    return 0;
}

/* Set len bytes to zero */
void zmemzero(Bytef *dest, uInt len)
{
    if (len == 0) return;
    do {
        *dest++ = 0; 
    } while (--len != 0);
}
#endif

/* The default allocation functions zcalloc and zcfree are in ZMEMORY.c */

/* compress.c -- compress a memory buffer
 * Copyright (C) 1995-1998 Jean-loup Gailly.
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* Modified for PC/GEOS. */

/* One-shot API: each buffer of the caller must fit in one segment. */
/* For larger data, use the streaming API with separate buffers. */
/* Compress source into dest with the given level. On return, *destLen */
/* is the compressed size. */
int ZEXPORT compress2(Bytef *dest, uLongf *destLen,
                      const Bytef *source, uLong sourceLen, int level)
{
    z_stream stream;
    int err;

    if (destLen == Z_NULL)
        return Z_STREAM_ERROR;

    /* Check before accessing or narrowing the buffer lengths. */
    if ((uLong)(uInt)sourceLen != sourceLen ||
        (uLong)(uInt)*destLen != *destLen)
        return Z_BUF_ERROR;

    stream.next_in = (Bytef *)source;
    stream.avail_in = (uInt)sourceLen;
    stream.next_out = dest;
    stream.avail_out = (uInt)*destLen;
    stream.zalloc = (alloc_func)0;
    stream.zfree = (free_func)0;
    stream.opaque = (voidpf)0;

    err = deflateInit(&stream, level);
    if (err != Z_OK)
        return err;

    err = deflate(&stream, Z_FINISH);
    if (err != Z_STREAM_END) {
        deflateEnd(&stream);
        return err == Z_OK ? Z_BUF_ERROR : err;
    }

    *destLen = stream.total_out;
    return deflateEnd(&stream);
}

/* Compress with the default level */
int ZEXPORT compress(Bytef *dest, uLongf *destLen,
                     const Bytef *source, uLong sourceLen)
{
    return compress2(dest, destLen, source, sourceLen, Z_DEFAULT_COMPRESSION);
}

/* uncompr.c -- decompress a memory buffer
 * Copyright (C) 1995-1998 Jean-loup Gailly.
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* Modified for PC/GEOS. */

/* One-shot API: each buffer of the caller must fit in one segment. */
/* For larger data, use the streaming API with separate buffers. */
/* Decompress source into dest. On return, *destLen is the size of the data. */
int ZEXPORT uncompress(Bytef *dest, uLongf *destLen,
                       const Bytef *source, uLong sourceLen)
{
    z_stream stream;
    int err;

    if (destLen == Z_NULL)
        return Z_STREAM_ERROR;

    /* Check before accessing or narrowing the buffer lengths. */
    if ((uLong)(uInt)sourceLen != sourceLen ||
        (uLong)(uInt)*destLen != *destLen)
        return Z_BUF_ERROR;

    stream.next_in = (Bytef *)source;
    stream.avail_in = (uInt)sourceLen;
    stream.next_out = dest;
    stream.avail_out = (uInt)*destLen;
    stream.zalloc = (alloc_func)0;
    stream.zfree = (free_func)0;
    stream.opaque = (voidpf)0;

    err = inflateInit(&stream);
    if (err != Z_OK)
        return err;

    err = inflate(&stream, Z_FINISH);
    if (err != Z_STREAM_END) {
        inflateEnd(&stream);
        return err == Z_OK ? Z_BUF_ERROR : err;
    }

    *destLen = stream.total_out;
    return inflateEnd(&stream);
}
