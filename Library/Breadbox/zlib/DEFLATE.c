/* Altered for PC/GEOS, based on zlib 1.4. The public GEOS ABI is the */
/* same; movable work buffers and resource-local hot paths. */
/* deflate.c -- compress data using the deflation algorithm
 * Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* ALGORITHM */
/* The "deflation" process depends on being able to identify portions of */
/* the input text which are identical to earlier input (within a sliding */
/* window trailing behind the input currently being processed). */
/* The most straightforward technique turns out to be the fastest for most */
/* input files: try all possible matches and select the longest. The key */
/* feature of this algorithm is that insertions into the string dictionary */
/* are very simple and thus fast, and deletions are avoided completely. */
/* Insertions are performed at each input character, whereas string matches */
/* are performed only when the previous match ends. So it is preferable to */
/* spend more time in matches to allow very fast string insertions and */
/* avoid deletions. The matching algorithm for small strings is inspired */
/* from that of Rabin & Karp. A brute force approach is used to find longer */
/* strings when a small match has been found. A similar algorithm is used */
/* in comic (by Jan-Mark Wams) and freeze (by Leonid Broukhis). */
/* A previous version of this file used a more sophisticated algorithm (by */
/* Fiala and Greene) which is guaranteed to run in linear amortized time, */
/* but has a larger average cost, uses more memory and is patented. However */
/* the F&G algorithm may be faster for some highly redundant files if the */
/* parameter max_chain_length (described below) is too large. */

/* ACKNOWLEDGEMENTS */
/* The idea of lazy evaluation of matches is due to Jan-Mark Wams, and I */
/* found it in 'freeze' written by Leonid Broukhis. */
/* Thanks to many people for bug reports and testing. */

/* REFERENCES */
/* Deutsch, L.P.,"DEFLATE Compressed Data Format Specification". */
/* Available at https://datatracker.ietf.org/doc/html/rfc1951 */
/* A description of the Rabin and Karp algorithm is given in the book */
/* "Algorithms" by R. Sedgewick, Addison-Wesley, p252. */
/* Fiala,E.R., and Greene,D.H. */
/* Data Compression with Finite Windows, Comm.ACM, 32,4 (1989) 490-595 */

/* @(#) $Id$ */

#include "deflate.h"
#include <ec.h>

/* Under GEOS this text is in the usernotes of zlib.gp, not in the code */
#ifndef __GEOS__
const char deflate_copyright[] =
   " deflate 1.4 Copyright 1995-2026 Jean-loup Gailly and Mark Adler ";
/*
  If you use the zlib library in a product, an acknowledgment is welcome
  in the documentation of your product. If for some reason you cannot
  include such an acknowledgment, I would appreciate that you keep this
  copyright string in the executable of your product.
 */
#endif

/* Local data */

/* Values for max_lazy_match, good_match and max_chain_length, depending on */
/* the desired pack level (0..9). The values given below have been tuned to */
/* exclude worst case performance for pathological files. Better values may */
/* be found for specific files. */
typedef struct config_s {
   ush good_length; /* reduce lazy search above this match length */
   ush max_lazy;    /* do not perform lazy search above this match length */
   ush nice_length; /* quit search above this match length */
   ush max_chain;
} config;

static const config configuration_table[10] = {
/*      good lazy nice chain */
/* 0 */ {0,    0,  0,    0},  /* store only */
/* 1 */ {4,    4,  8,    4}, /* max speed, no lazy matches */
/* 2 */ {4,    5, 16,    8},
/* 3 */ {4,    6, 32,   32},

/* 4 */ {4,    4, 16,   16},  /* lazy matches */
/* 5 */ {8,   16, 32,   32},
/* 6 */ {8,   16, 128, 128},
/* 7 */ {8,   32, 128, 256},
/* 8 */ {32, 128, 258, 1024},
/* 9 */ {32, 258, 258, 4096}}; /* max compression */

/* Note: the deflate() code requires max_lazy >= MIN_MATCH and */
/* max_chain >= 4. For deflate_fast() (levels <= 3) good is ignored and */
/* lazy has a different meaning. */

/* rank Z_BLOCK between Z_NO_FLUSH and Z_PARTIAL_FLUSH */
#define RANK(f) (((f) * 2) - ((f) > 4 ? 9 : 0))

