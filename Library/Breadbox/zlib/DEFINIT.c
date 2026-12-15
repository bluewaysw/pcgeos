/* definit.c -- set up, copy and end a deflate stream
 * Copyright (C) 1995-1998 Jean-loup Gailly.
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* This code was in deflate.c. It runs only at the start and end of a stream, */
/* so it is in its own resource (DEFINIT_TEXT) and DEFLATE_TEXT keeps only the hot code. */

#include "deflate.h"

local void lm_init        OF((deflate_state *s));
local voidpf deflate_zalloc OF((z_streamp strm, unsigned items, unsigned size));
local void deflate_try_free OF((z_streamp strm, voidpf p));
local int deflate_alloc_bufs OF((z_streamp strm, deflate_state *s));
#ifdef ASMV
      void match_init OF((void)); /* asm code initialization */
#endif

/* Values for max_lazy_match, good_match and max_chain_length, depending on
 * the desired pack level (0..9). The values given below have been tuned to
 * exclude worst case performance for pathological files. Better values may be
 * found for specific files.
 */
typedef struct config_s {
   ush good_length; /* reduce lazy search above this match length */
   ush max_lazy;    /* do not perform lazy search above this match length */
   ush nice_length; /* quit search above this match length */
   ush max_chain;
} config;

/* Levels 1-8 are tuned for less hash chain search on 8086; level 9 is unchanged. */
local const config configuration_table[10] = {
/*      good lazy nice chain */
/* 0 */ {0,    0,  0,    0},  /* store only */
/* 1 */ {4,    8,  8,    3}, /* maximum speed, no lazy matches */
/* 2 */ {4,    7, 32,    4},
/* 3 */ {4,    9, 24,    8},

/* 4 */ {4,    4, 24,   12},  /* lazy matches */
/* 5 */ {4,   16, 32,   32},
/* 6 */ {4,   24, 64,   48},
/* 7 */ {32,  48, 96,   64},
/* 8 */ {4,   64, 193, 256},
/* 9 */ {32, 258, 258, 4096}}; /* maximum compression */

/* Compression function per level: 0 deflate_stored, 1..3 deflate_fast, 4..9 deflate_slow. */
#define FUNC_CLASS(level) ((level) == 0 ? 0 : ((level) <= 3 ? 1 : 2))

/* Note: the deflate() code requires max_lazy >= MIN_MATCH and max_chain >= 1.
 * longest_match() keeps the chain length at 1 or more when it divides it by 4.
 * For deflate_fast() (levels <= 3) lazy has a different meaning.
 */

/* ===========================================================================
 * Functions and not the ZALLOC and TRY_FREE macros: each macro expansion costs
 * much code, and these calls occur only in init, copy and end.
 */
local voidpf deflate_zalloc(strm, items, size)
    z_streamp strm;
    unsigned items;
    unsigned size;
{
    return ZALLOC(strm, items, size);
}

local void deflate_try_free(strm, p)
    z_streamp strm;
    voidpf p;
{
    TRY_FREE(strm, p);
}

/* ===========================================================================
 * Allocate window, prev, head and pending_buf for deflateInit2_() and
 * deflateCopy(). w_size, hash_size and lit_bufsize must be set. If an
 * allocation fails, free the stream state with deflateEnd() and return
 * Z_MEM_ERROR.
 */
local int deflate_alloc_bufs(strm, s)
    z_streamp strm;
    deflate_state *s;
{
    ushf *overlay;
    /* We overlay pending_buf and d_buf+l_buf. This works since the average
     * output size for (length,distance) codes is <= 24 bits.
     */

    s->window = (Bytef *) deflate_zalloc(strm, s->w_size, 2*sizeof(Byte));
    s->prev   = (Posf *)  deflate_zalloc(strm, s->w_size, sizeof(Pos));
    s->head   = (Posf *)  deflate_zalloc(strm, s->hash_size, sizeof(Pos));
    overlay = (ushf *) deflate_zalloc(strm, s->lit_bufsize, sizeof(ush)+2);
    s->pending_buf = (uchf *) overlay;

    if (s->window == Z_NULL || s->prev == Z_NULL || s->head == Z_NULL ||
        s->pending_buf == Z_NULL) {
        s->status = INIT_STATE; /* prevent an abort in deflateEnd() */
        deflateEnd(strm);
        return Z_MEM_ERROR;
    }
    s->d_buf = overlay + s->lit_bufsize/sizeof(ush);
    s->l_buf = s->pending_buf + (1+sizeof(ush))*s->lit_bufsize;
    return Z_OK;
}

/* ========================================================================= */
int ZEXPORT deflateInit_(strm, level, version, stream_size)
    z_streamp strm;
    int level;
    const char *version;
    int stream_size;
{
    return deflateInit2_(strm, level, Z_DEFLATED, MAX_WBITS, DEF_MEM_LEVEL,
			 Z_DEFAULT_STRATEGY, version, stream_size);
    /* To do: ignore strm->next_in if we use it as window */
}

