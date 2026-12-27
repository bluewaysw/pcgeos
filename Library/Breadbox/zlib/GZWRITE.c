/* GZIP member writer, derived from legacy gzio.c and zlib 1.4 gzwrite.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly, Mark Adler.
 * Modified for PC/GEOS; distribution terms see zlib.h.
 */
#include "zgzip.h"
#include <stdarg.h>

/* Write the compressed bytes of the I/O buffer to the file */
static int drain(ZGzip *s, Byte *buf)
{
    if (s->count && FileWrite(s->file, buf, s->count, FALSE) != s->count) {
        s->error = Z_ERRNO;
        return 0;
    }
    s->count = 0;
    return 1;
}

/* Set the free part of the I/O buffer as deflate output */
static void bindOutput(ZGzip *s, Byte *buf)
{
    s->stream.next_out = buf + s->count;
    s->stream.avail_out = ZG_BUFFER - s->count;
}

/* Remove the buffer pointers from the stream and unlock the I/O buffer */
static void unbind(ZGzip *s)
{
    s->stream.next_in = s->stream.next_out = Z_NULL;
    s->stream.avail_in = s->stream.avail_out = 0;
    zMemUnlockBlock(&s->buffer);
}

/* Compress len bytes (at most ZG_MAX_IO) and return the number of bytes */
/* that were used */
static int writePart(gzFile file, const Byte *input, word len)
{
    ZGzip *s = (ZGzip *)file;
    Byte *buf;
    word done, before;
    int rc;
    if (!s || s->mode != 'w' || s->error < 0 || s->finished ||
        len > ZG_MAX_IO || (!input && len)) return 0;
    if (!len) return 0;
    buf = (Byte *)zMemLockBlock(&s->buffer);
    if (!buf) { s->error = Z_MEM_ERROR; return 0; }
    s->stream.next_in = (Bytef *)input;
    s->stream.avail_in = (uInt)len;
    while (s->stream.avail_in) {
        if (s->count == ZG_BUFFER && !drain(s, buf)) break;
        bindOutput(s, buf);
        before = s->stream.avail_in;
        rc = deflate(&s->stream, Z_NO_FLUSH);
        if (rc != Z_OK) { s->error = rc; break; }
        if (before == s->stream.avail_in && s->count == ZG_BUFFER - s->stream.avail_out) {
            s->error = Z_BUF_ERROR; break;
        }
        s->count = ZG_BUFFER - s->stream.avail_out;
    }

    /* CRC and size of the uncompressed data for the trailer */
    done = (word)len - s->stream.avail_in;
    if (done) s->crc = crc32(s->crc, (const Bytef *)input, done);
    s->position += done;
    unbind(s);
    return (int)done;
}

/* Compress len bytes and return the number of bytes that were used. As */
/* zlib 1.1.x any length is valid: write in parts of at most ZG_MAX_IO. A */
/* result above 32767 is negative, as in zlib 1.1.x. */
int ZEXPORT gzwrite(gzFile file, const voidp input, unsigned len)
{
    unsigned done = 0;
    word part;
    int n;
    while (done < len) {
        part = len - done > ZG_MAX_IO ? ZG_MAX_IO : (word)(len - done);
        n = writePart(file, (const Byte *)input + done, part);
        if (n <= 0) break;
        done += (unsigned)n;
        if ((word)n != part) break;
    }
    return (int)done;
}

/* Write one byte. It returns the byte, or -1 on an error. */
int ZEXPORT gzputc(gzFile file, int c)
{
    Byte b = (Byte)c;
    return gzwrite(file, &b, 1) == 1 ? b : -1;
}

/* Write a string without its terminator */
int ZEXPORT gzputs(gzFile file, const char *text)
{
    word len;
    if (!text || !file || ((ZGzip *)file)->mode != 'w' ||
        ((ZGzip *)file)->error < 0 || ((ZGzip *)file)->finished) return -1;
    len = 0;
    while (text[len]) ++len;
    return gzwrite(file, (voidp)text, len) == len ? (int)len : -1;
}

