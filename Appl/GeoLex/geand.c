/*
 * geand.c - GeoLex decoder for CompLex .AND dictionary files.
 *
 * GEOS port of native/and.c (see GeoLex/native/PORTING.md for the full
 * format specification).  The porting decisions are:
 *
 *   - The .AND file stays open (FileOpen); only small tables are read
 *     into memory at open time (token table ~8KB, index ~3KB, phrase
 *     tables ~4KB).  Article pages (2048 bytes) and wordlist record
 *     blocks (1024 bytes) are read on demand into shared buffers.
 *   - Headwords are decoded on demand, one record at a time.  Records
 *     are independent, so random access to headword i is cheap.
 *   - All allocations use GEOS memory blocks (MemAlloc/MemFree), no
 *     malloc.  Blocks are allocated unlocked and locked only while in
 *     use.  Scratch buffers are static (process is single threaded).
 *   - Output characters are converted CP850 -> GEOS charset (umlauts
 *     live at 0x80-0xa7 in GEOS, unlike CP850).
 *
 * AUTHOR: Codex/MeyerK
 */

#include "geand.h"

#include <geos.h>
#include <file.h>
#include <heap.h>
#include <fileEnum.h>

#include <string.h>

/*
 * One memory block holding all per-record wordlist tables.  Kept
 * together so an open book needs only one extra handle for them.
 */
typedef struct {
    word  limits[GL_MAXBLOCKS];     /* headword count per record */
    word  cum[GL_MAXBLOCKS + 1];    /* cumulative start index per record */
    byte  b7[GL_MAXBLOCKS];         /* per-record phrase start position */
    word  c1off[257];               /* C1 phrase offsets (NUL separated) */
    word  c2off[GL_MAXBLOCKS + 1];  /* C2 seed offsets (LF separated) */
    word  offScratch[GL_MAXBLOCKS]; /* raw record offsets, open only */
    word  c1n;                      /* number of C1 phrases */
    word  c2n;                      /* number of C2 seeds */
} GLMeta;

/*
 * Scratch buffers.  The process is single threaded ("process, single"),
 * so static scratch space is safe and keeps the stack small.
 */
static byte glToks[GL_MAXWORD];     /* running headword bytes */
static char glCmpBuf[GL_MAXWORD];   /* headword for binary search */

/*----------------------------------------------------------------------
 * Little/big endian readers
 *---------------------------------------------------------------------*/

/* word, little endian (wordlist layer) */
static word rd16(const byte *p)
{
    return (word)p[0] | ((word)p[1] << 8);
}

/* dword, little endian (file header) */
static dword rd32(const byte *p)
{
    return (dword)p[0] | ((dword)p[1] << 8) |
           ((dword)p[2] << 16) | ((dword)p[3] << 24);
}

/* dword, big endian (article layer) */
static dword rd32be(const byte *p)
{
    return ((dword)p[0] << 24) | ((dword)p[1] << 16) |
           ((dword)p[2] << 8) | (dword)p[3];
}

/*----------------------------------------------------------------------
 * File helpers
 *---------------------------------------------------------------------*/

/*
 * Read len bytes at absolute offset off.  Returns TRUE on success.
 * All decoder reads go through here.
 */
static Boolean glReadAt(FileHandle fh, dword off, void *buf, word len)
{
    if (len == 0) {
        return TRUE;
    }
    FilePos(fh, off, FILE_POS_START);
    return (FileRead(fh, buf, len, FALSE) == len);
}

/* Allocate a zero-initialized memory block (unlocked). */
static MemHandle glAlloc(word size)
{
    return MemAlloc(size, 0, HAF_ZERO_INIT);
}

/*----------------------------------------------------------------------
 * CP850 -> GEOS charset
 *---------------------------------------------------------------------*/

/*
 * Convert one CP850 byte to the GEOS character set.  Returns the GEOS
 * character code, '?' for unknown high bytes.  ASCII passes through.
 *
 * The table follows the verified mapping in native/and.c
 * (and_cp437_to_utf8), retargeted to the GEOS charset (CInclude/char.h).
 */
