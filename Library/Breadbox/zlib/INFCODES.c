/* Direct-output Deflate decoder for PC/GEOS.
 * Original Inflate: Copyright (C) 1995-1998 Mark Adler.
 * Modified source; distribution terms see zlib.h.
 */
#include "zutil.h"
#include "zinflate.h"
#include "zinfread.h"
#include "inffixed.h"

/* Error text in dgroup: the stream message outlives this movable resource */
static char ziErrorMessage[] = "invalid Deflate block or distance";

/* The history ring holds only output from earlier inflate calls. Within */
/* this call, matches reference the caller's output directly. Copy forward */
/* for overlapping matches; memcpy/memmove do not implement LZ repetition. */

/* Copy count bytes forward, one byte at a time, with 8086 rep movsb. The */
/* source can overlap the destination (src < dst): rep movsb reads each */
/* byte after it wrote the byte before, as LZ77 repetition needs. */
/* The names out and in are instructions in _asm: use dst and src. */
static void copyForward(Bytef *dst, const Bytef *src, word count)
{
    _asm {
        push    ds
        lds     si, src             /* DS:SI = source */
        les     di, dst             /* ES:DI = destination */
        mov     cx, count           /* CX = byte count; 0 copies nothing */
        cld                         /* copy to ascending addresses */
        rep     movsb
        pop     ds
    }
}

/* Copy a span without overlap. Small spans stay local; only longer spans */
/* use the bulk copy. */
static void copySpan(Bytef *out, const Bytef *source, word count)
{
    if (count >= 32) zmemcpy(out, source, count);
    else copyForward(out, source, count);
}

/* Copy count bytes of a match with the given distance to out. produced */
/* is the number of bytes this call wrote before out. Lock history only */
/* when a match actually refers to an earlier call. The owning descriptor */
/* keeps the view valid until the API returns. */
static int copyBytes(ZInflate FAR *s, Bytef *out, word produced,
                     word distance, word count)
{
    word back, pos, chunk, first;
    Bytef *window;
    const Bytef *source;
    if (!distance || distance > s->windowSize) return Z_DATA_ERROR;

    /* First the part of the match that is in the history ring */
    if (distance > produced) {
        back = distance - produced;
        if (back > s->history || !s->window.size) return Z_DATA_ERROR;
        if (!count) return Z_OK;
        window = s->window.locked ? (Bytef *)s->window.pointer :
                 (Bytef *)zMemLockBlock(&s->window);
        if (window == Z_NULL) return Z_MEM_ERROR;
        pos = (s->writePos - back) & (s->windowSize - 1);
        chunk = count < back ? count : back;
        first = s->windowSize - pos;
        if (first > chunk) first = chunk;
        copySpan(out, window + pos, first);
        if (chunk > first)
            copySpan(out + first, window, chunk - first);
        out += chunk;
        count -= chunk;
    }

    /* Then the part in the output of this call */
    if (count) {
        source = out - distance;
        /* Bulk copies are safe only if the entire source already exists. */
        /* For long overlapping matches, first copy one period, then grow */
        /* the known output prefix. Each memcpy is strictly nonoverlapping. */
        /* Keep short distances on the existing local forward-copy path. */
        if (count >= 32) {
            if (distance >= count) {
                zmemcpy(out, source, count);
                return Z_OK;
            }
            if (distance == 1) {
                memset(out, *source, count);
                return Z_OK;
            }
            if (distance >= 32 && count >= 64) {
                zmemcpy(out, source, distance);
                source = out;
                out += distance;
                count -= distance;
                chunk = distance;
                while (count >= chunk) {
                    zmemcpy(out, source, chunk);
                    out += chunk;
                    count -= chunk;
                    chunk += chunk;
                }
                if (count) copySpan(out, source, count);
                return Z_OK;
            }
        }
        copyForward(out, source, count);
    }
    return Z_OK;
}

