/* Private PC/GEOS Inflate state. Modified zlib.
 * Original Inflate: Copyright (C) 1995-1998 Mark Adler.
 * Distribution terms: zlib.h. No change to public z_stream.
 */
#ifndef Z_INFLATE_H
#define Z_INFLATE_H
#include "zmemory.h"

/* Entries of the dynamic table block: literal/length tables, then the */
/* distance tables (the upstream worst-case bounds 852 and 592) */
#define ZI_TABLE_COUNT 1444U
#define ZI_LITERAL_COUNT 852U
#define ZI_DISTANCE_COUNT 592U

/* Code lengths of one dynamic block (286 + 30, rounded up) */
#define ZI_LENGTH_COUNT 320U

/* Sorted symbol work array follows the byte lengths in the same block */
#define ZI_TREE_WORK_BYTES (ZI_LENGTH_COUNT + 288U * sizeof(word))

/* Flags in the op field of a table entry */
#define ZI_INVALID 64U
#define ZI_END 32U
#define ZI_EXTRA 16U

/* Decoding table entry, four bytes also on a host with 32-bit unsigned int. */
/* op 0 = literal, 1..15 = subtable bits, 16..29 = extra bits, 32 = EOB, */
/* 64 = invalid. Subtable offsets are relative to the tree root. */
typedef struct {
    Byte op;
    Byte bits;          /* code bits of this entry */
    word value;         /* literal, base value or subtable offset */
} ZInfCode;

/* Keep the table memory budget invariant on the target compiler */
typedef char ZInfCodeSizeCheck[sizeof(ZInfCode) == 4 ? 1 : -1];


/* Decoder modes. The order matters: inflate() compares modes with < and <=. */
typedef enum {
    ZI_HEAD, ZI_FLAG, ZI_DICT_ID, ZI_NEED_DICT,
    ZI_BLOCK, ZI_STORED_LEN, ZI_STORED_NLEN, ZI_STORED_COPY,
    ZI_DYN_COUNTS, ZI_DYN_CLENS, ZI_DYN_LENS, ZI_DYN_REPEAT,
    ZI_SYMBOL, ZI_LITERAL, ZI_LEN_EXTRA, ZI_DIST, ZI_DIST_EXTRA, ZI_MATCH,
    ZI_TRAILER, ZI_DONE, ZI_BAD, ZI_MEM, ZI_SYNC
} ZInfMode;

/* Inflate state, allocated as the stable z_stream state */
typedef struct {
    ZMemory owner;
    ZBlock window;          /* history ring, grows up to windowSize */
    ZBlock tables;          /* dynamic decoding tables */
    ZBlock lengths;         /* code lengths and sort work of a dynamic header */
    ZInfMode mode;
    uLong hold;             /* bit buffer, LSB first */
    uLong check;            /* running Adler-32 of the output */
    uLong expected;         /* dictionary id or trailer checksum being read */
    word bits;              /* number of bits in hold */
    word maxWindow;         /* window size from windowBits */
    word windowSize;        /* window size from the stream header */
    word history;           /* valid bytes in the history ring */
    word writePos;          /* next write offset in the history ring */
    word stored;            /* bytes left in a stored block */
    word length;            /* match length still to copy */
    word distance;          /* match distance */
    word nlit;              /* literal/length codes of a dynamic block */
    word ndist;             /* distance codes of a dynamic block */
    word nclen;             /* code length codes of a dynamic block */
    word index;             /* next code length to read */
    word distOffset;        /* distance tables in the table block */
    Byte raw;               /* no zlib header and trailer */
    Byte last;              /* current block is the last one */
    Byte fixed;             /* current block uses the fixed tables */
    Byte litBits;           /* root bits of the literal/length table */
    Byte distBits;          /* root bits of the distance table */
    Byte extra;             /* extra bits still to read */
    Byte literal;           /* literal that did not fit into the output */
    Byte repeat;            /* code length repeat symbol 16..18 */
    Byte header;            /* first byte of the zlib header */
    Byte count;             /* bytes read of dictionary id or trailer */
    Byte syncMark;          /* bytes found of the 00 00 FF FF sync pattern */
    Byte syncForbidden;     /* header or checksum error: no inflateSync */
    Byte skipCheck;         /* no trailer check after inflateSync */
    Byte clens[19];         /* code length code lengths */
} ZInflate;

/* State of a stream and mask of the n low bits */
#define ZI_STATE(z) ((ZInflate FAR *)(z)->state)
#define ZI_MASK(n) ((word)((1U << (n)) - 1U))

/* Decode blocks into the output buffer of the caller (INFCODES.c). */
/* The decoder works on one caller output buffer per invocation. History */
/* contains only bytes produced before that invocation. No retained views. */
int zInfDecode(z_streamp z, ZInflate FAR *s);

/* Read the header of a dynamic block and build its tables (INFTREES.c) */
int zInfDynamic(z_streamp z, ZInflate FAR *s);

#endif
