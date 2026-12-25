/* File-based GZIP regression tests. */
#include "ztinternal.h"

/* Write len bytes times times to a new native file in the current directory. */
static Boolean
ZTFileWrite(const char *nameP, const byte *dataP, word len, word times)
{
    FileHandle  fh;
    Boolean     ok = TRUE;

    EC(ECCheckBounds((void *)dataP));
    fh = FileCreate(nameP, FILE_CREATE_TRUNCATE | FCF_NATIVE | FILE_ACCESS_W |
                    FILE_DENY_RW, FILE_ATTR_NORMAL);
    if (fh == NullHandle) {
        return FALSE;
    }
    while (ok && times-- != 0) {
        ok = (FileWrite(fh, dataP, len, FALSE) == len);
    }
    FileClose(fh, FALSE);
    return ok;
}

/* Read a whole file; give 0 for an error or a file that does not fit. */
static word
ZTFileRead(const char *nameP, byte *dataP, word max)
{
    FileHandle  fh;
    word        n;

    EC(ECCheckBounds(dataP));
    fh = FileOpen(nameP, FILE_ACCESS_R | FILE_DENY_W);
    if (fh == NullHandle) {
        return 0;
    }
    n = FileRead(fh, dataP, max, FALSE);
    FileClose(fh, FALSE);
    return (n < max) ? n : 0;
}

/* Read len bytes from a gz file and compare them with expP. */
static Boolean
ZTGzCmp(gzFile f, const byte *expP, word len, byte *outP)
{
    return (gzread(f, outP, len) == (int)len && memcmp(outP, expP, len) == 0);
}

/* Read a gz file to the end; add its data to the CRC and the length. */
static Boolean
ZTGzCrc(const char *nameP, byte *outP, uLong *crcP, dword *lenP)
{
    gzFile  f;
    int     n;

    f = gzopen(nameP, "rb");
    if (f == NULL) {
        return FALSE;
    }
    do {
        n = gzread(f, outP, ZT_GZ_STEP);
        if (n > 0) {
            *crcP = crc32(*crcP, outP, (uInt)n);
            *lenP += (dword)n;
        }
    } while (n > 0);
    return (gzclose(f) == Z_OK && n == 0);
}

/* gzwrite, gzputs, gzputc, gzprintf and a gzseek that writes zeros. */
static Boolean
ZTGzWrite(byte *bufP)
{
    gzFile  f;
    Boolean ok;

    int     r1, r2, r3, r4, r5;
    long    r6;

    f = gzopen(ZT_GZ_NAME, "wb6V");
    if (f == NULL) {
        return FALSE;
    }
    r1 = gzwrite(f, bufP, 3001);
    r2 = gzwrite(f, bufP + 3001, ZT_PLAIN_LEN - 3001);
    r3 = gzputs(f, "line one\n");
    r4 = gzputc(f, 'Q');
    r5 = gzprintf(f, "n=%d\n", 42);
    r6 = (long)gzseek(f, ZT_GZ_ZEROS, SEEK_CUR);
    ok = r1 == 3001 && r2 == (int)(ZT_PLAIN_LEN - 3001) && r3 == 9 && r4 == 'Q' &&
         r5 == 5 && r6 == (long)ZT_GZ_DATA_LEN;
    /* gzclose must also succeed when a check above failed. */
    return (gzclose(f) == Z_OK) && ok;
}

/* Read back all parts of ZT_GZ_NAME and the end of the file. */
static Boolean
ZTGzRead(byte *bufP)
{
    byte    *outP = bufP + ZT_OUT_OFS;
    char    line[16];
    gzFile  f;
    word    i;
    Boolean ok;

    f = gzopen(ZT_GZ_NAME, "r");
    if (f == NULL) {
        return FALSE;
    }
    ok = ZTGzCmp(f, bufP, ZT_PLAIN_LEN, outP) &&
         gzgets(f, line, sizeof(line)) != NULL && strcmp(line, "line one\n") == 0 &&
         gzgetc(f) == 'Q' &&
         gzgets(f, line, sizeof(line)) != NULL && strcmp(line, "n=42\n") == 0 &&
         gzread(f, outP, ZT_GZ_ZEROS) == (int)ZT_GZ_ZEROS;
    for (i = 0; ok && i < ZT_GZ_ZEROS; i++) {
        ok = (outP[i] == 0);
    }
    ok = ok && gzread(f, outP, 10) == 0 && gzeof(f);
    return (gzclose(f) == Z_OK) && ok;
}

