/* Compare deflate profiles (windowBits and memLevel): size, speed and heap. */
#include "ztinternal.h"

#define ZTP_TICKS 60UL
#define ZTP_PROFILE_COUNT 8

static const byte ztpProfiles[ZTP_PROFILE_COUNT][2] = {
    {14, 7}, {14, 5}, {13, 6}, {13, 5},
    {12, 5}, {12, 4}, {11, 4}, {10, 3}
};

/* Callback measurement is separate from the timed native movable backend. */
static dword ztpCurrent, ztpPeak, ztpLargest;

static voidpf _export
ZTPAlloc(voidpf opaque, uInt items, uInt size)
{
    dword n = (dword)items * size;
    MemHandle h;
    word *p;

    if (opaque != Z_NULL || n == 0 || n > 0xFFF0UL - 4)
        return Z_NULL;
    h = MemAlloc((word)n + 4, HF_FIXED, HAF_ZERO_INIT);
    if (h == NullHandle)
        return Z_NULL;
    p = (word *)MemDeref(h);
    p[0] = h;
    p[1] = (word)n;
    ztpCurrent += n;
    if (ztpCurrent > ztpPeak) ztpPeak = ztpCurrent;
    if (n > ztpLargest) ztpLargest = n;
    return (voidpf)(p + 2);
}

static void _export
ZTPFree(voidpf opaque, voidpf ptr)
{
    word *p;
    if (opaque != Z_NULL || ptr == Z_NULL) return;
    p = (word *)ptr - 2;
    ztpCurrent -= p[1];
    MemFree((MemHandle)p[0]);
}

/* Inflate n bytes of deflate output at buf + chunk and compare the result */
/* with the repeated source; *offP is the source offset of the next byte. */
/* The output goes to the free end of the work block (4 KiB or more). */
static int
ZTPInflateCmp(z_stream *infP, byte *buf, word chunk, word n, word *offP)
{
    byte *outP = buf + chunk + ZT_COMP_MAX;
    word room = ZT_BUF_LEN - chunk - ZT_COMP_MAX;
    word got, j;
    int ret;

    infP->next_in = buf + chunk;
    infP->avail_in = n;
    do {
        infP->next_out = outP;
        infP->avail_out = room;
        ret = inflate(infP, Z_NO_FLUSH);
        /* No input and no output left is not an error */
        if (ret == Z_BUF_ERROR && !infP->avail_in) return Z_OK;
        if (ret != Z_OK && ret != Z_STREAM_END) return ret;
        got = room - (word)infP->avail_out;
        for (j = 0; j < got; ++j) {
            if (outP[j] != buf[*offP]) return Z_DATA_ERROR;
            if (++*offP == chunk) *offP = 0;
        }
    } while (ret == Z_OK && (infP->avail_in || !infP->avail_out));
    return ret == Z_STREAM_END && infP->avail_in ? Z_DATA_ERROR : ret;
}

/* Repeated input chunks are supplied without regenerating the source inside
 * the timed loop. The largest source is 12 KiB, followed by 8448 B output;
 * both fit in the application's existing work block. No extra heap buffers.
 * The counted round also inflates each output part at once and compares it
 * with the source, so the whole stream is checked without storing it.
 */
