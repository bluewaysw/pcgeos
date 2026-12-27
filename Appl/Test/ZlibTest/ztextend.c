/* Extended streaming and compression regression tests. */
#include "ztinternal.h"

/* A zlib stream with fixed Huffman codes and the distance 32768 */
static const byte ztExFarStream[] = {
    0x78, 0x01, 0x73, 0x64, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51,
    0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82,
    0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C,
    0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14,
    0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60,
    0x14, 0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3,
    0x60, 0x14, 0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05,
    0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18,
    0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28,
    0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1,
    0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46,
    0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51, 0x30, 0x0A,
    0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51, 0x30,
    0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82, 0x51,
    0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C, 0x82,
    0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14, 0x8C,
    0x82, 0x51, 0x30, 0x0A, 0x46, 0xC1, 0x28, 0x18, 0x05, 0xA3, 0x60, 0x14,
    0x8C, 0x82, 0x51, 0x30, 0x0A, 0x46, 0x01, 0xF0, 0xFE, 0x7F, 0x00, 0x03,
    0x78, 0x00, 0x83
};

static Boolean
ZTExRound(byte *bufP, word len, int level, int bits, int mem, int strategy)
{
    z_stream zs;
    int ret, endRet;
    word compLen;

    memset(&zs, 0, sizeof(zs));
    if (deflateInit2(&zs, level, Z_DEFLATED, bits, mem, strategy) != Z_OK)
        return FALSE;
    zs.next_in = bufP;
    zs.avail_in = len;
    zs.next_out = bufP + ZT_COMP_OFS;
    zs.avail_out = ZT_COMP_MAX;
    ret = deflate(&zs, Z_FINISH);
    compLen = (word)zs.total_out;
    endRet = deflateEnd(&zs);
    if (ret != Z_STREAM_END || endRet != Z_OK)
        return FALSE;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, bits) != Z_OK)
        return FALSE;
    zs.next_in = bufP + ZT_COMP_OFS;
    zs.avail_in = compLen;
    zs.next_out = bufP + ZT_OUT_OFS;
    zs.avail_out = ZT_PLAIN_LEN;
    ret = inflate(&zs, Z_FINISH);
    endRet = inflateEnd(&zs);
    return ret == Z_STREAM_END && endRet == Z_OK &&
           zs.total_out == len && zs.total_in == compLen &&
           memcmp(bufP, bufP + ZT_OUT_OFS, len) == 0;
}

/* A real 32 KiB distance, crossing many output calls and window wraps. */
static Boolean
ZTExFarDistance(byte *bufP, word inStep, word outStep)
{
    z_stream zs;
    word supplied = 0, count, i;
    dword position = 0, beforeIn, beforeOut;
    int ret, endRet;
    Boolean ok = TRUE;
    byte *outP = bufP + ZT_OUT_OFS;

    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, 15) != Z_OK)
        return FALSE;
    do {
        if (zs.avail_in == 0 && supplied < sizeof(ztExFarStream)) {
            count = sizeof(ztExFarStream) - supplied;
            if (count > inStep) count = inStep;
            zs.next_in = (Bytef *)ztExFarStream + supplied;
            zs.avail_in = count;
            supplied += count;
        }
        zs.next_out = outP;
        zs.avail_out = outStep;
        beforeIn = zs.total_in;
        beforeOut = zs.total_out;
        ret = inflate(&zs, Z_NO_FLUSH);
        count = outStep - zs.avail_out;
        for (i = 0; i < count; ++i, ++position) {
            if (position >= 32771UL ||
                outP[i] != ((position == 0 || position == 32768UL) ? 65 : 0))
                ok = FALSE;
        }
        if (ret == Z_OK && beforeIn == zs.total_in && beforeOut == zs.total_out) {
            ok = FALSE;
            break;
        }
    } while (ok && ret == Z_OK);
    endRet = inflateEnd(&zs);
    return ok && ret == Z_STREAM_END && endRet == Z_OK && position == 32771UL &&
           zs.total_in == sizeof(ztExFarStream);
}

