/* Altered for PC/GEOS, based on zlib 1.4. The public GEOS ABI is the */
/* same; movable work buffers and resource-local hot paths. */
/* deflate.h -- internal compression state
 * Copyright (C) 1995-2026 Jean-loup Gailly
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* WARNING: this file should *not* be used by applications. It is part of */
/* the implementation of the compression library and is subject to change. */
/* Applications should only use zlib.h. */

/* @(#) $Id$ */

#ifndef DEFLATE_H
#define DEFLATE_H

#include "zutil.h"
#include "zmemory.h"

#define ZLIB_INTERNAL
#define Z_BLOCK 5 /* private flush used only by deflateParams */

/* Deflate state of a stream */
#define ZD_STATE(s) ((deflate_state *)(s)->state)

/* Internal compression state. */

/* number of length codes, not counting the special END_BLOCK code */
#define LENGTH_CODES 29

/* number of literal bytes 0..255 */
#define LITERALS  256

/* number of Literal or Length codes, including the END_BLOCK code */
#define L_CODES (LITERALS+1+LENGTH_CODES)

/* number of distance codes */
#define D_CODES   30

/* number of codes used to transfer the bit lengths */
#define BL_CODES  19

/* maximum heap size */
#define HEAP_SIZE (2*L_CODES+1)

/* All codes must not exceed MAX_BITS bits */
#define MAX_BITS 15

/* size of bit buffer in bi_buf */
#define Buf_size 16

/* Stream status */
#define INIT_STATE    42    /* zlib header -> BUSY_STATE */
#define BUSY_STATE   113    /* deflate -> FINISH_STATE */
#define FINISH_STATE 666    /* stream complete */

/* Data structure describing a single value and its code string. */
typedef struct ct_data_s {
    union {
        ush  freq;       /* frequency count */
        ush  code;       /* bit string */
    } fc;
    union {
        ush  dad;        /* father node in Huffman tree */
        ush  len;        /* length of bit string */
    } dl;
} FAR ct_data;

/* Short names of the union fields */
#define Freq fc.freq
#define Code fc.code
#define Dad  dl.dad
#define Len  dl.len


/* Description of a static tree and its extra bits */
typedef struct static_tree_desc_s {
    const ct_data *static_tree;  /* static tree or NULL */
    const uchf *extra_bits;      /* extra bits for each code or NULL */
    int     extra_base;          /* base index for extra_bits */
    int     elems;               /* max number of elements in the tree */
    int     max_length;          /* max bit length for the codes */
} static_tree_desc;


/* Description of a dynamic tree */
typedef struct tree_desc_s {
    ct_data *dyn_tree;           /* the dynamic tree */
    int     max_code;            /* largest code with non zero frequency */
    const static_tree_desc *stat_desc;  /* the corresponding static tree */
} FAR tree_desc;

/* Huffman work set at the end of the movable pending block. */
/* It is valid only while the work blocks are locked. */
typedef struct {
    struct ct_data_s dyn_ltree[HEAP_SIZE];   /* literal and length tree */
    struct ct_data_s dyn_dtree[2*D_CODES+1]; /* distance tree */
    struct ct_data_s bl_tree[2*BL_CODES+1];  /* Huffman tree for bit lengths */
    ush bl_count[MAX_BITS+1];                /* codes at each bit length */
    int heap[2*L_CODES+1];                   /* heap to build the trees */
    uch depth[2*L_CODES+1];                  /* depth of each subtree */
} ZdTrees;

/* Bytes of ZdTrees in the pending block, rounded for 4-byte items */
#define ZD_TREE_BYTES ((word)((sizeof(ZdTrees) + 3) & ~3U))

/* A Pos is an index in the character window. We use short instead of int */
/* to save space in the various tables. IPos is used only for parameter */
/* passing. */
typedef ush Pos;
typedef Pos FAR Posf;
typedef unsigned IPos;

/* The pending buffer 4 * lit_bufsize must fit in one block with the trees */
#if MAX_MEM_LEVEL > 7
#error PC/GEOS deflate pending buffer requires MAX_MEM_LEVEL <= 7
#endif

/* Window offsets and high_water are 16-bit: 2 * w_size must be <= 32768 */
#if MAX_WBITS > 14
#error PC/GEOS deflate window offsets require MAX_WBITS <= 14
#endif

