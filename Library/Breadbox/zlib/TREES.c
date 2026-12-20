/* Altered for PC/GEOS, based on zlib 1.4. The public GEOS ABI is the */
/* same; movable work buffers and resource-local hot paths. */
/* trees.c -- output deflated data using Huffman coding
 * Copyright (C) 1995-2026 Jean-loup Gailly
 * detect_data_type() function provided freely by Cosmin Truta, 2006
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* ALGORITHM */
/* The "deflation" process uses several Huffman trees. The more common */
/* source values are represented by shorter bit sequences. */
/* Each code tree is stored in a compressed form which is itself a Huffman */
/* encoding of the lengths of all the code strings (in ascending order by */
/* source values). The actual code strings are reconstructed from the */
/* lengths in the inflate process, as described in the deflate */
/* specification. */

/* REFERENCES */
/* Deutsch, L.P.,"'Deflate' Compressed Data Format Specification". */
/* Available in ftp.uu.net:/pub/archiving/zip/doc/deflate-1.1.doc */
/* Storer, James A. */
/* Data Compression: Methods and Theory, pp. 49-50. */
/* Computer Science Press, 1988. ISBN 0-7167-8156-5. */
/* Sedgewick, R. */
/* Algorithms, p290. */
/* Addison-Wesley, 1983. ISBN 0-201-06672-6. */

/* @(#) $Id$ */

/* #define GEN_TREES_H */

#include "zdtree.h"
#include "zdbits.h"


/* Constants */

static const uch extra_lbits[LENGTH_CODES] /* extra bits for each length code */
   = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};

static const uch extra_dbits[D_CODES] /* extra bits for each distance code */
   = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};

static const uch extra_blbits[BL_CODES]/* extra bits for each bit length code */
   = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,3,7};

/* The lengths of the bit length codes are sent in order of decreasing */
/* probability, to avoid transmitting the lengths for unused bit length */
/* codes. */
static const uch bl_order[BL_CODES]
   = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

/* Local data. These are constant tables in the code resource. */

/* Only the encoder uses this table. At windowBits <= 14, distance-1 is <= */
/* 16383, hence the maximum index is 256 + 127. Inflate's 32 KiB window is */
/* independent and its tables are not affected. */
#if MAX_WBITS <= 14
#define DIST_CODE_LEN 384
#else
#define DIST_CODE_LEN 512
#endif

/* Static trees and the code tables (generated with -DGEN_TREES_H) */
#  include "trees.h"

/* Map a distance - 1 to a distance code. The argument must not have side */
/* effects. _dist_code[256] and _dist_code[257] are never used. */
#define d_code(dist) \
   ((dist) < 256 ? _dist_code[dist] : _dist_code[256+((dist)>>7)])

/* Block headers and alignment are not per symbol: share one copy of the bit */
/* writer here. compress_block uses its own local writer. */
static void blockBits(deflate_state *s, unsigned value, int length)
{
    send_bits(s, value, length);
}
#undef send_bits
#define send_bits(s, value, length) blockBits((s), (value), (length))

/* Flush the bit buffer, keeping at most 7 bits in it. */
static void bi_flush(deflate_state *s) {
    if (s->bi_valid == 16) {
        put_short(s, s->bi_buf);
        s->bi_buf = 0;
        s->bi_valid = 0;
    } else if (s->bi_valid >= 8) {
        put_byte(s, (Byte)s->bi_buf);
        s->bi_buf >>= 8;
        s->bi_valid -= 8;
    }
}

/* Flush the bit buffer and align the output on a byte boundary */
static void bi_windup(deflate_state *s) {
    if (s->bi_valid > 8) {
        put_short(s, s->bi_buf);
    } else if (s->bi_valid > 0) {
        put_byte(s, (Byte)s->bi_buf);
    }
    s->bi_buf = 0;
    s->bi_valid = 0;
}

