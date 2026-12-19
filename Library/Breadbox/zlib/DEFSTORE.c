/* Altered for PC/GEOS, based on zlib 1.4. The public GEOS ABI is the */
/* same; movable work buffers and resource-local hot paths. */
/* Stored and Huffman-only encoders, from zlib 1.4 deflate.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler.
 * See zlib.h for distribution terms. */
#include "deflate.h"
#include "zdread.h"
#include "zdflush.h"

/* Maximum stored block length in deflate format (not including header). */
#define MAX_STORED 65535

/* Minimum of a and b. */
#define MIN(a, b) ((a) > (b) ? (b) : (a))

/* Copy without compression as much as possible from the input stream, */
/* return the current block state. */
/* No hash arrays exist in stored mode. The window retains history for a */
/* subsequent deflateParams() transition to LZ77. */
/* deflate_stored() is written to minimize the number of times an input byte */
/* is copied. It is most efficient with large input and output buffers, */
/* which maximizes the opportunities to have a single copy from next_in to */
/* next_out. */
static block_state deflate_stored(deflate_state *s, int flush) {
    /* Smallest worthy block size when not flushing or finishing. By default */
    /* this is 32K. This can be as small as 507 bytes for memLevel == 1. For */
    /* large input and output buffers, the stored block size will be larger. */
    unsigned min_block = (unsigned)(MIN(4 * s->lit_bufsize - 5, s->w_size));

    /* Copy as many min_block or larger stored blocks directly to next_out */
    /* as possible. If flushing, copy the remaining available input to */
    /* next_out as stored blocks, if there is enough space. */
    int last = 0, all;
    unsigned len, left, have;
    z_streamp strm = s->strm;
    unsigned used = strm->avail_in;
    do {
        /* Set len to the maximum size block that we can copy directly with */
        /* the available input data and output space. Set left to how much */
        /* of that would be copied from what's left in the window. */
        len = MAX_STORED;       /* maximum deflate stored block length */
        have = ((unsigned)s->bi_valid + 42) >> 3;   /* bytes in header */
        if (strm->avail_out < have)          /* need room for header */
            break;

        /* maximum stored block length that will fit in avail_out: */
        have = strm->avail_out - have;
        left = (unsigned)(s->strstart - s->block_start);    /* window bytes */
        if (left < len && strm->avail_in < len - left)
            len = left + strm->avail_in;     /* limit len to the input */
        if (len > have)
            len = have;                         /* limit len to the output */

        /* all is true if len is all of the available input */
        all = len >= left && len - left == strm->avail_in;

        /* If the stored block would be less than min_block in length, or if */
        /* unable to copy all of the available input when flushing, then try */
        /* copying to the window and the pending buffer instead. Also don't */
        /* write an empty block when flushing -- deflate() does that. */
        if (len < min_block && ((len == 0 && flush != Z_FINISH) ||
                                flush == Z_NO_FLUSH ||
                                !all))
            break;

        /* Make a dummy stored block in pending to get the header bytes, */
        /* including any pending bits. This also updates the debugging */
        /* counts. */
        last = flush == Z_FINISH && all ? 1 : 0;
        _tr_stored_block(s, (char *)0, 0L, last);

        /* Replace the lengths in the dummy stored block with len. */
        s->pending_buf[s->pending - 4] = (Bytef)len;
        s->pending_buf[s->pending - 3] = (Bytef)(len >> 8);
        s->pending_buf[s->pending - 2] = (Bytef)~len;
        s->pending_buf[s->pending - 1] = (Bytef)(~len >> 8);

        /* Write the stored block header bytes. */
        zdFlushPending(strm);


        /* Copy uncompressed bytes from the window to next_out. */
        if (left) {
            if (left > len)
                left = len;
            zmemcpy(strm->next_out, s->window + s->block_start, left);
            strm->next_out += left;
            strm->avail_out -= left;
            strm->total_out += left;
            s->block_start += left;
            len -= left;
        }

        /* Copy uncompressed bytes directly from next_in to next_out, */
        /* updating the check value. */
        if (len) {
            read_buf(strm, strm->next_out, len);
            strm->next_out += len;
            strm->avail_out -= len;
            strm->total_out += len;
        }
    } while (last == 0);

    /* Update the sliding window with the last s->w_size bytes of the copied */
    /* data, or append all of the copied data to the existing window if less */
    /* than s->w_size bytes were copied. Also update the number of bytes to */
    /* insert in the hash tables, in the event that deflateParams() switches */
    /* to a non-zero compression level. */
    used -= strm->avail_in;      /* number of input bytes directly copied */
    if (used) {
        /* If any input was used, then no unused input remains in the */
        /* window, therefore s->block_start == s->strstart. */
        if (used >= s->w_size) {    /* supplant the previous history */
            zmemcpy(s->window, strm->next_in - s->w_size, s->w_size);
            s->strstart = s->w_size;
            s->insert = s->strstart;
        }
        else {
            if (2 * s->w_size - s->strstart <= used) {
                /* Slide the window down. */
                s->strstart -= s->w_size;
                zmemcpy(s->window, s->window + s->w_size, s->strstart);
                if (s->insert > s->strstart)
                    s->insert = s->strstart;
            }
            zmemcpy(s->window + s->strstart, strm->next_in - used, used);
            s->strstart += used;
            s->insert += MIN(used, (unsigned)(s->w_size - s->insert));
        }
        s->block_start = s->strstart;
    }
    if (s->high_water < s->strstart)
        s->high_water = s->strstart;

    /* If the last block was written to next_out, then done. */
    if (last) {
        return finish_done;
    }

    /* If flushing and all input has been consumed, then done. */
    if (flush != Z_NO_FLUSH && flush != Z_FINISH &&
        strm->avail_in == 0 && (long)s->strstart == s->block_start)
        return block_done;

    /* Fill the window with any remaining input. */
    have = (unsigned)(2 * s->w_size - s->strstart);
    if (strm->avail_in > have && s->block_start >= (long)s->w_size) {
        /* Slide the window down. */
        s->block_start -= s->w_size;
        s->strstart -= s->w_size;
        zmemcpy(s->window, s->window + s->w_size, s->strstart);
        have += s->w_size;          /* more space now */
        if (s->insert > s->strstart)
            s->insert = s->strstart;
    }
    if (have > strm->avail_in)
        have = strm->avail_in;
    if (have) {
        read_buf(strm, s->window + s->strstart, have);
        s->strstart += have;
        s->insert += MIN(have, (unsigned)(s->w_size - s->insert));
    }
    if (s->high_water < s->strstart)
        s->high_water = s->strstart;

    /* There was not enough avail_out to write a complete worthy or flushed */
    /* stored block to next_out. Write a stored block to pending instead, if */
    /* we have enough input for a worthy block, or if flushing and there is */
    /* enough room for the remaining input as a stored block in the pending */
    /* buffer. */
    have = ((unsigned)s->bi_valid + 42) >> 3;   /* bytes in header */

    /* maximum stored block length that will fit in pending: */
    /* pending buffer = 4 * lit_bufsize <= 32768, always < MAX_STORED. */
    have = 4 * s->lit_bufsize - have;
    min_block = MIN(have, s->w_size);
    left = (unsigned)(s->strstart - s->block_start);
    if (left >= min_block ||
        ((left || flush == Z_FINISH) && flush != Z_NO_FLUSH &&
         strm->avail_in == 0 && left <= have)) {
        len = MIN(left, have);
        last = flush == Z_FINISH && strm->avail_in == 0 &&
               len == left ? 1 : 0;
        _tr_stored_block(s, (charf *)s->window + s->block_start, len, last);
        s->block_start += len;
        zdFlushPending(strm);
    }

    /* We've done all we can with the available input and output. */
    return last ? finish_started : need_more;
}

/* Huffman-only mode: no match search or hash chains. Each byte is a literal. */
static block_state deflate_huff(deflate_state *s, int flush) {
    int bflush;             /* set if current block must be flushed */

    for (;;) {
        /* Make sure that we have a literal to write. */
        if (s->lookahead == 0) {
            zdFillWindow(s);
            if (s->lookahead == 0) {
                if (flush == Z_NO_FLUSH)
                    return need_more;
                break;      /* flush the current block */
            }
        }

        /* Output a literal byte */
        s->match_length = 0;
        Tracevv((stderr,"%c", s->window[s->strstart]));
        _tr_tally_lit(s, s->window[s->strstart], bflush);
        s->lookahead--;
        s->strstart++;
        if (bflush) FLUSH_BLOCK(s, 0);
    }
    s->insert = 0;
    if (flush == Z_FINISH) {
        FLUSH_BLOCK(s, 1);
        return finish_done;
    }
    if (s->sym_next)
        FLUSH_BLOCK(s, 0);
    return block_done;
}

/* Strategy for level 0 (stored) and Z_HUFFMAN_ONLY */
block_state zdEncodeSimple(deflate_state *s, int flush) {
    if (s->level == 0) return deflate_stored(s, flush);
    return deflate_huff(s, flush);
}
