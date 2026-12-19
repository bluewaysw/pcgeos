/* Internal Huffman interface, derived from zlib 1.4 trees.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly. Modified for PC/GEOS.
 * See zlib.h for distribution terms. */
#ifndef ZD_TREE_H
#define ZD_TREE_H
#include "deflate.h"

/* Bit length codes must not exceed MAX_BL_BITS bits */
#define MAX_BL_BITS 7

/* end of block literal code */
#define END_BLOCK 256

/* repeat previous bit length 3-6 times (2 bits of repeat count) */
#define REP_3_6      16

/* repeat a zero length 3-10 times  (3 bits of repeat count) */
#define REPZ_3_10    17

/* repeat a zero length 11-138 times  (7 bits of repeat count) */
#define REPZ_11_138  18

/* Build the dynamic trees and return the index of the last bit length */
/* code to send (DEFTREE.c) */
int zdBuildTrees(deflate_state *s, const uch *blOrder);

/* Send the header of a block with dynamic trees (DEFTREE.c) */
void zdSendTrees(deflate_state *s, int lcodes, int dcodes,
                 int blcodes, const uch *bl_order);
#endif