/* Set the tree pointers from dyn_ltree, which lockWork sets. ZdTrees is in */
/* the movable pending block, so do this again in each locked operation. */
static void bindTrees(deflate_state *s) {
    ZdTrees *trees = (ZdTrees *)s->dyn_ltree;
    s->l_desc.dyn_tree = s->dyn_ltree;
    s->dyn_dtree = s->d_desc.dyn_tree = trees->dyn_dtree;
    s->bl_tree = s->bl_desc.dyn_tree = trees->bl_tree;
    s->bl_count = trees->bl_count;
    s->heap = trees->heap;
    s->depth = trees->depth;
}

/* Initialize a new block: clear the frequencies of all trees */
static void init_block(deflate_state *s) {
    int n; /* iterates over tree elements */
    ct_data *tree;

    /* Initialize the trees. */
    tree = s->dyn_ltree;
    for (n = 0; n < L_CODES;  ++n) tree[n].Freq = 0;
    tree[END_BLOCK].Freq = 1;
    tree = s->dyn_dtree;
    for (n = 0; n < D_CODES;  ++n) tree[n].Freq = 0;
    tree = s->bl_tree;
    for (n = 0; n < BL_CODES; ++n) tree[n].Freq = 0;

    s->opt_len = s->static_len = 0L;
    s->sym_next = 0;
}

/* Initialize the tree data structures for a new zlib stream. */
void ZLIB_INTERNAL _tr_init(deflate_state *s) {

    bindTrees(s);
    s->l_desc.stat_desc = Z_NULL;
    s->d_desc.stat_desc = Z_NULL;
    s->bl_desc.stat_desc = Z_NULL;

    s->bi_buf = 0;
    s->bi_valid = 0;

    /* Initialize the first block of the first file: */
    init_block(s);
}

/* Send a stored block */
void ZLIB_INTERNAL _tr_stored_block(deflate_state *s, charf *buf,
                                    ulg stored_len, int last) {
    send_bits(s, (STORED_BLOCK<<1) + last, 3);  /* send block type */
    bi_windup(s);        /* align on byte boundary */
    put_short(s, (ush)stored_len);
    put_short(s, (ush)~stored_len);
    if (stored_len)
        zmemcpy(s->pending_buf + s->pending, (Bytef *)buf, stored_len);
    s->pending += stored_len;
}

/* Flush the bits in the bit buffer to pending output (leaves at most 7 */
/* bits) */
void ZLIB_INTERNAL _tr_flush_bits(deflate_state *s) {
    bi_flush(s);
}

/* Send one empty static block to give enough lookahead for inflate. This */
/* takes 10 bits, of which 7 may remain in the bit buffer. */
void ZLIB_INTERNAL _tr_align(deflate_state *s) {
    send_bits(s, STATIC_TREES<<1, 3);
    send_code(s, END_BLOCK, static_ltree);
    bi_flush(s);
}

/* Count the length and distance codes of the current block. The tally */
/* stores only the symbols; literal frequencies are counted there. */
static void count_matches(deflate_state *s) {
    uchf *sym = s->sym_buf;
    unsigned end = s->sym_next;
    unsigned sx;
    unsigned dist;
    ct_data *ltree = s->dyn_ltree;
    ct_data *dtree = s->dyn_dtree;

    for (sx = 0; sx < end; sx += 3) {
        dist = sym[sx] | ((unsigned)sym[sx + 1] << 8);
        if (dist == 0) continue;
        --dist;
        ltree[_length_code[sym[sx + 2]] + LITERALS + 1].Freq++;
        dtree[d_code(dist)].Freq++;
    }
}

/* Bit writer on local copies of bi_buf, bi_valid and the pending pointer. */
/* Same result as send_bits; the state is written back once per block. */
#define put_bits(value, length) { \
    int len_ = (length); \
    unsigned val_ = (unsigned)(value); \
    if (bv > (int)Buf_size - len_) { \
        if (bv < Buf_size) \
            bb |= (ush)(val_ << bv); \
        *dst++ = (uch)bb; \
        *dst++ = (uch)(bb >> 8); \
        bb = (ush)val_ >> (Buf_size - bv); \
        bv += len_ - Buf_size; \
    } else { \
        bb |= (ush)(val_ << bv); \
        bv += len_; \
    } \
}

/* Send the code of symbol c of a tree */
#define put_code(c, tree) put_bits(tree[c].Code, tree[c].Len)

