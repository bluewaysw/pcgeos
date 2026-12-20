/* Reference values of the C code: deflate output, Adler-32 and CRC-32 must stay the same. */
/* The values come from a host run of the library C code (pcgeos-tools ZlibTest/hostref). */
/* A deflate hash changes only if a change gives a different compressed stream on purpose. */
#include "ztinternal.h"

/* Data kinds of ZTRefGen. */
#define ZTR_TEXT        0
#define ZTR_RANDOM      1
#define ZTR_ZERO        2
#define ZTR_PERIOD2     3
#define ZTR_PERIOD3     4
#define ZTR_MIXED       5
#define ZTR_ONES        6

/* Length of one section of ZTR_MIXED. */
#define ZTR_SECTION     300U

/* FNV-1a, 32 bit. */
#define ZTR_FNV_START   0x811C9DC5UL
#define ZTR_FNV_PRIME   0x01000193UL

typedef struct {
    byte    kind;
    word    len;
    sword   level;
    sword   wbits;
    byte    mem;
    byte    strategy;
    dword   hash;       /* FNV-1a of the compressed stream */
    word    clen;       /* length of the compressed stream */
} ZTRefDeflate;

typedef struct {
    byte    kind;
    word    len;
    word    step;       /* bytes per call */
    dword   start;      /* value given to the first call */
    dword   result;
} ZTRefSum;

/* Windows of 512 bytes with small output steps make inflate copy from the window history. */
static const ZTRefDeflate ztRefDeflate[] = {
    { ZTR_TEXT,    8192, 6,  14, 6, Z_DEFAULT_STRATEGY, 0x07D4CE71UL, 1248 },
    { ZTR_TEXT,    8192, 1,  14, 6, Z_DEFAULT_STRATEGY, 0xAEE3BAF9UL, 1782 },
    { ZTR_TEXT,    8192, 9,  12, 7, Z_DEFAULT_STRATEGY, 0xA0DCCBC7UL, 1236 },
    { ZTR_TEXT,    8192, 0,  14, 6, Z_DEFAULT_STRATEGY, 0x1CAE2E3BUL, 8203 },
    { ZTR_TEXT,    8192, 6,  14, 6, Z_HUFFMAN_ONLY,     0xD4B50AC0UL, 4694 },
    { ZTR_TEXT,    8192, 6,  14, 6, Z_FILTERED,         0xB6009CB8UL, 1293 },
    { ZTR_RANDOM,  8192, 6,  14, 6, Z_DEFAULT_STRATEGY, 0x75AE160FUL, 8208 },
    { ZTR_ZERO,    8192, 6,  14, 6, Z_DEFAULT_STRATEGY, 0x0AA4C4A7UL, 31 },
    { ZTR_PERIOD2, 8192, 6,  14, 6, Z_DEFAULT_STRATEGY, 0xBAF1B057UL, 33 },
    { ZTR_PERIOD3, 8192, 4,  9,  1, Z_DEFAULT_STRATEGY, 0x37F2B9AAUL, 33 },
    { ZTR_MIXED,   8192, 9,  14, 7, Z_DEFAULT_STRATEGY, 0x1CE91169UL, 2960 },
    { ZTR_MIXED,   8192, 6,  9,  4, Z_DEFAULT_STRATEGY, 0xF1F7F985UL, 3395 },
    { ZTR_MIXED,   5553, 6, -13, 5, Z_DEFAULT_STRATEGY, 0x21533C3FUL, 2120 },
    { ZTR_MIXED,   8192, 1,  14, 6, Z_DEFAULT_STRATEGY, 0xD94283A1UL, 2993 },
    { ZTR_TEXT,    0,    6,  14, 6, Z_DEFAULT_STRATEGY, 0xD3C3AD46UL, 8 },
    { ZTR_TEXT,    1,    6,  14, 6, Z_DEFAULT_STRATEGY, 0x3FEF3B72UL, 9 },
    { ZTR_TEXT,    17,   6,  14, 6, Z_DEFAULT_STRATEGY, 0xAE1F5668UL, 25 },
    { ZTR_ONES,    5552, 6,  14, 6, Z_DEFAULT_STRATEGY, 0xE9242BFDUL, 28 },
    { ZTR_PERIOD2, 300,  1,  10, 3, Z_DEFAULT_STRATEGY, 0xC12CF0B3UL, 15 }
};

