/* Native regression tests for the phase-7 Inflate decoder. No main(). */
#include "ztinternal.h"

/* Independent raw fixed-Huffman stream for "abc" and trailing sentinel. */
static const byte rawABC[] = {0x4b,0x4c,0x4a,0x06,0x00,0xa7};
static const byte invalidDistance[] = {0x03,0x02,0x00};
static const byte syncStream[] = {
    0x07,0x00,0x00,0xff,0xff,0x01,0x03,0x00,0xfc,0xff,'a','b','c'
};
static const byte storedStream[] = {
    0x00,0x00,0x00,0xff,0xff,0x01,0x03,0x00,0xfc,0xff,'a','b','c'
};
/* Raw fixed block: 'A', match 3/1, then a length with the invalid distance */
/* code 30. The 8 zero bytes keep the symbol in the fast (asm) decoder. */
static const byte fixedBadDistance[] = {
    0x73,0x04,0x02,0xe0,0x03,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00
};
/* Zlib wrapper with 32 KiB header and stored "abc". */
static const byte wrappedABC[] = {
    0x78,0x01,0x01,0x03,0x00,0xfc,0xff,'a','b','c',0x02,0x4d,0x01,0x27
};

static Boolean ZTInfOne(byte *out, const byte *input, word size,
                       int bits, int expected, word consumed)
{
    z_stream zs;
    int ret, endRet;
    Boolean ok;
    memset(&zs, 0, sizeof(zs));
    ret = bits == 0 ? inflateInit(&zs) : inflateInit2(&zs, bits);
    if (ret != Z_OK) return FALSE;
    zs.next_in = (Bytef *)input;
    zs.avail_in = size;
    zs.next_out = out;
    zs.avail_out = 3;
    ret = inflate(&zs, Z_FINISH);
    ok = ret == expected;
    if (ok && expected == Z_STREAM_END) {
        ok = zs.total_in == consumed && zs.avail_in == size - consumed &&
             zs.total_out == 3 && memcmp(out, "abc", 3) == 0;
    }
    endRet = inflateEnd(&zs);
    return ok && endRet == Z_OK;
}

/* The invalid distance must stop with Z_DATA_ERROR after "AAAA". It must */
/* not repeat the match before it. */
static Boolean ZTInfBadDistance(byte *out)
{
    z_stream zs;
    int ret, endRet;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, -15) != Z_OK) return FALSE;
    zs.next_in = (Bytef *)fixedBadDistance;
    zs.avail_in = sizeof(fixedBadDistance);
    zs.next_out = out;
    zs.avail_out = 64;
    ret = inflate(&zs, Z_FINISH);
    endRet = inflateEnd(&zs);
    return ret == Z_DATA_ERROR && zs.total_out == 4 &&
           memcmp(out, "AAAA", 4) == 0 && endRet == Z_OK;
}

/* As zlib 1.1.x: next_in NULL is an error, next_out is not checked */
static Boolean ZTInfPointers(void)
{
    z_stream zs;
    int r1, r2, endRet;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit(&zs) != Z_OK) return FALSE;
    r1 = inflate(&zs, Z_NO_FLUSH);
    zs.next_in = (Bytef *)wrappedABC;
    zs.avail_in = 2;
    r2 = inflate(&zs, Z_NO_FLUSH);
    endRet = inflateEnd(&zs);
    return r1 == Z_STREAM_ERROR && r2 != Z_STREAM_ERROR &&
           zs.total_in == 2 && endRet == Z_OK;
}

static Boolean ZTInfSync(byte *out, Boolean point)
{
    z_stream zs;
    Boolean ok;
    word i;
    int ret;
    memset(&zs, 0, sizeof(zs));
    if (inflateInit2(&zs, -15) != Z_OK) return FALSE;
    zs.next_in = (Bytef *)(point ? storedStream : syncStream);
    zs.avail_in = 1;
    zs.next_out = out;
    zs.avail_out = 3;
    ret = inflate(&zs, Z_NO_FLUSH);
    if (point) {
        ok = ret == Z_OK && inflateSyncPoint(&zs) == 1;
        if (ok) zs.avail_in = sizeof(storedStream) - 1;
    } else {
        ok = ret == Z_DATA_ERROR;
        for (i = 0; ok && i < 4; ++i) {
            zs.avail_in = 1;
            ret = inflateSync(&zs);
            ok = ret == (i == 3 ? Z_OK : Z_DATA_ERROR);
        }
        if (ok) zs.avail_in = sizeof(syncStream) - 5;
    }
    if (ok) ok = inflate(&zs, Z_FINISH) == Z_STREAM_END &&
                 zs.total_out == 3 && memcmp(out, "abc", 3) == 0;
    ret = inflateEnd(&zs);
    return ok && ret == Z_OK;
}

void ZTDoInflateTests(byte *bufP)
{
    byte *out = bufP + ZT_OUT_OFS;
    ZTCheck("raw exact end (no dummy byte)",
            ZTInfOne(out, rawABC, sizeof(rawABC)-1, -15,
                     Z_STREAM_END, sizeof(rawABC)-1));
    ZTCheck("raw trailing byte not consumed",
            ZTInfOne(out, rawABC, sizeof(rawABC), -15,
                     Z_STREAM_END, sizeof(rawABC)-1));
    ZTCheck("initial invalid distance rejected",
            ZTInfOne(out, invalidDistance, sizeof(invalidDistance), -15,
                     Z_DATA_ERROR, 0));
    ZTCheck("fast path invalid distance rejected", ZTInfBadDistance(out));
    ZTCheck("next_in NULL rejected, next_out not checked", ZTInfPointers());
    ZTCheck("default Inflate accepts 32 KiB header",
            ZTInfOne(out, wrappedABC, sizeof(wrappedABC), 0,
                     Z_STREAM_END, sizeof(wrappedABC)));
    ZTCheck("stored SyncPoint before LEN", ZTInfSync(out, TRUE));
    ZTCheck("inflateSync split marker", ZTInfSync(out, FALSE));
}