/* Deflate state. The pointers into the work blocks are valid only while */
/* lockWork has locked the blocks, that is during one API call. */
typedef struct {
    z_streamp strm;      /* pointer back to this zlib stream */
    ZMemory memory;      /* allocation owner */
    ZBlock blocks[ZMEM_DEFLATE_BLOCKS]; /* window, prev, head, pending */
    word pendingOffset;  /* offset retained across unlocks */
    int memLevel;        /* memLevel of deflateInit2 */
    uInt headerBits; /* requested wrapped window, including 8-bit case */
    int   status;        /* as the name implies */
    Bytef *pending_buf;  /* output still pending */
    Bytef *pending_out;  /* next pending byte to output to the stream */
    word  pending;       /* pending bytes never exceed 4 * lit_bufsize */
    int   wrap;          /* bit 0 true for zlib, bit 1 true for gzip */
    int   last_flush;    /* value of flush param for previous deflate call */

    /* used by deflate.c: */

    uInt  w_size;        /* LZ77 window size (32K by default) */
    uInt  w_bits;        /* log2(w_size)  (9..14 in PC/GEOS) */
    uInt  w_mask;        /* w_size - 1 */

    /* Sliding window. Input bytes are read into the second half of the */
    /* window, and move to the first half later to keep a dictionary of at */
    /* least wSize bytes. With this organization, matches are limited to a */
    /* distance of wSize-MAX_MATCH bytes, but this ensures that IO is always */
    /* performed with a length multiple of the block size. Also, it limits */
    /* the window size to 64K, which is quite useful on MSDOS. To do: use */
    /* the user input buffer as sliding window. */
    /* The window size is always 2 * w_size; it is not stored. */
    Bytef *window;

    /* Link to older string with same hash index. To limit the size of this */
    /* array to 64K, this link is maintained only for the last 32K strings. */
    /* An index in this array is thus a window index modulo 32K. */
    Posf *prev;

    Posf *head; /* Heads of the hash chains or NIL. */

    uInt  ins_h;          /* hash index of string to be inserted */
    uInt  hash_size;      /* number of elements in hash table */
    uInt  hash_mask;      /* hash_size-1 */

    /* Number of bits by which ins_h must be shifted at each input step. It */
    /* must be such that after MIN_MATCH steps, the oldest byte no longer */
    /* takes part in the hash key, that is: */
    /*   hash_shift * MIN_MATCH >= hash_bits */
    /* hash_bits (memLevel + 7) is not stored. */
    uInt  hash_shift;

    /* Window position at the beginning of the current output block. Gets */
    /* negative when the window is moved backwards. */
    long block_start;

    uInt match_length;           /* length of best match */
    IPos prev_match;             /* previous match */
    int match_available;         /* set if previous match exists */
    uInt strstart;               /* start of string to insert */
    uInt match_start;            /* start of matching string */
    uInt lookahead;              /* number of valid bytes ahead in window */

    /* Length of the best match at previous step. Matches not greater than */
    /* this are discarded. This is used in the lazy match evaluation. */
    uInt prev_length;

    /* To speed up deflation, hash chains are never searched beyond this */
    /* length. A higher limit improves compression ratio but degrades the */
    /* speed. */
    uInt max_chain_length;

    /* Attempt to find a better match only when the current match is */
    /* strictly smaller than this value. This mechanism is used only for */
    /* compression levels >= 4. */
    uInt max_lazy_match;

    /* Insert new strings in the hash table only if the match length is not */
    /* greater than this length. This saves time but degrades compression. */
    /* max_insert_length is used only for compression levels <= 3. */
#   define max_insert_length  max_lazy_match

    int level;    /* compression level (1..9) */
    int strategy; /* favor or force Huffman coding*/

    /* deflateParams for another encoder waits for the end of the block */
    int pendingLevel;
    int pendingStrategy;
    int paramsPending;  /* pendingLevel and pendingStrategy are valid */

    /* Use a faster search when the previous match is longer than this */
    uInt good_match;

    int nice_match; /* Stop searching when current match exceeds this */

    /* used by trees.c: */
    /* These point into ZdTrees. lockWork sets dyn_ltree for each operation; */
    /* _tr_init and _tr_flush_block set the other pointers from it. */
    struct ct_data_s *dyn_ltree;  /* literal and length tree */
    struct ct_data_s *dyn_dtree;  /* distance tree */
    struct ct_data_s *bl_tree;    /* Huffman tree for bit lengths */

    struct tree_desc_s l_desc;               /* desc. for literal tree */
    struct tree_desc_s d_desc;               /* desc. for distance tree */
    struct tree_desc_s bl_desc;              /* desc. for bit length tree */

    /* number of codes at each bit length for an optimal tree */
    ush *bl_count;

    /* The sons of heap[n] are heap[2*n] and heap[2*n+1]. heap[0] is not */
    /* used. The same heap array is used to build all trees. */
    int *heap;                  /* heap used to build the Huffman trees */
    int heap_len;               /* number of elements in the heap */
    int heap_max;               /* element of largest frequency */

    /* Depth of each subtree used as tie breaker for trees of equal */
    /* frequency */
    uch *depth;

    /* sym_buf has LIT_BUFS bytes per symbol slot in the pending block */
#   define LIT_BUFS 4
    uchf *sym_buf;        /* buffer for distances and literals/lengths */

    /* Size of match buffer for literals/lengths. There are 4 reasons for */
    /* limiting lit_bufsize to 64K: */
    /* - frequencies can be kept in 16 bit counters */
    /* - if compression is not successful for the first block, all input */
    /*   data is still in the window so we can still emit a stored block */
    /*   even when input comes from standard input. (This can also be done */
    /*   for all blocks if lit_bufsize is not greater than 32K.) */
    /* - if compression is not successful for a file smaller than 64K, we */
    /*   can even emit a stored file instead of a stored block (saving 5 */
    /*   bytes). This is applicable only for zip (not gzip or zlib). */
    /* - creating new Huffman trees less frequently may not provide fast */
    /*   adaptation to changes in the input data statistics. (Take for */
    /*   example a binary file with poorly compressible code followed by */
    /*   a highly compressible string table.) Smaller buffer sizes give */
    /*   fast adaptation but have of course the overhead of transmitting */
    /*   trees more frequently. */
    /* - I can't count above 4 */
    uInt  lit_bufsize;

    uInt sym_next;      /* running index in symbol buffer */
    uInt sym_end;       /* symbol table full when sym_next reaches this */

    ulg opt_len;        /* bit length of current block with optimal trees */
    ulg static_len;     /* bit length of current block with static trees */
    uInt insert;        /* bytes at end of window left to insert */

    /* Output buffer. bits are inserted starting at the bottom (least */
    /* significant bits). */
    ush bi_buf;

    /* Number of valid bits in bi_buf. All bits above the last valid bit are */
    /* always zero. */
    int bi_valid;

    /* High water mark offset in window for initialized bytes -- bytes above */
    /* this are set to zero in order to avoid memory check warnings when */
    /* longest match routines access bytes past the input. This is then */
    /* updated to the new high water mark. */
    uInt high_water;
} FAR deflate_state;

