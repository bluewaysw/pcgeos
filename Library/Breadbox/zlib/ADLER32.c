/* adler32.c -- compute the Adler-32 checksum of a data stream
 * Copyright (C) 1995-1998 Mark Adler
 * For conditions of distribution and use, see copyright notice in zlib.h 
 */

/* Modified for PC/GEOS. */

#include "zlib.h"

/* Largest prime smaller than 65536 */
#define ADLER_BASE 65521UL

/* NMAX bounds the two sums to 32 bits, even for an arbitrary seed */
#define ADLER_NMAX 5552U

/* Reduce a sum modulo BASE. The argument is a local unsigned accumulator, */
/* never an expression. Since 2^16 == 15 modulo BASE, two folds and one */
/* subtraction are sufficient. */
#define ADLER_REDUCE(value, high) do { \
    (high) = (value) >> 16; \
    (value) = ((value) & 0xffffUL) + (((high) << 4) - (high)); \
    (high) = (value) >> 16; \
    (value) = ((value) & 0xffffUL) + (((high) << 4) - (high)); \
    if ((value) >= ADLER_BASE) (value) -= ADLER_BASE; \
} while (0)

/* Add 16 bytes to the 16-bit sums a and b. For 16 bytes, a <= 4080 and */
/* b <= 34680: both fit in an unsigned 16-bit word, independent of the */
/* incoming Adler state. The two 32-bit sums change only once per group. */
#define ADLER_STEP(i) do { a += buf[i]; b += a; } while (0)
#define ADLER_STEP2(i) ADLER_STEP(i); ADLER_STEP((i) + 1)
#define ADLER_STEP4(i) ADLER_STEP2(i); ADLER_STEP2((i) + 2)
#define ADLER_STEP8(i) ADLER_STEP4(i); ADLER_STEP4((i) + 4)
#define ADLER_STEP16() ADLER_STEP8(0); ADLER_STEP8(8)

/* Update the Adler-32 checksum with len bytes. A NULL buffer gives the */
/* start value 1. */
uLong ZEXPORT adler32(uLong adler, const Bytef *buf, uInt len)
{
    uLong s1 = adler & 0xffffUL;
    uLong s2 = (adler >> 16) & 0xffffUL;
    uLong high;
    uInt count;
    unsigned short a, b;

    if (buf == Z_NULL)
        return 1UL;

    while (len != 0) {
        /* Reduce the sums at least every NMAX bytes */
        count = len < ADLER_NMAX ? len : ADLER_NMAX;
        len -= count;
        /* Groups of 16 bytes with 16-bit sums */
        while (count >= 16) {
            a = b = 0;
            ADLER_STEP16();
            s2 += (s1 << 4) + b;
            s1 += a;
            buf += 16;
            count -= 16;
        }
        /* Remaining bytes */
        while (count != 0) {
            s1 += *buf++;
            s2 += s1;
            --count;
        }
        ADLER_REDUCE(s1, high);
        ADLER_REDUCE(s2, high);
    }
    return (s2 << 16) | s1;
}
