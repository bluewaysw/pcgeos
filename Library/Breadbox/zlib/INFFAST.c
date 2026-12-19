/* inffast.c -- fast decoding
 * Copyright (C) 1995-2026 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h
 */

#include "zutil.h"
#include "inftrees.h"
#include "inflate.h"
#include "inffast.h"

#ifdef ASMINF
#  pragma message("Assembler code may have bugs -- use at your own risk")
#else

/*
   Decode literal, length, and distance codes and write out the resulting
   literal and match bytes until either not enough input or output is
   available, an end-of-block is encountered, or a data error is encountered.
   When large enough input and output buffers are supplied to inflate(), for
   example, a 16K input buffer and a 64K output buffer, more than 95% of the
   inflate execution time is spent in this routine.

   Entry assumptions:

        state->mode == LEN
        strm->avail_in >= 6
        strm->avail_out >= 258 (C code), >= 1 with USE_ASSEMBLER_IMPLEMENTATION
        start >= strm->avail_out
        state->bits < 8

   On return, state->mode is one of:

        LEN -- ran out of enough output space or enough available input
        MATCH -- the _asm block: a match does not fit in the output space,
                 inflate() copies the remaining bytes
        TYPE -- reached end of block code, inflate() to interpret next block
        BAD -- error in block data

   Notes:

    - The maximum input bits used by a length/distance pair is 15 bits for the
      length code, 5 bits for the length extra, 15 bits for the distance code,
      and 13 bits for the distance extra.  This totals 48 bits, or six bytes.
      Therefore if strm->avail_in >= 6, then there is enough input to avoid
      checking for available input while decoding.

    - The maximum bytes that a single length/distance pair can output is 258
      bytes, which is the maximum length that can be coded.  inflate_fast()
      requires strm->avail_out >= 258 for each loop to avoid checking for
      output space.  The _asm block checks the output space for each match
      instead, thus it does not need the 258 bytes.
 */
