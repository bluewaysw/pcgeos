/* Benchmarks, allocator callbacks and resource measurements. */
#include "ztinternal.h"

static word ztCompLen;

/* Counters of the counting zalloc for the measurement round (1.3). */
static Boolean ztMemCountOn;
static dword ztMemCount;
static dword ztMemCur;
static dword ztMemPeak;
static dword ztMemMax;

/* Counting zalloc: a fixed block per allocation, the handle and the size in front of the data. */
/* zlib calls ZTAlloc and ZTFree with DS = zlib dgroup: _export (= __loadds) loads our dgroup. */
static voidpf _export
ZTAlloc(voidpf opaque, uInt items, uInt size)
{
    dword       n = (dword)items * size;
    MemHandle   h;
    word        *p;

    /* zlib passes opaque 0; the test does not use it. */
    if (opaque != Z_NULL || n > 0xFFF0UL - 4) {
        return Z_NULL;
    }
    h = MemAlloc((word)n + 4, HF_FIXED, HAF_ZERO_INIT);
    if (h == NullHandle) {
        return Z_NULL;
    }
    p = (word *)MemDeref(h);
    p[0] = (word)h;
    p[1] = (word)n;
    ztMemCount++;
    ztMemCur += n;
    if (ztMemCur > ztMemPeak) {
        ztMemPeak = ztMemCur;
    }
    if (n > ztMemMax) {
        ztMemMax = n;
    }
    return (voidpf)(p + 2);
}

static void _export
ZTFree(voidpf opaque, voidpf ptr)
{
    word    *p = (word *)ptr - 2;

    EC(ECCheckBounds(ptr));
    if (opaque != Z_NULL) {
        return;
    }
    ztMemCur -= p[1];
    MemFree((MemHandle)p[0]);
}

/* One benchmark round; deflate and inflate include init and end, as callers do. */
static Boolean
ZTBenchRound(word kind, int level, byte *bufP)
{
    z_stream    zs;
    int         ret;
    word        n;

    switch (kind) {
    case ZTB_CRC:
        crc32(0L, bufP, ZT_PLAIN_LEN);
        return TRUE;

    case ZTB_ADLER:
        adler32(1L, bufP, ZT_PLAIN_LEN);
        return TRUE;

    case ZTB_NONE:
        return TRUE;

    case ZTB_INFLATE256:
        memset(&zs, 0, sizeof(zs));
        if (ztMemCountOn) {
            zs.zalloc = ZTAlloc;
            zs.zfree = ZTFree;
        }
        if (inflateInit(&zs) != Z_OK) {
            return FALSE;
        }
        zs.next_in = bufP + ZT_COMP_OFS;
        zs.avail_in = ztCompLen;
        zs.next_out = bufP + ZT_OUT_OFS;
        /* Give at most 256 bytes of output space for each call; never more than the buffer. */
        do {
            n = ZT_PLAIN_LEN - (word)zs.total_out;
            zs.avail_out = (n < 256) ? n : 256;
            ret = inflate(&zs, Z_NO_FLUSH);
        } while (ret == Z_OK);
        inflateEnd(&zs);
        return (ret == Z_STREAM_END && zs.total_out == ZT_PLAIN_LEN);

    case ZTB_DEFLATE:
        memset(&zs, 0, sizeof(zs));
        if (ztMemCountOn) {
            zs.zalloc = ZTAlloc;
            zs.zfree = ZTFree;
        }
        if (deflateInit(&zs, level) != Z_OK) {
            return FALSE;
        }
        zs.next_in = bufP;
        zs.avail_in = ZT_PLAIN_LEN;
        zs.next_out = bufP + ZT_COMP_OFS;
        zs.avail_out = ZT_COMP_MAX;
        ret = deflate(&zs, Z_FINISH);
        deflateEnd(&zs);
        return (ret == Z_STREAM_END);

    default:
        memset(&zs, 0, sizeof(zs));
        if (ztMemCountOn) {
            zs.zalloc = ZTAlloc;
            zs.zfree = ZTFree;
        }
        if (inflateInit(&zs) != Z_OK) {
            return FALSE;
        }
        zs.next_in = bufP + ZT_COMP_OFS;
        zs.avail_in = ztCompLen;
        zs.next_out = bufP + ZT_OUT_OFS;
        zs.avail_out = ZT_PLAIN_LEN;
        ret = inflate(&zs, Z_FINISH);
        inflateEnd(&zs);
        return (ret == Z_STREAM_END && zs.total_out == ZT_PLAIN_LEN);
    }
}