/* Output a byte on the stream. */
/* IN assertion: there is enough room in pending_buf. */
#define put_byte(s, c) {s->pending_buf[s->pending++] = (Bytef)(c);}

/* Minimum amount of lookahead, except at the end of the input file. See */
/* deflate.c for comments about the MIN_MATCH+1. */
#define MIN_LOOKAHEAD (MAX_MATCH+MIN_MATCH+1)

/* In order to simplify the code, particularly on 16 bit machines, match */
/* distances are limited to MAX_DIST instead of WSIZE. */
#define MAX_DIST(s)  ((unsigned)((s)->w_size-MIN_LOOKAHEAD))

/* Number of bytes after end of data in window to initialize in order to */
/* avoid memory checker errors from longest match routines */
#define WIN_INIT MAX_MATCH

/* in trees.c (TREES resource) */
void ZLIB_INTERNAL _tr_init(deflate_state *s);
void ZLIB_INTERNAL _tr_flush_block(deflate_state *s, charf *buf,
                                   ulg stored_len, int last);
void ZLIB_INTERNAL _tr_flush_bits(deflate_state *s);
void ZLIB_INTERNAL _tr_align(deflate_state *s);
void ZLIB_INTERNAL _tr_stored_block(deflate_state *s, charf *buf,
                                    ulg stored_len, int last);


/* Inline versions of _tr_tally for speed: */
/* Length and distance frequencies are counted in _tr_flush_block. */
# define _tr_tally_lit(s, c, flush) \
  { uch cc = (c); \
    uchf *sp = s->sym_buf + s->sym_next; \
    sp[0] = 0; \
    sp[1] = 0; \
    sp[2] = cc; \
    s->sym_next += 3; \
    s->dyn_ltree[cc].Freq++; \
    flush = (s->sym_next == s->sym_end); \
   }
# define _tr_tally_dist(s, distance, length, flush) \
  { uch len = (uch)(length); \
    ush dist = (ush)(distance); \
    uchf *sp = s->sym_buf + s->sym_next; \
    sp[0] = (uch)dist; \
    sp[1] = (uch)(dist >> 8); \
    sp[2] = len; \
    s->sym_next += 3; \
    flush = (s->sym_next == s->sym_end); \
  }

/* Result of a deflate strategy */
typedef enum { need_more, block_done, finish_started, finish_done } block_state;

/* Tail of hash chains */
#define NIL 0

/* Update a hash value with the given input byte */
#define UPDATE_HASH(s,h,c) (h = (((h) << s->hash_shift) ^ (c)) & s->hash_mask)

/* Set the hash table to NIL, if the stream has one */
#define CLEAR_HASH(s) do { \
    if ((s)->head != Z_NULL) { \
        (s)->head[(s)->hash_size - 1] = NIL; \
        zmemzero((s)->head, (unsigned)((s)->hash_size - 1)*sizeof(*(s)->head)); \
    } \
} while (0)

/* Window and hash maintenance (DEFMATCH.c) */
void zdSlideHash(deflate_state *s);
void zdFillWindow(deflate_state *s);
unsigned zdReadBuf(z_streamp strm, Bytef *buf, unsigned size);
void zdInsertRun(deflate_state *s, uInt str, uInt count);

/* Output of pending bytes and blocks (DEFLATE.c) */
void zdFlushPending(z_streamp strm);
void zdFlushBlock(deflate_state *s, int last);

/* Deflate strategies: LZ77 levels (DEFMATCH.c), stored and Huffman-only */
/* (DEFSTORE.c) */
block_state zdEncodeLz(deflate_state *s, int flush);
block_state zdEncodeSimple(deflate_state *s, int flush);

#endif /* DEFLATE_H */