/* Seek forward and back in a gzip file; the small gzseek scratch buffer skips the data. */
static Boolean
ZTGzSeek(byte *bufP)
{
    byte    *outP = bufP + ZT_OUT_OFS;
    gzFile  f;
    Boolean ok;

    f = gzopen(ZT_GZ_NAME, "r");
    if (f == NULL) {
        return FALSE;
    }
    ok = gzseek(f, 5000L, SEEK_SET) == 5000L && ZTGzCmp(f, bufP + 5000, 100, outP) &&
         gzseek(f, 100L, SEEK_SET) == 100L && ZTGzCmp(f, bufP + 100, 100, outP) &&
         gztell(f) == 200L &&
         gzseek(f, 50L, SEEK_CUR) == 250L && ZTGzCmp(f, bufP + 250, 100, outP) &&
         gzrewind(f) == 0 && gztell(f) == 0L && ZTGzCmp(f, bufP, 100, outP);
    return (gzclose(f) == Z_OK) && ok;
}

/* A plain file: no inflate state, seek clears EOF, rewind sets the position to 0. */
static Boolean
ZTGzPlain(byte *bufP)
{
    byte    *outP = bufP + ZT_OUT_OFS;
    gzFile  f;
    Boolean ok;

    if (!ZTFileWrite(ZT_GZ_PLAIN, bufP, ZT_PLAIN_LEN, 1)) {
        return FALSE;
    }
    f = gzopen(ZT_GZ_PLAIN, "rb");
    if (f == NULL) {
        return FALSE;
    }
    ok = ZTGzCmp(f, bufP, ZT_PLAIN_LEN, outP) &&
         gzread(f, outP, 10) == 0 && gzeof(f) &&
         gzseek(f, 100L, SEEK_SET) == 100L && !gzeof(f) &&
         ZTGzCmp(f, bufP + 100, 50, outP) &&
         gzrewind(f) == 0 && gztell(f) == 0L && ZTGzCmp(f, bufP, 50, outP) &&
         gzseek(f, 10L, SEEK_CUR) == 60L && ZTGzCmp(f, bufP + 60, 50, outP);
    return (gzclose(f) == Z_OK) && ok;
}

/* Two members in one file must give the data of both members. */
static Boolean
ZTGzMulti(byte *bufP)
{
    uLong   crcExp = 0;
    uLong   crc = 0;
    dword   lenExp = 0;
    dword   len = 0;
    word    n;

    n = ZTFileRead(ZT_GZ_NAME, bufP + ZT_COMP_OFS, ZT_COMP_MAX);
    if (n == 0 || !ZTFileWrite(ZT_GZ_MULTI, bufP + ZT_COMP_OFS, n, 2)) {
        return FALSE;
    }
    return ZTGzCrc(ZT_GZ_NAME, bufP + ZT_OUT_OFS, &crcExp, &lenExp) &&
           ZTGzCrc(ZT_GZ_NAME, bufP + ZT_OUT_OFS, &crcExp, &lenExp) &&
           ZTGzCrc(ZT_GZ_MULTI, bufP + ZT_OUT_OFS, &crc, &len) &&
           lenExp == 2UL * ZT_GZ_DATA_LEN && len == lenExp && crc == crcExp;
}

/* A file without the last 2 bytes of ISIZE must give Z_DATA_ERROR. */
/* gzeof must then give 1, as in zlib 1.1.x, so that a gzeof loop ends. */
static Boolean
ZTGzCut(byte *bufP)
{
    gzFile  f;
    int     n;
    int     err;
    int     eof;
    word    len;

    len = ZTFileRead(ZT_GZ_NAME, bufP + ZT_COMP_OFS, ZT_COMP_MAX);
    if (len < 20 || !ZTFileWrite(ZT_GZ_CUT, bufP + ZT_COMP_OFS, len - 2, 1)) {
        return FALSE;
    }
    f = gzopen(ZT_GZ_CUT, "r");
    if (f == NULL) {
        return FALSE;
    }
    do {
        n = gzread(f, bufP + ZT_OUT_OFS, ZT_GZ_STEP);
    } while (n > 0);
    gzerror(f, &err);
    eof = gzeof(f);
    return (gzclose(f) == Z_DATA_ERROR && n == -1 && err == Z_DATA_ERROR && eof);
}

