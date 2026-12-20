/* PC/GEOS GZIP open/close, positions and error handling.
 * Derived from gzio.c and zlib 1.4 gzlib.c, Copyright (C) 1995-2026
 * Jean-loup Gailly, Mark Adler. Modified source; see zlib.h for terms.
 */
#include "zgzip.h"

/* Translate legacy zlib mode into GEOS File API flags. Preserve the legacy */
/* V switch (native rather than GEOS file), ignore binary mode. Append mode */
/* is not supported. '+' is accepted and ignored, as zlib 1.1.x did: the */
/* stream only reads or only writes. It returns 'r', 'w' or 0 for an */
/* invalid mode. */
static int parseMode(const char *mode, word *flags, int *level, int *strategy)
{
    char access = 0, c;
    word deny = 0, native = 0;
    if (!mode) return 0;
    while ((c = *mode++) != 0) {
        switch (c) {
        case 'r': case 'w':
            if (access) return 0;
            access = c; break;
        case 'b': case '+': break;
        case 'V': native = FCF_NATIVE; break;
        case 'E': case 'N': case 'R': case 'W':
            if (deny) return 0;
            deny = c == 'E' ? FILE_DENY_RW : (c == 'N' ? FILE_DENY_NONE :
                   (c == 'R' ? FILE_DENY_R : FILE_DENY_W));
            break;
        case 'f': *strategy = Z_FILTERED; break;
        case 'h': *strategy = Z_HUFFMAN_ONLY; break;
        default:
            if (c < '0' || c > '9') return 0;
            *level = c - '0'; break;
        }
    }
    if (!access) return 0;
    if (!deny) deny = FILE_DENY_RW;
    *flags = deny | (access == 'w' ? FILE_ACCESS_W | FILE_CREATE_TRUNCATE | native : FILE_ACCESS_R);
    return access;
}

/* End the codec, close the file and free the memory of a GZIP stream. */
/* It returns the first error. */
static int release(ZGzip *s)
{
    int rc = s->error, end;
    if (s->stream.state) {
        end = s->mode == 'w' ? deflateEnd(&s->stream) : inflateEnd(&s->stream);
        if (rc == Z_OK && end != Z_OK) rc = end;
    }
    if (s->file && FileClose(s->file, FALSE) != 0 && rc == Z_OK) rc = Z_ERRNO;
    zMemFreeBlock(&s->memory, &s->buffer);
    zcfree(Z_NULL, s);
    return rc;
}

/* Open a GZIP stream on a path or on an open file handle (path NULL). */
/* In write mode, write the GZIP header at once. */
static gzFile openGzip(const char *path, int fd, const char *mode)
{
    ZGzip *s;
    word flags;
    Byte header[10];
    int access, level = Z_DEFAULT_COMPRESSION, strategy = Z_DEFAULT_STRATEGY;
    int rc;
    access = parseMode(mode, &flags, &level, &strategy);
    if (!access || (!path && fd < 0)) return Z_NULL;

    /* Stream struct and I/O buffer; the buffer is a native movable block */
    s = (ZGzip *)zcalloc(Z_NULL, 1, sizeof(ZGzip));
    if (!s) return Z_NULL;
    s->mode = (Byte)access;
    s->memory.nativeBlocks = TRUE;
    rc = zMemAllocBlock(&s->memory, &s->buffer, ZG_BUFFER, 1, FALSE);
    if (rc != Z_OK) goto fail;
    /* Do not initialize Inflate before detecting GZIP. Plain files need no */
    /* codec. Prepare the writer before opening/truncating the output file. */
    if (access == 'w') {
        rc = deflateInit2_(&s->stream, level, Z_DEFLATED, -MAX_WBITS,
                           DEF_MEM_LEVEL, strategy, ZLIB_VERSION, sizeof(z_stream));
        if (rc != Z_OK) goto fail;
    }

    /* Open or create the file */
    if (path) {
        /* Preserve the legacy fopen path representation: the public char */
        /* pointer was passed directly to the native File API. */
        s->file = access == 'w' ? FileCreate((const TCHAR *)path, flags, FILE_ATTR_NORMAL) :
                  FileOpen((const TCHAR *)path, (byte)flags);
    } else s->file = (FileHandle)fd;
    if (!s->file) goto fail;

    /* Write mode: minimal GZIP header. Read mode: remember the start for */
    /* gzrewind and gzseek. */
    if (access == 'w') {
        memset(header, 0, sizeof(header));
        header[0] = 0x1f; header[1] = 0x8b; header[2] = Z_DEFLATED;
        header[9] = OS_CODE;
        if (FileWrite(s->file, header, sizeof(header), FALSE) != sizeof(header)) goto fail;
    } else {
        s->origin = FilePos(s->file, 0, FILE_POS_RELATIVE);
        if (s->origin == 0xffffffffUL) goto fail;
    }
    return (gzFile)s;
fail:
    /* On gzdopen failure ownership has not transferred. */
    if (!path) s->file = NullHandle;
    release(s);
    return Z_NULL;
}