void ZLIB_INTERNAL inflate_fast(z_streamp strm, unsigned start) {
    struct inflate_state FAR *state;
    z_const unsigned char FAR *in;      /* local strm->next_in */
    z_const unsigned char FAR *last;    /* have enough input while in < last */
    unsigned char FAR *out;     /* local strm->next_out */
    unsigned char FAR *beg;     /* inflate()'s initial strm->next_out */
    unsigned char FAR *end;     /* while out < end, enough space available */
#ifdef INFLATE_STRICT
    unsigned dmax;              /* maximum distance from zlib header */
#endif
    unsigned wsize;             /* window size or zero if not using window */
    unsigned whave;             /* valid bytes in the window */
    unsigned wnext;             /* window write index */
    unsigned char FAR *window;  /* allocated sliding window, if wsize != 0 */
    unsigned long hold;         /* local strm->hold */
    unsigned bits;              /* local strm->bits */
    code const FAR *lcode;      /* local strm->lencode */
    code const FAR *dcode;      /* local strm->distcode */
    unsigned lmask;             /* mask for first level of length codes */
    unsigned dmask;             /* mask for first level of distance codes */
#ifndef USE_ASSEMBLER_IMPLEMENTATION
    code const *here;           /* retrieved table entry */
#endif
    unsigned op;                /* code bits, operation, extra bits, or */
                                /*  window position, window bytes to copy */
    unsigned len;               /* match length, unused bytes */
    unsigned dist;              /* match distance */
    unsigned char FAR *from;    /* where to copy match from */
#ifdef USE_ASSEMBLER_IMPLEMENTATION
    unsigned char FAR *dst;     /* out for the _asm blocks, out is an instruction name there */
    z_const unsigned char FAR *inp; /* in for the _asm block, in is an instruction name there */
    unsigned begofs;            /* offset of beg */
    unsigned lastofs;           /* offset of last */
    unsigned endofs;            /* offset of end */
    unsigned lofs;              /* offset of lcode */
    unsigned dofs;              /* offset of dcode */
    unsigned tabseg;            /* segment of lcode and dcode */
    /* The _asm block sets the next variables; the initial values stop warning W200. */
    unsigned exitc = 0;         /* 0 end of input or output, 1 window, 2 end-of-block, 3 and 4 bad code, 5 no space */
    unsigned opv = 0;           /* number of extra bits */
    unsigned valv = 0;          /* val of a table entry */
#endif

    /* copy state to local variables */
    state = (struct inflate_state FAR *)strm->state;
    in = strm->next_in;
    last = in + (strm->avail_in - 5);
    out = strm->next_out;
    beg = out - (start - strm->avail_out);
#ifdef USE_ASSEMBLER_IMPLEMENTATION
    end = out + strm->avail_out;    /* exact end: the _asm block checks the space for each match */
#else
    end = out + (strm->avail_out - 257);
#endif
#ifdef INFLATE_STRICT
    dmax = state->dmax;
#endif
    wsize = state->wsize;
    whave = state->whave;
    wnext = state->wnext;
    window = state->window;
    hold = state->hold;
    bits = state->bits;
    lcode = state->lencode;
    dcode = state->distcode;
    lmask = (1U << state->lenbits) - 1;
    dmask = (1U << state->distbits) - 1;

#ifdef USE_ASSEMBLER_IMPLEMENTATION
#if defined(INFLATE_STRICT) || defined(INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR)
#error The _asm block of inflate_fast does not support INFLATE_STRICT or INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR.
#endif
    /* The _asm block decodes literals, lengths and distances and copies matches from the output. */
    /* It returns to C for a copy from the window, for end-of-block and for an invalid code. */
    /* end is the exact end of the output; a match that does not fit goes to mode MATCH of inflate(). */
    /* Thus inflate() can call inflate_fast() with less than 258 bytes of output space. */
    /* It reads the input at the same points as the C code, thus hold, bits, in and out are the same. */
    inp = in;
    dst = out;
    begofs = (unsigned)(unsigned long)beg;
    lastofs = (unsigned)(unsigned long)last;
    endofs = (unsigned)(unsigned long)end;
    lofs = (unsigned)(unsigned long)lcode;
    dofs = (unsigned)(unsigned long)dcode;
    tabseg = (unsigned)((unsigned long)lcode >> 16);
    dist = 0;                                   /* the _asm block sets dist; the initial value stops warning W200 */
    EC_ERROR_IF((unsigned)((unsigned long)dcode >> 16) != tabseg, ERROR_INFLATE_FAST_TABLES);
    for (;;) {
        /* Registers: dx:ax hold, ch bits, cl shift count, ds:bx code tables, es:di out, si offset of in. */
        /* Refill: add bx << bits to dx:ax; the bits of hold above bits are zero, thus or is the same as add. */
        /* Drop cl bits: shift dx:ax right by cl. */
        /* PM-TODO: each refill loads ds with the input segment (up to 4 times for each symbol); keep the input in a segment register. */
        _asm {
            push    ds
            cld
            les     di, dst
            mov     si, word ptr inp
            mov     ax, word ptr hold
            mov     dx, word ptr hold+2
            mov     ch, byte ptr bits
            mov     ds, tabseg
        if_loop:                        ; refill to 15 or more bits for the length code
            cmp     ch, 15
            jae     short if_lhave
            push    ds
            mov     ds, word ptr inp+2
            mov     bx, [si]
            pop     ds
            add     si, 2
            mov     cl, ch
            push    bx
            shl     bx, cl
            or      ax, bx
            pop     bx
            neg     cl
            add     cl, 16
            shr     bx, cl
            or      dx, bx
            add     ch, 16
        if_lhave:                       ; find the lcode entry
            mov     bx, ax
            and     bx, lmask
            shl     bx, 1
            shl     bx, 1
            add     bx, lofs
        if_dolen:                       ; drop the code bits; a literal goes to the output
            mov     cl, [bx+1]
            sub     ch, cl
            push    word ptr [bx+2]
            push    word ptr [bx]
            shr     ax, cl
            mov     bx, dx
            shr     dx, cl
            neg     cl
            add     cl, 16
            shl     bx, cl
            or      ax, bx
            pop     bx
            test    bl, bl
            jnz     short if_lnotlit
            pop     bx
            mov     es:[di], bl
            inc     di
        if_next:                        ; stop at the end of the input or the output
            cmp     si, lastofs
            jae     short if_end
            cmp     di, endofs
            jae     short if_end
            jmp     short if_loop
        if_end:
            mov     exitc, 0
            jmp     if_exit
        if_lnotlit:                     ; length base, second level table, end-of-block or bad code
            test    bl, 16
            jnz     short if_len
            pop     valv
            test    bl, 64
            jnz     short if_lbad
            mov     cl, bl
            mov     bx, 1
            shl     bx, cl
            dec     bx
            and     bx, ax
            add     bx, valv
            shl     bx, 1
            shl     bx, 1
            add     bx, lofs
            jmp     short if_dolen
        if_lbad:
            mov     exitc, 3
            test    bl, 32
            jz      short if_lbadx
            mov     exitc, 2
        if_lbadx:
            jmp     if_exit
        if_len:                         ; length base: add the extra length bits
            and     bl, 15
            mov     byte ptr opv, bl
            pop     len
            mov     cl, bl
            test    cl, cl
            jz      short if_lnoext
            cmp     ch, cl
            jae     short if_lhavext
            push    ds
            mov     ds, word ptr inp+2
            mov     bl, [si]
            pop     ds
            inc     si
            xor     bh, bh
            mov     cl, ch
            push    bx
            shl     bx, cl
            or      ax, bx
            pop     bx
            neg     cl
            add     cl, 16
            shr     bx, cl
            or      dx, bx
            add     ch, 8
        if_lhavext:
            mov     cl, byte ptr opv
            mov     bx, 1
            shl     bx, cl
            dec     bx
            and     bx, ax
            add     len, bx
            sub     ch, cl
            shr     ax, cl
            mov     bx, dx
            shr     dx, cl
            neg     cl
            add     cl, 16
            shl     bx, cl
            or      ax, bx
        if_lnoext:                      ; refill to 15 or more bits for the distance code
            cmp     ch, 15
            jae     short if_dhave
            push    ds
            mov     ds, word ptr inp+2
            mov     bx, [si]
            pop     ds
            add     si, 2
            mov     cl, ch
            push    bx
            shl     bx, cl
            or      ax, bx
            pop     bx
            neg     cl
            add     cl, 16
            shr     bx, cl
            or      dx, bx
            add     ch, 16
        if_dhave:                       ; find the dcode entry
            mov     bx, ax
            and     bx, dmask
            shl     bx, 1
            shl     bx, 1
            add     bx, dofs
        if_dodist:                      ; drop the code bits
            mov     cl, [bx+1]
            sub     ch, cl
            push    word ptr [bx+2]
            push    word ptr [bx]
            shr     ax, cl
            mov     bx, dx
            shr     dx, cl
            neg     cl
            add     cl, 16
            shl     bx, cl
            or      ax, bx
            pop     bx
            pop     valv
            test    bl, 16
            jnz     short if_dbase
            jmp     if_dnotbase
        if_dbase:                       ; distance base: get up to 2 more bytes for the extra bits
            and     bl, 15
            mov     byte ptr opv, bl
            mov     bx, valv
            mov     dist, bx
            mov     cl, byte ptr opv
            cmp     ch, cl
            jae     short if_dhavext
            push    ds
            mov     ds, word ptr inp+2
            mov     bl, [si]
            pop     ds
            inc     si
            xor     bh, bh
            mov     cl, ch
            push    bx
            shl     bx, cl
            or      ax, bx
            pop     bx
            neg     cl
            add     cl, 16
            shr     bx, cl
            or      dx, bx
            add     ch, 8
            mov     cl, byte ptr opv
            cmp     ch, cl
            jae     short if_dhavext
            push    ds
            mov     ds, word ptr inp+2
            mov     bl, [si]
            pop     ds
            inc     si
            xor     bh, bh
            mov     cl, ch
            push    bx
            shl     bx, cl
            or      ax, bx
            pop     bx
            neg     cl
            add     cl, 16
            shr     bx, cl
            or      dx, bx
            add     ch, 8
        if_dhavext:                     ; add the extra distance bits, then check space and distance
            mov     cl, byte ptr opv
            mov     bx, 1
            shl     bx, cl
            dec     bx
            and     bx, ax
            add     dist, bx
            sub     ch, cl
            shr     ax, cl
            mov     bx, dx
            shr     dx, cl
            neg     cl
            add     cl, 16
            shl     bx, cl
            or      ax, bx
            mov     bx, endofs
            sub     bx, di
            cmp     bx, len
            jae     short if_dfits
            mov     exitc, 5
            jmp     short if_exit
        if_dfits:
            mov     bx, di
            sub     bx, begofs
            cmp     bx, dist
            jae     short if_dout
            mov     exitc, 1
            jmp     short if_exit
        if_dout:                        ; copy the match from the output
            push    ds
            push    si
            push    cx
            mov     si, di
            sub     si, dist
            mov     cx, len
            push    es
            pop     ds
            rep     movsb
            pop     cx
            pop     si
            pop     ds
            jmp     if_next
        if_dnotbase:                    ; second level table or bad code
            test    bl, 64
            jnz     short if_dbad
            mov     cl, bl
            mov     bx, 1
            shl     bx, cl
            dec     bx
            and     bx, ax
            add     bx, valv
            shl     bx, 1
            shl     bx, 1
            add     bx, dofs
            jmp     if_dodist
        if_dbad:
            mov     exitc, 4
        if_exit:                        ; write back in, out, hold and bits
            pop     ds
            mov     word ptr inp, si
            mov     word ptr dst, di
            mov     word ptr hold, ax
            mov     word ptr hold+2, dx
            mov     cl, ch
            xor     ch, ch
            mov     bits, cx
        }
        in = inp;
        out = dst;
        if (exitc != 1) break;                  /* 1: copy from the window */

        /* Copy from the window: dist is more than the bytes in the output. */
        op = (unsigned)(out - beg);             /* max distance in output */
        op = dist - op;                         /* distance back in window */
        if (op > whave) {
            if (INFLATE_SANE(state)) {
                strm->msg = (z_const char *)inflate_msg_too_far;
                state->mode = BAD;
                break;
            }
        }
        from = window;
        if (wnext == 0) {                       /* very common case */
            from += wsize - op;
        }
        else if (wnext < op) {                  /* wrap around window */
            from += wsize + wnext - op;
            op -= wnext;
            if (op < len) {                     /* some from end of window */
                len -= op;
                do {
                    *out++ = *from++;
                } while (--op);
                from = window;                  /* next part from start of window */
                op = wnext;
            }
        }
        else {                                  /* contiguous in window */
            from += wnext - op;
        }
        if (op > len) op = len;                 /* bytes from window */
        len -= op;                              /* bytes from output */
        /* Copy op bytes from the window, then len bytes from out - dist. */
        /* rep movsb copies forward byte by byte, thus an overlap repeats the bytes. */
        /* Registers: ds:si window or out - dist, es:di out, cx byte count. */
        dst = out;
        _asm {
            push    ds
            les     di, dst
            cld
            mov     cx, op
            jcxz    ifc_rest
            lds     si, from
            rep     movsb
        ifc_rest:
            mov     cx, len
            jcxz    ifc_done
            mov     si, di
            sub     si, dist
            push    es
            pop     ds
            rep     movsb
        ifc_done:
            pop     ds
            mov     word ptr dst, di
        }
        out = dst;
        if (in >= last || out >= end) break;
    }
    if (exitc == 2) {                           /* end-of-block */
        Tracevv((stderr, "inflate:         end of block\n"));
        state->mode = TYPE;
    }
    else if (exitc == 3) {
        strm->msg = (z_const char *)inflate_msg_lit_code;
        state->mode = BAD;
    }
    else if (exitc == 4) {
        strm->msg = (z_const char *)inflate_msg_dist_code;
        state->mode = BAD;
    }
    else if (exitc == 5) {                      /* the match does not fit into the output */
        state->offset = dist;                   /* inflate() copies it in mode MATCH */
        state->length = len;
        state->mode = MATCH;
    }
#else
    /* decode literals and length/distances until end-of-block or not enough
       input data or output space */
    do {
        if (bits < 15) {
            hold += (unsigned long)(*in++) << bits;
            bits += 8;
            hold += (unsigned long)(*in++) << bits;
            bits += 8;
        }
        here = lcode + (hold & lmask);
      dolen:
        op = (unsigned)(here->bits);
        hold >>= op;
        bits -= op;
        op = (unsigned)(here->op);
        if (op == 0) {                          /* literal */
            Tracevv((stderr, here->val >= 0x20 && here->val < 0x7f ?
                    "inflate:         literal '%c'\n" :
                    "inflate:         literal 0x%02x\n", here->val));
            *out++ = (unsigned char)(here->val);
        }
        else if (op & 16) {                     /* length base */
            len = (unsigned)(here->val);
            op &= 15;                           /* number of extra bits */
            if (op) {
                if (bits < op) {
                    hold += (unsigned long)(*in++) << bits;
                    bits += 8;
                }
                len += (unsigned)hold & ((1U << op) - 1);
                hold >>= op;
                bits -= op;
            }
            Tracevv((stderr, "inflate:         length %u\n", len));
            if (bits < 15) {
                hold += (unsigned long)(*in++) << bits;
                bits += 8;
                hold += (unsigned long)(*in++) << bits;
                bits += 8;
            }
            here = dcode + (hold & dmask);
          dodist:
            op = (unsigned)(here->bits);
            hold >>= op;
            bits -= op;
            op = (unsigned)(here->op);
            if (op & 16) {                      /* distance base */
                dist = (unsigned)(here->val);
                op &= 15;                       /* number of extra bits */
                if (bits < op) {
                    hold += (unsigned long)(*in++) << bits;
                    bits += 8;
                    if (bits < op) {
                        hold += (unsigned long)(*in++) << bits;
                        bits += 8;
                    }
                }
                dist += (unsigned)hold & ((1U << op) - 1);
#ifdef INFLATE_STRICT
                if (dist > dmax) {
                    strm->msg = (z_const char *)inflate_msg_too_far;
                    state->mode = BAD;
                    break;
                }
#endif
                hold >>= op;
                bits -= op;
                Tracevv((stderr, "inflate:         distance %u\n", dist));
                op = (unsigned)(out - beg);     /* max distance in output */
                if (dist > op) {                /* see if copy from window */
                    op = dist - op;             /* distance back in window */
                    if (op > whave) {
                        if (INFLATE_SANE(state)) {
                            strm->msg = (z_const char *)inflate_msg_too_far;
                            state->mode = BAD;
                            break;
                        }
#ifdef INFLATE_ALLOW_INVALID_DISTANCE_TOOFAR_ARRR
                        if (len <= op - whave) {
                            do {
                                *out++ = 0;
                            } while (--len);
                            continue;
                        }
                        len -= op - whave;
                        do {
                            *out++ = 0;
                        } while (--op > whave);
                        if (op == 0) {
                            from = out - dist;
                            do {
                                *out++ = *from++;
                            } while (--len);
                            continue;
                        }
#endif
                    }
                    from = window;
                    if (wnext == 0) {           /* very common case */
                        from += wsize - op;
                        if (op < len) {         /* some from window */
                            len -= op;
                            do {
                                *out++ = *from++;
                            } while (--op);
                            from = out - dist;  /* rest from output */
                        }
                    }
                    else if (wnext < op) {      /* wrap around window */
                        from += wsize + wnext - op;
                        op -= wnext;
                        if (op < len) {         /* some from end of window */
                            len -= op;
                            do {
                                *out++ = *from++;
                            } while (--op);
                            from = window;
                            if (wnext < len) {  /* some from start of window */
                                op = wnext;
                                len -= op;
                                do {
                                    *out++ = *from++;
                                } while (--op);
                                from = out - dist;      /* rest from output */
                            }
                        }
                    }
                    else {                      /* contiguous in window */
                        from += wnext - op;
                        if (op < len) {         /* some from window */
                            len -= op;
                            do {
                                *out++ = *from++;
                            } while (--op);
                            from = out - dist;  /* rest from output */
                        }
                    }
                    while (len > 2) {
                        *out++ = *from++;
                        *out++ = *from++;
                        *out++ = *from++;
                        len -= 3;
                    }
                    if (len) {
                        *out++ = *from++;
                        if (len > 1)
                            *out++ = *from++;
                    }
                }
                else {
                    from = out - dist;          /* copy direct from output */
                    do {                        /* minimum length is three */
                        *out++ = *from++;
                        *out++ = *from++;
                        *out++ = *from++;
                        len -= 3;
                    } while (len > 2);
                    if (len) {
                        *out++ = *from++;
                        if (len > 1)
                            *out++ = *from++;
                    }
                }
            }
            else if ((op & 64) == 0) {          /* 2nd level distance code */
                here = dcode + here->val + (hold & ((1U << op) - 1));
                goto dodist;
            }
            else {
                strm->msg = (z_const char *)inflate_msg_dist_code;
                state->mode = BAD;
                break;
            }
        }
        else if ((op & 64) == 0) {              /* 2nd level length code */
            here = lcode + here->val + (hold & ((1U << op) - 1));
            goto dolen;
        }
        else if (op & 32) {                     /* end-of-block */
            Tracevv((stderr, "inflate:         end of block\n"));
            state->mode = TYPE;
            break;
        }
        else {
            strm->msg = (z_const char *)inflate_msg_lit_code;
            state->mode = BAD;
            break;
        }
    } while (in < last && out < end);
#endif /* USE_ASSEMBLER_IMPLEMENTATION */

    /* return unused bytes (on entry, bits < 8, so in won't go too far back) */
    len = bits >> 3;
    in -= len;
    bits -= len << 3;
    hold &= (1U << bits) - 1;

    /* update state and return */
    strm->next_in = in;
    strm->next_out = out;
    strm->avail_in = (unsigned)(in < last ? 5 + (last - in) : 5 - (in - last));
#ifdef USE_ASSEMBLER_IMPLEMENTATION
    strm->avail_out = (unsigned)(end - out);
#else
    strm->avail_out = (unsigned)(out < end ?
                                 257 + (end - out) : 257 - (out - end));
#endif
    state->hold = hold;
    state->bits = bits;
    return;
}

/*
   inflate_fast() speedups that turned out slower (on a PowerPC G3 750CXe):
   - Using bit fields for code structure
   - Different op definition to avoid & for extra bits (do & for table bits)
   - Three separate decoding do-loops for direct, window, and wnext == 0
   - Special case for distance > 1 copies to do overlapped load and store copy
   - Explicit branch predictions (based on measured branch probabilities)
   - Deferring match copy and interspersed it with decoding subsequent codes
   - Swapping literal/length else
   - Swapping window/direct else
   - Larger unrolled copy loops (three is about right)
   - Moving len -= 3 statement into middle of loop
 */

#endif /* !ASMINF */