/* Flush as much pending output as possible. All deflate() output, except */
/* for some deflate_stored() output, goes through this function so some */
/* applications may wish to modify it to avoid allocating a large */
/* strm->next_out buffer and copying into it. (See also zdReadBuf()). */
/* The stream management and the block encoders share it. */
void zdFlushPending(z_streamp strm) {
    unsigned len;
    deflate_state *s = ZD_STATE(strm);

    /* Fewer than 8 bits give no output byte: skip the call to TREES */
    if (s->bi_valid >= 8)
        _tr_flush_bits(s);
    len = s->pending > strm->avail_out ? strm->avail_out :
                                         (unsigned)s->pending;
    if (len == 0) return;

    zmemcpy(strm->next_out, s->pending_out, len);
    strm->next_out  += len;
    s->pending_out  += len;
    strm->total_out += len;
    strm->avail_out -= len;
    s->pending      -= len;
    if (s->pending == 0) {
        s->pending_out = s->pending_buf;
    }
}

/* Flush the current block and the pending output. Call it only at a */
/* block boundary, with all work buffers locked. */
void zdFlushBlock(deflate_state *s, int last) {
    _tr_flush_block(s, (s->block_start >= 0L ?
                   (charf *)&s->window[(unsigned)s->block_start] :
                   (charf *)Z_NULL),
                (ulg)((long)s->strstart - s->block_start), last);
    s->block_start = s->strstart;
    zdFlushPending(s->strm);
    Tracev((stderr,"[FLUSH]"));
}

/* Initialize a stream for deflate with the default parameters */
int ZEXPORT deflateInit_(z_streamp strm, int level, const char *version,
                         int stream_size) {
    return deflateInit2_(strm, level, Z_DEFLATED, MAX_WBITS, DEF_MEM_LEVEL,
                         Z_DEFAULT_STRATEGY, version, stream_size);
}