/* Open a GZIP file by path */
gzFile ZEXPORT gzopen(const char *path, const char *mode)
{
    if (!path) return Z_NULL;
    return openGzip(path, -1, mode);
}

/* Open a GZIP stream on an open GEOS file handle */
gzFile ZEXPORT gzdopen(int fd, const char *mode)
{
    if (fd <= 0) return Z_NULL;
    return openGzip(Z_NULL, fd, mode);
}

/* Finish the member in write mode and close the stream */
int ZEXPORT gzclose(gzFile file)
{
    ZGzip *s = (ZGzip *)file;
    if (!s) return Z_STREAM_ERROR;
    if (s->mode == 'w' && s->error == Z_OK) s->error = zgWriteFinish(s);
    return release(s);
}

/* Return the error text and code of the stream. Only expose stable */
/* library strings; no allocation in an error path. */
const char * ZEXPORT gzerror(gzFile file, int *errnum)
{
    ZGzip *s = (ZGzip *)file;
    int rc = s ? s->error : Z_STREAM_ERROR;
    /* As zlib 1.1.x: the clean end of GZIP data is Z_STREAM_END */
    if (rc == Z_OK && s->mode == 'r' && s->readMode == ZG_DONE &&
        s->seenMember) rc = Z_STREAM_END;
    if (errnum) *errnum = rc;
    return zError(rc);
}

/* Return the position in the uncompressed data */
z_off_t ZEXPORT gztell(gzFile file)
{
    ZGzip *s = (ZGzip *)file;
    if (!s || s->error < 0 || s->position > ZG_SEEK_MAX) return -1L;
    return (z_off_t)s->position;
}

/* Move to a position in the uncompressed data (SEEK_SET or SEEK_CUR). */
/* In write mode only forward moves are possible. */
z_off_t ZEXPORT gzseek(gzFile file, z_off_t offset, int whence)
{
    ZGzip *s = (ZGzip *)file;
    uLong target, delta;
    if (!s || s->error < 0) return -1L;

    /* Calculate the target without overflow */
    if (whence == SEEK_SET) {
        if (offset < 0 || (uLong)offset > ZG_SEEK_MAX) return -1L;
        target = (uLong)offset;
    } else if (whence == SEEK_CUR) {
        if (s->position > ZG_SEEK_MAX) return -1L;
        if (offset < 0) {
            delta = (uLong)(-(offset + 1L)) + 1UL;
            if (delta > s->position) return -1L;
            target = s->position - delta;
        } else {
            if ((uLong)offset > ZG_SEEK_MAX - s->position) return -1L;
            target = s->position + (uLong)offset;
        }
    } else return -1L;
    if (s->mode == 'w') {
        if (!zgWriteSeek(s, target)) return -1L;
    } else if (!zgReadSeek(s, target)) return -1L;
    return (z_off_t)s->position;
}

