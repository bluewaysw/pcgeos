/* Internal block flush macros of the deflate strategies. */
/* They add no calls to the symbol loops. */
#ifndef ZD_FLUSH_H
#define ZD_FLUSH_H

/* Flush the current block, with given end-of-file flag */
#define FLUSH_BLOCK_ONLY(s,last) zdFlushBlock((s),(last))

/* Same but force premature exit if necessary */
#define FLUSH_BLOCK(s, last) { \
   FLUSH_BLOCK_ONLY(s, last); \
   if (s->strm->avail_out == 0) { \
      if (!(last)) return need_more; \
      if (s->pending != 0 || s->wrap != 0) return finish_started; \
   } \
}

#endif
