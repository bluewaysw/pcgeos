/* Altered for PC/GEOS, based on zlib 1.4. The public GEOS ABI is the */
/* same; movable work buffers and resource-local hot paths. */
/* trees.c -- output deflated data using Huffman coding
 * Copyright (C) 1995-2026 Jean-loup Gailly
 * detect_data_type() function provided freely by Cosmin Truta, 2006
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* Huffman tree construction (DEFTREE resource): one call from TREES per */
/* block. */
#include "zdtree.h"
#include "zdbits.h"

/* Reverse the first len bits of a code, using straightforward code (a */
/* faster method would use a table) */
/* IN assertion: 1 <= len <= 15 */
static unsigned bi_reverse(unsigned code, int len) {
    unsigned res = 0;
    do {
        res |= code & 1;
        code >>= 1, res <<= 1;
    } while (--len > 0);
    return res >> 1;
}

/* Generate the codes for a given tree and bit counts (which need not be */
/* optimal). */
/* IN assertion: the array bl_count contains the bit length statistics for */
/*   the given tree and the field len is set for all tree elements. */
/* OUT assertion: the field code is set for all tree elements of non zero */
/*   code length. */
static void gen_codes(ct_data *tree, int max_code, ushf *bl_count) {
    ush next_code[MAX_BITS+1]; /* next code value for each bit length */
    unsigned code = 0;         /* running code value */
    int bits;                  /* bit index */
    int n;                     /* code index */

    /* The distribution counts are first used to generate the code values */
    /* without bit reversal. */
    for (bits = 1; bits <= MAX_BITS; ++bits) {
        code = (code + bl_count[bits - 1]) << 1;
        next_code[bits] = (ush)code;
    }
    /* Check that the bit counts in bl_count are consistent. The last code */
    /* must be all ones. */
    Assert (code + bl_count[MAX_BITS] - 1 == (1 << MAX_BITS) - 1,
            "inconsistent bit counts");
    Tracev((stderr,"\ngen_codes: max_code %d ", max_code));

    for (n = 0;  n <= max_code; ++n) {
        int len = tree[n].Len;
        if (len == 0) continue;
        /* Now reverse the bits */
        tree[n].Code = (ush)bi_reverse(next_code[len]++, len);

        Tracecv(tree != static_ltree, (stderr,"\nn %3d %c l %2d c %4x (%x) ",
            n, (isgraph(n & 0xff) ? n : ' '), len, tree[n].Code, next_code[len] - 1));
    }
}




/* Index within the heap array of least frequent node in the Huffman tree */
#define SMALLEST 1


/* Remove the smallest element from the heap and recreate the heap with one */
/* less element. Updates heap and heap_len. */
#define pqremove(s, tree, top) \
{\
    top = heap[SMALLEST]; \
    heap[SMALLEST] = heap[s->heap_len--]; \
    pqdownheap(s, tree, SMALLEST); \
}

/* Compares to subtrees, using the tree depth as tie breaker when the */
/* subtrees have equal frequency. This minimizes the worst case length. */
#define smaller(tree, n, m, depth) \
   (tree[n].Freq < tree[m].Freq || \
   (tree[n].Freq == tree[m].Freq && depth[n] <= depth[m]))

/* Restore the heap property by moving down the tree starting at node k, */
/* exchanging a node with the smallest of its two sons if necessary, */
/* stopping when the heap property is re-established (each father smaller */
/* than its two sons). */
static void pqdownheap(deflate_state *s, ct_data *tree, int k) {
    int *heap = s->heap;
    uch *depth = s->depth;
    int v = heap[k];
    int j = k << 1;  /* left son of k */
    while (j <= s->heap_len) {
        /* Set j to the smallest of the two sons: */
        if (j < s->heap_len &&
            smaller(tree, heap[j + 1], heap[j], depth)) {
            ++j;
        }
        /* Exit if v is smaller than both sons */
        if (smaller(tree, v, heap[j], depth)) break;

        /* Exchange v with the smallest son */
        heap[k] = heap[j];  k = j;

        /* And continue down the tree, setting j to the left son of k */
        j <<= 1;
    }
    heap[k] = v;
}

