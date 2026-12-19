/* inffast.h -- header to use inffast.c
 * Copyright (C) 1995-2003, 2010 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

/* WARNING: this file should *not* be used by applications. It is
   part of the implementation of the compression library and is
   subject to change. Applications should only use zlib.h.
 */

void ZLIB_INTERNAL inflate_fast(z_streamp strm, unsigned start);

/* Error messages that inflate() and inflate_fast() both use: one copy in fixed memory (INFLATE.c). */
extern const char inflate_msg_too_far[];
extern const char inflate_msg_dist_code[];
extern const char inflate_msg_lit_code[];
