/* Core checksums, reference streams, round trips and error tests. */
#include "ztinternal.h"

/* Host zlib, windowBits 14, Z_FIXED: first 128 bytes of the text (fixed Huffman). */
static const byte ztRefFixed[87] = {
    0x68, 0x05, 0x2B, 0xCF, 0xCC, 0x4B, 0xC9, 0x2F, 0x57, 0x28, 0x49, 0x4C,
    0xCA, 0x49, 0x55, 0xA8, 0xCA, 0xC9, 0x4C, 0x52, 0x48, 0xCA, 0x2C, 0x81,
    0x63, 0x77, 0x57, 0xFF, 0x60, 0x30, 0xA3, 0xB8, 0xA4, 0x28, 0x35, 0x31,
    0x57, 0xA1, 0x1C, 0xA2, 0x3A, 0x37, 0xB1, 0x24, 0x39, 0x43, 0x21, 0xBF,
    0xB4, 0xA4, 0xA0, 0xB4, 0x44, 0x21, 0x27, 0x35, 0x2F, 0xBD, 0x24, 0x03,
    0x46, 0x81, 0x8D, 0xC8, 0xCC, 0x4B, 0xCB, 0x49, 0x2C, 0x81, 0x9A, 0x07,
    0x55, 0x06, 0x66, 0x43, 0xAC, 0x81, 0x9A, 0x02, 0x36, 0x1C, 0x00, 0xC8,
    0xCC, 0x2E, 0x97
};

/* Host zlib, windowBits 14, level 9: first 512 bytes of the text (dynamic Huffman). */
static const byte ztRefDyn[181] = {
    0x68, 0xDE, 0x5D, 0x91, 0x41, 0x12, 0xC2, 0x20, 0x0C, 0x45, 0xAF, 0x92,
    0xCB, 0x38, 0x2E, 0x5D, 0x78, 0x02, 0x0A, 0x28, 0x8C, 0x14, 0x1C, 0x4D,
    0x87, 0x19, 0x4F, 0x6F, 0xFD, 0x09, 0x15, 0x58, 0x94, 0x40, 0x92, 0xFF,
    0xF2, 0x0B, 0x35, 0x66, 0x57, 0x2A, 0xB1, 0x59, 0x92, 0xA7, 0x4F, 0x8A,
    0x0B, 0x2D, 0x91, 0x8F, 0xEF, 0x7C, 0xBA, 0x5C, 0xB1, 0x79, 0xF3, 0xCB,
    0x9B, 0x95, 0xAA, 0x74, 0xAF, 0x86, 0x6D, 0xA0, 0xB2, 0xF1, 0x73, 0x63,
    0x4A, 0x3E, 0xDF, 0x39, 0xB4, 0x00, 0x44, 0xCC, 0xB7, 0x64, 0x58, 0x79,
    0xDA, 0x86, 0xBD, 0x8C, 0x51, 0x0A, 0xE0, 0x5A, 0x6D, 0x8A, 0x16, 0xB5,
    0xA5, 0x1D, 0x6D, 0x71, 0x9E, 0x76, 0x0B, 0x9E, 0x9C, 0x97, 0x8C, 0x8E,
    0xFB, 0x17, 0x54, 0xE1, 0x0C, 0x9B, 0xCE, 0x7A, 0x2A, 0xF6, 0x21, 0xA3,
    0x27, 0xA1, 0xFE, 0x90, 0x34, 0x4C, 0x26, 0xC4, 0xA5, 0x94, 0x7E, 0x28,
    0xF0, 0xC1, 0xC3, 0xB8, 0x89, 0x84, 0x89, 0xBD, 0x05, 0x91, 0x2B, 0x13,
    0x0A, 0x2C, 0x9A, 0x18, 0xC3, 0x20, 0x01, 0xA9, 0xD1, 0xE5, 0x8E, 0x65,
    0x05, 0x7D, 0xB8, 0x3B, 0x64, 0xC6, 0x47, 0x91, 0x7A, 0x7F, 0x2F, 0x2A,
    0xEE, 0xED, 0x68, 0xAF, 0x3C, 0x46, 0xD8, 0xA1, 0x5F, 0x24, 0xA1, 0xBC,
    0x4F
};

/* Deflate or inflate srcP in small steps for both input and output. */
static Boolean
ZTStreamChunked(Boolean doInflate, byte *srcP, word srcLen, byte *dstP,
                word dstMax, word *dstLenP)
{
    z_stream    zs;
    word        inLeft = srcLen;
    word        step;
    int         ret;

    EC(ECCheckBounds(srcP));
    EC(ECCheckBounds(dstP));
    memset(&zs, 0, sizeof(zs));
    ret = doInflate ? inflateInit(&zs) : deflateInit(&zs, Z_DEFAULT_COMPRESSION);
    if (ret != Z_OK) {
        ZTLogF("      diag: chunked %s init %d", doInflate ? "inflate" : "deflate", ret);
        return FALSE;
    }
    zs.next_in = srcP;
    zs.next_out = dstP;

    /* Give new input or output space only when zlib has used all of it. */
    do {
        if (zs.avail_in == 0 && inLeft != 0) {
            step = (inLeft < ZT_IN_STEP) ? inLeft : ZT_IN_STEP;
            zs.avail_in = step;
            inLeft -= step;
        }
        if (zs.avail_out == 0) {
            step = dstMax - (word)zs.total_out;
            zs.avail_out = (step < ZT_OUT_STEP) ? step : ZT_OUT_STEP;
        }
        if (doInflate) {
            ret = inflate(&zs, Z_NO_FLUSH);
        } else {
            ret = deflate(&zs, (inLeft == 0) ? Z_FINISH : Z_NO_FLUSH);
        }
    } while (ret == Z_OK);

    *dstLenP = (word)zs.total_out;
    /* ATTENTION: diagnostic output for the 3.x emulator test; remove after the error is found. */
    ZTLogF("      diag: chunked %s ret %d in %lu out %lu msg %s", doInflate ? "inflate" : "deflate",
           ret, zs.total_in, zs.total_out, zs.msg ? zs.msg : "-");
    if (doInflate) {
        inflateEnd(&zs);
    } else {
        deflateEnd(&zs);
    }
    return (ret == Z_STREAM_END && zs.total_in == srcLen);
}