/* Flush deflate with the given mode and write all output to the file. */
/* A Z_BUF_ERROR with no output is the normal repeated-flush case. */
int zgWriteFlush(ZGzip *s, int flush)
{
    Byte *buf;
    int rc;
    word produced;
    if (!s || s->mode != 'w' || flush < Z_NO_FLUSH || flush > Z_FINISH)
        return Z_STREAM_ERROR;
    if (s->error < 0) return s->error;
    if (s->finished) return flush == Z_FINISH ? Z_OK : Z_STREAM_ERROR;
    buf = (Byte *)zMemLockBlock(&s->buffer);
    if (!buf) return s->error = Z_MEM_ERROR;
    s->stream.next_in = Z_NULL;
    s->stream.avail_in = 0;
    for (;;) {
        if (!drain(s, buf)) break;
        bindOutput(s, buf);
        rc = deflate(&s->stream, flush);
        s->count = produced = ZG_BUFFER - s->stream.avail_out;
        if (rc != Z_OK && rc != Z_STREAM_END && rc != Z_BUF_ERROR) {
            s->error = rc; break;
        }
        if (!drain(s, buf)) break;
        if (rc == Z_STREAM_END) { s->finished = 1; break; }
        if (flush == Z_FINISH) {
            if (!produced) { s->error = Z_BUF_ERROR; break; }
        } else if (produced < ZG_BUFFER) break;
    }
    unbind(s);
    return s->error;
}

/* Flush the stream. Z_FINISH also writes the trailer. As zlib 1.1.x, it */
/* does not commit the file. */
int ZEXPORT gzflush(gzFile file, int flush)
{
    ZGzip *s = (ZGzip *)file;
    if (!s || s->mode != 'w') return Z_STREAM_ERROR;
    return flush == Z_FINISH ? zgWriteFinish(s) : zgWriteFlush(s, flush);
}

/* Change level and strategy. Pending output goes to the file first. */
int ZEXPORT gzsetparams(gzFile file, int level, int strategy)
{
    ZGzip *s = (ZGzip *)file;
    Byte *buf;
    int rc;
    word before;
    if (!s || s->mode != 'w' || s->finished || level < -1 || level > 9 ||
        strategy < Z_DEFAULT_STRATEGY || strategy > Z_HUFFMAN_ONLY) return Z_STREAM_ERROR;
    if (s->error < 0) return s->error;
    buf = (Byte *)zMemLockBlock(&s->buffer);
    if (!buf) return s->error = Z_MEM_ERROR;
    s->stream.next_in = Z_NULL;
    s->stream.avail_in = 0;
    for (;;) {
        if (s->count == ZG_BUFFER && !drain(s, buf)) { rc = s->error; break; }
        bindOutput(s, buf);
        before = s->count;
        rc = deflateParams(&s->stream, level, strategy);
        s->count = ZG_BUFFER - s->stream.avail_out;
        if (rc != Z_BUF_ERROR) break;
        if (before == s->count) {
            if (!before) break;
            if (!drain(s, buf)) { rc = s->error; break; }
        }
    }
    if (rc < 0 && rc != Z_STREAM_ERROR && rc != Z_BUF_ERROR) s->error = rc;
    unbind(s);
    return rc;
}

/* Store a 32-bit value LSB first */
static void putLong(Byte *buf, uLong value)
{
    int i;
    for (i = 0; i < 4; ++i) { *buf++ = (Byte)value; value >>= 8; }
}

/* Finish the deflate stream and write the GZIP trailer (CRC and size), once */
int zgWriteFinish(ZGzip *s)
{
    Byte trailer[8];
    int rc;
    if (s->error < 0) return s->error;
    if (s->trailerWritten) return Z_OK;
    rc = zgWriteFlush(s, Z_FINISH);
    if (rc != Z_OK) return rc;
    putLong(trailer, s->crc);
    putLong(trailer + 4, s->position);
    if (FileWrite(s->file, trailer, sizeof(trailer), FALSE) != sizeof(trailer))
        return s->error = Z_ERRNO;
    s->trailerWritten = 1;
    return Z_OK;
}

/* Move a write stream forward to target: write zero bytes */
int zgWriteSeek(ZGzip *s, uLong target)
{
    Byte zeros[256];
    word n;
    if (target < s->position || s->finished) return 0;
    if (target == s->position) return 1;
    memset(zeros, 0, sizeof(zeros));
    while (target > s->position) {
        n = target - s->position > sizeof(zeros) ? sizeof(zeros) : (word)(target - s->position);
        if (gzwrite((gzFile)s, zeros, n) != n) return 0;
    }
    return 1;
}

/* Bounded SBCS GZIP formatting for PC/GEOS. The target stdio has no */
/* vsnprintf; do not call unbounded vsprintf. GZIP remains a */
/* byte-oriented interface even in a DBCS build. Supported: integer, */
/* character, string, percent, width/precision/flags. Unsupported */
/* conversions fail without writing a partial formatted string. */

/* Largest formatted result */
#define ZG_FORMAT_MAX 4095U

/* Format flags */
#define F_LEFT 1
#define F_PLUS 2
#define F_SPACE 4
#define F_ZERO 8
#define F_ALT 16

/* Output of the formatter. length can grow above capacity: the first */
/* pass only measures the result. */
typedef struct {
    char *data;
    word length;
    word capacity;
} FormatBuffer;

