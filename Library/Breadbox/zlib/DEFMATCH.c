/* Altered for PC/GEOS, based on zlib 1.4. The public GEOS ABI is the */
/* same; movable work buffers and resource-local hot paths. */
/* Match finder and block encoders, from zlib 1.4 deflate.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly and Mark Adler.
 * See zlib.h for distribution terms. */
#include "deflate.h"
#include "zdflush.h"

/* Insert string str in the dictionary and set match_head to the previous */
/* head of the hash chain. It uses the locals window, prev, head, wmask, */
/* hmask and hshift of the caller. The work buffers stay locked and in */
/* place for the whole encoder call. */
#define INSERT_STRING(s, str, match_head) \
   (s->ins_h = ((s->ins_h << hshift) ^ window[(str) + (MIN_MATCH-1)]) & hmask, \
    match_head = prev[(str) & wmask] = head[s->ins_h], \
    head[s->ins_h] = (Pos)(str))

/* Read a new buffer from the current input stream, update the adler32 */
/* and total number of bytes read. All deflate() input goes through this */
/* function so some applications may wish to modify it to avoid allocating */
/* a large strm->next_in buffer and copying from it. */
/* (See also zdFlushPending()). DEFSTORE.c calls it, too. */
unsigned zdReadBuf(z_streamp strm, Bytef *buf, unsigned size) {
    unsigned len = strm->avail_in;

    if (len > size) len = size;
    if (len == 0) return 0;

    strm->avail_in  -= len;

    zmemcpy(buf, strm->next_in, len);
    if (ZD_STATE(strm)->wrap == 1) {
        strm->adler = adler32(strm->adler, buf, len);
    }
    strm->next_in  += len;
    strm->total_in += len;

    return len;
}

/* Insert a consecutive run with cached buffer pointers and hash state. The */
/* buffers stay locked throughout the call. Keep the final hash and the */
/* order of the chain insertions identical to INSERT_STRING. */
void zdInsertRun(deflate_state *s, uInt str, uInt count) {
    Bytef *window = s->window;
    Posf *prev = s->prev;
    Posf *head = s->head;
    uInt hash = s->ins_h;
    uInt shift = s->hash_shift;
    uInt mask = s->hash_mask;
    uInt wmask = s->w_mask;

    while (count != 0) {
        hash = ((hash << shift) ^ window[str + MIN_MATCH - 1]) & mask;
        prev[str & wmask] = head[hash];
        head[hash] = (Pos)str;
        ++str;
        --count;
    }
    s->ins_h = hash;
}

/* Slide the hash table and the prev chains down by w_size after the */
/* window moved. Entries that fall out of the window become NIL. */
void zdSlideHash(deflate_state *s) {
    unsigned n, m;
    Posf *p;
    uInt wsize = s->w_size;

    if (s->head == Z_NULL) return;
    n = s->hash_size;
    p = &s->head[n];
    do {
        m = *--p;
        *p = (Pos)(m >= wsize ? m - wsize : NIL);
    } while (--n);
    n = wsize;
    p = &s->prev[n];
    do {
        m = *--p;
        *p = (Pos)(m >= wsize ? m - wsize : NIL);
        /* If n is not on any hash chain, prev[n] is garbage but its value */
        /* will never be used. */
    } while (--n);
}