/* As zlib 1.1.x: '+' in the mode, one gzwrite and gzread above 32767 */
/* bytes, gzprintf with %w, %S and an unknown conversion, Z_STREAM_END */
/* from gzerror and gzeof at the end. */
static Boolean
ZTGzCompat(byte *bufP)
{
    MemHandle   h;
    byte        *bigP;
    gzFile      f;
    word        i;
    int         n;
    int         err = Z_OK;
    Boolean     ok;

    h = MemAlloc(ZT_GZ_BIG, HF_SWAPABLE, HAF_LOCK);
    if (h == NullHandle) return FALSE;
    bigP = (byte *)MemDeref(h);
    for (i = 0; i < ZT_GZ_BIG; i++) bigP[i] = bufP[i % ZT_PLAIN_LEN];
    /* 'V': ZTGzMulti wrote this file as a native file; FileCreate does not */
    /* replace a native file with a GEOS file. */
    f = gzopen(ZT_GZ_MULTI, "wb+V");
    ok = f != NULL;
    if (ok) {
        ok = gzwrite(f, bigP, ZT_GZ_BIG) == (int)ZT_GZ_BIG &&
             gzprintf(f, "%w|%S|%q", 0x00018000L, (char *)"ab") == 11;
        ok = gzclose(f) == Z_OK && ok;
    }
    f = ok ? gzopen(ZT_GZ_MULTI, "rb+") : NULL;
    ok = f != NULL;
    if (ok) {
        memset(bigP, 0, ZT_GZ_BIG);
        ok = gzread(f, bigP, ZT_GZ_BIG) == (int)ZT_GZ_BIG;
        for (i = 0; ok && i < ZT_GZ_BIG; i++) ok = bigP[i] == bufP[i % ZT_PLAIN_LEN];
        n = ok ? gzread(f, bigP, 20) : 0;
        ok = ok && n == 11 && memcmp(bigP, "1.5000|ab|X", 11) == 0 &&
             gzread(f, bigP, 1) == 0 && gzeof(f);
        gzerror(f, &err);
        ok = gzclose(f) == Z_OK && ok && err == Z_STREAM_END;
    }
    MemFree(h);
    return ok;
}

/* gzsetparams after data that does not compress: the old block is larger */
/* than the I/O buffer, thus the change waits. The next gzwrite must not */
/* fail while it writes the old block. */
static Boolean
ZTGzParams(byte *bufP, int level)
{
    byte    *srcP = bufP + ZT_COMP_OFS;
    gzFile  f;
    Boolean ok;

    ZTGenRandom(srcP, ZT_PLAIN_LEN);
    f = gzopen(ZT_GZ_MULTI, "wb1V");
    if (f == NULL) {
        return FALSE;
    }
    ok = gzwrite(f, srcP, ZT_GZ_PART) == (int)ZT_GZ_PART &&
         gzsetparams(f, level, Z_DEFAULT_STRATEGY) == Z_OK &&
         gzwrite(f, srcP + ZT_GZ_PART, ZT_PLAIN_LEN - ZT_GZ_PART) ==
             (int)(ZT_PLAIN_LEN - ZT_GZ_PART);
    ok = gzclose(f) == Z_OK && ok;
    f = ok ? gzopen(ZT_GZ_MULTI, "rb") : NULL;
    if (f == NULL) {
        return FALSE;
    }
    ok = ZTGzCmp(f, srcP, ZT_PLAIN_LEN, bufP + ZT_OUT_OFS) &&
         gzread(f, bufP + ZT_OUT_OFS, 1) == 0;
    return (gzclose(f) == Z_OK) && ok;
}

/* gz* functions with files in DOCUMENT; the test removes the files at the end. */
void
ZTDoGzTests(byte *bufP)
{
    EC(ECCheckBounds(bufP));
    FilePushDir();
    FileSetStandardPath(SP_DOCUMENT);

    ZTCheck("gz write: gzwrite, gzputs, gzputc, gzprintf, gzseek", ZTGzWrite(bufP));
    ZTCheck("gz read: gzread, gzgets, gzgetc, zeros, end", ZTGzRead(bufP));
    ZTCheck("gz seek forward and back, gztell, gzrewind", ZTGzSeek(bufP));
    ZTCheck("gz two members in one file", ZTGzMulti(bufP));
    ZTCheck("gz plain file: read, seek, rewind, tell", ZTGzPlain(bufP));
    ZTCheck("gz cut ISIZE gives Z_DATA_ERROR", ZTGzCut(bufP));
    ZTCheck("gz 1.1.x: mode '+', 40000 bytes, %w %S, stream end", ZTGzCompat(bufP));
    ZTCheck("gzsetparams waits, L1 to L0, then gzwrite", ZTGzParams(bufP, 0));
    ZTCheck("gzsetparams waits, L1 to L6, then gzwrite", ZTGzParams(bufP, 6));
    /* Not in this test: a write error at the trailer; it needs a full disk. */

    FileDelete(ZT_GZ_NAME);
    FileDelete(ZT_GZ_MULTI);
    FileDelete(ZT_GZ_CUT);
    FileDelete(ZT_GZ_PLAIN);
    ZTDoGzExtraTests(bufP + ZT_OUT_OFS);
    FilePopDir();
}

