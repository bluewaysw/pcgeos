/* Internal Huffman interface, derived from zlib 1.4 trees.c.
 * Copyright (C) 1995-2026 Jean-loup Gailly. Modified for PC/GEOS.
 * See zlib.h for distribution terms. */
#ifndef ZD_TREE_H
#define ZD_TREE_H
#include "deflate.h"
#define MAX_BL_BITS 7
/* Bit length codes must not exceed MAX_BL_BITS bits */

#define END_BLOCK 256
/* end of block literal code */

#define REP_3_6      16
/* repeat previous bit length 3-6 times (2 bits of repeat count) */

#define REPZ_3_10    17
/* repeat a zero length 3-10 times  (3 bits of repeat count) */

#define REPZ_11_138  18
/* repeat a zero length 11-138 times  (7 bits of repeat count) */

int zdBuildTrees(deflate_state *s, const uch *blOrder);
void zdSendTrees(deflate_state *s, int lcodes, int dcodes,
                 int blcodes, const uch *bl_order);
#endif
