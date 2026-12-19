/* Private GZIP adapter, PC/GEOS modernization phase 9.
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

#define ZG_BUFFER 2048U
#define ZG_MAX_IO 32767U
#define ZG_SEEK_MAX 0x7fffffffUL
#define ZG_PROBE 0
#define ZG_PLAIN 1
#define ZG_MEMBER 2
#define ZG_DONE 3

typedef struct {
    z_stream stream;
    ZMemory memory;
    ZBlock buffer;
    FileHandle file;
    uLong origin;
    uLong position;
    uLong crc;
    word first;                  /* input offset, or zero in write mode */
    word count;                  /* input bytes, or pending output bytes */
    int error;
    Byte mode;
    Byte readMode;
    Byte seenMember;
    Byte physicalEOF;
    Byte finished;
    Byte trailerWritten;
} ZGzip;

/* Internal cross-resource entry points; never called per byte. */
int zgWriteFlush(ZGzip *s, int flush);
int zgWriteFinish(ZGzip *s);
int zgReadSeek(ZGzip *s, uLong target);
int zgWriteSeek(ZGzip *s, uLong target);
#endif