/* Continue a match that did not fit into the output before */
static int copyMatch(z_streamp z, ZInflate FAR *s, uInt initialOut)
{
    word produced = (word)(initialOut - z->avail_out);
    word count = s->length;
    int rc;
    if (count > z->avail_out) count = (word)z->avail_out;
    rc = copyBytes(s, z->next_out, produced, s->distance, count);
    if (rc != Z_OK || !count) return rc;
    s->length -= count;
    z->avail_out -= count;
    z->next_out += count;
    if (!s->length) s->mode = ZI_SYMBOL;
    return Z_OK;
}

/* End a block without prefetching the next block or trailer. */
static void finishBlock(ZInflate FAR *s)
{
    if (!s->last) s->mode = ZI_BLOCK;
    else {
        ZI_DROP(s, s->bits & 7);
        s->mode = s->raw ? ZI_DONE : ZI_TRAILER;
        s->count = 0;
        s->expected = 0;
    }
}

/* Fast decoder with a 16-bit bit buffer. A complete length/distance pair */
/* consumes at most 48 bits. Root and subtable widths are at most nine */
/* (literal root 9, distance root 6, maximum code length 15). Pull a byte */
/* only if the current lookup needs it, so the reservoir never exceeds 16 */
/* bits. A long distance extra field is handled separately. Enter with fewer */
/* than eight buffered bits, at least six input bytes, and at least */
/* ZI_FAST_MIN_OUT output bytes. A match may span calls. */
/* Return speculative whole bytes before leaving this resource. One output */
/* byte is enough: a literal needs one byte, and a match that does not fit */
/* is continued in ZI_MATCH. */
#define ZI_FAST_MIN_OUT 1U

/* Bit buffer macros of the fast decoder */
#define FAST_PULL() do { \
    hold |= (word)((word)*inP++ << bits); \
    bits += 8; \
    --have; \
} while (0)
#define FAST_NEED(n) do { \
    while (bits < (n)) FAST_PULL(); \
} while (0)
#define FAST_DROP(n) do { hold >>= (n); bits -= (n); } while (0)
/* Decode one code with a root table and an optional subtable. Copy the */
/* table entry once; later fields come from the local copy. */
#define FAST_CODE(tree,width,mask) do { \
    FAST_NEED(width); \
    here = (tree)[hold & (mask)]; \
    op = here.op; \
    FAST_DROP(here.bits); \
    if (op && op < ZI_EXTRA) { \
        FAST_NEED(op); \
        here = (tree)[here.value + (hold & ZI_MASK(op))]; \
        op = here.op; \
        FAST_DROP(here.bits); \
    } \
} while (0)
/* Add the extra bits to value. Extra fields are at most 13 bits. If the */
/* reservoir cannot take a whole byte, consume only the necessary low bits */
/* of the next byte. */
#define FAST_EXTRA(value) do { \
    if (extra) { \
        if (bits < extra && bits <= 8) FAST_PULL(); \
        if (bits < extra) { \
            word need = extra - bits; \
            word next = *inP++; \
            --have; \
            (value) += hold | ((next & ZI_MASK(need)) << bits); \
            hold = next >> need; \
            bits = 8 - need; \
        } else { \
            (value) += hold & ZI_MASK(extra); \
            FAST_DROP(extra); \
        } \
    } \
} while (0)