/* Lengths around the 16-byte groups and NMAX (5552) of the C code; also start values */
/* that are not reduced modulo 65521. */
static const ZTRefSum ztRefAdler[] = {
    { ZTR_RANDOM,  0,    0,    0x00000001UL, 0x00000001UL },
    { ZTR_RANDOM,  1,    0,    0x00000001UL, 0x00A300A3UL },
    { ZTR_RANDOM,  2,    0,    0x00000001UL, 0x01EC0149UL },
    { ZTR_RANDOM,  15,   0,    0x00000001UL, 0x451607C8UL },
    { ZTR_RANDOM,  16,   0,    0x00000001UL, 0x4DC308ADUL },
    { ZTR_RANDOM,  17,   0,    0x00000001UL, 0x567A08B7UL },
    { ZTR_RANDOM,  5551, 0,    0x00000001UL, 0x59D1CC76UL },
    { ZTR_RANDOM,  5552, 0,    0x00000001UL, 0x2744CD64UL },
    { ZTR_RANDOM,  5553, 0,    0x00000001UL, 0xF558CE14UL },
    { ZTR_ONES,    8192, 0,    0x00000001UL, 0xF4A3E1D2UL },
    { ZTR_ONES,    8192, 0,    0xFFF0FFF0UL, 0xB4A2E1D0UL },
    { ZTR_ONES,    1,    0,    0xFFFFFFFFUL, 0x011B010DUL },
    { ZTR_ONES,    8192, 0,    0xFFFFFFFFUL, 0x94CFE1DFUL },
    { ZTR_TEXT,    8192, 7,    0x00000001UL, 0x5778B55BUL },
    { ZTR_RANDOM,  8192, 5553, 0x00000001UL, 0x4BDEE738UL },
    { ZTR_ZERO,    8192, 0,    0x12345678UL, 0xB4555678UL }
};

/* CRC-32 values from host zlib; the same data kinds as above. */
static const ZTRefSum ztRefCrc[] = {
    { ZTR_RANDOM,  0,    0,    0x00000000UL, 0x00000000UL },
    { ZTR_RANDOM,  1,    0,    0x00000000UL, 0xEADA2D49UL },
    { ZTR_RANDOM,  2,    0,    0x00000000UL, 0xE25DCA49UL },
    { ZTR_RANDOM,  3,    0,    0x00000000UL, 0x93E4C827UL },
    { ZTR_RANDOM,  4,    0,    0x00000000UL, 0xCBFD3D34UL },
    { ZTR_RANDOM,  5,    0,    0x00000000UL, 0x681924B5UL },
    { ZTR_RANDOM,  255,  0,    0x00000000UL, 0x105221E5UL },
    { ZTR_RANDOM,  8192, 0,    0x00000000UL, 0x82A1AAD7UL },
    { ZTR_ONES,    8192, 0,    0x00000000UL, 0xB4293435UL },
    { ZTR_TEXT,    8192, 7,    0x00000000UL, 0x2852F5E9UL },
    { ZTR_RANDOM,  8192, 5553, 0x12345678UL, 0xEBBD6FECUL },
    { ZTR_ZERO,    8192, 0,    0xA5A5A5A5UL, 0x1F5C5024UL }
};

/* Output steps of the inflate check; 0 means all output space at once. */
static const word ztRefSteps[] = { 0, 1, 7, 256 };

/* Fill bufP with len bytes of the given kind; the same kind gives the same bytes. */
static void
ZTRefGen(byte *bufP, word len, byte kind)
{
    static const char phrase[] = "the quick brown fox jumps over the lazy dog. ";
    dword   seed = 12345UL + kind;
    word    i;
    byte    b;

    for (i = 0; i < len; ++i) {
        seed = seed * 1103515245UL + 12345UL;
        switch (kind) {
        case ZTR_TEXT:
            /* Text with some random letters: literals and matches of many lengths. */
            b = (byte)phrase[i % (sizeof(phrase) - 1)];
            if (((word)(seed >> 16) & 15) == 0) {
                b = (byte)('a' + (word)(seed >> 20) % 26);
            }
            break;
        case ZTR_RANDOM:
            b = (byte)(seed >> 16);
            break;
        case ZTR_ZERO:
            b = 0;
            break;
        case ZTR_PERIOD2:
            b = (i & 1) ? 0x55 : 0xAA;
            break;
        case ZTR_PERIOD3:
            b = (byte)"xyz"[i % 3];
            break;
        case ZTR_MIXED:
            /* Sections of random bytes, text and a run of one byte. */
            switch ((i / ZTR_SECTION) % 3) {
            case 0:
                b = (byte)(seed >> 16);
                break;
            case 1:
                b = (byte)phrase[i % (sizeof(phrase) - 1)];
                break;
            default:
                b = 'r';
                break;
            }
            break;
        default:
            b = 0xFF;
            break;
        }
        bufP[i] = b;
    }
}

static dword
ZTRefHash(const byte *p, word len)
{
    dword   h = ZTR_FNV_START;

    while (len-- != 0) {
        h = (h ^ *p++) * ZTR_FNV_PRIME;
    }
    return h;
}