/* Append text; copy it only if it fits into the buffer */
static int append(FormatBuffer *b, const char *text, word length)
{
    if (length > ZG_FORMAT_MAX - b->length) return 0;
    if (length && b->length <= b->capacity &&
        length <= b->capacity - b->length)
        memcpy(b->data + b->length, text, length);
    b->length += length;
    return 1;
}

/* Append length copies of c; set them only if they fit into the buffer */
static int pad(FormatBuffer *b, char c, word length)
{
    if (length > ZG_FORMAT_MAX - b->length) return 0;
    if (length && b->length <= b->capacity &&
        length <= b->capacity - b->length)
        memset(b->data + b->length, c, length);
    b->length += length;
    return 1;
}

/* Read a decimal width or precision. It returns -1 for a too large value. */
static int decimal(const char **format)
{
    word n = 0;
    while (**format >= '0' && **format <= '9') {
        if (n > (ZG_FORMAT_MAX - (word)(**format - '0')) / 10U) return -1;
        n = n * 10U + (word)(*(*format)++ - '0');
    }
    return (int)n;
}

/* Append a field: prefix, zeros and text, padded to width */
static int field(FormatBuffer *b, const char *text, word n,
                 const char *prefix, word p, word zeros, word width, int flags)
{
    word total, spaces;
    if (n > ZG_FORMAT_MAX || p + zeros > ZG_FORMAT_MAX - n) return 0;
    total = n + p + zeros;
    spaces = width > total ? width - total : 0;
    if (!(flags & F_LEFT) && !(flags & F_ZERO) && !pad(b, ' ', spaces)) return 0;
    if (!append(b, prefix, p)) return 0;
    if (!(flags & F_LEFT) && (flags & F_ZERO) && !pad(b, '0', spaces)) return 0;
    if (!pad(b, '0', zeros) || !append(b, text, n)) return 0;
    return !(flags & F_LEFT) || pad(b, ' ', spaces);
}

/* Format an integer. Use an unsigned magnitude so LONG_MIN never overflows. */
static int number(FormatBuffer *b, unsigned long value, unsigned base,
                  int upper, int negative, int signedValue, int flags,
                  int precision, word width)
{
    char digits[24], prefix[2], *p = digits + sizeof(digits);
    word n, plen = 0, zeros;
    unsigned d;
    unsigned long original = value;
    if (value || precision != 0) do {
        d = (unsigned)(value % base);
        *--p = (char)(d < 10 ? '0' + d : (upper ? 'A' : 'a') + d - 10);
        value /= base;
    } while (value);
    n = (word)(digits + sizeof(digits) - p);
    if (signedValue) {
        if (negative) prefix[plen++] = '-';
        else if (flags & F_PLUS) prefix[plen++] = '+';
        else if (flags & F_SPACE) prefix[plen++] = ' ';
    }
    zeros = precision > (int)n ? (word)(precision - n) : 0;
    if (flags & F_ALT) {
        if (base == 8 && !zeros && (!n || *p != '0')) ++zeros;
        if (base == 16 && original) { prefix[plen++] = '0'; prefix[plen++] = upper ? 'X' : 'x'; }
    }
    if (precision >= 0) flags &= ~F_ZERO;
    return field(b, p, n, prefix, plen, zeros, width, flags);
}

/* Skip a double argument without a floating point load */
typedef struct { word w[4]; } ZGDoubleArg;