static char glCpToGeos(byte c)
{
    switch (c) {
        case 0x18: return '=';                  /* app convention: = */
        case 0x80: return 0x82;                 /* C-cedilla */
        case 0x81: return 0x9f;                 /* u-umlaut */
        case 0x82: return 0x8e;                 /* e-acute */
        case 0x83: return 0x89;                 /* a-circumflex */
        case 0x84: return 0x8a;                 /* a-umlaut */
        case 0x85: return 0x88;                 /* a-grave */
        case 0x86: return 0x8c;                 /* a-ring */
        case 0x87: return 0x8d;                 /* c-cedilla */
        case 0x88: return 0x90;                 /* e-circumflex */
        case 0x89: return 0x91;                 /* e-umlaut */
        case 0x8a: return 0x8f;                 /* e-grave */
        case 0x8b: return 0x95;                 /* i-umlaut */
        case 0x8c: return 0x94;                 /* i-circumflex */
        case 0x8d: return 0x93;                 /* i-grave */
        case 0x8e: return 0x80;                 /* A-umlaut */
        case 0x8f: return 0x81;                 /* A-ring */
        case 0x90: return 0xae;                 /* AE-ligature */
        case 0x91: return 0xae;                 /* AE */
        case 0x92: return 0xe6;                 /* E-circumflex */
        case 0x93: return 0xe8;                 /* E-umlaut */
        case 0x94: return 0x9a;                 /* o-umlaut */
        case 0x95: return 0xeb;                 /* I-circumflex */
        case 0x96: return 0xec;                 /* I-umlaut */
        case 0x97: return 0xeb;                 /* I-circumflex (alt) */
        case 0x98: return 0xaf;                 /* O-slash */
        case 0x99: return 0x85;                 /* O-umlaut */
        case 0x9a: return 0x86;                 /* U-umlaut */
        case 0x9b: return 0x85;                 /* O-umlaut (alt) */
        case 0x9c: return 0xa3;                 /* pound sign (CP850!) */
        case 0x9d: return 0x86;                 /* U-umlaut (alt) */
        case 0x9f: return 0xa7;                 /* sharp-s */
        case 0xa0: return 0x87;                 /* a-acute */
        case 0xa1: return 0x92;                 /* i-acute */
        case 0xa2: return 0x97;                 /* o-acute */
        case 0xa3: return 0x9d;                 /* u-acute */
        case 0xa4: return 0x96;                 /* n-tilde */
        case 0xa5: return 0x84;                 /* N-tilde */
        case 0xe0: return 0x88;                 /* a-grave */
        case 0xe1: return 0xa7;                 /* sharp-s (CP850) */
        case 0xe9: return 0x8e;                 /* e-acute (CP850) */
        case 0xeb: return 0x91;                 /* e-umlaut (CP850) */
        case 0xed: return 0x92;                 /* i-acute (CP850) */
        case 0xee: return 0x94;                 /* i-circumflex (CP850) */
        case 0xf4: return 0x98;                 /* o-grave (CP850) */
        case 0xf5: return 0x98;                 /* o-grave (alt) */
        case 0xf7: return 0xd6;                 /* division sign */
        case 0xf8: return 0xa1;                 /* degree sign */
        case 0xfd: return '2';                  /* superscript-2 (no 2 in GEOS) */
        case 0xfb: return '2';                  /* superscript-2 (alt) */
        case 0xfc: return 0xe1;                 /* middle dot */
        default:
            if (c < 0x80) {
                return (char)c;
            }
            return '?';
    }
}

/*----------------------------------------------------------------------
 * Headword decoding
 *---------------------------------------------------------------------*/

/*
 * Convert a raw stored headword into display text.
 *
 * Raw bytes use the front-coding alphabet (0x2a-0x43 -> a-z via +0x37,
 * other printable bytes literal).  A 0x01 byte separates the main word
 * from a disambiguation suffix; the suffix is dropped.  If the part
 * before 0x01 is empty, the part after it is the real headword (used
 * by the symbol entries like "P").
 *
 * capitalize: uppercase the first letter (German nouns).
 * Returns the number of characters written to out (NUL terminated).
 */
static word glWordToText(const byte *toks, word tlen, Boolean capitalize,
                         char *out, word cap)
{
    word hlen = 0;
    word start = 0;
    word i, n = 0;
    const byte *src = toks;

    /* find the 0x01 separator */
    while (hlen < tlen && toks[hlen] != 0x01) {
        hlen++;
    }

    /* empty before 0x01: the text after it is the headword */
    if (hlen == 0) {
        while (start < tlen && toks[start] != 0x01) {
            start++;
        }
        if (start < tlen) {
            start++;
        }
        if (start >= tlen) {
            out[0] = '\0';
            return 0;           /* both parts empty: keep index aligned */
        }
        src = toks + start;
        tlen -= start;
        hlen = tlen;
    }

    for (i = 0; i < hlen && n + 1 < cap; i++) {
        byte c = src[i];
        char ch;
        if (c == 0x01) {
            continue;           /* skip repeat markers */
        }
        if (c >= 0x2a && c <= 0x43) {
            ch = (char)(c + 0x37);
        } else if (c >= 0x20 && c <= 0x7e) {
            ch = (char)c;
        } else {
            ch = '?';
        }
        if (capitalize && n == 0 && ch >= 'a' && ch <= 'z') {
            ch = (char)(ch - 'a' + 'A');
        }
        out[n++] = ch;
    }
    out[n] = '\0';
    return n;
}