/* Send the block data compressed using the given Huffman trees */
static void compress_block(deflate_state *s, const ct_data *ltree,
                          const ct_data *dtree) {
    unsigned dist;      /* distance of matched string */
    int lc;             /* match length - MIN_MATCH */
    unsigned sx = 0;    /* running index in symbol buffers */
    unsigned code;      /* the code to send */
    int extra;          /* number of extra bits to send */
    uchf *sym = s->sym_buf;
    unsigned end = s->sym_next;
    uchf *symEnd = sym + end;
    uchf *dst = s->pending_buf + s->pending;    /* out is an _asm instruction */
    ush bb = s->bi_buf;
    int bv = s->bi_valid;

    for (;;) {
        /* 8086 code: send a run of literals with the bit buffer in DX and */
        /* the bit count in CL. It stops at a match or at the end of the */
        /* symbols. sym_buf and the output are in the pending block (ES); */
        /* ltree is static in the code or dynamic in the pending block (DS). */
        /* Same result as put_code: bv stays 0..16, a full buffer is written */
        /* LSB first. A shift by 16 gives 0 on the 8086 and on later CPUs. */
        _asm {
            push    ds
            les     di, dst             /* ES:DI = output */
            mov     si, word ptr sym    /* ES:SI = sym + sx */
            add     si, sx
            mov     ds, word ptr ltree+2    /* DS = segment of ltree */
            mov     dx, bb              /* DX = bit buffer */
            mov     cx, bv              /* CL = valid bits, CH = 0 */
            cld                         /* stosw writes ascending addresses */
        cb_next:
            cmp     si, word ptr symEnd
            jae     short cb_done       /* end of the symbols */
            cmp     word ptr es:[si], 0
            jne     short cb_done       /* distance != 0: C sends the match */
            mov     bl, es:[si+2]       /* BX = offset of ltree[literal] */
            xor     bh, bh
            shl     bx, 1
            shl     bx, 1
            add     bx, word ptr ltree
            add     si, 3
            mov     ax, [bx]            /* bb |= Code << bv */
            shl     ax, cl
            or      dx, ax
            add     cl, [bx+2]          /* bv += Len */
            cmp     cl, 16
            jbe     short cb_next       /* the code fits in the bit buffer */
            mov     ax, dx              /* buffer full: write 16 bits, LSB first */
            stosw
            sub     cl, 16              /* CH = bits of the code that did not fit */
            mov     ch, cl
            mov     cl, [bx+2]          /* bb = Code >> (Len - CH) */
            sub     cl, ch
            mov     dx, [bx]
            shr     dx, cl
            mov     cl, ch              /* bv = CH */
            jmp     short cb_next
        cb_done:
            pop     ds
            xor     ch, ch
            mov     bv, cx
            mov     bb, dx
            mov     word ptr dst, di
            sub     si, word ptr sym
            mov     sx, si
        }
        if (sx >= end) break;

        /* A match: lc is the match length - MIN_MATCH. Fixed offsets and */
        /* one add: smaller than three sx++ under -d2. */
        dist = sym[sx];
        dist += (unsigned)sym[sx + 1] << 8;
        lc = sym[sx + 2];
        sx += 3;
        code = _length_code[lc];
        put_code(code + LITERALS + 1, ltree);   /* send length code */
        extra = extra_lbits[code];
        if (extra != 0) {
            lc -= base_length[code];
            put_bits(lc, extra);       /* send the extra length bits */
        }
        --dist; /* dist is now the match distance - 1 */
        code = d_code(dist);
        Assert (code < D_CODES, "bad d_code");

        put_code(code, dtree);       /* send the distance code */
        extra = extra_dbits[code];
        if (extra != 0) {
            dist -= (unsigned)base_dist[code];
            put_bits(dist, extra); /* send the extra bits */
        }

        /* Check for no overlay of pending_buf on needed symbols */
        Assert((unsigned)(dst - s->pending_buf) < s->lit_bufsize + sx,
               "pendingBuf overflow");
    }

    put_code(END_BLOCK, ltree);
    s->pending = (word)(dst - s->pending_buf);
    s->bi_buf = bb;
    s->bi_valid = bv;
}
#undef put_code
#undef put_bits