/* Repeat rounds until minTicks have passed; one tick is too coarse for one round. */
static Boolean
ZTBenchRun(word kind, int level, byte *bufP, dword minTicks, dword *roundsP,
           dword *ticksP)
{
    dword   t0;

    /* Start at a tick edge, so the first partial tick does not count. */
    t0 = TimerGetCount();
    while (TimerGetCount() == t0) {
    }
    t0++;

    *roundsP = 0;
    do {
        if (!ZTBenchRound(kind, level, bufP)) {
            return FALSE;
        }
        (*roundsP)++;
        *ticksP = TimerGetCount() - t0;
    } while (*ticksP < minTicks);
    return TRUE;
}

/* KB of plain data per second, in tenths; ZT_PLAIN_LEN is 8 KB. */
static dword
ZTBenchTenths(dword rounds, dword ticks)
{
    return (rounds * (ZT_PLAIN_LEN / 1024U) * ZT_TICKS_PER_SEC * 10UL) / ticks;
}

static void
ZTBench(const char *nameP, word kind, int level, byte *bufP)
{
    dword   ticks;
    dword   rounds;
    dword   tenths;

    if (!ZTBenchRun(kind, level, bufP, ZT_BENCH_TICKS, &rounds, &ticks)) {
        ZTLogF("FAIL  %s: zlib error", nameP);
        return;
    }
    tenths = ZTBenchTenths(rounds, ticks);
    ZTLogF("%-12s %6lu rounds %5lu ticks %6lu.%lu KB/s", nameP, rounds, ticks,
           tenths / 10UL, tenths % 10UL);
}

void
ZTDoBench(byte *bufP)
{
    uLong   len = ZT_COMP_MAX;

    ZTLogF(ZT_VERSION_FMT "benchmark, %u bytes of text, at least %lu s each",
           zlibVersion(), ZT_PLAIN_LEN, ZT_BENCH_TICKS / ZT_TICKS_PER_SEC);
    ZTLogF("");
    ZTBench("crc32", ZTB_CRC, 0, bufP);
    ZTBench("adler32", ZTB_ADLER, 0, bufP);
    ZTLogF("");
    ZTBench("deflate L1", ZTB_DEFLATE, 1, bufP);
    ZTBench("deflate L6", ZTB_DEFLATE, 6, bufP);
    ZTBench("deflate L9", ZTB_DEFLATE, 9, bufP);

    ZTLogF("");
    /* Inflate the level 6 output of this zlib. */
    if (compress2(bufP + ZT_COMP_OFS, &len, bufP, ZT_PLAIN_LEN, 6) != Z_OK) {
        ZTLogF("FAIL  inflate: compress2 error");
        return;
    }
    ztCompLen = (word)len;
    ZTBench("inflate", ZTB_INFLATE, 0, bufP);
    ZTBench("inflate 256", ZTB_INFLATE256, 0, bufP);
}

/* ATTENTION: the stack measurement reads the kernel-private ThreadPrivateData at SS:0; developer use only. */
/* PM-TODO: Check the SS:0 layout and the stack limit in the 16-bit PM kernel. */

/* Fill the free stack below this routine with ZT_STACK_FILL; return the stack limit. */
static word
ZTStackFill(void)
{
    byte    marker;
    byte    *baseP = (byte *)((dword)PtrToSegment(&marker) << 16);
    word    top = PtrToOffset(&marker) - ZT_STACK_GAP;
    word    bot = *(word *)(baseP + ZT_TPD_STACK_BOT);
    word    o;

    for (o = bot; o < top; o++) {
        baseP[o] = ZT_STACK_FILL;
    }
    return bot;
}

/* Run one round and give the stack bytes it used below this routine. */
/* The kernel can put data at the stack limit (stack borrowing), thus the scan skips */
/* it: the deepest use is the first written byte above a run of untouched fill bytes. */
static word
ZTStackUse(word kind, int level, byte *bufP, Boolean *okP)
{
    byte    marker;
    byte    *baseP = (byte *)((dword)PtrToSegment(&marker) << 16);
    word    top = PtrToOffset(&marker);
    word    run = 0;
    word    o;

    o = ZTStackFill();
    *okP = ZTBenchRound(kind, level, bufP);
    for (; o < top; o++) {
        if (baseP[o] == ZT_STACK_FILL) {
            run++;
        } else if (run >= ZT_STACK_RUN) {
            break;
        } else {
            run = 0;
        }
    }
    return top - o;
}

static void
ZTMeasureStack(const char *nameP, word kind, int level, byte *bufP)
{
    Boolean ok;
    word    used;

    used = ZTStackUse(kind, level, bufP, &ok);
    ZTLogF("%s  stack %-12s %5u B", ok ? "    " : "FAIL", nameP, used);
}

/* Heap of one deflate or inflate round through the counting zalloc. */
static void
ZTMeasureHeap(const char *nameP, word kind, int level, byte *bufP)
{
    Boolean ok;

    ztMemCount = ztMemCur = ztMemPeak = ztMemMax = 0;
    ztMemCountOn = TRUE;
    ok = ZTBenchRound(kind, level, bufP);
    ztMemCountOn = FALSE;
    /* A block that is still allocated after End is a leak */
    ok = ok && ztMemCur == 0;
    ZTLogF("%s  heap %-10s %lu allocs, peak %lu B, largest %lu B, left %lu B",
           ok ? "    " : "FAIL", nameP, ztMemCount, ztMemPeak, ztMemMax, ztMemCur);
}

