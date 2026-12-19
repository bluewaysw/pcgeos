/* Internal PC/GEOS configuration; not part of the public zlib API.
 * Based on zutil.h, Copyright (C) 1995-1998 Jean-loup Gailly.
 * For distribution terms see zlib.h. Modified for PC/GEOS.
 */
#ifndef Z_INTERNAL_CONFIG_H
#define Z_INTERNAL_CONFIG_H

        /* common constants */

/* The encoder limit must not restrict the supported Deflate history. */
#define Z_INFLATE_MAX_WBITS 15
#define DEF_WBITS Z_INFLATE_MAX_WBITS

/* Default memLevel for deflateInit and gzip. 6 gives a deflate work set */
/* of about 100 KB instead of 132 KB with 7, for a small loss in ratio. */
#if MAX_MEM_LEVEL >= 6
#  define DEF_MEM_LEVEL 6
#else
#  define DEF_MEM_LEVEL  MAX_MEM_LEVEL
#endif

#define STORED_BLOCK 0
#define STATIC_TREES 1
#define DYN_TREES    2
/* The three kinds of block type */

#define MIN_MATCH  3
#define MAX_MATCH  258
/* The minimum and maximum match lengths */

#define PRESET_DICT 0x20 /* preset dictionary flag in zlib header */

/* Preserve the legacy GZIP OS identifier. */
#ifndef OS_CODE
#define OS_CODE 0x03
#endif

#endif
