/* adler32.c -- compute the Adler-32 checksum of a data stream
 * Copyright (C) 1995-1998 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* @(#) $Id$ */

#include "zlib.h"
#include "zlibconf.h"

#define BASE 65521UL /* largest prime smaller than 65536 */

/* Only the C code uses NMAX, DO1..DO16 and CHOP; the _asm block needs only len < 65536. */
#define NMAX 5552
/* NMAX is the largest n such that 255n(n+1)/2 + (n+1)(BASE-1) <= 2^32-1 */

#define DO1(buf,i)  {s1 += buf[i]; s2 += s1;}
#define DO2(buf,i)  DO1(buf,i); DO1(buf,i+1);
#define DO4(buf,i)  DO2(buf,i); DO2(buf,i+2);
#define DO8(buf,i)  DO4(buf,i); DO4(buf,i+4);
#define DO16(buf)   DO8(buf,0); DO8(buf,8);

/* Fold a < 2^32 to a < 2^20 without a 32-bit division: 65536 % BASE == 15. */
#define CHOP(a) { (a) = ((a) & 0xffffUL) + ((a) >> 16) * 15UL; }

/* ========================================================================= */
uLong ZEXPORT adler32(adler, buf, len)
    uLong adler;
    const Bytef *buf;
    uInt len;
{
#ifdef USE_ASSEMBLER_IMPLEMENTATION
    unsigned s1 = (unsigned)(adler & 0xffff);
    unsigned s2 = (unsigned)((adler >> 16) & 0xffff);

    if (buf == Z_NULL) return 1L;
    if (len == 0) return ((uLong)s2 << 16) | s1;

    /* bx holds a value congruent to s1 modulo BASE, from 0 to 65535. */
    /* A carry out of bx removes 65536, thus add 65536 % BASE == 15; bx is then at most 269. */
    /* dx:di holds s2; 65535 + 65535 * 65535 < 2^32, thus s2 needs no fold for len < 65536. */
    /* Registers: ds:si buf, cx byte counter, ax next byte (ah stays 0); the result goes to s1 and s2. */
    _asm {
            push    ds
            lds     si, buf
            mov     bx, s1
            mov     di, s2
            xor     dx, dx
            xor     ax, ax
            cld
            mov     cx, len
            push    cx
            and     cx, 3
            jcxz    ad_four
        ad_one:                         ; first len % 4 bytes, one at a time
            lodsb
            add     bx, ax
            jc      short ad_c0
        ad_r0:
            add     di, bx
            adc     dx, 0
            loop    ad_one
        ad_four:
            pop     cx
            shr     cx, 1
            shr     cx, 1
            jcxz    ad_done
        ad_loop:                        ; then len / 4 times four bytes
            lodsb
            add     bx, ax
            jc      short ad_c1
        ad_r1:
            add     di, bx
            adc     dx, 0
            lodsb
            add     bx, ax
            jc      short ad_c2
        ad_r2:
            add     di, bx
            adc     dx, 0
            lodsb
            add     bx, ax
            jc      short ad_c3
        ad_r3:
            add     di, bx
            adc     dx, 0
            lodsb
            add     bx, ax
            jc      short ad_c4
        ad_r4:
            add     di, bx
            adc     dx, 0
            loop    ad_loop
            jmp     short ad_done
        ad_c0:                          ; carry out of bx: add 65536 % BASE
            add     bx, 15
            jmp     short ad_r0
        ad_c1:
            add     bx, 15
            jmp     short ad_r1
        ad_c2:
            add     bx, 15
            jmp     short ad_r2
        ad_c3:
            add     bx, 15
            jmp     short ad_r3
        ad_c4:
            add     bx, 15
            jmp     short ad_r4
        ad_done:                        ; reduce s1 and s2 modulo BASE
            pop     ds
            cmp     bx, 65521
            jb      short ad_s1
            sub     bx, 65521
        ad_s1:
            mov     s1, bx
            cmp     dx, 65521
            jb      short ad_s2
            sub     dx, 65521
        ad_s2:
            mov     ax, di
            mov     cx, 65521
            div     cx
            mov     s2, dx
    }
    return ((uLong)s2 << 16) | s1;
#else
    unsigned long s1 = adler & 0xffff;
    unsigned long s2 = (adler >> 16) & 0xffff;
    int k;

    if (buf == Z_NULL) return 1L;

    while (len > 0) {
        k = len < NMAX ? len : NMAX;
        len -= k;
        while (k >= 16) {
            DO16(buf);
	    buf += 16;
            k -= 16;
        }
        if (k != 0) do {
            s1 += *buf++;
	    s2 += s1;
        } while (--k);
        /* s1 < 2^21 needs at most 22 subtractions, s2 after CHOP < 2^20 at most 16. */
        CHOP(s2);
        while (s1 >= BASE) s1 -= BASE;
        while (s2 >= BASE) s2 -= BASE;
    }
    return (s2 << 16) | s1;
#endif /* USE_ASSEMBLER_IMPLEMENTATION */
}