/* Initialize a stream for deflate. A negative windowBits means a raw */
/* stream without zlib header and trailer. */
int ZEXPORT deflateInit2_(z_streamp strm, int level, int method,
                          int windowBits, int memLevel, int strategy,
                          const char *version, int stream_size) {
    deflate_state *s;
    int wrap = 1;
    int result;
    uInt headerBits;
    ZMemory owner;

    if (version == Z_NULL || version[0] != ZLIB_VERSION[0] ||
        stream_size != sizeof(z_stream)) {
        return Z_VERSION_ERROR;
    }
    if (strm == Z_NULL) return Z_STREAM_ERROR;

    strm->msg = Z_NULL;
    if (level == Z_DEFAULT_COMPRESSION) level = 6;

    if (windowBits < 0) { /* suppress zlib wrapper */
        wrap = 0;
        if (windowBits < -15)
            return Z_STREAM_ERROR;
        windowBits = -windowBits;
    }
    if (memLevel < 1 || memLevel > MAX_MEM_LEVEL || method != Z_DEFLATED ||
        windowBits < 8 || windowBits > MAX_WBITS || level < 0 || level > 9 ||
        strategy < 0 || strategy > Z_HUFFMAN_ONLY) {
        return Z_STREAM_ERROR;
    }
    /* Internal 9-bit window provides lookahead. MAX_DIST is only 250, hence */
    /* a requested 8-bit history is still respected, including raw. */
    /* headerBits keeps the requested value for the zlib header. */
    headerBits = (uInt)windowBits;
    if (windowBits == 8) windowBits = 9;

    /* Allocate the state */
    zMemInit(&owner, strm);
    s = (deflate_state *)zMemAllocState(&owner, sizeof(deflate_state));
    if (s == Z_NULL) return Z_MEM_ERROR;
    s->memory = owner;
    s->memLevel = memLevel;
    s->headerBits = headerBits;
    strm->state = (struct internal_state FAR *)s;
    s->strm = strm;
    s->status = INIT_STATE;     /* to pass state test in deflateReset() */

    s->wrap = wrap;
    s->w_bits = (uInt)windowBits;
    s->w_size = 1 << s->w_bits;
    s->w_mask = s->w_size - 1;

    /* hash_bits = memLevel + 7; it is not stored. */
    s->hash_size = 1 << (memLevel + 7);
    s->hash_mask = s->hash_size - 1;
    s->hash_shift =  ((memLevel + 7 + MIN_MATCH-1) / MIN_MATCH);

    s->high_water = 0;      /* nothing written to s->window yet */

    s->lit_bufsize = 1 << (memLevel + 6); /* 4K elements with memLevel 6 */

    /* We overlay pending_buf and sym_buf. This works since the average size */
    /* for length/distance pairs over any compressed block is assured to be */
    /* 31 bits or less. */

    /* Analysis: The longest fixed codes are a length code of 8 bits plus 5 */
    /* extra bits, for lengths 131 to 257. The longest fixed distance codes */
    /* are 5 bits plus 13 extra bits, for distances 16385 to 32768. The */
    /* longest possible fixed-codes length/distance pair is then 31 bits */
    /* total. */

    /* sym_buf starts one-fourth of the way into pending_buf. So there are */
    /* three bytes in sym_buf for every four bytes in pending_buf. Each */
    /* symbol in sym_buf is three bytes -- two for the distance and one for */
    /* the literal/length. As each symbol is consumed, the pointer to the */
    /* next sym_buf value to read moves forward three bytes. From that */
    /* symbol, up to 31 bits are written to pending_buf. The closest the */
    /* written pending_buf bits gets to the next sym_buf symbol to read is */
    /* just before the last code is written. At that time, 31*(n - 2) bits */
    /* have been written, just after 24*(n - 2) bits have been consumed from */
    /* sym_buf. sym_buf starts at 8*n bits into pending_buf. (Note that the */
    /* symbol buffer fills when n - 1 symbols are written.) The closest the */
    /* writing gets to what is unread is then n + 14 bits. Here n is */
    /* lit_bufsize, which is 4096 with the default memLevel 6, and can */
    /* range from 128 to 8192 in PC/GEOS (memLevel 1..7). */

    /* Therefore, at a minimum, there are 142 bits of space between what is */
    /* written and what is read in the overlain buffers, so the symbols */
    /* cannot be overwritten by the compressed data. That space is actually */
    /* 139 bits, due to the three-bit fixed-code block header. */

    /* That covers the case where either Z_FIXED is specified, forcing fixed */
    /* codes, or when the use of fixed codes is chosen, because that choice */
    /* results in a smaller compressed block than dynamic codes. That latter */
    /* condition then assures that the above analysis also covers all */
    /* dynamic blocks. A dynamic-code block will only be chosen to be */
    /* emitted if it has fewer bits than a fixed-code block would for the */
    /* same set of symbols. Therefore its average symbol length is assured */
    /* to be less than 31. So the compressed data for a dynamic block also */
    /* cannot overwrite the symbols from which it is being constructed. */

    /* Allocate the work blocks. Level 0 and Huffman-only need no hash */
    /* arrays. The Huffman trees follow the pending bytes. The blocks are */
    /* not zero-filled: deflateReset clears head with lm_init. */
    result = zMemAllocDeflateWork(&s->memory, s->blocks, windowBits, memLevel,
                                  ZD_TREE_BYTES,
                                  level != 0 && strategy != Z_HUFFMAN_ONLY);
    if (result != Z_OK) {
        strm->state = Z_NULL;
        zMemFreeState(&owner, s);
        strm->msg = (char *)ERR_MSG(result);
        return result;
    }
    s->sym_end = (s->lit_bufsize - 1) * 3;
    /* We avoid equality with lit_bufsize*3 because of wraparound at 64K on */
    /* 16 bit machines and because stored blocks are restricted to 64K-1 */
    /* bytes. */

    s->level = level;
    s->strategy = strategy;

    result = deflateReset(strm);
    if (result != Z_OK) {
        deflateEnd(strm);
        strm->msg = (char *)ERR_MSG(result);
    }
    return result;
}

/* Check for a valid deflate stream state and bind it to strm. Return 0 */
/* if ok, 1 if not. */
static int deflateStateCheck(z_streamp strm) {
    deflate_state *s;
    if (strm == Z_NULL ||
        strm->zalloc == (alloc_func)0 || strm->zfree == (free_func)0)
        return 1;
    s = ZD_STATE(strm);
    if (s == Z_NULL || (s->status != INIT_STATE &&
                        s->status != BUSY_STATE &&
                        s->status != FINISH_STATE))
        return 1;
    /* An application can move the z_stream between calls (for example in */
    /* an LMem chunk). Use the current address, as zlib 1.1.x did. */
    s->strm = strm;
    return 0;
}

/* Lock masks of the work blocks. Each API operation locks the pending */
/* block first. The LZ77 coder blocks are locked only if the operation */
/* reads or writes them: a call that only outputs pending bytes leaves */
/* up to 80 KB unlocked, movable and swapped out. */
#define ZD_LOCK_PENDING ZMEM_MASK(ZMEM_PENDING)
#define ZD_LOCK_CODER (ZMEM_MASK(ZMEM_WINDOW) | ZMEM_MASK(ZMEM_PREV) | \
                       ZMEM_MASK(ZMEM_HEAD))