/* Return 1 if a read stream reached the end of the data. After a read */
/* error (for example a truncated file) no more data comes: return 1 as */
/* zlib 1.1.x did, so that a loop on gzeof ends. */
int ZEXPORT gzeof(gzFile file)
{
    ZGzip *s = (ZGzip *)file;
    return s && s->mode == 'r' && (s->readMode == ZG_DONE || s->error < 0);
}

/* GZIP member reader, derived from legacy gzio.c and zlib 1.4 gzread.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly, Mark Adler.
 * Modified for PC/GEOS; distribution terms see zlib.h.
 */

/* Fill the I/O buffer until it holds at least need bytes. It returns 0 at */
/* the end of the file or on an error. */
/* Retain up to two lookahead bytes across a refill. FileRead returns */
/* (word)-1 on a hard error and a byte count on short read / EOF. */
static int fill(ZGzip *s, Byte *buf, word need)
{
    word n;
    if (s->count >= need) return 1;
    if (s->physicalEOF || s->error < 0) return 0;
    if (s->count && s->first) memmove(buf, buf + s->first, s->count);
    s->first = 0;
    while (s->count < need) {
        n = FileRead(s->file, buf + s->count, ZG_BUFFER - s->count, FALSE);
        if (n == (word)-1) { s->error = Z_ERRNO; break; }
        if (!n) {
            s->physicalEOF = 1;
            break;
        }
        s->count += n;
    }
    return s->count >= need;
}

/* Return the next input byte, or -1 at the end of the file or on an error */
static int getByte(ZGzip *s, Byte *buf)
{
    if (!s->count && !fill(s, buf, 1)) return -1;
    --s->count;
    return buf[s->first++];
}

/* Return the next header byte and add it to the header CRC. */
/* Header CRC32 state (uncomplemented) is local to header parsing. Use the */
/* existing fixed table, avoiding an exported checksum call per byte. */
static int headerByte(ZGzip *s, Byte *buf, const uLongf *table, uLong *crc)
{
    int c = getByte(s, buf);
    if (c >= 0) *crc = table[(Byte)(*crc ^ (Byte)c)] ^ (*crc >> 8);
    return c;
}

/* Read the GZIP header of the next member and prepare inflate. Data */
/* without a GZIP header at the start is read as plain data. It returns 0 */
/* on an error. */
static int header(ZGzip *s, Byte *buf)
{
    const uLongf *table;
    uLong check = 0xffffffffUL;
    int flags, c, hi, i, rc;
    word extra;
    if (!fill(s, buf, 2)) {
        if (s->error < 0) return 0;
        if (s->seenMember || !s->count) s->readMode = ZG_DONE;
        else s->readMode = ZG_PLAIN;
        return 1;
    }
    if (buf[s->first] != 0x1f || buf[s->first + 1] != 0x8b) {
        /* Match upstream: initial plain data is transparent, trailing */
        /* non-GZIP garbage after a complete member is ignored. */
        /* ATTENTION: zlib 1.1.x gave data after a member as plain data. */
        /* Here gzread drops it, as zlib 1.2 and later do: garbage at the */
        /* end of a file is not data. To restore, set ZG_PLAIN here. */
        s->readMode = s->seenMember ? ZG_DONE : ZG_PLAIN;
        return 1;
    }

    /* Magic, method, flags, time, extra flags and OS */
    table = get_crc_table();
    headerByte(s, buf, table, &check); headerByte(s, buf, table, &check);
    if (headerByte(s, buf, table, &check) != Z_DEFLATED) goto bad;
    flags = headerByte(s, buf, table, &check);
    if (flags < 0 || (flags & 0xe0)) goto bad;
    for (i = 0; i < 6; ++i) if (headerByte(s, buf, table, &check) < 0) goto bad;

    /* Optional extra field, file name, comment and header CRC */
    if (flags & 4) {
        c = headerByte(s, buf, table, &check);
        hi = headerByte(s, buf, table, &check);
        if (c < 0 || hi < 0) goto bad;
        extra = (word)c | ((word)hi << 8);
        while (extra--) if (headerByte(s, buf, table, &check) < 0) goto bad;
    }
    for (i = 8; i <= 16; i <<= 1) if (flags & i) {
        do { c = headerByte(s, buf, table, &check); } while (c > 0);
        if (c < 0) goto bad;
    }
    if (flags & 2) {
        c = getByte(s, buf); hi = getByte(s, buf);
        if (c < 0 || hi < 0 || ((word)c | ((word)hi << 8)) !=
            (word)(check ^ 0xffffffffUL)) goto bad;
    }

    /* Raw inflate for the member data */
    rc = s->stream.state ? inflateReset(&s->stream) :
        inflateInit2_(&s->stream, -Z_INFLATE_MAX_WBITS, ZLIB_VERSION, sizeof(z_stream));
    if (rc != Z_OK) { s->error = rc; return 0; }
    s->crc = 0;
    s->seenMember = 1;
    s->readMode = ZG_MEMBER;
    return 1;
bad:
    if (s->error == Z_OK) s->error = Z_DATA_ERROR;
    return 0;
}

