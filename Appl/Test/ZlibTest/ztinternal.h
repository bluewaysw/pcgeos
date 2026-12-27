/* Private interfaces shared by the test application modules. */
#ifndef ZT_INTERNAL_H
#define ZT_INTERNAL_H

#include <geos.h>
#include <heap.h>
#include <file.h>
#include <ec.h>
#include <timer.h>
#include <stdarg.h>
#include <Ansi/stdio.h>
#include <Ansi/string.h>
#include <zlib.h>

/* Size of the generated test text. */
#define ZT_PLAIN_LEN        8192U
/* Output space for deflate; larger than the worst case for ZT_PLAIN_LEN. */
#define ZT_COMP_MAX         8448U
/* One work block: plain text, compressed data, inflate output. */
#define ZT_COMP_OFS         ZT_PLAIN_LEN
#define ZT_OUT_OFS          (ZT_PLAIN_LEN + ZT_COMP_MAX)
#define ZT_BUF_LEN          (ZT_OUT_OFS + ZT_PLAIN_LEN)

/* Odd step sizes for the chunked stream test, to split codes at many places. */
#define ZT_IN_STEP          97U
#define ZT_OUT_STEP         61U

/* TimerGetCount gives 60 ticks per second; each benchmark runs at least 5 s. */
#define ZT_TICKS_PER_SEC    60UL
#define ZT_BENCH_TICKS      300UL
/* The measurement round runs 2 s per value; 20 deflate and 20 inflate values per data set. */
#define ZT_MEASURE_TICKS    120UL

/* CRC-32 and Adler-32 of the generated text, computed with host zlib 1.3. */
#define ZT_TEXT_CRC         0xD019D4BFUL
#define ZT_TEXT_ADLER       0xE908A086UL

#define ZT_LINE_MAX         100
/* vsprintf has no limit: the buffer has room above ZT_LINE_MAX */
#define ZT_LINE_BUF         160
/* Start of the log headers: zlibVersion() is the API version (1.1.x), */
/* but the code of the library follows zlib 1.4. */
#define ZT_VERSION_FMT      "zlib API %s, code after zlib 1.4: "
#define ZT_LOG_NAME         "ZLIBTEST.TXT"

/* gz* test files in DOCUMENT; V gives native DOS files that a host gzip can read. */
/* gzopen ignores the mode b; the tests use modes with and without b. */
#define ZT_GZ_NAME          "ZTGZ1.GZ"
#define ZT_GZ_MULTI         "ZTGZ2.GZ"
#define ZT_GZ_CUT           "ZTGZ3.GZ"
#define ZT_GZ_PLAIN         "ZTGZ4.TXT"
/* Zero bytes that gzseek writes; more than the small gzseek scratch buffer. */
#define ZT_GZ_ZEROS         1500U
/* Data in ZT_GZ_NAME: text, "line one\n", 'Q', "n=42\n", zeros. */
#define ZT_GZ_DATA_LEN      (ZT_PLAIN_LEN + 9U + 1U + 5U + ZT_GZ_ZEROS)
/* Read step for the CRC of a gz file. */
#define ZT_GZ_STEP          4096U
/* Bytes before gzsetparams: more than one block of 4096 literals (memLevel 6). */
#define ZT_GZ_PART          5000U
/* One gzwrite and gzread above ZG_MAX_IO (32767) */
#define ZT_GZ_BIG           40000U

/* Benchmark kinds. */
#define ZTB_CRC             0
#define ZTB_ADLER           1
#define ZTB_DEFLATE         2
#define ZTB_INFLATE         3
/* An empty round: the floor of the stack measurement. */
#define ZTB_NONE            4
/* Inflate in 256-byte output parts, as PDFViewer does. */
#define ZTB_INFLATE256      5

/* Run modes of ZTRun. */
#define ZT_MODE_TESTS       0
#define ZT_MODE_BENCH       1
#define ZT_MODE_MEASURE     2
#define ZT_MODE_EXTENDED    3
#define ZT_MODE_GZIP        4
#define ZT_MODE_PROFILES    5

/* Offset of TPD_stackBot in ThreadPrivateData (Include/Internal/heapInt.def). */
#define ZT_TPD_STACK_BOT    18
/* Fill byte for the stack measurement and the space below the filler that stays unwritten. */
#define ZT_STACK_FILL       0xA5
#define ZT_STACK_GAP        64
/* Fill bytes in a row that count as stack the round did not touch. */
#define ZT_STACK_RUN        16

/* Cross-resource calls are outside the measured benchmark loop. */
void ZTLogF(const char *fmt, ...);
void ZTCheck(const char *nameP, Boolean ok);
void ZTReport(void);
Boolean ZTUncompressCmp(byte *bufP, const byte *srcP, word srcLen, word len);
void ZTGenRandom(byte *bufP, word len);
void ZTDoTests(byte *bufP);
void ZTDoRefTests(byte *bufP);
void ZTDoGzTests(byte *bufP);
void ZTDoGzExtraTests(byte *work);
void ZTDoBench(byte *bufP);
void ZTDoMeasure(byte *bufP);
void ZTDoExtended(byte *bufP);
void ZTDoInflateTests(byte *bufP);
void ZTDoDeflateTests(byte *bufP);
void ZTDoMemoryTests(void);
void ZTDoProfiles(byte *bufP);

#endif