void
ZTDoTests(byte *bufP)
{
    static const int levels[4] = { 0, 1, 6, 9 };
    char        name[40];
    uLong       len;
    word        i;
    word        n;

    ZTLogF(ZT_VERSION_FMT "tests", zlibVersion());
    ZTDiagHeap("start");

    ZTLogF("");
    /* Check values and start values of the checksums. */
    ZTCheck("crc32 start value", crc32(0L, Z_NULL, 0) == 0UL);
    ZTCheck("crc32 \"123456789\"",
            crc32(0L, (const Bytef *)"123456789", 9) == 0xCBF43926UL);
    ZTCheck("crc32 text, one call", crc32(0L, bufP, ZT_PLAIN_LEN) == ZT_TEXT_CRC);
    ZTCheck("crc32 text, two calls", crc32(crc32(0L, bufP, 3001),
            bufP + 3001, ZT_PLAIN_LEN - 3001) == ZT_TEXT_CRC);
    ZTCheck("adler32 start value", adler32(0L, Z_NULL, 0) == 1UL);
    ZTCheck("adler32 \"123456789\"",
            adler32(1L, (const Bytef *)"123456789", 9) == 0x091E01DEUL);
    ZTCheck("adler32 text, one call",
            adler32(1L, bufP, ZT_PLAIN_LEN) == ZT_TEXT_ADLER);
    ZTCheck("adler32 text, two calls", adler32(adler32(1L, bufP, 3001),
            bufP + 3001, ZT_PLAIN_LEN - 3001) == ZT_TEXT_ADLER);

    ZTLogF("");
    /* Streams from another zlib make sure that the format is correct. */
    ZTCheck("inflate host stream, fixed Huffman",
            ZTUncompressCmp(bufP, ztRefFixed, sizeof(ztRefFixed), 128));
    ZTCheck("inflate host stream, dynamic Huffman",
            ZTUncompressCmp(bufP, ztRefDyn, sizeof(ztRefDyn), 512));

    ZTLogF("");
    /* Round trips; level 0 gives stored blocks. */
    for (i = 0; i < 4; i++) {
        len = ZT_COMP_MAX;
        sprintf(name, "compress2 level %d + uncompress", levels[i]);
        ZTCheck(name, compress2(bufP + ZT_COMP_OFS, &len, bufP, ZT_PLAIN_LEN,
                                levels[i]) == Z_OK &&
                ZTUncompressCmp(bufP, bufP + ZT_COMP_OFS, (word)len,
                                ZT_PLAIN_LEN));
    }
    ZTDiagHeap("before steps");
    ZTCheck("deflate + inflate in small steps",
            ZTStreamChunked(FALSE, bufP, ZT_PLAIN_LEN, bufP + ZT_COMP_OFS,
                            ZT_COMP_MAX, &n) &&
            ZTStreamChunked(TRUE, bufP + ZT_COMP_OFS, n, bufP + ZT_OUT_OFS,
                            ZT_PLAIN_LEN, &n) &&
            n == ZT_PLAIN_LEN &&
            memcmp(bufP + ZT_OUT_OFS, bufP, ZT_PLAIN_LEN) == 0);

    ZTLogF("");
    /* Bad input must give the documented return codes. */
    memcpy(bufP + ZT_COMP_OFS, ztRefDyn, sizeof(ztRefDyn));
    bufP[ZT_COMP_OFS + 1] ^= 0x01;
    len = 512;
    ZTCheck("bad header gives Z_DATA_ERROR", uncompress(bufP + ZT_OUT_OFS,
            &len, bufP + ZT_COMP_OFS, sizeof(ztRefDyn)) == Z_DATA_ERROR);
    bufP[ZT_COMP_OFS + 1] ^= 0x01;
    bufP[ZT_COMP_OFS + sizeof(ztRefDyn) - 1] ^= 0x01;
    len = 512;
    ZTCheck("bad Adler-32 gives Z_DATA_ERROR", uncompress(bufP + ZT_OUT_OFS,
            &len, bufP + ZT_COMP_OFS, sizeof(ztRefDyn)) == Z_DATA_ERROR);
    len = 511;
    ZTCheck("small output gives Z_BUF_ERROR", uncompress(bufP + ZT_OUT_OFS,
            &len, ztRefDyn, sizeof(ztRefDyn)) == Z_BUF_ERROR);
    /* zlib 1.1 gives Z_BUF_ERROR here; zlib 1.2.9 and later give Z_DATA_ERROR. */
    len = 512;
    ZTCheck("truncated input gives Z_BUF_ERROR", uncompress(bufP + ZT_OUT_OFS,
            &len, ztRefDyn, 100) == Z_BUF_ERROR);
    len = ZT_COMP_MAX;
    ZTCheck("level 10 gives Z_STREAM_ERROR", compress2(bufP + ZT_COMP_OFS,
            &len, bufP, ZT_PLAIN_LEN, 10) == Z_STREAM_ERROR);

    ZTDoRefTests(bufP);

    ZTLogF("");
    ZTLogF("GZIP tests run separately (GZIP Tests).");
    ZTReport();
}