static Boolean
ZTExDictionary(byte *bufP)
{
    z_stream zs;
    int ret, endRet;
    word compLen;
    const word dictLen = 128;
    const word len = 512;
    uLong expected = adler32(1L, bufP, dictLen);
    Boolean ok;

    memset(&zs, 0, sizeof(zs));
    if (deflateInit2(&zs, 6, Z_DEFLATED, 12, 5, Z_DEFAULT_STRATEGY) != Z_OK)
        return FALSE;
    ret = deflateSetDictionary(&zs, bufP, dictLen);
    if (ret == Z_OK) {
        zs.next_in = bufP;
        zs.avail_in = len;
        zs.next_out = bufP + ZT_COMP_OFS;
        zs.avail_out = ZT_COMP_MAX;
        ret = deflate(&zs, Z_FINISH);
    }
    compLen = (word)zs.total_out;
    endRet = deflateEnd(&zs);
    if (ret != Z_STREAM_END || endRet != Z_OK) return FALSE;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, 15) != Z_OK) return FALSE;
    zs.next_in = bufP + ZT_COMP_OFS;
    zs.avail_in = compLen;
    zs.next_out = bufP + ZT_OUT_OFS;
    zs.avail_out = ZT_PLAIN_LEN;
    ret = inflate(&zs, Z_NO_FLUSH);
    ok = ret == Z_NEED_DICT && zs.adler == expected;
    if (ok) {
        /* A wrong dictionary must be rejected; the correct one must still work. */
        ok = inflateSetDictionary(&zs, bufP + 1, dictLen) == Z_DATA_ERROR;
        if (ok) ok = inflateSetDictionary(&zs, bufP, dictLen) == Z_OK;
        if (ok) ok = inflate(&zs, Z_FINISH) == Z_STREAM_END;
        if (ok) ok = zs.total_out == len && memcmp(bufP, bufP + ZT_OUT_OFS, len) == 0;
    }
    endRet = inflateEnd(&zs);
    if (!ok || endRet != Z_OK) return FALSE;

    /* As zlib 1.1.x: an inflate call without the dictionary after */
    /* Z_NEED_DICT gives Z_STREAM_ERROR and a message. */
    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, 15) != Z_OK) return FALSE;
    zs.next_in = bufP + ZT_COMP_OFS;
    zs.avail_in = compLen;
    zs.next_out = bufP + ZT_OUT_OFS;
    zs.avail_out = ZT_PLAIN_LEN;
    ok = inflate(&zs, Z_NO_FLUSH) == Z_NEED_DICT &&
         inflate(&zs, Z_NO_FLUSH) == Z_STREAM_ERROR && zs.msg != Z_NULL;
    endRet = inflateEnd(&zs);
    return ok && endRet == Z_OK;
}

static Boolean
ZTExResetParams(byte *bufP)
{
    z_stream ds, is;
    Boolean ok = TRUE;
    word i, n;
    int r1, r2;

    memset(&ds, 0, sizeof(ds));
    memset(&is, 0, sizeof(is));
    if (deflateInit2(&ds, 1, Z_DEFLATED, 12, 5, Z_DEFAULT_STRATEGY) != Z_OK)
        return FALSE;
    if (inflateInit2(&is, 15) != Z_OK) {
        deflateEnd(&ds);
        return FALSE;
    }
    for (i = 0; i < 2 && ok; ++i) {
        if (i != 0) {
            r1 = deflateReset(&ds);
            r2 = inflateReset(&is);
            ok = r1 == Z_OK && r2 == Z_OK;
            if (!ok) break;
            ok = ds.total_in == 0 && ds.total_out == 0 &&
                 is.total_in == 0 && is.total_out == 0;
            if (!ok) break;
        }
        ds.next_in = bufP;
        ds.avail_in = 4096;
        ds.next_out = bufP + ZT_COMP_OFS;
        ds.avail_out = ZT_COMP_MAX;
        ok = deflate(&ds, Z_SYNC_FLUSH) == Z_OK && ds.avail_in == 0;
        if (ok) ok = deflateParams(&ds, i == 0 ? 9 : 1, Z_FILTERED) == Z_OK;
        if (!ok) break;
        ds.avail_in = 4096;
        ok = deflate(&ds, Z_FINISH) == Z_STREAM_END;
        if (!ok) break;
        n = (word)ds.total_out;
        is.next_in = bufP + ZT_COMP_OFS;
        is.avail_in = n;
        is.next_out = bufP + ZT_OUT_OFS;
        is.avail_out = ZT_PLAIN_LEN;
        ok = inflate(&is, Z_FINISH) == Z_STREAM_END &&
             is.total_out == ZT_PLAIN_LEN &&
             memcmp(bufP, bufP + ZT_OUT_OFS, ZT_PLAIN_LEN) == 0;
    }
    r1 = deflateEnd(&ds);
    r2 = inflateEnd(&is);
    return ok && r1 == Z_OK && r2 == Z_OK;
}