/* Read a 32-bit value LSB first. It returns 0 at the end of the file. */
static int readLong(ZGzip *s, Byte *buf, uLong *value)
{
    int i, c;
    *value = 0;
    for (i = 0; i < 32; i += 8) {
        c = getByte(s, buf);
        if (c < 0) return 0;
        *value |= (uLong)c << i;
    }
    return 1;
}

/* Read up to len uncompressed bytes into out. It returns the number of */
/* bytes, or -1 on an error without data. */
/* The I/O block is locked by the public operation, not by each read. Never */
/* retain codec pointers to this block after unlocking. */
static int readLocked(ZGzip *s, Byte *buf, Byte *out, word len)
{
    word done = 0, n, before;
    uLong crc, size;
    int rc;
    while (done < len && s->error == Z_OK && s->readMode != ZG_DONE) {
        if (s->readMode == ZG_PROBE) {
            if (!header(s, buf)) break;
            continue;
        }
        if (s->readMode == ZG_PLAIN) {
            if (!fill(s, buf, 1)) {
                if (s->error == Z_OK) s->readMode = ZG_DONE;
                break;
            }
            n = len - done;
            if (n > s->count) n = s->count;
            memcpy(out + done, buf + s->first, n);
            s->first += n; s->count -= n; done += n;
            continue;
        }

        /* GZIP member: inflate and check the CRC and size trailer */
        if (!s->count) fill(s, buf, 1);
        if (s->error < 0) break;
        s->stream.next_in = buf + s->first;
        s->stream.avail_in = before = s->count;
        s->stream.next_out = out + done;
        s->stream.avail_out = len - done;
        rc = inflate(&s->stream, Z_NO_FLUSH);
        s->first += before - s->stream.avail_in;
        s->count = s->stream.avail_in;
        n = len - done - s->stream.avail_out;
        if (n) s->crc = crc32(s->crc, out + done, n);
        done += n;
        if (rc == Z_STREAM_END) {
            if (!readLong(s, buf, &crc) || !readLong(s, buf, &size) ||
                crc != s->crc || size != s->stream.total_out) {
                if (s->error == Z_OK) s->error = Z_DATA_ERROR;
                break;
            }
            /* Release codec history between members. */
            inflateEnd(&s->stream);
            s->readMode = ZG_PROBE;
        } else if (rc != Z_OK && rc != Z_BUF_ERROR) {
            s->error = rc < 0 ? rc : Z_DATA_ERROR;
            break;
        } else if (!n && before == s->count) {
            /* No progress with room for output: truncated or invalid data. */
            s->error = Z_DATA_ERROR;
            break;
        }
    }

    /* No pointer into the buffers stays in the stream */
    s->stream.next_in = s->stream.next_out = Z_NULL;
    s->stream.avail_in = s->stream.avail_out = 0;
    s->position += done;
    return done ? (int)done : (s->error < 0 ? -1 : 0);
}