/* Lock the blocks in mask that are not locked yet, with one call, and set */
/* the pointers. An unlocked native block has a NULL pointer; a callback */
/* block has a stable pointer. Thus test the block size, not head != NULL, */
/* to find out if the hash arrays exist. Give the pending block only at the */
/* start of an API operation: it sets pending_out from pendingOffset, the */
/* only interior pointer that survives an operation. */
static int lockWork(deflate_state *s, word mask) {
    if (zMemLockBlocks(s->blocks, mask) != Z_OK) {
        /* Nothing was locked before the first lock of an operation. A */
        /* later lock leaves the blocks to unlockWork of the operation. */
        if (mask & ZD_LOCK_PENDING)
            zMemUnlockBlocks(s->blocks, ZMEM_DEFLATE_BLOCKS);
        return Z_MEM_ERROR;
    }
    s->window = (Bytef *)s->blocks[ZMEM_WINDOW].pointer;
    s->prev = (Posf *)s->blocks[ZMEM_PREV].pointer;
    s->head = (Posf *)s->blocks[ZMEM_HEAD].pointer;
    if (mask & ZD_LOCK_PENDING) {
        s->pending_buf = (Bytef *)s->blocks[ZMEM_PENDING].pointer;
        s->pending_out = s->pending_buf + s->pendingOffset;
        s->sym_buf = s->pending_buf + s->lit_bufsize;
        /* ZdTrees follows the 4 * lit_bufsize pending bytes. Only the */
        /* literal tree is set here; _tr_init and _tr_flush_block set the */
        /* others. */
EC( EC_ERROR_IF(s->blocks[ZMEM_PENDING].size != 4 * s->lit_bufsize + ZD_TREE_BYTES, -1);)
        s->dyn_ltree = ((ZdTrees *)(s->pending_buf + 4 * s->lit_bufsize))->dyn_ltree;
    }
EC( EC_ERROR_IF(!s->blocks[ZMEM_PENDING].locked, -1);)
    return Z_OK;
}

/* Save the pending output offset, clear the pointers and unlock the work */
/* blocks */
static void unlockWork(deflate_state *s) {
EC( EC_ERROR_IF(!s->blocks[ZMEM_PENDING].locked, -1);)
    s->pendingOffset = (word)(s->pending_out - s->pending_buf);
    s->window = Z_NULL;
    s->prev = s->head = Z_NULL;
    s->pending_buf = s->pending_out = s->sym_buf = Z_NULL;
    zMemUnlockBlocks(s->blocks, ZMEM_DEFLATE_BLOCKS);
}

/* Set the preset dictionary. The work blocks are locked. */
static int setDictionaryLocked(z_streamp strm, const Bytef *dictionary,
                                 uInt  dictLength) {
    deflate_state *s;
    uInt str, n;
    int wrap;
    unsigned avail;
    uLong total;
    Bytef *next;

    if (deflateStateCheck(strm) || dictionary == Z_NULL)
        return Z_STREAM_ERROR;
    s = ZD_STATE(strm);
    wrap = s->wrap;
    if (wrap == 2 || (wrap == 1 && s->status != INIT_STATE) || s->lookahead ||
        (wrap == 0 && (long)s->strstart != s->block_start))
        return Z_STREAM_ERROR;

    /* when using zlib wrappers, compute Adler-32 for provided dictionary */
    if (wrap == 1)
        strm->adler = adler32(strm->adler, dictionary, dictLength);
    s->wrap = 0;                    /* avoid computing Adler-32 in zdReadBuf */

    /* if dictionary would fill window, just replace the history */
    if (dictLength >= s->w_size) {
        if (wrap == 0) {            /* already empty otherwise */
            CLEAR_HASH(s);
            s->strstart = 0;
            s->block_start = 0L;
            s->insert = 0;
        }
        dictionary += dictLength - s->w_size;  /* use the tail */
        dictLength = s->w_size;
    }

    /* insert dictionary into window and hash */
    avail = strm->avail_in;
    total = strm->total_in;
    next = strm->next_in;
    strm->avail_in = dictLength;
    strm->next_in = (Bytef *)dictionary;
    zdFillWindow(s);
    while (s->lookahead >= MIN_MATCH) {
        str = s->strstart;
        n = s->lookahead - (MIN_MATCH-1);
        if (s->head != Z_NULL) zdInsertRun(s, str, n);
        s->strstart = str + n;
        s->lookahead = MIN_MATCH-1;
        zdFillWindow(s);
    }
    s->strstart += s->lookahead;
    s->block_start = (long)s->strstart;
    s->insert = s->lookahead;
    s->lookahead = 0;
    s->match_length = s->prev_length = MIN_MATCH-1;
    s->match_available = 0;
    strm->next_in = next;
    strm->avail_in = avail;
    strm->total_in = total; /* the dictionary is not payload */
    s->wrap = wrap;
    return Z_OK;
}

