/* Deflate regression tests: small windows, pending output, params, copy. */
#include "ztinternal.h"

/* Compare the complete result, also for raw streams and 8-bit windows. */
static Boolean ZTDCheckOutput(byte *bufP, word compLen, word len, int bits)
{
    z_stream zs;
    int ret, endRet;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, bits) != Z_OK) return FALSE;
    zs.next_in = bufP + ZT_COMP_OFS;
    zs.avail_in = compLen;
    zs.next_out = bufP + ZT_OUT_OFS;
    zs.avail_out = ZT_PLAIN_LEN;
    ret = inflate(&zs, Z_FINISH);
    endRet = inflateEnd(&zs);
    return ret == Z_STREAM_END && endRet == Z_OK &&
           zs.total_in == compLen && zs.total_out == len &&
           memcmp(bufP, bufP + ZT_OUT_OFS, len) == 0;
}

/* Preserve pending output across many unlocks and one-byte output buffers. */
static Boolean ZTDTiny(byte *bufP, int bits, int level, int strategy)
{
    z_stream zs;
    word supplied = 0, count, compLen;
    const word len = 512;
    dword inBefore, outBefore;
    int ret = Z_OK, endRet;
    Boolean ok = TRUE;
    memset(&zs, 0, sizeof(zs));
    if (deflateInit2(&zs, level, Z_DEFLATED, bits, 3, strategy) != Z_OK)
        return FALSE;
    while (ret == Z_OK && ok) {
        if (zs.avail_in == 0 && supplied < len) {
            count = len - supplied;
            if (count > 7) count = 7;
            zs.next_in = bufP + supplied;
            zs.avail_in = count;
            supplied += count;
        }
        if (zs.total_out >= ZT_COMP_MAX) { ok = FALSE; break; }
        zs.next_out = bufP + ZT_COMP_OFS + (word)zs.total_out;
        zs.avail_out = 1;
        inBefore = zs.total_in;
        outBefore = zs.total_out;
        ret = deflate(&zs, supplied == len ? Z_FINISH : Z_NO_FLUSH);
        if (ret == Z_OK && inBefore == zs.total_in && outBefore == zs.total_out)
            ok = FALSE;
    }
    compLen = (word)zs.total_out;
    endRet = deflateEnd(&zs);
    return ok && ret == Z_STREAM_END && endRet == Z_OK &&
           zs.total_in == len && ZTDCheckOutput(bufP, compLen, len, bits);
}

/* Exercise both directions of the sparse-hash transition with real data.
 * The current mode is flushed before the new mode takes effect. */
static Boolean ZTDModeChanges(byte *bufP, int level, int strategy)
{
    z_stream zs;
    word i, compLen;
    int ret = Z_OK, endRet, nextLevel, nextStrategy;
    Boolean ok = TRUE;
    memset(&zs, 0, sizeof(zs));
    if (deflateInit2(&zs, level, Z_DEFLATED, 12, 5, strategy) != Z_OK)
        return FALSE;
    zs.next_out = bufP + ZT_COMP_OFS;
    zs.avail_out = ZT_COMP_MAX;
    for (i = 0; i < 3 && ok; ++i) {
        zs.next_in = bufP + i * 1024U;
        zs.avail_in = 1024;
        ret = deflate(&zs, i == 2 ? Z_FINISH : Z_NO_FLUSH);
        ok = zs.avail_in == 0 && ret == (i == 2 ? Z_STREAM_END : Z_OK);
        if (!ok || i == 2) break;
        nextLevel = i == 0 ? 6 : level;
        nextStrategy = i == 0 ? Z_DEFAULT_STRATEGY : strategy;
        ret = deflateParams(&zs, nextLevel, nextStrategy);
        ok = ret == Z_OK && zs.avail_out != 0;
    }
    compLen = (word)zs.total_out;
    endRet = deflateEnd(&zs);
    return ok && ret == Z_STREAM_END && endRet == Z_OK &&
           ZTDCheckOutput(bufP, compLen, 3072, 12);
}

/* Clone before all pending bytes have been delivered, including sparse
 * level-0 / Huffman-only work sets. Both streams have independent storage. */
static Boolean ZTDCopyPending(byte *bufP, int level, int strategy)
{
    z_stream a, b;
    word n, len;
    int r1, r2;
    Boolean ok;
    memset(&a, 0, sizeof(a));
    memset(&b, 0, sizeof(b));
    if (deflateInit2(&a, level, Z_DEFLATED, 10, 3, strategy) != Z_OK)
        return FALSE;
    a.next_in = bufP;
    a.avail_in = 1024;
    a.next_out = bufP + ZT_COMP_OFS;
    a.avail_out = 1;
    r1 = deflate(&a, Z_NO_FLUSH);
    if (r1 != Z_OK || a.total_out != 1 || deflateCopy(&b, &a) != Z_OK) {
        deflateEnd(&a);
        return FALSE;
    }
    n = (word)a.total_out;
    memcpy(bufP + ZT_OUT_OFS, bufP + ZT_COMP_OFS, n);
    a.next_out = bufP + ZT_COMP_OFS + n;
    a.avail_out = ZT_COMP_MAX - n;
    b.next_out = bufP + ZT_OUT_OFS + n;
    b.avail_out = ZT_PLAIN_LEN - n;
    r1 = deflate(&a, Z_FINISH);
    r2 = deflate(&b, Z_FINISH);
    len = (word)a.total_out;
    ok = r1 == Z_STREAM_END && r2 == Z_STREAM_END &&
         a.total_out == b.total_out && len <= ZT_PLAIN_LEN &&
         memcmp(bufP + ZT_COMP_OFS, bufP + ZT_OUT_OFS, len) == 0;
    r1 = deflateEnd(&a);
    r2 = deflateEnd(&b);
    return ok && r1 == Z_OK && r2 == Z_OK &&
           ZTDCheckOutput(bufP, len, 1024, 10);
}

void ZTDoDeflateTests(byte *bufP)
{
    ZTCheck("deflate 8-bit wrapped window", ZTDTiny(bufP, 8, 6, Z_DEFAULT_STRATEGY));
    ZTCheck("deflate 8-bit raw window", ZTDTiny(bufP, -8, 6, Z_DEFAULT_STRATEGY));
    ZTCheck("stored 1-byte output", ZTDTiny(bufP, 12, 0, Z_DEFAULT_STRATEGY));
    ZTCheck("Huffman 1-byte output", ZTDTiny(bufP, 12, 6, Z_HUFFMAN_ONLY));
    ZTCheck("stored -> LZ77 -> stored", ZTDModeChanges(bufP, 0, Z_DEFAULT_STRATEGY));
    ZTCheck("Huffman -> LZ77 -> Huffman", ZTDModeChanges(bufP, 6, Z_HUFFMAN_ONLY));
    ZTCheck("copy pending LZ77", ZTDCopyPending(bufP, 6, Z_DEFAULT_STRATEGY));
    ZTCheck("copy pending stored", ZTDCopyPending(bufP, 0, Z_DEFAULT_STRATEGY));
    ZTCheck("copy pending Huffman", ZTDCopyPending(bufP, 6, Z_HUFFMAN_ONLY));
}