/* Fill the window when the lookahead becomes insufficient. Updates */
/* strstart and lookahead. */
/* IN assertion: lookahead < MIN_LOOKAHEAD */
/* OUT assertions: strstart <= window_size-MIN_LOOKAHEAD */
/*    At least one byte has been read, or avail_in == 0; reads are */
/*    performed for at least two bytes (required for the zip translate_eol */
/*    option -- not supported here). */
void zdFillWindow(deflate_state *s) {
    unsigned n;
    unsigned more;    /* Amount of free space at the end of the window. */
    uInt wsize = s->w_size;
    uInt count;

    Assert(s->lookahead < MIN_LOOKAHEAD, "already enough lookahead");

    do {
        /* GEOS encoder window <= 32 KiB: no 64K wrap or long arithmetic. */
        more = 2 * wsize - s->lookahead - s->strstart;

        /* If the window is almost full and there is insufficient lookahead, */
        /* move the upper half to the lower one to make room in the upper */
        /* half. */
        if (s->strstart >= wsize + MAX_DIST(s)) {

            zmemcpy(s->window, s->window + wsize, (unsigned)wsize - more);
            s->match_start -= wsize;
            s->strstart    -= wsize; /* we now have strstart >= MAX_DIST */
            s->block_start -= (long) wsize;
            if (s->insert > s->strstart)
                s->insert = s->strstart;
            zdSlideHash(s);
            more += wsize;
        }
        if (s->strm->avail_in == 0) break;

        /* If there was no sliding: */
        /*   strstart <= WSIZE+MAX_DIST-1 && lookahead <= MIN_LOOKAHEAD-1 && */
        /*    more == window_size - lookahead - strstart */
        /* => more >= window_size - (MIN_LOOKAHEAD-1 + WSIZE + MAX_DIST-1) */
        /* => more >= window_size - 2*WSIZE + 2 */
        /* In the BIG_MEM or MMAP case (not yet supported), */
        /*   window_size == input_size + MIN_LOOKAHEAD  && */
        /*   strstart + s->lookahead <= input_size => more >= MIN_LOOKAHEAD. */
        /* Otherwise, window_size == 2*WSIZE so more >= 2. */
        /* If there was sliding, more >= WSIZE. So in all cases, more >= 2. */
        Assert(more >= 2, "more < 2");

        n = zdReadBuf(s->strm, s->window + s->strstart + s->lookahead, more);
        s->lookahead += n;

        /* Initialize the hash value now that we have some input: */
        if (s->head != Z_NULL && s->lookahead + s->insert >= MIN_MATCH) {
            uInt str = s->strstart - s->insert;
            s->ins_h = s->window[str];
            UPDATE_HASH(s, s->ins_h, s->window[str + 1]);
            /* Insert the pending strings, but keep MIN_MATCH-1 bytes after */
            /* the last one: count = min(insert, lookahead + insert - 2) */
            count = s->insert;
            if (s->lookahead < MIN_MATCH-1)
                count -= MIN_MATCH-1 - s->lookahead;
            zdInsertRun(s, str, count);
            s->insert -= count;
        }
        /* If the whole input has less than MIN_MATCH bytes, ins_h is */
        /* garbage, but this is not important since only literal bytes will */
        /* be emitted. */

    } while (s->lookahead < MIN_LOOKAHEAD && s->strm->avail_in != 0);

    /* If the WIN_INIT bytes after the end of the current data have never */
    /* been written, then zero those bytes in order to avoid memory check */
    /* reports of the use of uninitialized (or uninitialised as Julian */
    /* writes) bytes by the longest match routines. Update the high water */
    /* mark for the next time through here. WIN_INIT is set to MAX_MATCH */
    /* since the longest match routines allow scanning to strstart + */
    /* MAX_MATCH, ignoring lookahead. */
    {
        uInt end = 2 * wsize;
        uInt high = s->high_water;
        if (high < end) {
            uInt curr = s->strstart + s->lookahead;
            uInt room = end - curr;
            uInt target = curr + (room < WIN_INIT ? room : WIN_INIT);
            if (high < target) {
                uInt first = high < curr ? curr : high;
                if (first < target)
                    zmemzero(s->window + first, target - first);
                s->high_water = target;
            }
        }
    }

    Assert(s->strstart <= 2 * wsize - MIN_LOOKAHEAD,
           "not enough room for search");
}