/* Set the preset dictionary before the first deflate() call */
int ZEXPORT deflateSetDictionary(z_streamp strm, const Bytef *dictionary,
                                uInt dictLength) {
    deflate_state *s;
    int ret;
    if (deflateStateCheck(strm) || dictionary == Z_NULL) return Z_STREAM_ERROR;
    s = ZD_STATE(strm);
    /* The dictionary goes into the window and the hash chains */
    ret = lockWork(s, ZD_LOCK_PENDING | ZD_LOCK_CODER);
    if (ret != Z_OK) return ret;
    ret = setDictionaryLocked(strm, dictionary, dictLength);
    unlockWork(s);
    return ret;
}

/* Initialize the "longest match" routines for a new zlib stream */
static void setConfiguration(deflate_state *s) {
    const config *c = &configuration_table[s->level];
    s->max_lazy_match   = c->max_lazy;
    s->good_match       = c->good_length;
    s->nice_match       = c->nice_length;
    s->max_chain_length = c->max_chain;
}

/* Clear the hash table and set the match state to the start of a stream */
static void lm_init(deflate_state *s) {
    CLEAR_HASH(s);

    /* Set the default configuration parameters: */
    setConfiguration(s);

    s->strstart = 0;
    s->block_start = 0L;
    s->lookahead = 0;
    s->insert = 0;
    s->match_length = s->prev_length = MIN_MATCH-1;
    s->match_available = 0;
    s->ins_h = 0;
}

/* Forward declaration: deflateReset makes a waiting change */
static int setParams(deflate_state *s, int level, int strategy);

/* Start a new stream with the same parameters and keep the work blocks */
int ZEXPORT deflateReset(z_streamp strm) {
    deflate_state *s;
    int ret;
    if (deflateStateCheck(strm)) return Z_STREAM_ERROR;
    s = ZD_STATE(strm);
    /* _tr_init needs the trees in the pending block, lm_init clears head */
    ret = lockWork(s, ZD_LOCK_PENDING | ZMEM_MASK(ZMEM_HEAD));
    if (ret != Z_OK) return ret;
    if (s->paramsPending) {
        /* As zlib 1.1.x: a deflateParams change also holds after a reset. */
        /* If there is no memory for the hash arrays, the stream stays as it is. */
        ret = setParams(s, s->pendingLevel, s->pendingStrategy);
        if (ret != Z_OK) {
            unlockWork(s);
            return ret;
        }
    }
    strm->total_in = strm->total_out = 0;
    strm->msg = Z_NULL;
    strm->data_type = Z_UNKNOWN;
    strm->adler = 1UL; /* adler32(0L, Z_NULL, 0) without a call */
    s->pending = 0;
    s->pending_out = s->pending_buf;
    if (s->wrap < 0) s->wrap = -s->wrap;
    /* A raw stream also stays in INIT_STATE until the first deflate call. */
    /* Thus deflateEnd of an unused raw stream gives Z_OK, and */
    /* deflateSetDictionary works on a raw stream. */
    s->status = INIT_STATE;
    s->last_flush = -2;
    _tr_init(s);
    lm_init(s);
    unlockWork(s);
    return Z_OK;
}

/* Forward declaration: deflateParams flushes through it */
static int deflateLocked(z_streamp strm, int flush);

/* Allocate the hash arrays when the stream changes to an LZ77 level. */
/* A stream in level 0 or Huffman-only needs no LZ77 hash arrays. A mode */
/* change that needs them allocates both or neither. History is still in the */
/* window; fill_window will rebuild the hash from its most recent bytes. */
static int enableHashes(deflate_state *s) {
    int ret;
    /* Only head must be zero: a prev entry is used only after its insert */
    ret = zMemAllocBlock(&s->memory, &s->blocks[ZMEM_PREV], s->w_size,
                         sizeof(Pos), FALSE);
    if (ret != Z_OK) return ret;
    ret = zMemAllocBlock(&s->memory, &s->blocks[ZMEM_HEAD], s->hash_size,
                         sizeof(Pos), TRUE);
    if (ret != Z_OK) goto fail;
    s->prev = (Posf *)zMemLockBlock(&s->blocks[ZMEM_PREV]);
    if (s->prev == Z_NULL) goto fail;
    s->head = (Posf *)zMemLockBlock(&s->blocks[ZMEM_HEAD]);
    if (s->head == Z_NULL) goto fail;
    s->insert = s->strstart < s->w_size ? s->strstart : s->w_size;
    return Z_OK;
fail:
    zMemFreeBlock(&s->memory, &s->blocks[ZMEM_HEAD]);
    zMemFreeBlock(&s->memory, &s->blocks[ZMEM_PREV]);
    s->head = s->prev = Z_NULL;
    return Z_MEM_ERROR;
}

