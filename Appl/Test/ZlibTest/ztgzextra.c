/* Native GZIP regressions for phase 9. No application entry point. */
#include "ztinternal.h"

#define ZT_GZ_EXTRA "ZTGZ5.GZ"

/* Independent host-zlib fixture: optional fields and FHCRC. */
static const byte fixture[] = {
    0x1f, 0x8b, 0x08, 0x1e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03,
    0x03, 0x00, 0x61, 0x62, 0x63, 0x64, 0x61, 0x74, 0x61, 0x00,
    0x6e, 0x6f, 0x74, 0x65, 0x00, 0xda, 0x14, 0x73, 0x77, 0xf5, 0x0f, 0x56, 0xc8, 0x2f, 0x28, 0xc9, 0xcc, 0xcf, 0x4b, 0xcc, 0x51, 0xc8, 0x48, 0x4d, 0x4c, 0x49, 0x2d, 0xe2, 0x02, 0x00, 0x58, 0x73, 0x68, 0x31, 0x15, 0x00, 0x00, 0x00
};

static Boolean writeFixture(const byte *data, word len)
{
    FileHandle h = FileCreate(ZT_GZ_EXTRA, FILE_CREATE_TRUNCATE | FCF_NATIVE |
                              FILE_ACCESS_W | FILE_DENY_RW, FILE_ATTR_NORMAL);
    Boolean ok;
    if (!h) return FALSE;
    ok = FileWrite(h, data, len, FALSE) == len;
    if (FileClose(h, FALSE) != 0) ok = FALSE;
    return ok;
}

static Boolean optionalHeader(byte *work)
{
    gzFile f;
    Boolean ok;
    if (!writeFixture(fixture, sizeof(fixture))) return FALSE;
    f = gzopen(ZT_GZ_EXTRA, "rb");
    if (!f) return FALSE;
    ok = gzread(f, work, 64) == 21 && memcmp(work, "GEOS optional header\n", 21) == 0 &&
         gzread(f, work, 1) == 0 && gzeof(f);
    return gzclose(f) == Z_OK && ok;
}

static Boolean corruptFixture(byte *work, word offset)
{
    gzFile f;
    int n, err;
    memcpy(work, fixture, sizeof(fixture));
    work[offset] ^= 0x80;
    if (!writeFixture(work, sizeof(fixture))) return FALSE;
    f = gzopen(ZT_GZ_EXTRA, "rb");
    if (!f) return FALSE;
    do { n = gzread(f, work, 64); } while (n > 0);
    gzerror(f, &err);
    return gzclose(f) == Z_DATA_ERROR && n == -1 && err == Z_DATA_ERROR;
}

static Boolean modeReject(void)
{
    gzFile f;
    f = gzopen(ZT_GZ_EXTRA, "wb+");
    if (f) { gzclose(f); return FALSE; }
    f = gzopen(ZT_GZ_EXTRA, "wb?");
    if (f) { gzclose(f); return FALSE; }
    f = gzopen(ZT_GZ_EXTRA, "a");
    if (f) { gzclose(f); return FALSE; }
    return TRUE;
}

static Boolean paramsAndFlush(byte *work)
{
    gzFile f = gzopen(ZT_GZ_EXTRA, "wb0V");
    Boolean ok;
    if (!f) return FALSE;
    ok = gzwrite(f, "ABC", 3) == 3 && gzflush(f, Z_SYNC_FLUSH) == Z_OK &&
         gzsetparams(f, 6, Z_DEFAULT_STRATEGY) == Z_OK && gzwrite(f, "DEF", 3) == 3 &&
         gzsetparams(f, 1, Z_HUFFMAN_ONLY) == Z_OK && gzwrite(f, "GHI", 3) == 3 &&
         gzflush(f, Z_FINISH) == Z_OK && gzflush(f, Z_FINISH) == Z_OK;
    if (gzclose(f) != Z_OK || !ok) return FALSE;
    f = gzopen(ZT_GZ_EXTRA, "rb");
    if (!f) return FALSE;
    ok = gzread(f, work, 64) == 9 && memcmp(work, "ABCDEFGHI", 9) == 0 && gzread(f, work, 1) == 0;
    return gzclose(f) == Z_OK && ok;
}

static Boolean formatBounds(byte *work)
{
    gzFile f = gzopen(ZT_GZ_EXTRA, "wb6V");
    Boolean ok;
    word i;
    static const char expected[] = "0x00002a|   -42|a    |abc|-2147483648|%";
    if (!f) return FALSE;
    ok = gzprintf(f, "%#08x|%+6d|%-5s|%.*s|%ld|%%", (unsigned)42, -42, "a", 3, "abcdef", -2147483647L-1L) == sizeof(expected)-1 &&
         gzprintf(f, "%4096d", 1) == 0 && gztell(f) == sizeof(expected)-1 &&
         gzprintf(f, "%4095d", 1) == 4095;
    if (gzclose(f) != Z_OK || !ok) return FALSE;
    f = gzopen(ZT_GZ_EXTRA, "rb");
    if (!f) return FALSE;
    ok = gzread(f, work, sizeof(expected)-1) == sizeof(expected)-1 &&
         memcmp(work, expected, sizeof(expected)-1) == 0 && gzread(f, work, 4095) == 4095;
    for (i = 0; ok && i < 4094; ++i) ok = work[i] == ' ';
    ok = ok && work[4094] == '1' && gzread(f, work, 1) == 0;
    return gzclose(f) == Z_OK && ok;
}

static Boolean descriptorOrigin(byte *work)
{
    FileHandle h;
    gzFile f;
    Boolean ok;
    memcpy(work, "prefix", 6);
    memcpy(work+6, fixture, sizeof(fixture));
    if (!writeFixture(work, sizeof(fixture)+6)) return FALSE;
    h = FileOpen(ZT_GZ_EXTRA, FILE_ACCESS_R | FILE_DENY_RW);
    if (!h) return FALSE;
    if (FilePos(h, 6, FILE_POS_START) != 6) { FileClose(h, FALSE); return FALSE; }
    f = gzdopen((int)h, "rb");
    if (!f) { FileClose(h, FALSE); return FALSE; }
    ok = gzread(f, work, 64) == 21 && gzrewind(f) == 0 && gztell(f) == 0 &&
         gzread(f, work, 64) == 21 && memcmp(work, "GEOS optional header\n", 21) == 0;
    return gzclose(f) == Z_OK && ok;
}

void ZTDoGzExtraTests(byte *work)
{
    ZTCheck("gz optional fields and FHCRC", optionalHeader(work));
    ZTCheck("gz corrupted FHCRC", corruptFixture(work, 25));
    ZTCheck("gz corrupted CRC", corruptFixture(work, sizeof(fixture)-8));
    ZTCheck("gz corrupted ISIZE", corruptFixture(work, sizeof(fixture)-4));
    ZTCheck("gz invalid modes rejected", modeReject());
    ZTCheck("gz parameter switches and finish", paramsAndFlush(work));
    ZTCheck("gzprintf bounded formatting", formatBounds(work));
    ZTCheck("gzdopen nonzero origin and rewind", descriptorOrigin(work));
    FileDelete(ZT_GZ_EXTRA);
}