/*
 * Decode headword localIdx (0-based within record r) from record r.
 * Port of native/and.c decode_record, stopping at the wanted word.
 * All buffers must be locked by the caller.
 *
 * Returns TRUE and fills out (display text) on success.
 */
static Boolean glDecodeWord(const GLBook *book, const GLMeta *meta,
                            const byte *rec, const byte *c1, const byte *c2,
                            word r, word localIdx,
                            Boolean capitalize, char *out, word cap)
{
    word limit, ip, pi, pos, flen, tlen;
    word k;
    Boolean over;
    const byte *frag;

    if (r >= book->nrec || localIdx >= meta->limits[r]) {
        return FALSE;
    }
    limit = meta->limits[r];
    if (limit > book->recsize) {
        limit = book->recsize;
    }

    /* seed: the C2 seed line for this record */
    tlen = 0;
    if (meta->c2off[r + 1] > meta->c2off[r]) {
        word a = meta->c2off[r];
        word b = meta->c2off[r + 1];
        tlen = b - a - 1;
        if (tlen > sizeof(glToks)) {
            tlen = sizeof(glToks);
        }
        memcpy(glToks, c2 + a, tlen);
    }

    /* phrase pointers start after the packed nibble area */
    ip = (limit + 1) / 2;
    if (ip >= book->recsize) {
        return FALSE;
    }
    pi = rec[ip];
    if (pi >= meta->c1n) {
        return FALSE;
    }
    pos = meta->b7[r];
    frag = c1 + meta->c1off[pi];
    flen = meta->c1off[pi + 1] - meta->c1off[pi] - 1;

    over = FALSE;
    for (k = 0; k < limit; k++) {
        byte nib = (k & 1) ? (rec[k / 2] & 0x0f) : (rec[k / 2] >> 4);
        if (nib < tlen) {
            tlen = nib;
        }
        for (;;) {
            if (pos >= flen) {
                ip++;
                if (ip >= book->recsize) {
                    over = TRUE;
                    break;
                }
                pi = rec[ip];
                if (pi >= meta->c1n) {
                    over = TRUE;
                    break;
                }
                frag = c1 + meta->c1off[pi];
                flen = meta->c1off[pi + 1] - meta->c1off[pi] - 1;
                pos = 0;
                continue;
            }
            if (frag[pos] == 0x0a) {
                pos++;
                break;              /* end of this headword */
            }
            if (frag[pos] == 0) {
                pos++;
                continue;           /* skip */
            }
            if (tlen < sizeof(glToks) - 1) {
                glToks[tlen++] = frag[pos];
            }
            pos++;
        }
        if (over) {
            break;
        }
        if (k == localIdx) {
            glWordToText(glToks, tlen, capitalize, out, cap);
            return TRUE;
        }
    }
    return FALSE;
}

/*
 * Decode headword idx into buf.  capitalize selects the display form
 * (first letter uppercase); the search path needs the lowercase stored
 * form for correct ordering.
 */
static word GLWordAtMode(const GLBook *book, dword idx, char *buf,
                         word cap, Boolean capitalize)
{
    GLMeta *meta;
    byte *rec, *c1, *c2;
    word r, len = 0;

    if (cap == 0) {
        return 0;
    }
    buf[0] = '\0';
    if (!book->fh || idx >= book->wc) {
        return 0;
    }

    meta = (GLMeta *)MemLock(book->metaH);
    rec = (byte *)MemLock(book->recH);
    c1 = (byte *)MemLock(book->c1H);
    c2 = (byte *)MemLock(book->c2H);

    /* find the record containing this headword */
    r = 0;
    while (r + 1 < book->nrec && meta->cum[r + 1] <= idx) {
        r++;
    }
    if (idx >= meta->cum[r] &&
        glReadAt(book->fh, book->recbase + (dword)r * book->recsize,
                 rec, book->recsize)) {
        if (glDecodeWord(book, meta, rec, c1, c2, r,
                         (word)(idx - meta->cum[r]),
                         capitalize, buf, cap)) {
            len = strlen(buf);
        }
    }

    MemUnlock(book->c2H);
    MemUnlock(book->c1H);
    MemUnlock(book->recH);
    MemUnlock(book->metaH);
    return len;
}

/*
 * Decode headword idx into buf in display form (first letter
 * capitalized).
 */
word _pascal GLWordAt(const GLBook *book, dword idx, char *buf, word cap)
{
    return GLWordAtMode(book, idx, buf, cap, TRUE);
}