/* Inflate srcP with all input at once and step bytes of output space per call. */
static Boolean
ZTRefInflate(const ZTRefDeflate *c, byte *srcP, word srcLen, byte *dstP, word step,
             const byte *plainP)
{
    z_stream    zs;
    int         ret;
    word        room;

    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, c->wbits) != Z_OK) {
        return FALSE;
    }
    zs.next_in = srcP;
    zs.avail_in = srcLen;
    zs.next_out = dstP;
    do {
        room = ZT_PLAIN_LEN - (word)zs.total_out;
        zs.avail_out = (step != 0 && step < room) ? step : room;
        ret = inflate(&zs, Z_NO_FLUSH);
    } while (ret == Z_OK);
    inflateEnd(&zs);
    if (ret != Z_STREAM_END || zs.total_out != c->len || memcmp(dstP, plainP, c->len) != 0) {
        ZTLogF("      inflate step %u: ret %d out %lu", step, ret, (unsigned long)zs.total_out);
        return FALSE;
    }
    return TRUE;
}

static Boolean
ZTRefDeflateCase(const ZTRefDeflate *c, byte *bufP)
{
    z_stream    zs;
    byte        *compP = bufP + ZT_COMP_OFS;
    dword       hash;
    word        clen;
    word        i;
    int         ret;
    Boolean     ok;

    ZTRefGen(bufP, c->len, c->kind);
    memset(&zs, 0, sizeof(zs));
    ret = deflateInit2(&zs, c->level, Z_DEFLATED, c->wbits, c->mem, c->strategy);
    if (ret != Z_OK) {
        ZTLogF("      deflateInit2 %d", ret);
        return FALSE;
    }
    zs.next_in = bufP;
    zs.avail_in = c->len;
    zs.next_out = compP;
    zs.avail_out = ZT_COMP_MAX;
    ret = deflate(&zs, Z_FINISH);
    clen = (word)zs.total_out;
    deflateEnd(&zs);
    if (ret != Z_STREAM_END) {
        ZTLogF("      deflate %d", ret);
        return FALSE;
    }

    /* Report the computed values only if they differ from the table. */
    hash = ZTRefHash(compP, clen);
    ok = (hash == c->hash && clen == c->clen);
    if (!ok) {
        ZTLogF("      got hash 0x%08lXUL len %u", (unsigned long)hash, clen);
    }

    for (i = 0; i < sizeof(ztRefSteps) / sizeof(ztRefSteps[0]); ++i) {
        if (ztRefSteps[i] == 1 && c->len > 1024) {
            continue;
        }
        if (!ZTRefInflate(c, compP, clen, bufP + ZT_OUT_OFS, ztRefSteps[i], bufP)) {
            ok = FALSE;
        }
    }
    return ok;
}

static Boolean
ZTRefSumCase(const ZTRefSum *c, byte *bufP, Boolean doCrc)
{
    uLong   sum = c->start;
    word    done = 0;
    word    n;

    ZTRefGen(bufP, c->len, c->kind);
    do {
        n = c->len - done;
        if (c->step != 0 && c->step < n) {
            n = c->step;
        }
        sum = doCrc ? crc32(sum, bufP + done, n) : adler32(sum, bufP + done, n);
        done += n;
    } while (done < c->len);
    if (sum != c->result) {
        ZTLogF("      got 0x%08lXUL", (unsigned long)sum);
        return FALSE;
    }
    return TRUE;
}

void
ZTDoRefTests(byte *bufP)
{
    char    name[ZT_LINE_MAX];
    word    i;
    const ZTRefDeflate *d;
    const ZTRefSum *a;

    EC(ECCheckBounds(bufP));
    ZTLogF("");
    ZTLogF("Reference values of the C code:");
    for (i = 0; i < sizeof(ztRefDeflate) / sizeof(ztRefDeflate[0]); ++i) {
        d = &ztRefDeflate[i];
        sprintf(name, "ref deflate %u: kind %u len %u L%d w%d m%u s%u", i, d->kind, d->len,
                d->level, d->wbits, d->mem, d->strategy);
        ZTCheck(name, ZTRefDeflateCase(d, bufP));
    }
    for (i = 0; i < sizeof(ztRefAdler) / sizeof(ztRefAdler[0]); ++i) {
        a = &ztRefAdler[i];
        sprintf(name, "ref adler32 %u: kind %u len %u step %u", i, a->kind, a->len, a->step);
        ZTCheck(name, ZTRefSumCase(a, bufP, FALSE));
    }
    ZTCheck("ref adler32 NULL buffer", adler32(0x12345678UL, Z_NULL, 0) == 1UL);
    for (i = 0; i < sizeof(ztRefCrc) / sizeof(ztRefCrc[0]); ++i) {
        a = &ztRefCrc[i];
        sprintf(name, "ref crc32 %u: kind %u len %u step %u", i, a->kind, a->len, a->step);
        ZTCheck(name, ZTRefSumCase(a, bufP, TRUE));
    }
    ZTCheck("ref crc32 NULL buffer", crc32(0x12345678UL, Z_NULL, 0) == 0UL);
}