/* Compressed size and speed for levels 0 to 9 of the data in bufP. */
static void
ZTMeasureLevels(const char *nameP, byte *bufP)
{
    dword   rounds;
    dword   ticks;
    dword   defT;
    dword   infT;
    uLong   len;
    int     level;
    int     ret;

    for (level = 0; level <= 9; level++) {
        len = ZT_COMP_MAX;
        ret = compress2(bufP + ZT_COMP_OFS, &len, bufP, ZT_PLAIN_LEN, level);
        if (ret != Z_OK) {
            /* ATTENTION: diag output for the sporadic compress2 failure; remove when the cause is known. */
            ZTLogF("FAIL  %s L%d: compress2 error %d", nameP, level, ret);
            ZTDiagHeap("measure level");
            continue;
        }
        ztCompLen = (word)len;
        defT = ZTBenchRun(ZTB_DEFLATE, level, bufP, ZT_MEASURE_TICKS, &rounds, &ticks) ?
               ZTBenchTenths(rounds, ticks) : 0;
        infT = ZTBenchRun(ZTB_INFLATE, 0, bufP, ZT_MEASURE_TICKS, &rounds, &ticks) ?
               ZTBenchTenths(rounds, ticks) : 0;
        ZTLogF("%-6s L%d %5lu B %3lu.%lu %%  deflate %5lu.%lu  inflate %5lu.%lu KB/s",
               nameP, level, len, (len * 1000UL / ZT_PLAIN_LEN) / 10UL,
               (len * 1000UL / ZT_PLAIN_LEN) % 10UL,
               defT / 10UL, defT % 10UL, infT / 10UL, infT % 10UL);
    }
}

/* The deflate rounds write over the level 6 data: compress it again */
/* before the inflate rounds */
static Boolean
ZTCompL6(byte *bufP)
{
    uLong   len = ZT_COMP_MAX;
    int     ret;

    ret = compress2(bufP + ZT_COMP_OFS, &len, bufP, ZT_PLAIN_LEN, 6);
    if (ret != Z_OK) {
        ZTLogF("FAIL  compress2 error %d", ret);
        return FALSE;
    }
    ztCompLen = (word)len;
    return TRUE;
}

/* Measurement round for plan points 1.3 and 1.4. */
void
ZTDoMeasure(byte *bufP)
{
    uLong   len = ZT_COMP_MAX;
    int     ret;

    ZTLogF(ZT_VERSION_FMT "measurements, %u bytes per round",
           zlibVersion(), ZT_PLAIN_LEN);
    ZTLogF("");
    /* The inflate rounds use the level 6 output of this zlib. */
    ret = compress2(bufP + ZT_COMP_OFS, &len, bufP, ZT_PLAIN_LEN, 6);
    if (ret != Z_OK) {
        /* ATTENTION: diag output for the sporadic compress2 failure; remove when the cause is known. */
        ZTLogF("FAIL  compress2 error %d", ret);
        ZTDiagHeap("measure");
        return;
    }
    ztCompLen = (word)len;
    ZTMeasureHeap("deflate L1", ZTB_DEFLATE, 1, bufP);
    ZTMeasureHeap("deflate L9", ZTB_DEFLATE, 9, bufP);
    if (!ZTCompL6(bufP)) return;
    ZTMeasureHeap("inflate", ZTB_INFLATE, 0, bufP);
    ZTMeasureHeap("inflate256", ZTB_INFLATE256, 0, bufP);
    ZTLogF("      Phase 7: callback backend includes all Inflate work blocks.");

    ZTLogF("");
    /* Values include kernel calls and interrupts on this stack. */
    ZTMeasureStack("none", ZTB_NONE, 0, bufP);
    ZTMeasureStack("crc32", ZTB_CRC, 0, bufP);
    ZTMeasureStack("adler32", ZTB_ADLER, 0, bufP);
    ZTMeasureStack("deflate L1", ZTB_DEFLATE, 1, bufP);
    ZTMeasureStack("deflate L6", ZTB_DEFLATE, 6, bufP);
    ZTMeasureStack("deflate L9", ZTB_DEFLATE, 9, bufP);
    if (!ZTCompL6(bufP)) return;
    ZTMeasureStack("inflate", ZTB_INFLATE, 0, bufP);

    ZTLogF("");
    ZTMeasureLevels("text", bufP);
    ZTLogF("");
    ZTGenRandom(bufP, ZT_PLAIN_LEN);
    ZTMeasureLevels("random", bufP);
}

