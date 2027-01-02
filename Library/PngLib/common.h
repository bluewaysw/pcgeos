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