/* ========================================================================= */
int ZEXPORT deflateInit2_(strm, level, method, windowBits, memLevel, strategy,
		  version, stream_size)
    z_streamp strm;
    int  level;
    int  method;
    int  windowBits;
    int  memLevel;
    int  strategy;
    const char *version;
    int stream_size;
{
    deflate_state *s;
    int noheader = 0;
    static alloc_func pf_zcalloc = zcalloc;
    static free_func pf_zcfree = zcfree;
    static const char* my_version = ZLIB_VERSION;

    if (version == Z_NULL || version[0] != my_version[0] ||
        stream_size != sizeof(z_stream)) {
	return Z_VERSION_ERROR;
    }
    if (strm == Z_NULL) return Z_STREAM_ERROR;

    strm->msg = Z_NULL;
    if (strm->zalloc == Z_NULL) {
        strm->zalloc = pf_zcalloc;
	strm->opaque = (voidpf)0;
    }
    if (strm->zfree == Z_NULL) strm->zfree = pf_zcfree;

    if (level == Z_DEFAULT_COMPRESSION) level = 6;
#ifdef FASTEST
    level = 1;
#endif

    if (windowBits < 0) { /* undocumented feature: suppress zlib header */
        noheader = 1;
        windowBits = -windowBits;
    }
    if (memLevel < 1 || memLevel > MAX_MEM_LEVEL || method != Z_DEFLATED ||
        windowBits < 8 || windowBits > MAX_WBITS || level < 0 || level > 9 ||
	strategy < 0 || strategy > Z_HUFFMAN_ONLY) {
        return Z_STREAM_ERROR;
    }
    s = (deflate_state *) deflate_zalloc(strm, 1, sizeof(deflate_state));
    if (s == Z_NULL) return Z_MEM_ERROR;
    strm->state = (struct internal_state FAR *)s;
    s->strm = strm;

    s->noheader = noheader;
    s->w_bits = windowBits;
    s->w_size = 1 << s->w_bits;
    s->w_mask = s->w_size - 1;

    s->hash_bits = memLevel + 7;
    s->hash_size = 1 << s->hash_bits;
    s->hash_mask = s->hash_size - 1;
    s->hash_shift =  ((s->hash_bits+MIN_MATCH-1)/MIN_MATCH);

    s->lit_bufsize = 1 << (memLevel + 6); /* 16K elements by default */
    s->pending_buf_size = (ulg)s->lit_bufsize * (sizeof(ush)+2L);

    if (deflate_alloc_bufs(strm, s) != Z_OK) {
	strm->msg = (char*)ERR_MSG(Z_MEM_ERROR);
	return Z_MEM_ERROR;
    }

    s->level = level;
    s->strategy = strategy;
    s->method = (Byte)method;

    return deflateReset(strm);
}

/* ========================================================================= */
int ZEXPORT deflateSetDictionary (strm, dictionary, dictLength)
    z_streamp strm;
    const Bytef *dictionary;
    uInt  dictLength;
{
    deflate_state *s;
    uInt length = dictLength;
    IPos hash_head = 0;

    if (strm == Z_NULL || STRM_STATE == Z_NULL || dictionary == Z_NULL ||
        STRM_STATE->status != INIT_STATE) return Z_STREAM_ERROR;

    s = STRM_STATE;
    strm->adler = adler32(strm->adler, dictionary, dictLength);

    if (length < MIN_MATCH) return Z_OK;
    if (length > MAX_DIST(s)) {
	length = MAX_DIST(s);
#ifndef USE_DICT_HEAD
	dictionary += dictLength - length; /* use the tail of the dictionary */
#endif
    }
    zmemcpy(s->window, dictionary, length);
    s->strstart = length;
    s->block_start = (long)length;

    /* Insert all strings in the hash table (except for the last two bytes).
     * s->lookahead stays null, so s->ins_h will be recomputed at the next
     * call of fill_window.
     */
    s->ins_h = s->window[0];
    UPDATE_HASH(s, s->ins_h, s->window[1]);
    hash_head = insert_run(s, 0, length - (MIN_MATCH-1), (uInt)-1, hash_head);
    if (hash_head) hash_head = 0;  /* to make compiler happy */
    return Z_OK;
}

/* ========================================================================= */
int ZEXPORT deflateReset (strm)
    z_streamp strm;
{
    deflate_state *s;
    
    if (strm == Z_NULL || STRM_STATE == Z_NULL ||
        strm->zalloc == Z_NULL || strm->zfree == Z_NULL) return Z_STREAM_ERROR;

    strm->total_in = strm->total_out = 0;
    strm->msg = Z_NULL; /* use zfree if we ever allocate msg dynamically */
    strm->data_type = Z_UNKNOWN;

    s = (deflate_state *)STRM_STATE;
    s->pending = 0;
    s->pending_out = s->pending_buf;

    if (s->noheader < 0) {
        s->noheader = 0; /* was set to -1 by deflate(..., Z_FINISH); */
    }
    s->status = s->noheader ? BUSY_STATE : INIT_STATE;
    strm->adler = 1;
    s->last_flush = Z_NO_FLUSH;

    _tr_init(s);
    lm_init(s);

    return Z_OK;
}