/* Set match_start to the longest match starting at the given string and */
/* return its length. Matches shorter or equal to prev_length are */
/* discarded, in which case the result is equal to prev_length and */
/* match_start is garbage. */
/* IN assertions: cur_match is the head of the hash chain for the current */
/*   string (strstart) and its distance is <= MAX_DIST, and */
/*   prev_length >= 1 */
/* OUT assertion: the match length is not greater than s->lookahead. */
static uInt longest_match(deflate_state *s, IPos cur_match) {
    unsigned chain_length = s->max_chain_length;/* max hash chain length */
    Bytef *window = s->window;
    const Bytef *scan = window + s->strstart;   /* fixed base */
    const Bytef *match;                          /* candidate base */
    uInt len = 0;                               /* match length; asm sets it, 0 stops W200 */
    int best_len = (int)s->prev_length;         /* best match length so far */
    int nice_match = s->nice_match;             /* stop if match long enough */
    IPos limit = s->strstart > (IPos)MAX_DIST(s) ?
        s->strstart - (IPos)MAX_DIST(s) : NIL;
    /* Stop when cur_match becomes <= limit. To simplify the code, we */
    /* prevent matches with the string of window index 0. */
    Posf *prev = s->prev;
    uInt wmask = s->w_mask;
    word endOfs = 0;                            /* window offset + best_len - 1; asm sets it, 0 stops W200 */

    /* x86 permits unaligned word access: compare two bytes at a time. */
    ush scan_start = *(const ushf *)scan;
    ush scan_end   = *(const ushf *)(scan + best_len - 1);

    /* The code is optimized for HASH_BITS >= 8 and MAX_MATCH-2 multiple of */
    /* 16. It is easy to get rid of this optimization if necessary. */
    Assert(s->hash_size >= 256 && MAX_MATCH == 258, "Code too clever");

    /* Do not waste too much time if we already have a good match: */
    if (s->prev_length >= s->good_match) {
        chain_length >>= 2;
    }
    /* Do not look for matches beyond the end of the input. This is */
    /* necessary to make deflate deterministic. */
    if ((uInt)nice_match > s->lookahead) nice_match = (int)s->lookahead;

    Assert(s->strstart <= 2 * s->w_size - MIN_LOOKAHEAD,
           "need lookahead");

    for (;;) {
        /* 8086 code: walk the hash chain over the candidates that cannot */
        /* increase the match length. A candidate continues only if the two */
        /* bytes at best_len - 1 and the first two bytes are equal. On exit */
        /* cur_match is the next candidate, or NIL at the end of the chain. */
        /* The window and prev are separate blocks: window in ES, prev in DS. */
        _asm {
            push    ds
            les     si, window          /* ES:SI = window */
            lds     ax, prev            /* DS:AX = prev */
            mov     di, best_len        /* endOfs = window offset + best_len - 1 */
            dec     di
            add     di, si
            mov     endOfs, di
            mov     bx, cur_match       /* BX = cur_match */
            mov     cx, chain_length    /* CX = chain_length */
            mov     dx, scan_end        /* DX = scan_end */
        lm_check:
            mov     di, bx              /* compare the two bytes at best_len - 1 */
            add     di, endOfs
            cmp     dx, es:[di]
            jne     short lm_next
            mov     di, es:[bx+si]      /* compare the first two bytes */
            cmp     di, scan_start
            je      short lm_found
        lm_next:
            mov     di, bx              /* cur_match = prev[cur_match & wmask] */
            and     di, wmask
            shl     di, 1
            add     di, ax
            mov     bx, [di]
            cmp     bx, limit           /* stop at limit or after chain_length steps */
            jbe     short lm_end
            loop    lm_check
        lm_end:
            xor     bx, bx              /* NIL: no more candidates */
        lm_found:
            pop     ds
            mov     cur_match, bx
            mov     chain_length, cx
        }
        if (cur_match == NIL) break;
        Assert(cur_match < s->strstart, "no future");
        match = window + cur_match;

        /* The hash and the first two bytes imply byte 2 is equal. 8086 code: */
        /* compare bytes 3..258 as 128 words with repe cmpsw. On a mismatch, */
        /* the first byte of the word decides the length. If all words are */
        /* equal, len is 259; clamp it to MAX_MATCH. The result is the same */
        /* as the upstream byte loop. */
        Assert(scan[2] == match[2], "match[2]?");
        _asm {
            push    ds
            lds     si, scan            /* DS:SI = scan */
            les     di, match           /* ES:DI = match */
            mov     dx, si              /* DX = scan offset */
            add     si, 3
            add     di, 3
            mov     cx, 128
            cld                         /* compare ascending addresses */
            repe    cmpsw
            je      short lm_all        /* all 128 words are equal */
            mov     al, [si-2]          /* first byte of the different word */
            cmp     al, es:[di-2]
            mov     ax, si              /* AX = offset after the different word */
            jne     short lm_first
            inc     ax                  /* first byte is equal: one byte more */
        lm_first:
            sub     ax, dx              /* len = offset of the first different byte */
            sub     ax, 2
            jmp     short lm_len
        lm_all:
            mov     ax, MAX_MATCH
        lm_len:
            pop     ds
            mov     len, ax
        }

        if (len > (uInt)best_len) {
            s->match_start = cur_match;
            best_len = (int)len;
            if (len >= (uInt)nice_match) break;
            scan_end   = *(const ushf *)(scan + best_len - 1);
        }
        cur_match = prev[cur_match & wmask];
        if (cur_match <= limit || --chain_length == 0) break;
    }

    if ((uInt)best_len <= s->lookahead) return (uInt)best_len;
    return s->lookahead;
}