/* Compute the optimal bit lengths for a tree and update the total bit */
/* length for the current block. */
/* IN assertion: the fields freq and dad are set, heap[heap_max] and above */
/* are the tree nodes sorted by increasing frequency. */
/* OUT assertions: the field len is set to the optimal bit length, the array */
/* bl_count contains the frequencies for each bit length. The length opt_len */
/* is updated; static_len is also updated if stree is not null. */
static void gen_bitlen(deflate_state *s, tree_desc *desc) {
    ct_data *tree        = desc->dyn_tree;
    int max_code         = desc->max_code;
    const ct_data *stree = desc->stat_desc->static_tree;
    const uchf *extra    = desc->stat_desc->extra_bits;
    int base             = desc->stat_desc->extra_base;
    int max_length       = desc->stat_desc->max_length;
    int h;              /* heap index */
    int n, m;           /* iterate over the tree elements */
    int bits;           /* bit length */
    int xbits;          /* extra bits */
    ush f;              /* frequency */
    int overflow = 0;   /* number of elements with bit length too large */
    int *heap = s->heap;
    ush *bl_count = s->bl_count;

    for (bits = 0; bits <= MAX_BITS; ++bits) bl_count[bits] = 0;

    /* In a first pass, compute the optimal bit lengths (which may overflow */
    /* in the case of the bit length tree). */
    tree[heap[s->heap_max]].Len = 0; /* root of the heap */

    for (h = s->heap_max + 1; h < HEAP_SIZE; ++h) {
        n = heap[h];
        bits = tree[tree[n].Dad].Len + 1;
        if (bits > max_length) bits = max_length, ++overflow;
        tree[n].Len = (ush)bits;
        /* We overwrite tree[n].Dad which is no longer needed */

        if (n > max_code) continue; /* not a leaf node */

        bl_count[bits]++;
        xbits = 0;
        if (n >= base) xbits = extra[n - base];
        f = tree[n].Freq;
        s->opt_len += (ulg)f * (unsigned)(bits + xbits);
        if (stree) s->static_len += (ulg)f * (unsigned)(stree[n].Len + xbits);
    }
    if (overflow == 0) return;

    Tracev((stderr,"\nbit length overflow\n"));
    /* This happens for example on obj2 and pic of the Calgary corpus */

    /* Find the first bit length which could increase: */
    do {
        bits = max_length - 1;
        while (bl_count[bits] == 0) --bits;
        bl_count[bits]--;        /* move one leaf down the tree */
        bl_count[bits + 1] += 2; /* move one overflow item as its brother */
        bl_count[max_length]--;
        /* The brother of the overflow item also moves one step up, but this */
        /* does not affect bl_count[max_length] */
        overflow -= 2;
    } while (overflow > 0);

    /* Now recompute all bit lengths, scanning in increasing frequency. h is */
    /* still equal to HEAP_SIZE. (It is simpler to reconstruct all lengths */
    /* instead of fixing only the wrong ones. This idea is taken from 'ar' */
    /* written by Haruhiko Okumura.) */
    for (bits = max_length; bits != 0; --bits) {
        n = bl_count[bits];
        while (n != 0) {
            m = heap[--h];
            if (m > max_code) continue;
            if ((unsigned) tree[m].Len != (unsigned) bits) {
                Tracev((stderr,"code %d bits %d->%d\n", m, tree[m].Len, bits));
                s->opt_len += ((ulg)bits - tree[m].Len) * tree[m].Freq;
                tree[m].Len = (ush)bits;
            }
            --n;
        }
    }
}