/* Free the hash arrays when the stream changes to level 0 or Huffman-only */
static void disableHashes(deflate_state *s) {
    zMemFreeBlock(&s->memory, &s->blocks[ZMEM_HEAD]);
    zMemFreeBlock(&s->memory, &s->blocks[ZMEM_PREV]);
    s->head = s->prev = Z_NULL;
}

/* Encoder of a level and a strategy: stored, fast, slow or Huffman-only */
static int encoderOf(int level, int strategy) {
    if (level == 0) return 0;
    if (strategy == Z_HUFFMAN_ONLY) return 3;
    return level <= 3 ? 1 : 2;
}

/* Return TRUE if all input in the window is in complete blocks */
static Boolean blockDone(deflate_state *s) {
    return !((s->strstart - s->block_start) + s->lookahead);
}

/* Set level and strategy, and allocate or free the hash arrays for them. */
/* The block of the old encoder is complete. On an error a waiting change */
/* stays: a later deflate call tries it again. */
static int setParams(deflate_state *s, int level, int strategy) {
    Boolean hashes;
    int ret;

    /* Test the block size: head is NULL also if the block is not locked */
    hashes = (level != 0 && strategy != Z_HUFFMAN_ONLY);
    if (hashes && s->blocks[ZMEM_HEAD].size == 0) {
        ret = enableHashes(s);
        if (ret != Z_OK) return ret;
    } else if (!hashes && s->blocks[ZMEM_HEAD].size != 0) {
        disableHashes(s);
    }
    if (s->level != level) {
        s->level = level;
        setConfiguration(s);
    }
    s->strategy = strategy;
    s->paramsPending = 0;
    return Z_OK;
}

/* Change level and strategy. The pending block is locked; the flush locks */
/* the coder blocks if it needs them. Only a change of the encoder first */
/* flushes the current block, as in zlib 1.1.x. */
static int paramsLocked(z_streamp strm, int level, int strategy) {
    int ret;
    deflate_state *s;

    if (deflateStateCheck(strm)) return Z_STREAM_ERROR;
    s = ZD_STATE(strm);

    if (level == Z_DEFAULT_COMPRESSION) level = 6;
    if (level < 0 || level > 9 || strategy < 0 || strategy > Z_HUFFMAN_ONLY) {
        return Z_STREAM_ERROR;
    }
    /* A new call replaces a change that still waits */
    s->paramsPending = 0;
    if (encoderOf(s->level, s->strategy) != encoderOf(level, strategy) &&
        s->last_flush != -2) {
        /* Flush the last buffer: */
        ret = deflateLocked(strm, Z_BLOCK);
        if (ret != Z_OK && ret != Z_BUF_ERROR)
            return ret;
        if (strm->avail_in != 0 || !blockDone(s)) {
            /* The output is full. As zlib 1.1.x, do not fail: the next */
            /* deflate call completes the block and then makes the change. */
            s->pendingLevel = level;
            s->pendingStrategy = strategy;
            s->paramsPending = 1;
            return ret;
        }
        /* Nothing to flush is not an error */
        if (ret == Z_BUF_ERROR) strm->msg = Z_NULL;
    }
    return setParams(s, level, strategy);
}

/* Change the compression level and strategy of a stream */
int ZEXPORT deflateParams(z_streamp strm, int level, int strategy) {
    deflate_state *s;
    int ret;
    if (deflateStateCheck(strm)) return Z_STREAM_ERROR;
    s = ZD_STATE(strm);
    ret = lockWork(s, ZD_LOCK_PENDING);
    if (ret != Z_OK) return ret;
    ret = paramsLocked(strm, level, strategy);
    unlockWork(s);
    return ret;
}

/* Put a 16-bit value MSB first into the pending buffer */
static void putShortMSB(deflate_state *s, uInt b) {
    put_byte(s, (Byte)(b >> 8));
    put_byte(s, (Byte)(b & 0xff));
}

