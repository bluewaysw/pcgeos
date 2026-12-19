/* Private PC/GEOS Inflate state. Modified zlib, phase 7.
 * Original Inflate: Copyright (C) 1995-1998 Mark Adler.
 * Distribution terms: zlib.h. No change to public z_stream.
 */
#ifndef Z_INFLATE_H
#define Z_INFLATE_H
#include "zmemory.h"

#define ZI_TABLE_COUNT 1444U
#define ZI_LITERAL_COUNT 852U
#define ZI_DISTANCE_COUNT 592U
#define ZI_LENGTH_COUNT 320U
/* Sorted symbol work array follows the byte lengths in the same block. */
#define ZI_TREE_WORK_BYTES (ZI_LENGTH_COUNT + 288U * sizeof(word))
#define ZI_INVALID 64U
#define ZI_END 32U
#define ZI_EXTRA 16U

/* Four-byte entries even on a host with 32-bit unsigned int.
 * op 0 = literal, 1..15 = subtable bits, 16..29 = extra bits,
 * 32 = EOB, 64 = invalid. Subtable offsets are relative to tree root.
 */
typedef struct {
    Byte op;
    Byte bits;
    word value;
} ZInfCode;
/* Keep the table memory budget invariant on the target compiler. */
typedef char ZInfCodeSizeCheck[sizeof(ZInfCode) == 4 ? 1 : -1];

typedef enum {
    ZI_HEAD, ZI_FLAG, ZI_DICT_ID, ZI_NEED_DICT,
    ZI_BLOCK, ZI_STORED_LEN, ZI_STORED_NLEN, ZI_STORED_COPY,
    ZI_DYN_COUNTS, ZI_DYN_CLENS, ZI_DYN_LENS, ZI_DYN_REPEAT,
    ZI_SYMBOL, ZI_LITERAL, ZI_LEN_EXTRA, ZI_DIST, ZI_DIST_EXTRA, ZI_MATCH,
    ZI_TRAILER, ZI_DONE, ZI_BAD, ZI_MEM, ZI_SYNC
} ZInfMode;

typedef struct {
    ZMemory owner;
    ZBlock window;
    ZBlock tables;
    ZBlock lengths;
    ZInfMode mode;
    uLong hold;
    uLong check;
    uLong expected;
    word bits;
    word maxWindow;
    word windowSize;
    word history;
    word writePos;
    word stored;
    word length;
    word distance;
    word nlit;
    word ndist;
    word nclen;
    word index;
    word distOffset;
    Byte raw;
    Byte last;
    Byte fixed;
    Byte litBits;
    Byte distBits;
    Byte extra;
    Byte literal;
    Byte repeat;
    Byte header;
    Byte count;
    Byte syncMark;
    Byte syncForbidden;
    Byte skipCheck;
    Byte clens[19];
} ZInflate;

#define ZI_STATE(z) ((ZInflate FAR *)(z)->state)
#define ZI_MASK(n) ((word)((1U << (n)) - 1U))

/* The decoder works on one caller output buffer per invocation. History
 * contains only bytes produced before that invocation. No retained views.
 */
int zInfDecode(z_streamp z, ZInflate FAR *s);
int zInfDynamic(z_streamp z, ZInflate FAR *s);

#endif