/* ========================================================================= */
int ZEXPORT deflateParams(strm, level, strategy)
    z_streamp strm;
    int level;
    int strategy;
{
    deflate_state *s;
    int err = Z_OK;

    if (strm == Z_NULL || STRM_STATE == Z_NULL) return Z_STREAM_ERROR;
    s = STRM_STATE;

    if (level == Z_DEFAULT_COMPRESSION) {
	level = 6;
    }
    if (level < 0 || level > 9 || strategy < 0 || strategy > Z_HUFFMAN_ONLY) {
	return Z_STREAM_ERROR;
    }
    if (FUNC_CLASS(s->level) != FUNC_CLASS(level) && strm->total_in != 0) {
	/* Flush the last buffer: */
	err = deflate(strm, Z_PARTIAL_FLUSH);
    }
    if (s->level != level) {
	s->level = level;
	s->max_lazy_match   = configuration_table[level].max_lazy;
	s->good_match       = configuration_table[level].good_length;
	s->nice_match       = configuration_table[level].nice_length;
	s->max_chain_length = configuration_table[level].max_chain;
    }
    s->strategy = strategy;
    return err;
}

/* ========================================================================= */
int ZEXPORT deflateEnd (strm)
    z_streamp strm;
{
    int status;

    if (strm == Z_NULL || STRM_STATE == Z_NULL) return Z_STREAM_ERROR;

    status = STRM_STATE->status;
    if (status != INIT_STATE && status != BUSY_STATE &&
	status != FINISH_STATE) {
      return Z_STREAM_ERROR;
    }

    /* Deallocate in reverse order of allocations: */
    deflate_try_free(strm, STRM_STATE->pending_buf);
    deflate_try_free(strm, STRM_STATE->head);
    deflate_try_free(strm, STRM_STATE->prev);
    deflate_try_free(strm, STRM_STATE->window);

    deflate_try_free(strm, STRM_STATE);
    strm->state = Z_NULL;

    return status == BUSY_STATE ? Z_DATA_ERROR : Z_OK;
}

/* =========================================================================
 * Copy the source state to the destination state.
 * To simplify the source, this is not supported for 16-bit MSDOS (which
 * doesn't have enough memory anyway to duplicate compression states).
 * GEOS does not define MAXSEG_64K; the buffers are 32K or less, thus
 * deflateCopy and the copies below work.
 */
int ZEXPORT deflateCopy (dest, source)
    z_streamp dest;
    z_streamp source;
{
#ifdef MAXSEG_64K
    return Z_STREAM_ERROR;
#else
    deflate_state *ds;
    deflate_state *ss;


    if (source == Z_NULL || dest == Z_NULL || source->state == Z_NULL) {
        return Z_STREAM_ERROR;
    }

    ss = (deflate_state *)source->state;

    *dest = *source;

    ds = (deflate_state *) deflate_zalloc(dest, 1, sizeof(deflate_state));
    if (ds == Z_NULL) return Z_MEM_ERROR;
    dest->state = (struct internal_state FAR *) ds;
    *ds = *ss;
    ds->strm = dest;

    if (deflate_alloc_bufs(dest, ds) != Z_OK) return Z_MEM_ERROR;
    /* following zmemcpy do not work for 16-bit MSDOS */
    zmemcpy(ds->window, ss->window, ds->w_size * 2 * sizeof(Byte));
    zmemcpy(ds->prev, ss->prev, ds->w_size * sizeof(Pos));
    zmemcpy(ds->head, ss->head, ds->hash_size * sizeof(Pos));
    zmemcpy(ds->pending_buf, ss->pending_buf, (uInt)ds->pending_buf_size);

    ds->pending_out = ds->pending_buf + (ss->pending_out - ss->pending_buf);

    ds->l_desc.dyn_tree = ds->dyn_ltree;
    ds->d_desc.dyn_tree = ds->dyn_dtree;
    ds->bl_desc.dyn_tree = ds->bl_tree;

    return Z_OK;
#endif
}

/* ===========================================================================
 * Initialize the "longest match" routines for a new zlib stream
 */
local void lm_init (s)
    deflate_state *s;
{
    s->window_size = (ulg)2L*s->w_size;

    CLEAR_HASH(s);

    /* Set the default configuration parameters:
     */
    s->max_lazy_match   = configuration_table[s->level].max_lazy;
    s->good_match       = configuration_table[s->level].good_length;
    s->nice_match       = configuration_table[s->level].nice_length;
    s->max_chain_length = configuration_table[s->level].max_chain;

    s->strstart = 0;
    s->block_start = 0L;
    s->lookahead = 0;
    s->match_length = s->prev_length = MIN_MATCH-1;
    s->match_available = 0;
    s->ins_h = 0;
#ifdef ASMV
    match_init(); /* initialize the asm code */
#endif
}