/* Decode literals and matches while enough input and output are */
/* available. It stops at the end of a block, on an error or on a match */
/* that does not fit. */
static int fastDecode(z_streamp z, ZInflate FAR *s, uInt initialOut, const ZInfCode FAR *litTable,
                      const ZInfCode FAR *distTable)
{
    const Bytef *inP = z->next_in;
    Bytef *outP = z->next_out;
    word have = (word)z->avail_in, left = (word)z->avail_out;
    word hold = (word)s->hold;
    word bits = s->bits;
    word litWidth = s->litBits, distWidth = s->distBits;
    word litMask = ZI_MASK(litWidth), distMask = ZI_MASK(distWidth);
    ZInfCode here;
    word len, dist, extra, unused, produced, count, op;
    word windowSize = s->windowSize;
    word inLimit = 0, outEnd = 0;   /* offsets for the asm loop; 0 stops W200 */
    int rc = Z_OK;
    Boolean end = FALSE;

    while (have >= 6 && left >= ZI_FAST_MIN_OUT) {
        /* 8086 code: decode a run of literals from the root table with */
        /* the bit buffer in DX and the bit count in CH. It stops before an */
        /* entry with op != 0, if fewer than 6 input bytes are left or if */
        /* the output is full. The input, the output (ES) and the table */
        /* (DS) can be in three segments: a byte pull loads DS for lodsb. */
        /* Same result as FAST_CODE and the literal case below. */
        _asm {
            push    ds
            les     di, outP            /* ES:DI = output */
            mov     si, word ptr inP    /* SI = input offset */
            mov     ax, have            /* inLimit = last offset with 6 input bytes */
            sub     ax, 6
            add     ax, si
            mov     inLimit, ax
            mov     ax, left            /* outEnd = offset after the output space */
            add     ax, di
            mov     outEnd, ax
            mov     dx, hold            /* DX = bit buffer */
            mov     ch, byte ptr bits   /* CH = bit count */
            mov     ds, word ptr litTable+2 /* DS = segment of the literal table */
            cld                         /* lodsb and stosb use ascending addresses */
        lit_next:
            cmp     si, inLimit
            ja      short lit_done      /* fewer than 6 input bytes */
            cmp     di, outEnd
            jae     short lit_done      /* the output is full */
            cmp     ch, byte ptr litWidth
            jae     short lit_look
        lit_pull:
            push    ds                  /* hold |= next input byte << bits */
            mov     ds, word ptr inP+2
            lodsb
            pop     ds
            xor     ah, ah
            mov     cl, ch
            shl     ax, cl
            or      dx, ax
            add     ch, 8
            cmp     ch, byte ptr litWidth
            jb      short lit_pull
        lit_look:
            mov     bx, dx              /* BX = offset of litTable[hold & litMask] */
            and     bx, litMask
            shl     bx, 1
            shl     bx, 1
            add     bx, word ptr litTable
            cmp     byte ptr [bx], 0    /* op != 0: C decodes this entry */
            jne     short lit_done
            mov     cl, [bx+1]          /* drop the code bits */
            shr     dx, cl
            sub     ch, cl
            mov     al, [bx+2]          /* write the literal */
            stosb
            jmp     short lit_next
        lit_done:
            pop     ds
            mov     word ptr outP, di
            mov     word ptr inP, si
            mov     hold, dx
            mov     cl, ch
            xor     ch, ch
            mov     bits, cx
            mov     ax, inLimit         /* have = inLimit + 6 - SI */
            add     ax, 6
            sub     ax, si
            mov     have, ax
            mov     ax, outEnd          /* left = outEnd - DI */
            sub     ax, di
            mov     left, ax
        }
        /* After pulls for a long code fewer than 6 bytes can be left: */
        /* the slow path continues with the bits in the buffer. */
        if (have < 6 || left < ZI_FAST_MIN_OUT) break;

        /* End of block, length code, or a literal from a subtable */
        FAST_CODE(litTable, litWidth, litMask);
        if (!op) {
            *outP++ = (Byte)here.value;
            --left;
            continue;
        }
        if (op == ZI_END) { end = TRUE; break; }
        if (op & ZI_INVALID || !(op & ZI_EXTRA)) {
            rc = Z_DATA_ERROR;
            break;
        }
        /* Length with extra bits, then the distance with extra bits */
        len = here.value;
        extra = op & 15;
        FAST_EXTRA(len);
        FAST_CODE(distTable, distWidth, distMask);
        if (op & ZI_INVALID || !(op & ZI_EXTRA)) {
            rc = Z_DATA_ERROR;
            break;
        }
        dist = here.value;
        extra = op & 15;
        FAST_EXTRA(dist);
        produced = (word)(initialOut - left);
        count = len < left ? len : left;
        /* Short match inside this call's output: copy forward here. */
        /* History, long matches and invalid distances use copyBytes. */
        if (dist <= produced && dist <= windowSize && count < 32) {
            copyForward(outP, outP - dist, count);
        } else {
            rc = copyBytes(s, outP, produced, dist, count);
            if (rc != Z_OK) break;
        }
        outP += count;
        left -= count;

        /* The rest of the match follows in the slow path */
        if (count != len) {
            s->length = len - count;
            s->distance = dist;
            s->mode = ZI_MATCH;
            break;
        }
    }

    /* Give back the whole bytes that are still in the bit buffer */
    unused = bits >> 3;
    inP -= unused;
    have += unused;
    bits &= 7;
    hold &= ZI_MASK(bits);
    z->total_in += z->avail_in - have;
    z->avail_in = have;
    z->next_in = (Bytef *)inP;
    z->avail_out = left;
    z->next_out = outP;
    s->hold = hold;
    s->bits = bits;
    if (end) finishBlock(s);
    return rc;
}
#undef FAST_PULL
#undef FAST_NEED
#undef FAST_DROP
#undef FAST_CODE
#undef FAST_EXTRA