/* As zlib 1.1.x: a strategy change in the same encoder needs no flush and */
/* gives Z_OK. A change of the encoder with a full output does not fail but */
/* waits. The small window and the many small blocks (9/1) leave input after */
/* deflateParams, thus the change must wait. The next deflate calls (or */
/* deflateReset) make the change: they give Z_OK while the output is full, */
/* and pack new input with the new level. Level 0 is larger than its input, */
/* the other levels are smaller. data_type stays Z_UNKNOWN. */
static Boolean
ZTExParamsWait(byte *bufP, int from, int to, Boolean reset)
{
    z_stream zs;
    uLong at;
    int ret, p1, p2, endRet;
    Boolean ok;

    memset(&zs, 0, sizeof(zs));
    if (deflateInit2(&zs, from, Z_DEFLATED, 9, 1, Z_DEFAULT_STRATEGY) != Z_OK)
        return FALSE;
    zs.next_in = bufP;
    zs.avail_in = 100;
    zs.next_out = bufP + ZT_COMP_OFS;
    zs.avail_out = 64;
    ret = deflate(&zs, Z_NO_FLUSH);
    zs.avail_in += ZT_PLAIN_LEN / 2;
    p1 = deflateParams(&zs, from, Z_FILTERED);
    p2 = deflateParams(&zs, to, Z_DEFAULT_STRATEGY);
    ok = ret == Z_OK && p1 == Z_OK && p2 == Z_OK && zs.avail_out == 0 &&
         zs.avail_in != 0;
    if (reset) {
        ok = ok && deflateReset(&zs) == Z_OK;
        zs.next_in = bufP;
        zs.next_out = bufP + ZT_COMP_OFS;
    }
    at = zs.total_in;
    zs.avail_in = ZT_PLAIN_LEN - (word)at;
    while (ok) {
        if (zs.total_out + 16 > ZT_COMP_MAX) { ok = FALSE; break; }
        zs.avail_out = 16;
        ret = deflate(&zs, Z_FINISH);
        if (ret == Z_STREAM_END) break;
        if (ret != Z_OK) ok = FALSE;
    }
    ok = ok && zs.data_type == Z_UNKNOWN &&
         (to == 0 ? zs.total_out > ZT_PLAIN_LEN - at : zs.total_out < ZT_PLAIN_LEN);
    endRet = deflateEnd(&zs);
    return ok && endRet == Z_OK &&
           ZTUncompressCmp(bufP, bufP + ZT_COMP_OFS, (word)zs.total_out, ZT_PLAIN_LEN);
}

/* As zlib 1.1.x: the application can move the z_stream between calls. */
static Boolean
ZTExMoved(byte *bufP)
{
    z_stream a, b;
    uLong outLen = ZT_PLAIN_LEN;
    int ret, endRet;

    memset(&a, 0, sizeof(a));
    if (deflateInit(&a, 6) != Z_OK) return FALSE;
    a.next_in = bufP;
    a.avail_in = ZT_PLAIN_LEN / 2;
    a.next_out = bufP + ZT_COMP_OFS;
    a.avail_out = ZT_COMP_MAX;
    ret = deflate(&a, Z_NO_FLUSH);
    b = a;
    memset(&a, 0, sizeof(a));
    if (ret == Z_OK) {
        b.avail_in = ZT_PLAIN_LEN - (word)b.total_in;
        ret = deflate(&b, Z_FINISH);
    }
    endRet = deflateEnd(&b);
    if (ret != Z_STREAM_END || endRet != Z_OK) return FALSE;
    ret = uncompress(bufP + ZT_OUT_OFS, &outLen, bufP + ZT_COMP_OFS, b.total_out);
    return ret == Z_OK && outLen == ZT_PLAIN_LEN &&
           memcmp(bufP, bufP + ZT_OUT_OFS, ZT_PLAIN_LEN) == 0;
}