/* Construct one Huffman tree and assigns the code bit strings and lengths. */
/* Update the total bit length for the current block. */
/* IN assertion: the field freq is set for all tree elements. */
/* OUT assertions: the fields len and code are set to the optimal bit length */
/* and corresponding code. The length opt_len is updated; static_len is also */
/* updated if stree is not null. The field max_code is set. */
static void build_tree(deflate_state *s, tree_desc *desc) {
    ct_data *tree         = desc->dyn_tree;
    const ct_data *stree  = desc->stat_desc->static_tree;
    int elems             = desc->stat_desc->elems;
    int n, m;          /* iterate over heap elements */
    int max_code = -1; /* largest code with non zero frequency */
    int node;          /* new node being created */
    int *heap = s->heap;
    uch *depth = s->depth;

    /* Construct the initial heap, with least frequent element in */
    /* heap[SMALLEST]. The sons of heap[n] are heap[2*n] and heap[2*n + 1]. */
    /* heap[0] is not used. */
    s->heap_len = 0, s->heap_max = HEAP_SIZE;

    for (n = 0; n < elems; ++n) {
        if (tree[n].Freq != 0) {
            heap[++(s->heap_len)] = max_code = n;
            depth[n] = 0;
        } else {
            tree[n].Len = 0;
        }
    }

    /* The pkzip format requires that at least one distance code exists, and */
    /* that at least one bit should be sent even if there is only one */
    /* possible code. So to avoid special checks later on we force at least */
    /* two codes of non zero frequency. */
    while (s->heap_len < 2) {
        node = heap[++(s->heap_len)] = (max_code < 2 ? ++max_code : 0);
        tree[node].Freq = 1;
        depth[node] = 0;
        s->opt_len--; if (stree) s->static_len -= stree[node].Len;
        /* node is 0 or 1 so it does not have extra bits */
    }
    desc->max_code = max_code;

    /* The elements heap[heap_len/2 + 1 .. heap_len] are leaves of the tree, */
    /* establish sub-heaps of increasing lengths: */
    for (n = s->heap_len/2; n >= 1; --n) pqdownheap(s, tree, n);

    /* Construct the Huffman tree by repeatedly combining the least two */
    /* frequent nodes. */
    node = elems;              /* next internal node of the tree */
    do {
        pqremove(s, tree, n);  /* n = node of least frequency */
        m = heap[SMALLEST]; /* m = node of next least frequency */

        heap[--(s->heap_max)] = n; /* keep the nodes sorted by frequency */
        heap[--(s->heap_max)] = m;

        /* Create a new node father of n and m */
        tree[node].Freq = tree[n].Freq + tree[m].Freq;
        depth[node] = (uch)((depth[n] >= depth[m] ?
                                depth[n] : depth[m]) + 1);
        tree[n].Dad = tree[m].Dad = (ush)node;
        /* and insert the new node in the heap */
        heap[SMALLEST] = node++;
        pqdownheap(s, tree, SMALLEST);

    } while (s->heap_len >= 2);

    heap[--(s->heap_max)] = heap[SMALLEST];

    /* At this point, the fields freq and dad are set. We can now generate */
    /* the bit lengths. */
    gen_bitlen(s, (tree_desc *)desc);

    /* The field len is now set, we can generate the bit codes */
    gen_codes ((ct_data *)tree, max_code, s->bl_count);
}

/* Scan a literal or distance tree to determine the frequencies of the codes */
/* in the bit length tree. */
static void scan_tree(deflate_state *s, ct_data *tree, int max_code) {
    int n;                     /* iterates over all tree elements */
    int prevlen = -1;          /* last emitted length */
    int curlen;                /* length of current code */
    int nextlen = tree[0].Len; /* length of next code */
    int count = 0;             /* repeat count of the current code */
    int max_count = 7;         /* max repeat count */
    int min_count = 4;         /* min repeat count */
    ct_data *bl = s->bl_tree;

    if (nextlen == 0) max_count = 138, min_count = 3;
    tree[max_code + 1].Len = (ush)0xffff; /* guard */

    for (n = 0; n <= max_code; ++n) {
        curlen = nextlen; nextlen = tree[n + 1].Len;
        if (++count < max_count && curlen == nextlen) {
            continue;
        } else if (count < min_count) {
            bl[curlen].Freq += (ush)count;
        } else if (curlen != 0) {
            if (curlen != prevlen) bl[curlen].Freq++;
            bl[REP_3_6].Freq++;
        } else if (count <= 10) {
            bl[REPZ_3_10].Freq++;
        } else {
            bl[REPZ_11_138].Freq++;
        }
        count = 0; prevlen = curlen;
        if (nextlen == 0) {
            max_count = 138, min_count = 3;
        } else if (curlen == nextlen) {
            max_count = 6, min_count = 3;
        } else {
            max_count = 7, min_count = 4;
        }
    }
}