/* The debug check of a match is empty in this build */
#  define check_match(s, start, match, length)

/* Compress as much as possible from the input stream, return the current */
/* block state. This function does not perform lazy evaluation of matches */
/* and inserts new strings in the dictionary only for unmatched strings or */
/* for short matches. It is used only for the fast compression options. */
static block_state deflate_fast(deflate_state *s, int flush) {
    IPos hash_head;       /* head of the hash chain */
    int bflush;           /* set if current block must be flushed */
    Bytef *window = s->window;
    Posf *prev = s->prev;
    Posf *head = s->head;
    uInt wmask = s->w_mask;
    uInt hmask = s->hash_mask;
    uInt hshift = s->hash_shift;

    for (;;) {
        /* Make sure that we always have enough lookahead, except at the end */
        /* of the input file. We need MAX_MATCH bytes for the next match, */
        /* plus MIN_MATCH bytes to insert the string following the next */
        /* match. */
        if (s->lookahead < MIN_LOOKAHEAD) {
            zdFillWindow(s);
            if (s->lookahead < MIN_LOOKAHEAD && flush == Z_NO_FLUSH) {
                return need_more;
            }
            if (s->lookahead == 0) break; /* flush the current block */
        }

        /* Insert the string window[strstart .. strstart + 2] in the */
        /* dictionary, and set hash_head to the head of the hash chain: */
        hash_head = NIL;
        if (s->lookahead >= MIN_MATCH) {
            INSERT_STRING(s, s->strstart, hash_head);
        }

        /* Find the longest match, discarding those <= prev_length. At this */
        /* point we have always match_length < MIN_MATCH */
        if (hash_head != NIL && s->strstart - hash_head <= MAX_DIST(s)) {
            /* To simplify the code, we prevent matches with the string of */
            /* window index 0 (in particular we have to avoid a match of the */
            /* string with itself at the start of the input file). */
            s->match_length = longest_match (s, hash_head);
            /* longest_match() sets match_start */
        }
        if (s->match_length >= MIN_MATCH) {
            check_match(s, s->strstart, s->match_start, (int)s->match_length);

            _tr_tally_dist(s, s->strstart - s->match_start,
                           s->match_length - MIN_MATCH, bflush);

            s->lookahead -= s->match_length;

            /* Insert new strings in the hash table only if the match length */
            /* is not too large. This saves time but degrades compression. */
            if (s->match_length <= s->max_insert_length &&
                s->lookahead >= MIN_MATCH) {
                uInt count = s->match_length - 1;
                zdInsertRun(s, s->strstart + 1, count);
                s->strstart += s->match_length;
                s->match_length = 0;
            } else
            {
                s->strstart += s->match_length;
                s->match_length = 0;
                s->ins_h = s->window[s->strstart];
                UPDATE_HASH(s, s->ins_h, s->window[s->strstart + 1]);
                /* If lookahead < MIN_MATCH, ins_h is garbage, but it does */
                /* not matter since it will be recomputed at next deflate */
                /* call. */
            }
        } else {
            /* No match, output a literal byte */
            Tracevv((stderr,"%c", s->window[s->strstart]));
            _tr_tally_lit(s, window[s->strstart], bflush);
            s->lookahead--;
            s->strstart++;
        }
        if (bflush) FLUSH_BLOCK(s, 0);
    }
    s->insert = s->strstart < MIN_MATCH-1 ? s->strstart : MIN_MATCH-1;
    if (flush == Z_FINISH) {
        FLUSH_BLOCK(s, 1);
        return finish_done;
    }
    if (s->sym_next)
        FLUSH_BLOCK(s, 0);
    return block_done;
}