static Boolean
ZTExCopy(byte *bufP)
{
    z_stream a, b;
    Boolean ok;
    word n, len;
    int r1, r2;

    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    /* Small profile deliberately avoids two simultaneous 128 KiB streams. */
    if (deflateInit2(&a, 6, Z_DEFLATED, 10, 3, Z_DEFAULT_STRATEGY) != Z_OK)
        return FALSE;
    a.next_in = bufP;
    a.avail_in = 1024;
    a.next_out = bufP + ZT_COMP_OFS;
    a.avail_out = ZT_COMP_MAX;
    if (deflate(&a, Z_NO_FLUSH) != Z_OK || a.avail_in != 0 ||
        a.total_out >= ZT_PLAIN_LEN || deflateCopy(&b, &a) != Z_OK) {
        deflateEnd(&a);
        return FALSE;
    }
    n = (word)a.total_out;
    memcpy(bufP + ZT_OUT_OFS, bufP + ZT_COMP_OFS, n);
    b.next_out = bufP + ZT_OUT_OFS + n;
    b.avail_out = ZT_PLAIN_LEN - n;
    a.avail_in = b.avail_in = ZT_PLAIN_LEN - 1024;
    r1 = deflate(&a, Z_FINISH);
    r2 = deflate(&b, Z_FINISH);
    len = (word)a.total_out;
    ok = r1 == Z_STREAM_END && r2 == Z_STREAM_END &&
         a.total_out == b.total_out &&
         memcmp(bufP + ZT_COMP_OFS, bufP + ZT_OUT_OFS, len) == 0;
    r1 = deflateEnd(&a);
    r2 = deflateEnd(&b);
    return ok && r1 == Z_OK && r2 == Z_OK &&
           ZTUncompressCmp(bufP, bufP + ZT_COMP_OFS, len, ZT_PLAIN_LEN);
}

void
ZTDoExtended(byte *bufP)
{
    static const byte profiles[7][2] = {
        {14,7}, {13,6}, {12,5}, {12,4}, {11,4}, {11,3}, {10,3}
    };
    char name[48];
    word i;
    int level;

    ZTLogF(ZT_VERSION_FMT "extended regression tests", zlibVersion());
    for (level = 0; level <= 9; ++level) {
        sprintf(name, "text L%d explicit 12/5", level);
        ZTCheck(name, ZTExRound(bufP, ZT_PLAIN_LEN, level, 12, 5, Z_DEFAULT_STRATEGY));
    }
    for (i = 0; i < 7; ++i) {
        sprintf(name, "text L6 profile %u/%u", (word)profiles[i][0], (word)profiles[i][1]);
        ZTCheck(name, ZTExRound(bufP, ZT_PLAIN_LEN, 6, profiles[i][0], profiles[i][1], Z_DEFAULT_STRATEGY));
    }
    ZTCheck("empty stream", ZTExRound(bufP, 0, 6, 12, 5, Z_DEFAULT_STRATEGY));
    ZTCheck("single byte", ZTExRound(bufP, 1, 6, 12, 5, Z_DEFAULT_STRATEGY));
    ZTCheck("raw deflate", ZTExRound(bufP, ZT_PLAIN_LEN, 6, -12, 5, Z_DEFAULT_STRATEGY));
    ZTCheck("filtered", ZTExRound(bufP, ZT_PLAIN_LEN, 6, 12, 5, Z_FILTERED));
    ZTCheck("Huffman only", ZTExRound(bufP, ZT_PLAIN_LEN, 6, 12, 5, Z_HUFFMAN_ONLY));
    ZTCheck("dictionary: wrong, correct, missing", ZTExDictionary(bufP));
    ZTCheck("sync flush, params, resets", ZTExResetParams(bufP));
    ZTCheck("copy active deflate stream", ZTExCopy(bufP));
    ZTCheck("move z_stream between deflate calls", ZTExMoved(bufP));
    ZTCheck("distance 32768, 97/257 chunks", ZTExFarDistance(bufP, 97, 257));
    ZTCheck("distance 32768, 1/1 chunks", ZTExFarDistance(bufP, 1, 1));
    ZTCheck("deflateParams waits, L1 to L0", ZTExParamsWait(bufP, 1, 0, FALSE));
    ZTCheck("deflateParams waits, L0 to L6", ZTExParamsWait(bufP, 0, 6, FALSE));
    ZTCheck("deflateParams waits, L1 to L0, reset", ZTExParamsWait(bufP, 1, 0, TRUE));
    ZTCheck("deflateParams waits, L0 to L6, reset", ZTExParamsWait(bufP, 0, 6, TRUE));
    /* The deflate tests use the text: random data has almost no matches */
    ZTDoInflateTests(bufP);
    ZTDoDeflateTests(bufP);
    ZTGenRandom(bufP, ZT_PLAIN_LEN);
    ZTCheck("random data L0", ZTExRound(bufP, ZT_PLAIN_LEN, 0, 12, 5, Z_DEFAULT_STRATEGY));
    ZTCheck("random data L6", ZTExRound(bufP, ZT_PLAIN_LEN, 6, 12, 5, Z_DEFAULT_STRATEGY));
    ZTReport();
}