/* Construct the Huffman tree for the bit lengths and return the index in */
/* bl_order of the last bit length code to send. */
static int build_bl_tree(deflate_state *s, const uch *blOrder) {
    int max_blindex;  /* index of last bit length code of non zero freq */

    /* Determine the bit length frequencies for literal and distance trees */
    scan_tree(s, (ct_data *)s->dyn_ltree, s->l_desc.max_code);
    scan_tree(s, (ct_data *)s->dyn_dtree, s->d_desc.max_code);

    /* Build the bit length tree: */
    build_tree(s, (tree_desc *)(&(s->bl_desc)));
    /* opt_len now includes the length of the tree representations, except */
    /* the lengths of the bit lengths codes and the 5 + 5 + 4 bits for the */
    /* counts. */

    /* Determine the number of bit length codes to send. The pkzip format */
    /* requires that at least 4 bit length codes be sent. (appnote.txt says */
    /* 3 but the actual value used is 4.) */
    for (max_blindex = BL_CODES-1; max_blindex >= 3; --max_blindex) {
        if (s->bl_tree[blOrder[max_blindex]].Len != 0) break;
    }
    /* Update opt_len to include the bit length tree and counts */
    s->opt_len += 3*((ulg)max_blindex + 1) + 5 + 5 + 4;
    Tracev((stderr, "\ndyn trees: dyn %lu, stat %lu",
            s->opt_len, s->static_len));

    return max_blindex;
}

/* Check if the data type is TEXT or BINARY, using the following */
/* algorithm: */
/* - TEXT if the two conditions below are satisfied: */
/*   a) There are no non-portable control characters belonging to the */
/*      "block list" (0..6, 14..25, 28..31). */
/*   b) There is at least one printable character belonging to the */
/*      "allow list" (9 {TAB}, 10 {LF}, 13 {CR}, 32..255). */
/* - BINARY otherwise. */
/* - The following partially-portable control characters form a */
/*   "gray list" that is ignored in this detection algorithm: */
/*   (7 {BEL}, 8 {BS}, 11 {VT}, 12 {FF}, 26 {SUB}, 27 {ESC}). */
/* IN assertion: the fields Freq of dyn_ltree are set. */
static int detect_data_type(deflate_state *s) {
    /* block_mask is the bit mask of block-listed bytes */
    /* set bits 0..6, 14..25, and 28..31 */
    /* 0xf3ffc07f = binary 11110011111111111100000001111111 */
    unsigned long block_mask = 0xf3ffc07fUL;
    int n;
    ct_data *tree = s->dyn_ltree;

    /* Check for non-textual ("block-listed") bytes. */
    for (n = 0; n <= 31; ++n, block_mask >>= 1)
        if ((block_mask & 1) && (tree[n].Freq != 0))
            return Z_BINARY;

    /* Check for textual ("allow-listed") bytes. */
    if (tree[9].Freq != 0 || tree[10].Freq != 0
            || tree[13].Freq != 0)
        return Z_ASCII;
    for (n = 32; n < LITERALS; ++n)
        if (tree[n].Freq != 0)
            return Z_ASCII;

    /* There are no "block-listed" or "allow-listed" bytes: this stream */
    /* either is empty or has tolerated ("gray-listed") bytes only. */
    return Z_BINARY;
}

/* Set the data type on the first block, build the literal, distance and */
/* bit length trees and return the index of the last bit length code */
int zdBuildTrees(deflate_state *s, const uch *blOrder) {
    if (s->strm->data_type == Z_UNKNOWN)
        s->strm->data_type = detect_data_type(s);
    build_tree(s, &s->l_desc);
    build_tree(s, &s->d_desc);
    return build_bl_tree(s, blOrder);
}

