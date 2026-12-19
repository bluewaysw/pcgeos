/* Private GZIP adapter of PC/GEOS.
 * Derived from the architecture of zlib 1.4 and the legacy GEOS gzio.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly, Mark Adler.
 * Modified source; distribution terms see zlib.h and LICENSE-UPSTREAM-1.4.txt.
 */
#ifndef Z_GZIP_H
#define Z_GZIP_H
#include "zutil.h"
#include "zmemory.h"
#include <file.h>

/* z_off_t whence constants match FilePosMode. */

/* Size of the I/O buffer, largest read or write and largest position */
#define ZG_BUFFER 2048U
#define ZG_MAX_IO 32767U
#define ZG_SEEK_MAX 0x7fffffffUL

/* Read modes: look for a header, plain data, GZIP member, end */
#define ZG_PROBE 0
#define ZG_PLAIN 1
#define ZG_MEMBER 2
#define ZG_DONE 3

/* State of a GZIP stream (the gzFile) */
typedef struct {
    z_stream stream;
    ZMemory memory;
    ZBlock buffer;               /* I/O buffer of ZG_BUFFER bytes */
    FileHandle file;
    uLong origin;                /* file position of the data start (read) */
    uLong position;              /* position in the uncompressed data */
    uLong crc;                   /* CRC-32 of the current member */
    word first;                  /* input offset, or zero in write mode */
    word count;                  /* input bytes, or pending output bytes */
    int error;                   /* first error, Z_OK if none */
    Byte mode;                   /* 'r' or 'w' */
    Byte readMode;               /* ZG_PROBE .. ZG_DONE */
    Byte seenMember;             /* a GZIP member was read */
    Byte physicalEOF;            /* FileRead reached the end of the file */
    Byte finished;               /* deflate stream is finished */
    Byte trailerWritten;         /* GZIP trailer is written */
} ZGzip;

/* Internal cross-resource entry points; never called per byte. */
int zgWriteFlush(ZGzip *s, int flush);
int zgWriteFinish(ZGzip *s);
int zgReadSeek(ZGzip *s, uLong target);
int zgWriteSeek(ZGzip *s, uLong target);
#endif