/* Read up to len uncompressed bytes. As zlib 1.1.x any length is valid: */
/* read in parts of at most ZG_MAX_IO. A result above 32767 is negative, */
/* as in zlib 1.1.x. */
int ZEXPORT gzread(gzFile file, voidp out, unsigned len)
{
    ZGzip *s = (ZGzip *)file;
    Byte *buf;
    unsigned done = 0;
    word part;
    int rc = 0;
    if (!s || s->mode != 'r' || (!out && len)) return -1;
    if (s->error < 0) return -1;
    if (!len || s->readMode == ZG_DONE) return 0;
    buf = (Byte *)zMemLockBlock(&s->buffer);
    if (!buf) { s->error = Z_MEM_ERROR; return -1; }
    while (done < len) {
        part = len - done > ZG_MAX_IO ? ZG_MAX_IO : (word)(len - done);
        rc = readLocked(s, buf, (Byte *)out + done, part);
        if (rc <= 0) break;
        done += (unsigned)rc;
        if ((word)rc != part) break;
    }
    zMemUnlockBlock(&s->buffer);
    return done ? (int)done : rc;
}

/* Read one byte, or -1 at the end or on an error */
int ZEXPORT gzgetc(gzFile file)
{
    Byte c;
    return gzread(file, &c, 1) == 1 ? c : -1;
}

/* Read a line of at most len - 1 characters, with the newline */
char * ZEXPORT gzgets(gzFile file, char *out, int len)
{
    ZGzip *s = (ZGzip *)file;
    Byte *buf;
    int n = 0;
    if (!s || s->mode != 'r' || !out || len <= 0 || s->error < 0) return Z_NULL;
    if (len == 1) { *out = 0; return out; }
    buf = (Byte *)zMemLockBlock(&s->buffer);
    if (!buf) { s->error = Z_MEM_ERROR; return Z_NULL; }
    while (n < len - 1 && readLocked(s, buf, (Byte *)out + n, 1) == 1) {
        if (out[n++] == '\n') break;
    }
    zMemUnlockBlock(&s->buffer);
    out[n] = 0;
    return n ? out : Z_NULL;
}

/* Move a read stream back to the start of the data */
int ZEXPORT gzrewind(gzFile file)
{
    ZGzip *s = (ZGzip *)file;
    if (!s || s->mode != 'r' || FilePos(s->file, s->origin, FILE_POS_START) != s->origin) return -1;
    if (s->stream.state) inflateEnd(&s->stream);
    memset(&s->stream, 0, sizeof(z_stream));
    s->position = s->crc = 0;
    s->first = s->count = 0;
    s->error = Z_OK;
    s->readMode = ZG_PROBE;
    s->physicalEOF = s->seenMember = 0;
    return 0;
}

/* Move a read stream to target. Plain data uses a file seek; compressed */
/* data is read from the start or forward. It returns 0 on failure. */
int zgReadSeek(ZGzip *s, uLong target)
{
    Byte scratch[256];
    word n;
    int got;
    Byte *buf;
    if (target == s->position) return 1;
    if (s->readMode == ZG_PROBE && !s->seenMember) {
        buf = (Byte *)zMemLockBlock(&s->buffer);
        if (!buf) { s->error = Z_MEM_ERROR; return 0; }
        got = header(s, buf);
        zMemUnlockBlock(&s->buffer);
        if (!got) return 0;
    }
    if (s->readMode == ZG_PLAIN || (s->readMode == ZG_DONE && !s->seenMember)) {
        if (target > 0xffffffffUL - s->origin ||
            FilePos(s->file, s->origin + target, FILE_POS_START) != s->origin + target) return 0;
        s->first = s->count = 0; s->physicalEOF = 0;
        s->readMode = ZG_PLAIN; s->position = target;
        return 1;
    }
    if (target < s->position && gzrewind((gzFile)s) != 0) return 0;
    while (target > s->position) {
        n = target - s->position > sizeof(scratch) ? sizeof(scratch) : (word)(target - s->position);
        got = gzread((gzFile)s, scratch, n);
        if (got <= 0) return 0;
    }
    return 1;
}