/* Compress as much data as possible, with the work blocks locked. Write */
/* the zlib header first and the trailer after Z_FINISH. */
static int deflateLocked(z_streamp strm, int flush) {
    int old_flush; /* value of flush param for previous deflate call */
    deflate_state *s;

    if (deflateStateCheck(strm) || flush > Z_BLOCK || flush < 0) {
        return Z_STREAM_ERROR;
    }
    s = ZD_STATE(strm);

    if (strm->next_out == Z_NULL ||
        (strm->avail_in != 0 && strm->next_in == Z_NULL) ||
        (s->status == FINISH_STATE && flush != Z_FINISH)) {
        ERR_RETURN(strm, Z_STREAM_ERROR);
    }
    if (strm->avail_out == 0) ERR_RETURN(strm, Z_BUF_ERROR);

    old_flush = s->last_flush;
    s->last_flush = flush;

    /* Flush as much pending output as possible */
    if (s->pending != 0) {
        zdFlushPending(strm);
        if (strm->avail_out == 0) {
            /* Since avail_out is 0, deflate will be called again with more */
            /* output space, but possibly with both pending and avail_in */
            /* equal to zero. There won't be anything to do, but this is not */
            /* an error situation so make sure we return OK instead of */
            /* BUF_ERROR at next call of deflate: */
            s->last_flush = -1;
            return Z_OK;
        }

    /* Make sure there is something to do and avoid duplicate consecutive */
    /* flushes. For repeated and useless calls with Z_FINISH, we keep */
    /* returning Z_STREAM_END instead of Z_BUF_ERROR. */
    } else if (strm->avail_in == 0 && RANK(flush) <= RANK(old_flush) &&
               flush != Z_FINISH) {
        ERR_RETURN(strm, Z_BUF_ERROR);
    }

    /* User must not provide more input after the first FINISH: */
    if (s->status == FINISH_STATE && strm->avail_in != 0) {
        ERR_RETURN(strm, Z_BUF_ERROR);
    }

    /* Write the header */
    if (s->status == INIT_STATE && s->wrap == 0)
        s->status = BUSY_STATE;
    if (s->status == INIT_STATE) {
        /* zlib header */
        uInt header = (uInt)((Z_DEFLATED + ((s->headerBits - 8U) << 4)) << 8);
        uInt level_flags;

        if (s->strategy >= Z_HUFFMAN_ONLY || s->level < 2)
            level_flags = 0;
        else if (s->level < 6)
            level_flags = 1;
        else if (s->level == 6)
            level_flags = 2;
        else
            level_flags = 3;
        header |= (level_flags << 6);
        if (s->strstart != 0) header |= PRESET_DICT;
        header += 31 - (header % 31);

        putShortMSB(s, header);

        /* Save the adler32 of the preset dictionary: */
        if (s->strstart != 0) {
            putShortMSB(s, (uInt)(strm->adler >> 16));
            putShortMSB(s, (uInt)(strm->adler & 0xffff));
        }
        strm->adler = 1UL; /* adler32(0L, Z_NULL, 0) without a call */
        s->status = BUSY_STATE;

        /* Compression must start with an empty pending buffer */
        zdFlushPending(strm);
        if (s->pending != 0) {
            s->last_flush = -1;
            return Z_OK;
        }
    }

    /* Start a new block or continue the current one. */
    if (strm->avail_in != 0 || s->lookahead != 0 ||
        (flush != Z_NO_FLUSH && s->status != FINISH_STATE)) {
        block_state bstate;

        /* Only the coder needs the window and the hash arrays. Until here */
        /* the call can output pending bytes with only the pending block */
        /* locked. On an error the pending output can already be gone: do */
        /* not return Z_BUF_ERROR for the same flush in the next call. */
        if (lockWork(s, ZD_LOCK_CODER) != Z_OK) {
            s->last_flush = -1;
            return Z_MEM_ERROR;
        }
        bstate = (s->level == 0 || s->strategy == Z_HUFFMAN_ONLY) ?
                 zdEncodeSimple(s, flush) : zdEncodeLz(s, flush);

        if (bstate == finish_started || bstate == finish_done) {
            s->status = FINISH_STATE;
        }
        if (bstate == need_more || bstate == finish_started) {
            if (strm->avail_out == 0) {
                s->last_flush = -1; /* avoid BUF_ERROR next call, see above */
            }
            return Z_OK;
            /* If flush != Z_NO_FLUSH && avail_out == 0, the next call of */
            /* deflate should use the same flush parameter to make sure that */
            /* the flush is complete. So we don't have to output an empty */
            /* block here, this will be done at next call. This also ensures */
            /* that for a very small output buffer, we emit at most one */
            /* empty block. */
        }
        if (bstate == block_done) {
            if (flush == Z_PARTIAL_FLUSH) {
                _tr_align(s);
            } else if (flush != Z_BLOCK) { /* FULL_FLUSH or SYNC_FLUSH */
                _tr_stored_block(s, (char*)0, 0L, 0);
                /* For a full flush, this empty block will be recognized as */
                /* a special marker by inflate_sync(). */
                if (flush == Z_FULL_FLUSH) {
                    CLEAR_HASH(s);             /* forget history */
                    if (s->lookahead == 0) {
                        s->strstart = 0;
                        s->block_start = 0L;
                        s->insert = 0;
                    }
                }
            }
            zdFlushPending(strm);
            if (strm->avail_out == 0) {
              s->last_flush = -1; /* avoid BUF_ERROR at next call, see above */
              return Z_OK;
            }
        }
    }

    if (flush != Z_FINISH) return Z_OK;
    if (s->wrap <= 0) return Z_STREAM_END;

    /* Write the trailer */
    {
        putShortMSB(s, (uInt)(strm->adler >> 16));
        putShortMSB(s, (uInt)(strm->adler & 0xffff));
    }
    zdFlushPending(strm);
    /* If avail_out is zero, the application will call deflate again to */
    /* flush the rest. */
    if (s->wrap > 0) s->wrap = -s->wrap; /* write the trailer only once! */
    return s->pending != 0 ? Z_OK : Z_STREAM_END;
}