/* Dynamic Huffman header output, from zlib 1.4 trees.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly. Modified for PC/GEOS.
 * See zlib.h for distribution terms. */

/* Header output is per block, not per input symbol. Share the macro body */
/* locally to avoid multiple copies of the pending-buffer bit writer. */
static void headerBits(deflate_state *s, unsigned value, int length)
{
    send_bits(s, value, length);
}
#undef send_bits
#define send_bits(s, value, length) headerBits((s), (value), (length))

/* Send a literal or distance tree in compressed form, using the codes in */
/* bl_tree. */
static void send_tree(deflate_state *s, ct_data *tree, int max_code) {
    int n;                     /* iterates over all tree elements */
    int prevlen = -1;          /* last emitted length */
    int curlen;                /* length of current code */
    int nextlen = tree[0].Len; /* length of next code */
    int count = 0;             /* repeat count of the current code */
    int max_count = 7;         /* max repeat count */
    int min_count = 4;         /* min repeat count */
    ct_data *bl = s->bl_tree;

    /* tree[max_code + 1].Len = -1; */  /* guard already set */
    if (nextlen == 0) max_count = 138, min_count = 3;

    for (n = 0; n <= max_code; ++n) {
        curlen = nextlen; nextlen = tree[n + 1].Len;
        if (++count < max_count && curlen == nextlen) {
            continue;
        } else if (count < min_count) {
            do { send_code(s, curlen, bl); } while (--count != 0);

        } else if (curlen != 0) {
            if (curlen != prevlen) {
                send_code(s, curlen, bl); --count;
            }
            Assert(count >= 3 && count <= 6, " 3_6?");
            send_code(s, REP_3_6, bl); send_bits(s, count - 3, 2);

        } else if (count <= 10) {
            send_code(s, REPZ_3_10, bl); send_bits(s, count - 3, 3);

        } else {
            send_code(s, REPZ_11_138, bl); send_bits(s, count - 11, 7);
        }
        count = 0; prevlen = curlen;
        if (nextlen == 0) {
            max_count = 138, min_count = 3;
        } else if (curlen == nextlen) {
            max_count = 6, min_count = 3;
        } else {
            max_count = 7, min_count = 4;
        }
    }
}

/* Send the header for a block using dynamic Huffman trees: the counts, the */
/* lengths of the bit length codes, the literal tree and the distance tree. */
/* IN assertion: lcodes >= 257, dcodes >= 1, blcodes >= 4. */
void zdSendTrees(deflate_state *s, int lcodes, int dcodes,
                 int blcodes, const uch *bl_order) {
    int rank;                    /* index in bl_order */

    Assert (lcodes >= 257 && dcodes >= 1 && blcodes >= 4, "not enough codes");
    Assert (lcodes <= L_CODES && dcodes <= D_CODES && blcodes <= BL_CODES,
            "too many codes");
    Tracev((stderr, "\nbl counts: "));
    send_bits(s, lcodes - 257, 5);  /* not +255 as stated in appnote.txt */
    send_bits(s, dcodes - 1,   5);
    send_bits(s, blcodes - 4,  4);  /* not -3 as stated in appnote.txt */
    for (rank = 0; rank < blcodes; ++rank) {
        Tracev((stderr, "\nbl code %2d ", bl_order[rank]));
        send_bits(s, s->bl_tree[bl_order[rank]].Len, 3);
    }
    Tracev((stderr, "\nbl tree: sent %lu", s->bits_sent));

    send_tree(s, (ct_data *)s->dyn_ltree, lcodes - 1);  /* literal tree */
    Tracev((stderr, "\nlit tree: sent %lu", s->bits_sent));

    send_tree(s, (ct_data *)s->dyn_dtree, dcodes - 1);  /* distance tree */
    Tracev((stderr, "\ndist tree: sent %lu", s->bits_sent));
}

