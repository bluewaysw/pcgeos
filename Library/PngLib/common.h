#include <geos.h>

/* Swap the byte order of a 32-bit value (PNG stores big-endian values). */
/* It is static: each resource gets a near copy. Byte moves only, because */
/* 32-bit shifts are slow and large in this build. */
static dword _pascal swapEndian(dword val)
{
    union { dword d; byte b[4]; } in, out;

    in.d = val;
    out.b[0] = in.b[3];
    out.b[1] = in.b[2];
    out.b[2] = in.b[1];
    out.b[3] = in.b[0];

    return out.d;
}

/* Swap the byte order of a constant: the compiler calculates the result */
#define SWAP_ENDIAN_CONST(v) \
    ((((dword)(v) >> 24) & 0x000000FFUL) | \
     (((dword)(v) >> 8)  & 0x0000FF00UL) | \
     (((dword)(v) << 8)  & 0x00FF0000UL) | \
     (((dword)(v) << 24) & 0xFF000000UL))

/* Absolute value. Use it only with simple variables (x is used twice). */
#define PNG_ABS(x) (((x) < 0) ? -(x) : (x))

/* Paeth predictor of PNG. It is static: pngimp and pngexp get a local */
/* copy each, thus the byte loops do not call into another resource. */
/* With p = a + b - c: |p - a| = |b - c|, |p - b| = |a - c|, */
/* |p - c| = |(b - c) + (a - c)|. The order of selection is the same */
/* as in the PNG specification. */
static byte _pascal paethPredictor(byte a, byte b, byte c)
{
    sword pa = (sword)b - c;
    sword pb = (sword)a - c;
    sword pc = pa + pb;

    pa = PNG_ABS(pa);
    pb = PNG_ABS(pb);
    pc = PNG_ABS(pc);

    if (pa <= pb && pa <= pc)
        return a;

    if (pb <= pc)
        return b;

    return c;
}
