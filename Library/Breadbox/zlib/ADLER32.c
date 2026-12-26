/* adler32.c -- compute the Adler-32 checksum of a data stream
 * Copyright (C) 1995-1998 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* Modified for PC/GEOS. */

#include "zlib.h"

/* Largest prime smaller than 65536; used in the assembler code */
#define ADLER_BASE 65521

/* Update the Adler-32 checksum with len bytes. A NULL buffer gives the */
/* start value 1. A length of 0 gives adler unchanged. */
uLong ZEXPORT adler32(uLong adler, const Bytef *buf, uInt len)
{
    word s1 = (word)adler;
    word s2 = (word)(adler >> 16);

    if (buf == Z_NULL)
        return 1UL;
    if (len == 0)
        return adler;

    /* 8086 code. BX holds a value congruent to s1 modulo BASE, 0 to 65535. */
    /* A carry out of BX drops 65536: add 65536 mod BASE == 15 (BX <= 269). */
    /* DX:DI holds s2. It grows at most 65535 for each byte, so it stays */
    /* below 65535 * 65536 for len < 65536 and needs no fold in the loop. */
    _asm {
        push    ds
        lds     si, buf             /* DS:SI = data */
        mov     bx, s1              /* BX = s1 */
        mov     di, s2              /* DX:DI = s2 */
        xor     dx, dx
        xor     ax, ax              /* AH stays 0: AX = the byte after lodsb */
        mov     cx, len
        cld                         /* lodsb reads ascending addresses */
        shr     cx, 1               /* CX = byte pairs, CF = odd byte */
        jnc     short adl_first     /* len > 0: an even len has at least one pair */
        inc     cx                  /* the odd byte runs as the second half of one more pass */
        jmp     short adl_second
    adl_fix1:
        add     bx, 15              /* carry out of BX: fold 65536 */
        jmp     short adl_back1
    adl_fix2:
        add     bx, 15
        jmp     short adl_back2
    adl_first:
        lodsb                       /* AX = next byte */
        add     bx, ax              /* s1 += byte */
        jc      short adl_fix1
    adl_back1:
        add     di, bx              /* s2 += s1 */
        adc     dx, 0
    adl_second:
        lodsb
        add     bx, ax
        jc      short adl_fix2
    adl_back2:
        add     di, bx
        adc     dx, 0
        loop    adl_first
        pop     ds
        mov     cx, ADLER_BASE
        cmp     bx, cx              /* BX < 2 * BASE: one subtraction reduces s1 */
        jb      short adl_s1
        sub     bx, cx
    adl_s1:
        cmp     dx, cx              /* a high word >= BASE would overflow the quotient */
        jb      short adl_s2
        mov     ax, dx              /* reduce the high word first */
        xor     dx, dx
        div     cx
    adl_s2:
        mov     ax, di
        div     cx                  /* DX = s2 mod BASE */
        mov     s1, bx
        mov     s2, dx
    }
    return ((uLong)s2 << 16) | s1;
}