/* Compress data from next_in to next_out */
int ZEXPORT deflate(z_streamp strm, int flush) {
    deflate_state *s;
    int ret;
    uInt avail;
    if (deflateStateCheck(strm) || flush < 0 || flush > Z_FINISH)
        return Z_STREAM_ERROR;
    s = ZD_STATE(strm);
    /* deflateLocked locks the coder blocks only if it needs them */
    ret = lockWork(s, ZD_LOCK_PENDING);
    if (ret != Z_OK) return ret;
    if (s->paramsPending) {
        /* A deflateParams change waits: complete the block of the old */
        /* encoder first, then change and do the call of the caller. The */
        /* block can be complete already if the change failed before. */
        if (!blockDone(s)) {
            /* Hide the input of the caller: it is for the new encoder */
            avail = strm->avail_in;
            strm->avail_in = 0;
            ret = deflateLocked(strm, Z_BLOCK);
            strm->avail_in = avail;
            /* If the output is full, this call made progress. Do not call */
            /* deflateLocked again: it gives Z_BUF_ERROR. The next call */
            /* makes the change. */
            if (strm->avail_out == 0 || !blockDone(s)) goto done;
        }
        ret = setParams(s, s->pendingLevel, s->pendingStrategy);
        /* The internal flush is not a flush of the caller */
        s->last_flush = -1;
        if (ret != Z_OK) goto done;
    }
    ret = deflateLocked(strm, flush);
done:
    unlockWork(s);
    return ret;
}

/* Free all memory of the stream. Z_DATA_ERROR means that the stream was */
/* not finished. */
int ZEXPORT deflateEnd(z_streamp strm) {
    deflate_state *s;
    int status;
    ZMemory owner;
    if (deflateStateCheck(strm)) return Z_STREAM_ERROR;
    s = ZD_STATE(strm);
    status = s->status;
    owner = s->memory;
    zMemFreeBlocks(&owner, s->blocks, ZMEM_DEFLATE_BLOCKS);
    strm->state = Z_NULL;
    zMemFreeState(&owner, s);
    return status == BUSY_STATE ? Z_DATA_ERROR : Z_OK;
}

/* Copy the complete state of a stream, with new work blocks */
int ZEXPORT deflateCopy(z_streamp dest, z_streamp source) {
    deflate_state *ds, *ss;
    int ret;
    if (dest == Z_NULL || dest == source || deflateStateCheck(source))
        return Z_STREAM_ERROR;
    ss = ZD_STATE(source);
    ds = (deflate_state *)zMemAllocState(&ss->memory, sizeof(deflate_state));
    if (ds == Z_NULL) { dest->state = Z_NULL; return Z_MEM_ERROR; }
    /* The source is unlocked. Never duplicate ownership of a descriptor. */
    zmemcpy(ds, ss, sizeof(deflate_state));
    zmemzero(ds->blocks, sizeof(ds->blocks));
    ret = zMemCopyDeflateWork(&ds->memory, ds->blocks, ss->blocks,
                          ds->w_bits, ds->memLevel, ZD_TREE_BYTES);
    if (ret != Z_OK) {
        zMemFreeState(&ss->memory, ds);
        dest->state = Z_NULL;
        return ret;
    }
    zmemcpy(dest, source, sizeof(z_stream));
    dest->state = (struct internal_state FAR *)ds;
    ds->strm = dest;
    return Z_OK;
}