/* Decode blocks until the input or the output is empty, the last block */
/* ends, or an error occurs. Each mode can continue in a later call. */
int zInfDecode(z_streamp z, ZInflate FAR *s)
{
    const ZInfCode FAR *table = Z_NULL;
    const ZInfCode FAR *litTable;
    const ZInfCode FAR *distTable;
    ZInfCode entry;
    uInt initialOut = z->avail_out;
    word value, count;
    int rc = Z_OK;

    for (;;) {
dispatch:
        switch (s->mode) {
        case ZI_BLOCK:
            /* Block header: last flag and block type */
            if (!ziNeed(z, s, 3)) goto leave;
            value = (word)s->hold & 7;
            ZI_DROP(s, 3);
            s->last = (Byte)(value & 1);
            switch (value >> 1) {
            case 0:
                ZI_DROP(s, s->bits & 7);
                s->mode = ZI_STORED_LEN;
                break;
            case 1:
                s->fixed = 1;
                s->litBits = 9;
                s->distBits = 5;
                s->mode = ZI_SYMBOL;
                break;
            case 2:
                if (table != Z_NULL) {
                    zMemUnlockBlock(&s->tables);
                    table = Z_NULL;
                }
                s->mode = ZI_DYN_COUNTS;
                break;
            default:
                goto bad;
            }
            break;
        case ZI_STORED_LEN:
            /* Stored block: LEN, NLEN and the bytes */
            if (!ziNeed(z, s, 16)) goto leave;
            s->stored = (word)s->hold;
            ZI_DROP(s, 16);
            s->mode = ZI_STORED_NLEN;
            break;
        case ZI_STORED_NLEN:
            if (!ziNeed(z, s, 16)) goto leave;
            value = (word)s->hold;
            ZI_DROP(s, 16);
            if ((word)(s->stored ^ value) != 0xffffU) goto bad;
            s->mode = ZI_STORED_COPY;
            break;
        case ZI_STORED_COPY:
            count = s->stored;
            if (count > z->avail_in) count = (word)z->avail_in;
            if (count > z->avail_out) count = (word)z->avail_out;
            if (count) {
                zmemcpy(z->next_out, z->next_in, count);
                z->next_in += count;
                z->avail_in -= count;
                z->total_in += count;
                z->next_out += count;
                z->avail_out -= count;
                s->stored -= count;
            }
            if (s->stored) goto leave;
            finishBlock(s);
            break;
        case ZI_DYN_COUNTS:
        case ZI_DYN_CLENS:
        case ZI_DYN_LENS:
        case ZI_DYN_REPEAT:
            /* Header of a dynamic block (INFTREES.c) */
            rc = zInfDynamic(z, s);
            if (rc != Z_OK || s->mode != ZI_SYMBOL) goto leave;
            break;
        case ZI_SYMBOL:
            /* Use the fast decoder if possible, else the slow path */
            if (s->fixed) litTable = ziFixedLit;
            else {
                if (table == Z_NULL) {
                    table = (const ZInfCode FAR *)zMemLockBlock(&s->tables);
                    if (table == Z_NULL) { rc = Z_MEM_ERROR; goto leave; }
                }
                litTable = table;
            }
            if (s->bits < 8 && z->avail_in >= 6 &&
                z->avail_out >= ZI_FAST_MIN_OUT &&
                s->litBits <= 9 && s->distBits <= 9) {
                distTable = s->fixed ? ziFixedDist : table + s->distOffset;
                rc = fastDecode(z, s, initialOut, litTable, distTable);
                if (rc == Z_DATA_ERROR) goto bad;
                if (rc != Z_OK) goto leave;
                if (s->mode != ZI_SYMBOL) break;
            }
            /* Hot literal run stays in this resource and avoids repeated */
            /* mode dispatch. The same reader handles short input buffers. */
            for (;;) {
                if (!ziReadCode(z, s, litTable, s->litBits, &entry)) goto leave;
                if (entry.op != 0) break;
                if (!z->avail_out) {
                    s->literal = (Byte)entry.value;
                    s->mode = ZI_LITERAL;
                    goto leave;
                }
                *z->next_out++ = (Byte)entry.value;
                --z->avail_out;
                /* Return to the fast decoder as soon as it may run. */
                if (s->bits < 8 && z->avail_in >= 6 &&
                    z->avail_out >= ZI_FAST_MIN_OUT) goto dispatch;
            }
            if (entry.op & ZI_INVALID) goto bad;
            if (entry.op == ZI_END) {
                finishBlock(s);
                break;
            }
            if (!(entry.op & ZI_EXTRA)) goto bad;
            s->length = entry.value;
            s->extra = entry.op & 15;
            s->mode = ZI_LEN_EXTRA;
            break;
        case ZI_LITERAL:
            /* Literal that did not fit into the output before */
            if (!z->avail_out) goto leave;
            *z->next_out++ = s->literal;
            --z->avail_out;
            s->mode = ZI_SYMBOL;
            break;
        case ZI_LEN_EXTRA:
            /* Slow path of a match: length extra bits, distance, distance */
            /* extra bits and the copy */
            if (!ziNeed(z, s, s->extra)) goto leave;
            s->length += (word)s->hold & ZI_MASK(s->extra);
            ZI_DROP(s, s->extra);
            s->mode = ZI_DIST;
            break;
        case ZI_DIST:
            if (s->fixed) distTable = ziFixedDist;
            else {
                if (table == Z_NULL) {
                    table = (const ZInfCode FAR *)zMemLockBlock(&s->tables);
                    if (table == Z_NULL) { rc = Z_MEM_ERROR; goto leave; }
                }
                distTable = table + s->distOffset;
            }
            if (!ziReadCode(z, s, distTable, s->distBits, &entry)) goto leave;
            if ((entry.op & ZI_INVALID) || !(entry.op & ZI_EXTRA)) goto bad;
            s->distance = entry.value;
            s->extra = entry.op & 15;
            s->mode = ZI_DIST_EXTRA;
            break;
        case ZI_DIST_EXTRA:
            if (!ziNeed(z, s, s->extra)) goto leave;
            s->distance += (word)s->hold & ZI_MASK(s->extra);
            ZI_DROP(s, s->extra);
            s->mode = ZI_MATCH;
            break;
        case ZI_MATCH:
            rc = copyMatch(z, s, initialOut);
            if (rc == Z_DATA_ERROR) goto bad;
            if (rc != Z_OK) goto leave;
            if (s->length) goto leave;
            break;
        case ZI_TRAILER:
        case ZI_DONE:
            goto leave;
        default:
            rc = Z_STREAM_ERROR;
            goto leave;
        }
    }
bad:
    z->msg = ziErrorMessage;
    rc = Z_DATA_ERROR;
leave:
    if (table != Z_NULL) zMemUnlockBlock(&s->tables);
    return rc;
}