/* Format fmt with args into b. It returns 0 for an invalid or too */
/* large conversion. */
static int formatText(FormatBuffer *b, const char *fmt, va_list args)
{
    int flags, width, precision, length, c, neg;
    const char *text, *start;
    char ch;
    word n;
    long sv;
    unsigned long uv;
    unsigned base;
    char wwText[12];
    word i, frac;
    while (*fmt) {
        start = fmt;
        while (*fmt && *fmt != '%') {
            if ((unsigned)(fmt - start) == ZG_FORMAT_MAX) return 0;
            ++fmt;
        }
        if (!append(b, start, (word)(fmt - start))) return 0;
        if (!*fmt) break;

        /* Conversion: flags, width, precision, length and type */
        ++fmt;
        flags = 0;
        for (;;) {
            switch (*fmt) {
            case '-': flags |= F_LEFT; break;
            case '+': flags |= F_PLUS; break;
            case ' ': flags |= F_SPACE; break;
            case '0': flags |= F_ZERO; break;
            case '#': flags |= F_ALT; break;
            default: goto flagsDone;
            }
            ++fmt;
        }
flagsDone:
        if (*fmt == '*') {
            ++fmt; width = va_arg(args, int);
            if (width < -(int)ZG_FORMAT_MAX || width > (int)ZG_FORMAT_MAX) return 0;
            if (width < 0) { flags |= F_LEFT; width = -width; }
        } else if ((width = decimal(&fmt)) < 0) return 0;
        precision = -1;
        if (*fmt == '.') {
            ++fmt;
            if (*fmt == '*') { ++fmt; precision = va_arg(args, int); if (precision < 0) precision = -1; }
            else if ((precision = decimal(&fmt)) < 0) return 0;
            if (precision > (int)ZG_FORMAT_MAX) return 0;
        }
        length = 0;
        if (*fmt == 'l' || *fmt == 'h') { length = *fmt++; }
        c = *fmt;
        if (!c) return 0;
        ++fmt;
        if (c == 's' || c == 'S' || c == 'c' || c == '%') {
            if (length) return 0;
            if (c == 's' || c == 'S') {
                text = va_arg(args, const char *);
                if (!text) text = "(null)";
                n = 0;
                while ((precision < 0 || n < (word)precision) && text[n]) {
                    if (n == ZG_FORMAT_MAX) return 0;
                    ++n;
                }
            } else {
                ch = c == '%' ? '%' : (char)va_arg(args, int);
                text = &ch; n = 1;
            }
            if (!field(b, text, n, "", 0, 0, (word)width, flags & F_LEFT)) return 0;
        } else if (c == 'd' || c == 'i' || c == 'u' || c == 'o' || c == 'x' || c == 'X') {
            neg = 0;
            if (c == 'd' || c == 'i') {
                sv = length == 'l' ? va_arg(args, long) : va_arg(args, int);
                if (length == 'h') sv = (short)sv;
                neg = sv < 0;
                uv = neg ? 0UL - (unsigned long)sv : (unsigned long)sv;
            } else {
                uv = length == 'l' ? va_arg(args, unsigned long) : va_arg(args, unsigned int);
                if (length == 'h') uv = (unsigned short)uv;
            }
            base = c == 'o' ? 8 : (c == 'x' || c == 'X' ? 16 : 10);
            if (!number(b, uv, base, c == 'X', neg, c == 'd' || c == 'i', flags, precision, (word)width)) return 0;
        } else if (c == 'w') {
            /* WWFixed as the ansic printf: integer part, '.' and 0 or 4 */
            /* rounded decimals of the fraction */
            sv = va_arg(args, long);
            neg = sv < 0;
            uv = neg ? 0UL - (unsigned long)sv : (unsigned long)sv;
            i = sizeof(wwText);
            frac = (word)uv;
            if (!frac) wwText[--i] = '0';
            else {
                frac = (word)(((unsigned long)frac * 10000UL + 5000UL) >> 16);
                for (n = 0; n < 4; ++n) { wwText[--i] = (char)('0' + frac % 10); frac /= 10; }
            }
            wwText[--i] = '.';
            n = (word)(uv >> 16);
            do { wwText[--i] = (char)('0' + n % 10); n /= 10; } while (n);
            if (neg) wwText[--i] = '-';
            else if (flags & F_PLUS) wwText[--i] = '+';
            else if (flags & F_SPACE) wwText[--i] = ' ';
            if (!field(b, wwText + i, (word)(sizeof(wwText) - i), "", 0, 0, (word)width, flags & F_LEFT)) return 0;
        } else {
            /* As the ansic printf: %f and %F skip their double argument, */
            /* and each unknown conversion writes 'X' */
            if (c == 'f' || c == 'F') (void)va_arg(args, ZGDoubleArg);
            if (!field(b, "X", 1, "", 0, 0, (word)width, flags & F_LEFT)) return 0;
        }
    }
    return 1;
}

/* Write formatted text. A result of up to 128 bytes uses a stack buffer, */
/* a larger one a buffer of the exact size. */
int ZEXPORTVA gzprintf(gzFile file, const char *format, ...)
{
    ZGzip *s = (ZGzip *)file;
    FormatBuffer b;
    char small[128];
    va_list args;
    int rc;
    if (!s || s->mode != 'w' || s->error < 0 || s->finished || !format) return 0;
    b.data = small;
    b.capacity = sizeof(small);
    b.length = 0;
    va_start(args, format);
    rc = formatText(&b, format, args);
    va_end(args);
    if (!rc) return 0;
    if (b.length <= b.capacity) return gzwrite(file, small, b.length);
    /* The first pass measured the complete result without overrunning the */
    /* small buffer. Allocate exactly the required size, then render. */
    b.capacity = b.length;
    b.data = (char *)zcalloc(Z_NULL, 1, b.capacity);
    if (!b.data) { s->error = Z_MEM_ERROR; return 0; }
    b.length = 0;
    va_start(args, format);
    rc = formatText(&b, format, args);
    va_end(args);
    rc = rc && b.length <= b.capacity ? gzwrite(file, b.data, b.length) : 0;
    zcfree(Z_NULL, b.data);
    return rc;
}