/* Same as above, but achieves better compression. We use a lazy evaluation */
/* for matches: a match is finally adopted only if there is no better match */
/* at the next window position. */
static block_state deflate_slow(deflate_state *s, int flush) {
    IPos hash_head;          /* head of hash chain */
    int bflush;              /* set if current block must be flushed */
    Bytef *window = s->window;
    Posf *prev = s->prev;
    Posf *head = s->head;
    uInt wmask = s->w_mask;
    uInt hmask = s->hash_mask;
    uInt hshift = s->hash_shift;

    /* Process the input block. */
    for (;;) {
        /* Make sure that we always have enough lookahead, except at the end */
        /* of the input file. We need MAX_MATCH bytes for the next match, */
        /* plus MIN_MATCH bytes to insert the string following the next */
        /* match. */
        if (s->lookahead < MIN_LOOKAHEAD) {
            zdFillWindow(s);
            if (s->lookahead < MIN_LOOKAHEAD && flush == Z_NO_FLUSH) {
                return need_more;
            }
            if (s->lookahead == 0) break; /* flush the current block */
        }

        /* Insert the string window[strstart .. strstart + 2] in the */
        /* dictionary, and set hash_head to the head of the hash chain: */
        hash_head = NIL;
        if (s->lookahead >= MIN_MATCH) {
            INSERT_STRING(s, s->strstart, hash_head);
        }

        /* Find the longest match, discarding those <= prev_length. */
        s->prev_length = s->match_length, s->prev_match = s->match_start;
        s->match_length = MIN_MATCH-1;

        if (hash_head != NIL && s->prev_length < s->max_lazy_match &&
            s->strstart - hash_head <= MAX_DIST(s)) {
            /* To simplify the code, we prevent matches with the string of */
            /* window index 0 (in particular we have to avoid a match of the */
            /* string with itself at the start of the input file). */
            s->match_length = longest_match (s, hash_head);
            /* longest_match() sets match_start */

            if (s->match_length <= 5 && (s->strategy == Z_FILTERED
                || (s->match_length == MIN_MATCH &&
                    s->strstart - s->match_start > 4096)
                )) {

                /* If prev_match is also MIN_MATCH, match_start is garbage */
                /* but we will ignore the current match anyway. */
                s->match_length = MIN_MATCH-1;
            }
        }
        /* If there was a match at the previous step and the current match */
        /* is not better, output the previous match: */
        if (s->prev_length >= MIN_MATCH && s->match_length <= s->prev_length) {
            uInt max_insert = s->strstart + s->lookahead - MIN_MATCH;
            /* Do not insert strings in hash table beyond this. */

            check_match(s, s->strstart - 1, s->prev_match,
                        (int)s->prev_length);

            _tr_tally_dist(s, s->strstart - 1 - s->prev_match,
                           s->prev_length - MIN_MATCH, bflush);

            /* Insert in hash table all strings up to the end of the match. */
            /* strstart - 1 and strstart are already inserted. If there is */
            /* not enough lookahead, the last two strings are not inserted */
            /* in the hash table. */
            s->lookahead -= s->prev_length - 1;
            {
                uInt count = s->prev_length - 2;
                uInt first = s->strstart + 1;
                if (first <= max_insert) {
                    uInt valid = max_insert - first + 1;
                    if (valid > count) valid = count;
                    zdInsertRun(s, first, valid);
                }
                s->strstart += count;
                s->prev_length = 0;
            }
            s->match_available = 0;
            s->match_length = MIN_MATCH-1;
            s->strstart++;

            if (bflush) FLUSH_BLOCK(s, 0);

        } else if (s->match_available) {
            /* If there was no match at the previous position, output a */
            /* single literal. If there was a match but the current match is */
            /* longer, truncate the previous match to a single literal. */
            Tracevv((stderr,"%c", s->window[s->strstart - 1]));
            _tr_tally_lit(s, window[s->strstart - 1], bflush);
            if (bflush) {
                FLUSH_BLOCK_ONLY(s, 0);
            }
            s->strstart++;
            s->lookahead--;
            if (s->strm->avail_out == 0) return need_more;
        } else {
            /* There is no previous match to compare with, wait for the next */
            /* step to decide. */
            s->match_available = 1;
            s->strstart++;
            s->lookahead--;
        }
    }
    Assert (flush != Z_NO_FLUSH, "no flush?");
    if (s->match_available) {
        Tracevv((stderr,"%c", s->window[s->strstart - 1]));
        _tr_tally_lit(s, window[s->strstart - 1], bflush);
        s->match_available = 0;
    }
    s->insert = s->strstart < MIN_MATCH-1 ? s->strstart : MIN_MATCH-1;
    if (flush == Z_FINISH) {
        FLUSH_BLOCK(s, 1);
        return finish_done;
    }
    if (s->sym_next)
        FLUSH_BLOCK(s, 0);
    return block_done;
}

/* Strategy for the LZ77 levels: deflate_fast for 1..3, deflate_slow for 4..9 */
block_state zdEncodeLz(deflate_state *s, int flush) {
    if (s->level <= 3) return deflate_fast(s, flush);
    return deflate_slow(s, flush);
}