/* Determine the best encoding for the current block: dynamic trees, static */
/* trees or store, and write out the encoded block. */
void ZLIB_INTERNAL _tr_flush_block(deflate_state *s, charf *buf,
                                   ulg stored_len, int last) {
    ulg opt_lenb, static_lenb; /* opt_len and static_len in bytes */
    int max_blindex = 0;  /* index of last bit length code of non zero freq */

    bindTrees(s);

    /* Build the Huffman trees unless a stored block is forced */
    if (s->level > 0) {

        /* The caller resource remains locked while the builder uses these */
        /* descriptors. Do not retain their addresses between API calls. */
        static_tree_desc ldesc, ddesc, bdesc;
        count_matches(s);
        ldesc.static_tree = static_ltree;
        ldesc.extra_bits = extra_lbits;
        ldesc.extra_base = LITERALS + 1;
        ldesc.elems = L_CODES;
        ldesc.max_length = MAX_BITS;
        ddesc.static_tree = static_dtree;
        ddesc.extra_bits = extra_dbits;
        ddesc.extra_base = 0;
        ddesc.elems = D_CODES;
        ddesc.max_length = MAX_BITS;
        bdesc.static_tree = Z_NULL;
        bdesc.extra_bits = extra_blbits;
        bdesc.extra_base = 0;
        bdesc.elems = BL_CODES;
        bdesc.max_length = MAX_BL_BITS;
        s->l_desc.stat_desc = &ldesc;
        s->d_desc.stat_desc = &ddesc;
        s->bl_desc.stat_desc = &bdesc;
        max_blindex = zdBuildTrees(s, bl_order);
        s->l_desc.stat_desc = Z_NULL;
        s->d_desc.stat_desc = Z_NULL;
        s->bl_desc.stat_desc = Z_NULL;

        /* Determine the best encoding. Compute the block lengths in bytes. */
        opt_lenb = (s->opt_len + 3 + 7) >> 3;
        static_lenb = (s->static_len + 3 + 7) >> 3;

        Tracev((stderr, "\nopt %lu(%lu) stat %lu(%lu) stored %lu lit %u ",
                opt_lenb, s->opt_len, static_lenb, s->static_len, stored_len,
                s->sym_next / 3));

        if (static_lenb <= opt_lenb)
            opt_lenb = static_lenb;

    } else {
        Assert(buf != (char*)0, "lost buf");
        opt_lenb = static_lenb = stored_len + 5; /* force a stored block */
    }

    /* 4: two words for the lengths */
    if (stored_len + 4 <= opt_lenb && buf != (char*)0) {
        /* The test buf != NULL is only necessary if LIT_BUFSIZE > WSIZE. */
        /* Otherwise we can't have processed more than WSIZE input bytes */
        /* since the last block flush, because compression would have been */
        /* successful. If LIT_BUFSIZE <= WSIZE, it is never too late to */
        /* transform a block into a stored block. */
        _tr_stored_block(s, buf, stored_len, last);

    } else if (static_lenb == opt_lenb) {
        send_bits(s, (STATIC_TREES<<1) + last, 3);
        compress_block(s, (const ct_data *)static_ltree,
                       (const ct_data *)static_dtree);
    } else {
        send_bits(s, (DYN_TREES<<1) + last, 3);
        zdSendTrees(s, s->l_desc.max_code + 1, s->d_desc.max_code + 1,
                    max_blindex + 1, bl_order);
        compress_block(s, (const ct_data *)s->dyn_ltree,
                       (const ct_data *)s->dyn_dtree);
    }
    Assert (s->compressed_len == s->bits_sent, "bad compressed size");
    /* The above check is made mod 2^32, for files larger than 512 MB and */
    /* uLong implemented on 32 bits. */
    init_block(s);

    if (last) {
        bi_windup(s);
    }
    Tracev((stderr,"\ncomprlen %lu(%lu) ", s->compressed_len >> 3,
           s->compressed_len - 7*(ulg)last));
}