/*
 * Binary search for the first headword >= prefix.  Compares against
 * the lowercase stored form (matches native and_lower_bound).
 * Each probe decodes one record block, so this costs about
 * log2(wc) record reads - fast enough for interactive search.
 */
dword _pascal GLFindPrefix(const GLBook *book, const char *prefix)
{
    dword lo = 0;
    dword hi = book->wc;

    if (!book->fh) {
        return 0;
    }
    while (lo < hi) {
        dword mid = lo + (hi - lo) / 2;
        if (GLWordAtMode(book, mid, glCmpBuf, sizeof(glCmpBuf), FALSE) > 0 &&
            strcmp(glCmpBuf, prefix) < 0) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo;
}

/*----------------------------------------------------------------------
 * Article layer
 *---------------------------------------------------------------------*/

/*
 * Decode one prefix-coded token from a data page.
 * Port of native/and.c art_decode_token.  The page buffer (2048 bytes)
 * must be locked; bits are read MSB-first.
 *
 * Returns 0 on success (*val = token index), -1 on page exhaustion.
 */
static int glDecodeToken(const GLBook *book, const byte *page,
                         dword *bit, dword *val)
{
    dword code = 0;
    dword bitpos = *bit;
    word i;
    dword limit = 0x800L * 8;

    for (i = 1; i <= book->modelcnt; i++) {
        byte b;
        if (bitpos >= limit) {
            *bit = bitpos;
            return -1;
        }
        b = (page[bitpos >> 3] >> (7 - (bitpos & 7))) & 1;
        bitpos++;
        code = (code << 1) | b;
        if (book->nstart[i] <= code && code < book->nend[i]) {
            *bit = bitpos;
            *val = book->nval[i] + (code - book->nstart[i]);
            return 0;
        }
    }
    *bit = bitpos;
    return -1;
}

/*
 * Index lookup: find the data page holding article idx.
 * Port of native/and.c art_lookup.  blk points to the locked master
 * pages (idxH contents).
 *
 * Returns TRUE and sets page and sum on success.
 */
static Boolean glArticleLookup(const GLBook *book, const byte *masters,
                               dword idx, dword *page, dword *sum)
{
    /* masters[] was read from art_idx + 32, so master page m (which
     * lives at art_idx + (m+1)*32 in the file) starts at m*32 here. */
    const byte *blk = masters + (idx / book->artDiv) * 32;
    dword vbase, s, entry, last;

    vbase = rd32be(blk);
    s = (idx / book->artDiv) * book->artDiv;
    entry = 0;
    for (;;) {
        entry++;
        if (entry > 28) {
            return FALSE;
        }
        last = blk[4 + entry];
        s += last;
        if (s > idx) {
            break;
        }
    }
    entry--;
    if (entry == 0) {
        s -= blk[4];
    }
    s -= last;
    *page = entry + vbase;
    *sum = s;
    return TRUE;
}

/*
 * Decode article idx into buf as GEOS text with inline format
 * markers retained for styled rendering.
 *
 * The data page is read from the file on demand; output characters
 * are converted CP850 -> GEOS charset.  The format markers are kept
 * in-band so the draw layer can toggle styles:
 *
 *   0x1b 0x62 ('b')  bold ON
 *   0x1b 0x53 ('S')  bold OFF
 *   0xb1             highlight (italic) ON
 *   0xb2             highlight (italic) OFF
 *
 * 0xb0 (the article separator) never appears in text and is dropped.
 *
 * Port of native/and.c and_get_article.
 */
word _pascal GLGetArticle(const GLBook *book, dword idx, char *buf, word cap)
{
    byte *page, *tokoff;
    const byte *tokdata, *masters;
    dword pg, sum, bit, counter, val, ti, a, b;
    word outlen = 0;
    Boolean artstart = FALSE;

    buf[0] = '\0';
    if (!book->fh || idx >= book->wc || book->artTokn == 0 || cap < 16) {
        return 0;
    }

    page = (byte *)MemLock(book->pageH);
    tokoff = (byte *)MemLock(book->tokH);
    masters = (const byte *)MemLock(book->idxH);
    tokdata = tokoff + (dword)book->artTokn * 2;

    if (!glArticleLookup(book, masters, idx, &pg, &sum)) {
        MemUnlock(book->idxH);
        MemUnlock(book->tokH);
        MemUnlock(book->pageH);
        return 0;
    }

    bit = 0;
    counter = sum - 1;
    while (pg < book->artIC && outlen + 8 < cap) {
        if (!glReadAt(book->fh, book->artData + pg * 0x800, page, 0x800)) {
            break;
        }
        for (;;) {
            if (glDecodeToken(book, page, &bit, &val) < 0) {
                if (!artstart) {
                    goto done;
                }
                pg++;               /* continue on the next page */
                bit = 0;
                break;
            }
            if (val == 0) {
                counter++;
                if (artstart) {
                    goto done;      /* reached the next article */
                }
                if (counter == idx) {
                    artstart = TRUE;
                }
            } else if (artstart && val < book->artTokn) {
                /* The file stores tokn offsets: file offset j is the
                 * END of token j (native tokoff[j+1]); token 0 starts
                 * at 0.  Token val spans [off[val-1], off[val]). */
                a = (val > 0) ? rd16(tokoff + (val - 1) * 2) : 0;
                b = rd16(tokoff + val * 2);
                for (ti = a; ti < b && outlen + 4 < cap; ) {
                    byte c = tokdata[ti];
                    if (c == 0x1b) {
                        /* ESC + arg: emit both bytes verbatim */
                        if (ti + 1 < b) {
                            buf[outlen++] = 0x1b;
                            buf[outlen++] = tokdata[ti + 1];
                            ti += 2;
                        } else {
                            ti++;
                        }
                    } else if (c == 0xb1 || c == 0xb2) {
                        /* highlight on/off: emit verbatim */
                        buf[outlen++] = c;
                        ti++;
                    } else if (c == 0xb0) {
                        ti++;       /* separator, never in text */
                    } else {
                        buf[outlen++] = glCpToGeos(c);
                        ti++;
                    }
                }
            }
        }
    }
done:
    buf[outlen] = '\0';
    MemUnlock(book->idxH);
    MemUnlock(book->tokH);
    MemUnlock(book->pageH);
    return outlen;
}

/*----------------------------------------------------------------------
 * Open / close
 *---------------------------------------------------------------------*/

/*
 * Close a book.  Frees all blocks and closes the file.  Safe to call
 * on a zeroed struct (all handles 0).
 */
void _pascal GLBookClose(GLBook *book)
{
    if (book->fh) {
        FileClose(book->fh, FALSE);
    }
    if (book->c1H) {
        MemFree(book->c1H);
    }
    if (book->c2H) {
        MemFree(book->c2H);
    }
    if (book->metaH) {
        MemFree(book->metaH);
    }
    if (book->tokH) {
        MemFree(book->tokH);
    }
    if (book->idxH) {
        MemFree(book->idxH);
    }
    if (book->pageH) {
        MemFree(book->pageH);
    }
    if (book->recH) {
        MemFree(book->recH);
    }
    memset(book, 0, sizeof(GLBook));
}

/*
 * Read and validate the wordlist sub-stream header and tables at
 * absolute offset stream.  Returns TRUE on success.
 */
static Boolean glLoadWordlist(GLBook *book, dword stream)
{
    GLMeta *meta;
    byte hdr[14];
    byte *c1, *c2;
    word i, c1pos, start, stride, base;
    Boolean ok = FALSE;

    if (!glReadAt(book->fh, stream, hdr, 14)) {
        return FALSE;
    }
    if (rd16(hdr) != 0x0ffa && rd16(hdr) != 0x0ffb) {
        return FALSE;                   /* wrong wordlist magic */
    }
    base = rd16(hdr + 2);               /* record area = stream + base*recsize */
    book->nrec = rd16(hdr + 4);
    book->recsize = rd16(hdr + 6);
    book->c1len = rd16(hdr + 10);
    book->c2len = rd16(hdr + 12);
    if (book->nrec == 0 || book->nrec > GL_MAXBLOCKS ||
        book->recsize == 0 || book->recsize > 2048 || book->c1len == 0) {
        return FALSE;
    }

    /* C1 phrase table */
    book->c1H = glAlloc(book->c1len);
    if (!book->c1H) {
        return FALSE;
    }
    c1 = (byte *)MemLock(book->c1H);
    if (!glReadAt(book->fh, stream + 14, c1, book->c1len)) {
        MemUnlock(book->c1H);
        return FALSE;
    }

    /* C2 seed words (follow stride + offsets + b7 in the file) */
    book->c2H = glAlloc(book->c2len ? book->c2len : 1);
    if (!book->c2H) {
        MemUnlock(book->c1H);
        return FALSE;
    }
    c2 = (byte *)MemLock(book->c2H);
    if (!glReadAt(book->fh, stream + 14 + book->c1len + 2 +
                  2 * book->nrec + book->nrec, c2, book->c2len)) {
        MemUnlock(book->c2H);
        MemUnlock(book->c1H);
        return FALSE;
    }

    /* stride, record offsets and b7 */
    meta = (GLMeta *)MemLock(book->metaH);
    if (glReadAt(book->fh, stream + 14 + book->c1len, hdr, 2) &&
        glReadAt(book->fh, stream + 14 + book->c1len + 2,
                 meta->offScratch, 2 * book->nrec) &&
        glReadAt(book->fh, stream + 14 + book->c1len + 2 + 2 * book->nrec,
                 meta->b7, book->nrec)) {
        stride = rd16(hdr);
        meta->limits[0] = meta->offScratch[0];
        for (i = 1; i < book->nrec; i++) {
            word v = meta->offScratch[i] - meta->offScratch[i - 1] + stride;
            if (v >= 0x8000) {
                v -= 0x10000;           /* signed wrap */
            }
            meta->limits[i] = v;
        }
        meta->cum[0] = 0;
        for (i = 0; i < book->nrec; i++) {
            meta->cum[i + 1] = meta->cum[i] + meta->limits[i];
        }

        /* C1 phrase offset table (NUL-delimited segments) */
        c1pos = 0;
        meta->c1n = 0;
        for (i = 0; i < 256; i++) {
            word e;
            meta->c1off[i] = c1pos;
            e = c1pos;
            while (e < book->c1len && c1[e] != 0) {
                e++;
            }
            c1pos = (e < book->c1len) ? e + 1 : book->c1len;
            meta->c1n++;
            if (e >= book->c1len) {
                break;
            }
        }
        for (i = meta->c1n; i < 256; i++) {
            meta->c1off[i] = c1pos;
        }
        meta->c1off[256] = c1pos;

        /* C2 seed offset table (LF-delimited segments) */
        meta->c2n = 0;
        start = 0;
        for (i = 0; i < book->c2len && meta->c2n < GL_MAXBLOCKS; i++) {
            if (c2[i] == '\n') {
                meta->c2off[meta->c2n++] = start;
                start = i + 1;
            }
        }
        meta->c2off[meta->c2n] = start;
        if (meta->c2n < book->nrec) {
            for (i = meta->c2n; i <= book->nrec && i < GL_MAXBLOCKS; i++) {
                meta->c2off[i] = meta->c2off[meta->c2n];
            }
            meta->c2n = book->nrec;
        }

        /* record area */
        book->recbase = stream + (dword)base * book->recsize;
        book->recH = glAlloc(book->recsize);
        ok = (book->recH != 0);
    }
    MemUnlock(book->metaH);
    MemUnlock(book->c2H);
    MemUnlock(book->c1H);
    return ok;
}

/*
 * Read and validate the article layer: token table, stream header,
 * model table and index section.  Returns TRUE on success.
 */
static Boolean glLoadArticles(GLBook *book)
{
    byte hdr[32];
    byte four[4];
    dword aOff, rel, sOff, modelOff, idxOff, tokDataLen;
    word i;
    byte *tok;
    dword cur, prevD = 0, prevStart = 0, prevVal = 0;

    /* article section base is dword[2] of the file header */
    if (!glReadAt(book->fh, 8, four, 4)) {
        return FALSE;
    }
    aOff = rd32(four);
    if (!glReadAt(book->fh, aOff, four, 4)) {
        return FALSE;
    }
    rel = rd32(four);
    sOff = aOff + rel;

    /* stream header at S (8 big-endian dwords) */
    if (!glReadAt(book->fh, sOff, hdr, 32)) {
        return FALSE;
    }
    if (rd32be(hdr) != 0x76232828L) {
        return FALSE;                   /* wrong article stream magic */
    }
    modelOff = rd32be(hdr + 8);
    idxOff = rd32be(hdr + 12);
    book->wc = rd32be(hdr + 16);
    book->artIC = rd32be(hdr + 20);
    book->artData = sOff + rd32be(hdr + 4);

    /* token table at A+4: data_len(2) tok_n(2), offsets, data */
    if (!glReadAt(book->fh, aOff + 4, four, 4)) {
        return FALSE;
    }
    tokDataLen = rd16(four);
    book->artTokn = rd16(four + 2);
    if (book->artTokn == 0 || book->artTokn > 4096) {
        return FALSE;
    }
    book->tokH = glAlloc((word)(book->artTokn * 2 + tokDataLen));
    if (!book->tokH) {
        return FALSE;
    }
    tok = (byte *)MemLock(book->tokH);
    if (!glReadAt(book->fh, aOff + 8, tok,
                  (word)(book->artTokn * 2 + tokDataLen))) {
        MemUnlock(book->tokH);
        return FALSE;
    }
    MemUnlock(book->tokH);

    /* model table at S+model_off: cnt + cnt big-endian dwords */
    if (!glReadAt(book->fh, sOff + modelOff, four, 4)) {
        return FALSE;
    }
    if (rd32be(four) > GL_MAX_NODES) {
        return FALSE;
    }
    book->modelcnt = (word)rd32be(four);
    for (i = 1; i <= book->modelcnt; i++) {
        /* keys[i] = D[i-1]; keys[0] = 0 */
        if (!glReadAt(book->fh, sOff + modelOff + 4 + (dword)(i - 1) * 4,
                      four, 4)) {
            return FALSE;
        }
        cur = rd32be(four);
        book->nstart[i] = 2 * (prevStart + prevD);
        book->nend[i] = book->nstart[i] + cur;
        book->nval[i] = prevVal + prevD;
        prevStart = book->nstart[i];
        prevVal = book->nval[i];
        prevD = cur;
    }

    /* index header at S+idx_off: div is big-endian dword [4] */
    if (!glReadAt(book->fh, sOff + idxOff, hdr, 24)) {
        return FALSE;
    }
    book->artDiv = rd32be(hdr + 16);
    if (book->artDiv == 0) {
        return FALSE;
    }
    book->artIdx = sOff + idxOff;

    /* master pages: (wc/div + 1) pages of 32 bytes, starting at idx+32.
     * Allocate one extra page: the lookup walk reads blk[4+entry] for
     * entry up to 28, i.e. one byte past a 32-byte master page; that
     * byte belongs to the next page in the file.  Read it from the
     * file so the last master page sees the real byte, not padding. */
    {
        word npages = (word)(book->wc / book->artDiv) + 1;
        word want = (word)(npages + 1) * 32;
        byte *p;

        book->idxH = glAlloc(want);
        if (!book->idxH) {
            return FALSE;
        }
        p = (byte *)MemLock(book->idxH);
        /* read npages+1 pages if the file has them; fall back to
         * npages (the rest stays zero from HAF_ZERO_INIT) */
        if (!glReadAt(book->fh, book->artIdx + 32, p, want)) {
            if (!glReadAt(book->fh, book->artIdx + 32, p, npages * 32)) {
                MemUnlock(book->idxH);
                return FALSE;
            }
        }
        MemUnlock(book->idxH);
    }

    /* shared data-page buffer */
    book->pageH = glAlloc(0x800);
    return (book->pageH != 0);
}

/*
 * Try to open "<path>\<name>.AND" after switching to the given
 * standard path, then a plain "<name>.AND" in the same path.
 * Returns a file handle or 0.
 */
static FileHandle glTryOpen(StandardPath sp, const char *path, const char *name)
{
    char file[80];
    FileHandle fh;

    FileSetStandardPath(sp);
    strcpy(file, path);
    strcat(file, "\\");
    strcat(file, name);
    strcat(file, ".AND");
    fh = FileOpen(file, FILE_ACCESS_R | FILE_DENY_RW);
    if (fh) {
        return fh;
    }
    strcpy(file, name);
    strcat(file, ".AND");
    return FileOpen(file, FILE_ACCESS_R | FILE_DENY_RW);
}

/*
 * Open a book by base name.  The books live in the userdata area in
 * the subfolder LEX (the document folder only holds user documents
 * in GEOS format).  Falls back to a plain "<name>.AND" in the same
 * standard path.
 */
Boolean _pascal GLBookOpen(GLBook *book, const char *name)
{
    byte hdr[4];

    memset(book, 0, sizeof(GLBook));

    book->fh = glTryOpen(SP_USER_DATA, "LEX", name);
    if (!book->fh) {
        return FALSE;
    }

    /* the meta block is needed while loading the wordlist */
    book->metaH = glAlloc(sizeof(GLMeta));
    if (!book->metaH) {
        GLBookClose(book);
        return FALSE;
    }

    /* dword[1] of the file header: wordlist sub-stream offset */
    if (!glReadAt(book->fh, 4, hdr, 4)) {
        GLBookClose(book);
        return FALSE;
    }
    if (!glLoadWordlist(book, rd32(hdr))) {
        GLBookClose(book);
        return FALSE;
    }
    if (!glLoadArticles(book)) {
        GLBookClose(book);
        return FALSE;
    }
    return TRUE;
}

/*----------------------------------------------------------------------
 * Book scanning
 *---------------------------------------------------------------------*/

/*
 * Read the short title from a .AND file's book-info block.
 * The book-info block is at dword[0]; the short title is a
 * NUL-terminated CP850 string starting at byte 3 of the block
 * (bytes 0-2 are marker/length bytes).  The title may have a
 * leading marker char ('#', '0', etc.) which is stripped.
 *
 * Converts CP850 to GEOS charset and writes into out (NUL-terminated).
 */
static void glReadBookTitle(FileHandle fh, char *out, word outcap)
{
    byte hdr[4];
    dword infoOff;
    byte buf[48];
    word i, n = 0;

    out[0] = '\0';
    if (outcap < 2 || !glReadAt(fh, 0, hdr, 4)) {
        return;
    }
    infoOff = rd32(hdr);
    /* read the first 48 bytes of the book-info block */
    if (!glReadAt(fh, infoOff, buf, sizeof(buf))) {
        return;
    }
    /* short title starts at byte 3 (after 0x00, marker, 0x00) */
    if (buf[2] != 0) {
        /* some files have a different prefix; scan for first
         * printable run */
        i = 0;
        while (i < sizeof(buf) && (buf[i] < 0x20 || buf[i] > 0x7e)) {
            i++;
        }
    } else {
        i = 3;
    }
    /* copy and convert until NUL or end of buffer */
    while (i < sizeof(buf) && n + 1 < outcap) {
        byte c = buf[i];
        if (c == 0) {
            break;
        }
        i++;
        /* strip leading marker chars */
        if (n == 0 && (c == '#' || c == '0' || c == ' ' || c < 0x20)) {
            continue;
        }
        out[n++] = glCpToGeos(c);
    }
    out[n] = '\0';
}

/*
 * Scan userdata\LEX for .AND files and fill the info array.
 * Returns the number of books found (0..GL_MAX_BOOKS).
 */
word _pascal GLScanBooks(GLBookInfo *infos)
{
    FileEnumParams params;
    FileExtAttrDesc returnAttrs[2];
    MemHandle bufH;
    word numNoFit;
    word count = 0;
    char *names;

    FileSetStandardPath(SP_USER_DATA);
    FilePushDir();
    FileSetCurrentPath(0, "LEX");

    /* enumerate non-GEOS files, return just names */
    returnAttrs[0].FEAD_attr = FEA_NAME;
    returnAttrs[0].FEAD_value = (void *)0;
    returnAttrs[0].FEAD_size = 0;
    returnAttrs[0].FEAD_name = (void *)0;
    returnAttrs[1].FEAD_attr = FEA_END_OF_LIST;

    params.FEP_searchFlags = FESF_NON_GEOS;
    params.FEP_returnAttrs = returnAttrs;
    params.FEP_returnSize = sizeof(FileLongName);
    params.FEP_matchAttrs = (void *)0;
    params.FEP_bufSize = GL_MAX_BOOKS;
    params.FEP_skipCount = 0;
    params.FEP_callback = (void *)0;
    params.FEP_callbackAttrs = (void *)0;
    params.FEP_cbData1 = 0;
    params.FEP_cbData2 = 0;
    params.FEP_headerSize = 0;

    if (FileEnum(&params, &bufH, &numNoFit) == 0xffff) {
        FilePopDir();
        return 0;
    }
    if (bufH == 0) {
        FilePopDir();
        return 0;
    }

    names = (char *)MemLock(bufH);
    {
        word i;
        for (i = 0; i < numNoFit && count < GL_MAX_BOOKS; i++) {
            char *fn = names + i * sizeof(FileLongName);
            FileHandle fh;
            word fnlen, j;

            /* check for .AND extension (case-insensitive) */
            fnlen = 0;
            while (fn[fnlen]) {
                fnlen++;
            }
            if (fnlen < 5) {
                continue;
            }
            /* check last 4 chars are ".AND" (case-insensitive) */
            if ((fn[fnlen-4] != '.' &&
                 fn[fnlen-4] != '.') ||
                (fn[fnlen-3] != 'A' && fn[fnlen-3] != 'a') ||
                (fn[fnlen-2] != 'N' && fn[fnlen-2] != 'n') ||
                (fn[fnlen-1] != 'D' && fn[fnlen-1] != 'd')) {
                continue;
            }

            /* open the file and read the short title */
            fh = FileOpen(fn, FILE_ACCESS_R | FILE_DENY_RW);
            if (!fh) {
                continue;
            }
            glReadBookTitle(fh, infos[count].title,
                            sizeof(infos[count].title));
            FileClose(fh, FALSE);

            /* copy the base name (without .AND extension) */
            if (fnlen - 4 >= sizeof(infos[count].name)) {
                fnlen = sizeof(infos[count].name) - 1;
            }
            for (j = 0; j < fnlen - 4; j++) {
                infos[count].name[j] = fn[j];
            }
            infos[count].name[fnlen - 4] = '\0';
            count++;
        }
    }
    MemUnlock(bufH);
    MemFree(bufH);
    FilePopDir();
    return count;
}