static Boolean
ZTPRound(byte *buf, word chunk, word repeats, int level, int w, int m,
         Boolean counted, dword *sizeP)
{
    z_stream s, inf;
    word i, off = 0;
    int ret, flush, endRet, infRet = Z_OK;
    dword beforeIn, beforeOut;
    Boolean ok = TRUE;

EC( EC_ERROR_IF(chunk + ZT_COMP_MAX >= ZT_BUF_LEN, -1);)
    memset(&s, 0, sizeof(s));
    memset(&inf, 0, sizeof(inf));
    if (counted) {
        s.zalloc = ZTPAlloc;
        s.zfree = ZTPFree;
        /* The inflate check uses the library allocator: not in the peak */
        if (inflateInit2(&inf, w) != Z_OK) return FALSE;
    }
    ret = deflateInit2(&s, level, Z_DEFLATED, w, m, Z_DEFAULT_STRATEGY);
    if (ret != Z_OK) {
        if (counted) inflateEnd(&inf);
        return FALSE;
    }
    ret = Z_OK;
    for (i = 0; i < repeats && ok; ++i) {
        s.next_in = buf;
        s.avail_in = chunk;
        flush = i == repeats - 1 ? Z_FINISH : Z_NO_FLUSH;
        do {
            s.next_out = buf + chunk;
            s.avail_out = ZT_COMP_MAX;
            beforeIn = s.total_in;
            beforeOut = s.total_out;
            ret = deflate(&s, flush);
            if (counted && s.total_out != beforeOut) {
                infRet = ZTPInflateCmp(&inf, buf, chunk, (word)(s.total_out - beforeOut), &off);
                if (infRet != Z_OK && infRet != Z_STREAM_END) {
                    ok = FALSE;
                    break;
                }
            }
            if (ret == Z_STREAM_END) {
                ok = (flush == Z_FINISH && s.avail_in == 0);
                break;
            }
            if (ret != Z_OK || (beforeIn == s.total_in && beforeOut == s.total_out)) {
                ok = FALSE;
                break;
            }
        } while (s.avail_in != 0 || flush == Z_FINISH);
    }
    *sizeP = s.total_out;
    ok = ok && ret == Z_STREAM_END && s.total_in == (dword)chunk * repeats;
    endRet = deflateEnd(&s);
    if (counted) {
        ok = ok && infRet == Z_STREAM_END && inf.total_out == s.total_in;
        if (inflateEnd(&inf) != Z_OK) ok = FALSE;
    }
    return ok && endRet == Z_OK;
}

static void
ZTPMeasure(byte *buf, word chunk, word repeats, int level, int w, int m)
{
    dword size, timedSize, peak, largest, start, ticks, rounds, tenths;
    Boolean ok;

    ztpCurrent = ztpPeak = ztpLargest = 0;
    ok = ZTPRound(buf, chunk, repeats, level, w, m, TRUE, &size);
    peak = ztpPeak;
    largest = ztpLargest;
    if (!ok || ztpCurrent != 0) {
        ZTLogF("FAIL  %d/%d L%d: encode/roundtrip, left %lu B", w, m, level, ztpCurrent);
        return;
    }
    /* Native backend, init/end included, no logging or custom callbacks. */
    start = TimerGetCount();
    while (TimerGetCount() == start) { }
    ++start;
    rounds = 0;
    do {
        if (!ZTPRound(buf, chunk, repeats, level, w, m, FALSE, &timedSize) || timedSize != size) {
            ZTLogF("FAIL  %d/%d L%d: native encode/size", w, m, level);
            return;
        }
        ++rounds;
        ticks = TimerGetCount() - start;
    } while (ticks < ZTP_TICKS);
    /* Avoid 32-bit overflow: each corpus is an integral number of KiB. */
    tenths = rounds * ((dword)chunk * repeats / 1024UL) * ZT_TICKS_PER_SEC * 10UL / ticks;
    ZTLogF("%d/%d L%d %5lu B %5lu.%lu KB/s peak %6lu max %5lu",
           w, m, level, size, tenths / 10UL, tenths % 10UL, peak, largest);
}

static void
ZTPMatrix(byte *buf, word chunk, word repeats, Boolean allLevels)
{
    word i;
    for (i = 0; i < ZTP_PROFILE_COUNT; ++i) {
        if (allLevels) ZTPMeasure(buf, chunk, repeats, 1, ztpProfiles[i][0], ztpProfiles[i][1]);
        ZTPMeasure(buf, chunk, repeats, 6, ztpProfiles[i][0], ztpProfiles[i][1]);
        if (allLevels) ZTPMeasure(buf, chunk, repeats, 9, ztpProfiles[i][0], ztpProfiles[i][1]);
    }
}

void ZTDoProfiles(byte *buf)
{
    word period;
    ZTLogF("Deflate profile comparison: bytes, KB/s, callback heap bytes");
    ZTLogF("8 KiB text, levels 1/6/9");
    ZTPMatrix(buf, ZT_PLAIN_LEN, 1, TRUE);
    ZTGenRandom(buf, ZT_PLAIN_LEN);
    ZTLogF("8 KiB random, levels 1/6/9");
    ZTPMatrix(buf, ZT_PLAIN_LEN, 1, TRUE);
    for (period = 3072; period <= 12288; period *= 2) {
        ZTGenRandom(buf, period);
        ZTLogF("48 KiB repeated random, period %u B, level 6", period);
        ZTPMatrix(buf, period, (word)(49152UL / period), FALSE);
    }
    ZTLogF("Peak/max: callback backend, excluding test buffers and allocator overhead.");
    ZTLogF("Timing: native backend, includes init/end, at least 60 ticks per row.");
}
