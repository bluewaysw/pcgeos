/*%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

PROJECT:    PC/GEOS
MODULE:     Native PDF Translation Library
FILE:       pdfWriter.c

AUTHOR:     Codex/MeyerK, Nov 2026

FUNCTIONS:
    PdfBegin       - Start PDF object output
    PdfBeginPage   - Open a page content stream
    PdfEndPage     - Close a page content stream
    PdfFinish      - Emit the page tree and cross-reference table
    PdfText        - Write PDF text operations

REVISION HISTORY:
    Name            Date        Description
    ----            ----        -----------
    Codex/MeyerK    11/07/26    Add GeoWorks-style module header.

DESCRIPTION:
    Write PDF 1.5 objects and page streams without seeking.
    Buffer only small output chunks and retain object offsets.

%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%*/

/* PDF object serialization, shared verbatim by GEOS and host regression tests.
 * Object IDs: 1 catalog, 2 pages, then the standard 14 PDF fonts;
 * each page then owns content, indirect length, page dictionary, in that order.
 */
#include "pdfWriter.h"
#include "pdfFont.h"
#include <heap.h>
#include <zlib.h>
#ifndef PDF_HOST_TEST
#include <resource.h>
#pragma Code ("PdfCode")
extern int _pascal PDFDEFLATE(z_stream *streamP, int flush);
typedef void _pascal PdfPointTransformCall(void *context, PdfFixed *xP,
                                          PdfFixed *yP, PdfPointTransform *callback);
#else
#define PDFDEFLATE deflate
#endif

typedef struct PdfFlate {
    MemHandle blockH;
    z_stream stream;
    unsigned char buffer[PDF_BUFFER_SIZE];
} PdfFlate;

static void _pascal ReleaseFlate(PdfDocument *p)
{
    PdfFlate *flateP = p->flateP;

    deflateEnd(&flateP->stream);
    MemFree(flateP->blockH);
    p->flateP = (void*)0;
}

static void _pascal WriteFlate(PdfDocument *p, int flush)
{
    PdfFlate *flateP = p->flateP;
    z_stream *streamP = &flateP->stream;
    PdfWord count;
    int status;

    streamP->next_in = p->buffer;
    streamP->avail_in = p->used;
    do {
        streamP->next_out = flateP->buffer;
        streamP->avail_out = sizeof(flateP->buffer);
        status = PDFDEFLATE(streamP, flush);
        if (status != Z_OK && status != Z_STREAM_END) {
            p->error = PDF_STATE_ERROR;
            break;
        }

        count = sizeof(flateP->buffer) - streamP->avail_out;
        if (count > 0xffffffffUL - p->position) {
            p->error = PDF_LIMIT_ERROR;
        } else if (count && PdfSink(p, flateP->buffer, count)) {
            p->error = PDF_IO_ERROR;
        } else {
            p->position += count;
        }
    } while (!p->error && status != Z_STREAM_END &&
             (streamP->avail_in || flush == Z_FINISH));
    p->used = 0;
}

static void byteOut(PdfDocument *p, unsigned char c)
{
    if (p->error) {
        return;
    }
    /* The compressed stream counts only the bytes that go to the sink. */
    if (!p->flateP) {
        if (p->position == 0xffffffffUL) {
            p->error = PDF_LIMIT_ERROR;
            return;
        }
        ++p->position;
    }

    p->buffer[p->used++] = c;
    if (p->used == PDF_BUFFER_SIZE) {
        PdfFlush(p);
    }
}

/* Commit only complete output chunks; remember stream errors in the job. */
void PdfFlush(PdfDocument *p)
{
    if (p->error || !p->used) {
        return;
    }
    if (p->flateP) {
        WriteFlate(p, Z_NO_FLUSH);
        return;
    }

    if (PdfSink(p, p->buffer, p->used)) {
        p->error = PDF_IO_ERROR;
    }
    p->used = 0;
}

void PdfRaw(PdfDocument *p, const char *s)
{
    while (*s && !p->error) {
        byteOut(p, (unsigned char)*s++);
    }
}

void PdfWriteBytes(PdfDocument *p, const void *data, PdfWord size)
{
    const unsigned char *dataP = data;

    while (size-- && !p->error) byteOut(p, *dataP++);
}

void PdfUnsigned(PdfDocument *p, PdfDWord v)
{
    char digits[10];
    int n = 0;

    do {
        digits[n++] = (char)('0' + v % 10);
        v /= 10;
    } while (v);
    while (n) {
        byteOut(p, (unsigned char)digits[--n]);
    }
}

void PdfInteger(PdfDocument *p, PdfFixed v)
{
    PdfDWord n = (PdfDWord)v;

    if (v < 0) {
        byteOut(p, '-');
        n = 0UL - n;
    }

    PdfUnsigned(p, n);
    byteOut(p, ' ');
}

void PdfNumber(PdfDocument *p, PdfFixed v)
{
    PdfDWord mag, frac;
    int i;

    mag = (PdfDWord)v;
    if (v < 0) {
        byteOut(p, '-');
        mag = 0UL - mag;
    }

    PdfUnsigned(p, mag >> 16);
    frac = mag & 65535UL;
    if (frac) {
        byteOut(p, '.');
        /* Five decimal places, truncate. Never floating point or exponent. */
        for (i = 0; i < 5 && frac; ++i) {
            frac *= 10;
            byteOut(p, (unsigned char)('0' + (frac >> 16)));
            frac &= 65535UL;
        }
    }

    byteOut(p, ' ');
}

/* Xref offsets are recorded at object start, before any buffered bytes. */
void PdfObject(PdfDocument *p, PdfWord id)
{
    if (id >= PDF_MAX_OBJECTS) {
        p->error = PDF_LIMIT_ERROR;
        return;
    }

    p->offsets[id] = p->position;
    PdfUnsigned(p, id);
    PdfRaw(p, " 0 obj\n");
}

void PdfReference(PdfDocument *p, PdfWord id)
{
    PdfUnsigned(p, id);
    PdfRaw(p, " 0 R ");
}

/* Write the stream dictionary before sending any bytes to the compressor.
 * A nonzero length1 supplies the uncompressed length of a font program. */
void _pascal PdfBeginStream(PdfDocument *p, PdfWord id, PdfWord lengthId,
                            PdfDWord length1)
{
    MemHandle blockH;
    PdfFlate *flateP;
    int status;

    if (p->error) {
        return;
    }
    if (p->flateP) {
        p->error = PDF_STATE_ERROR;
        return;
    }

    /* zlib keeps the stream address while the job block can move. */
    blockH = MemAlloc(sizeof(*flateP), HF_DYNAMIC, HAF_ZERO_INIT | HAF_LOCK);
    if (!blockH) {
        p->error = PDF_LIMIT_ERROR;
        return;
    }
    flateP = MemDeref(blockH);
    flateP->blockH = blockH;
    /* Use a 2 KB window and small tables to bound the required memory. */
    status = deflateInit2(&flateP->stream, Z_BEST_SPEED, Z_DEFLATED,
                          11, 3, Z_DEFAULT_STRATEGY);
    if (status != Z_OK) {
        MemFree(blockH);
        p->error = status == Z_MEM_ERROR ? PDF_LIMIT_ERROR : PDF_STATE_ERROR;
        return;
    }

    PdfObject(p, id);
    PdfRaw(p, "<< /Filter /FlateDecode /Length ");
    PdfReference(p, lengthId);
    if (length1) {
        PdfRaw(p, "/Length1 ");
        PdfUnsigned(p, length1);
        PdfRaw(p, " ");
    }
    PdfRaw(p, ">>\nstream\n");
    PdfFlush(p);
    p->contentStart = p->position;
    p->flateP = flateP;
    if (p->error) {
        ReleaseFlate(p);
    }
}

/* Keep the separator and the indirect length outside the compressed data. */
void _pascal PdfEndStream(PdfDocument *p, PdfWord lengthId)
{
    PdfDWord length;

    if (!p->flateP) {
        if (!p->error) {
            p->error = PDF_STATE_ERROR;
        }
        return;
    }
    if (!p->error) {
        WriteFlate(p, Z_FINISH);
    }
    ReleaseFlate(p);
    if (p->error) {
        return;
    }

    length = p->position - p->contentStart;
    PdfRaw(p, "\nendstream\nendobj\n");
    PdfObject(p, lengthId);
    PdfUnsigned(p, length);
    PdfRaw(p, "\nendobj\n");
}

/* Retained geometry supplies a native point-transform callback. Ordinary
 * writer primitives use their existing caller CTM and leave it unset. */
void _pascal PdfPathPoint(PdfDocument *p, PdfFixed x, PdfFixed y)
{
    if (p->pathTransform) {
#ifdef PDF_HOST_TEST
        p->pathTransform(p, &x, &y);
#else
        /* Movable code pointers contain virtual segments, not CPU segments. */
        ((PdfPointTransformCall *)ProcCallFixedOrMovable_pascal)(
            p, &x, &y, p->pathTransform);
#endif
    }
    PdfNumber(p, x);
    PdfNumber(p, y);
}

void _pascal PdfPathRect(PdfDocument *p, PdfFixed x1, PdfFixed y1, PdfFixed x2, PdfFixed y2)
{
    PdfPathPoint(p, x1, y1);
    PdfRaw(p, "m ");
    PdfPathPoint(p, x2, y1);
    PdfRaw(p, "l ");
    PdfPathPoint(p, x2, y2);
    PdfRaw(p, "l ");
    PdfPathPoint(p, x1, y2);
    PdfRaw(p, "l h\n");
}

/***********************************************************************
 *
 * FUNCTION:    PdfBegin
 *
 * DESCRIPTION: Write the initial PDF header and objects.
 *
 * PARAMETERS:  p = document context.
 *
 * STRATEGY:    Write the PDF header and fixed shared objects.
 *
 * KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:
 *              Remember object offsets without seeking.
 *
 * REVISION HISTORY:
 *      Codex/MeyerK 11/07/26 Document routine.
 *
 ***********************************************************************/

void PdfBegin(PdfDocument *p)
{
    PdfWord i;

    p->position = 0;
    p->used = 0;
    p->pages = 0;
    p->error = 0;
    p->inPage = 0;
    p->finished = 0;
    p->transformed = 0;
    p->imageOpen = 0;

    if (!p->width || !p->height) {
        p->error = PDF_STATE_ERROR;
        return;
    }

    PdfRaw(p, "%PDF-1.5\n%\200\201\202\203\n");
    PdfObject(p, 1);
    PdfRaw(p, "<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

    /* Standard Type 1 font objects are shared by every page. */
    for (i = 0; i < PDF_FONT_COUNT; ++i) {
        PdfObject(p, (PdfWord)(3 + i));
        PdfRaw(p, "<< /Type /Font /Subtype /Type1 /BaseFont /");
        if (i < 4) {
            PdfRaw(p, "Helvetica");
        } else if (i < 8) {
            PdfRaw(p, "Times");
        } else if (i < 12) {
            PdfRaw(p, "Courier");
        } else {
            PdfRaw(p, i == PDF_FONT_SYMBOL ? "Symbol" : "ZapfDingbats");
        }
        if (i < 12) {
            if (i == 4) {
                PdfRaw(p, "-Roman");
            } else if ((i & 3) == 1) {
                PdfRaw(p, "-Bold");
            } else if ((i & 3) == 2) {
                PdfRaw(p, i < 8 && i >= 4 ? "-Italic" : "-Oblique");
            } else if ((i & 3) == 3) {
                PdfRaw(p, i < 8 && i >= 4 ? "-BoldItalic" : "-BoldOblique");
            }
            PdfRaw(p, " /Encoding /MacRomanEncoding");
        }

        PdfRaw(p, " >>\nendobj\n");
    }
}

/***********************************************************************
 *
 * FUNCTION:    PdfBeginPage
 *
 * DESCRIPTION: Begin a physical page content stream.
 *
 * PARAMETERS:  p = document context.
 *
 * STRATEGY:    Open the content stream and clip to physical paper.
 *
 * KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:
 *              Requires a valid document state.
 *
 * REVISION HISTORY:
 *      Codex/MeyerK 11/07/26 Document routine.
 *
 ***********************************************************************/

void PdfBeginPage(PdfDocument *p)
{
    PdfWord id;

    if (p->error) {
        return;
    }
    if (p->inPage || p->finished) {
        p->error = PDF_STATE_ERROR;
        return;
    }

    if (p->pages == PDF_MAX_PAGES) {
        p->error = PDF_LIMIT_ERROR;
        return;
    }

    id = (PdfWord)(PDF_FIRST_PAGE_OBJECT + 3 * p->pages);
    PdfBeginStream(p, id, (PdfWord)(id + 1), 0);
    if (p->error) {
        return;
    }

    /* A fresh page starts with a clean transformation state. */
    p->inPage = 1;
    p->transformed = 0;
    PdfRaw(p, "q\n1 0 0 -1 0 ");
    PdfUnsigned(p, p->height);
    PdfRaw(p, " cm\n");
    /* Physical paper boundary also clips rotated/tiled document pages. */
    PdfRaw(p, "0 0 ");
    PdfUnsigned(p, p->width);
    PdfRaw(p, " ");
    PdfUnsigned(p, p->height);
    PdfRaw(p, " re W n\n");
}

void PdfPageMatrix(PdfDocument *p, const PdfFixed *m)
{
    int i;

    if (!p->inPage || p->transformed) {
        p->error = PDF_STATE_ERROR;
        return;
    }

    for (i = 0; i < 6; ++i) {
        p->pageMatrix[i] = m[i];
    }
    p->transformed = 1;
}

void PdfApplyPageMatrix(PdfDocument *p)
{
    int i;

    if (!p->inPage || !p->transformed) {
        p->error = PDF_STATE_ERROR;
        return;
    }

    for (i = 0; i < 6; ++i) {
        PdfNumber(p, p->pageMatrix[i]);
    }
    PdfRaw(p, "cm\n");
}

/***********************************************************************
 *
 * FUNCTION:    PdfEndPage
 *
 * DESCRIPTION: Close the physical page content stream.
 *
 * PARAMETERS:  p = document context.
 *
 * STRATEGY:    Close the content stream and emit a page dictionary.
 *
 * KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:
 *              Flush can report stream failure.
 *
 * REVISION HISTORY:
 *      Codex/MeyerK 11/07/26 Document routine.
 *
 ***********************************************************************/

void PdfEndPage(PdfDocument *p)
{
    PdfWord id, i;

    if (p->error) {
        return;
    }
    if (!p->inPage || p->imageOpen) {
        p->error = PDF_STATE_ERROR;
        return;
    }

    id = (PdfWord)(PDF_FIRST_PAGE_OBJECT + 3 * p->pages);
    PdfRaw(p, "Q\n");
    PdfEndStream(p, (PdfWord)(id + 1));
    if (p->error) {
        return;
    }
    PdfObject(p, (PdfWord)(id + 2));
    PdfRaw(p, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ");
    PdfUnsigned(p, p->width);
    PdfRaw(p, " ");
    PdfUnsigned(p, p->height);
    PdfRaw(p, "] /Resources << /ProcSet [/PDF /Text /ImageB /ImageC /ImageI] /Font << ");
    for (i = 0; i < PDF_FONT_COUNT; ++i) {
        PdfRaw(p, "/F");
        PdfUnsigned(p, i);
        PdfRaw(p, " ");
        PdfReference(p, (PdfWord)(3 + i));
    }

    PdfFontResources(p);
    PdfRaw(p, ">> >> /Contents ");
    PdfReference(p, id);
    PdfRaw(p, ">>\nendobj\n");
    ++p->pages;
    p->inPage = 0;
    PdfFontWritePending(p);
    PdfFlush(p); /* Bound latency and detect a failed stream at each page. */
}

/***********************************************************************
 *
 * FUNCTION:    PdfFinish
 *
 * DESCRIPTION: Write the PDF cross-reference table and trailer.
 *
 * PARAMETERS:  p = document context.
 *
 * STRATEGY:    Write the page tree, xref offsets and trailer.
 *
 * KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:
 *              Page count and object ID ranges are bounded.
 *
 * REVISION HISTORY:
 *      Codex/MeyerK 11/07/26 Document routine.
 *
 ***********************************************************************/

void PdfFinish(PdfDocument *p)
{
    PdfWord i, total;
    PdfDWord xref, divisor, offset;
    PdfWord nextFree, j;

    if (p->flateP) {
        ReleaseFlate(p);
        if (!p->error) {
            p->error = PDF_STATE_ERROR;
        }
    }
    if (p->error) {
        return;
    }
    if (p->inPage || p->finished || !p->pages) {
        p->error = PDF_STATE_ERROR;
        return;
    }

    PdfObject(p, 2);
    PdfRaw(p, "<< /Type /Pages /Count ");
    PdfUnsigned(p, p->pages);
    PdfRaw(p, " /Kids [");
    for (i = 0; i < p->pages; ++i)
        PdfReference(p, (PdfWord)(PDF_FIRST_PAGE_OBJECT + 3 * i + 2));
    PdfRaw(p, "] >>\nendobj\n");

    /* Xref offsets refer to the serialized stream, not buffer positions. */
    xref = p->position;
    total = (PdfWord)(PDF_FIRST_PAGE_OBJECT + 3 * p->pages);
    if (p->fontCount) total = PDF_FIRST_FONT_OBJECT + PDF_FONT_OBJECT_COUNT * p->fontCount;
    PdfRaw(p, "xref\n0 ");
    PdfUnsigned(p, total);
    PdfRaw(p, "\n");
    for (i = 0; i < total; ++i) {
        offset = p->offsets[i];
        if (!offset) {
            nextFree = 0;
            for (j = i + 1; j < total; ++j) {
                if (!p->offsets[j]) {
                    nextFree = j;
                    break;
                }
            }
            offset = nextFree;
        }
        for (divisor = 1000000000UL; divisor; divisor /= 10)
            byteOut(p, (unsigned char)('0' + offset / divisor % 10));
        PdfRaw(p, i == 0 ? " 65535 f \n" :
               p->offsets[i] ? " 00000 n \n" : " 00000 f \n");
    }

    PdfRaw(p, "trailer\n<< /Size ");
    PdfUnsigned(p, total);
    PdfRaw(p, " /Root 1 0 R >>\nstartxref\n");
    PdfUnsigned(p, xref);
    PdfRaw(p, "\n%%EOF\n");
    PdfFlush(p);
    p->finished = !p->error;
}

void PdfColor(PdfDocument *p, PdfDWord rgb, int stroke)
{
    int i;
    /* GEOS RGBColorAsDWord stores red in the lowest byte. */
    for (i = 0; i < 3; ++i) {
        PdfNumber(p, (PdfFixed)(((rgb & 255UL) * 65536UL) / 255));
        rgb >>= 8;
    }

    PdfRaw(p, stroke ? "RG\n" : "rg\n");
}

void _pascal PdfTextFont(PdfDocument *p, PdfFixed size, PdfWord font)
{
    PdfRaw(p, "/F");
    PdfUnsigned(p, font);
    PdfRaw(p, " ");
    PdfNumber(p, size);
    PdfRaw(p, "Tf\n");
}

/* Keep absolute glyph positions; no PDF font-width table is needed. */
void PdfText(PdfDocument *p, PdfFixed x, PdfFixed y,
             const unsigned char *s, PdfWord count)
{
    PdfWord i;
    unsigned char c;

    PdfRaw(p, "1 0 0 -1 ");
    PdfNumber(p, x);
    PdfNumber(p, y);
    PdfRaw(p, "Tm (");

    for (i = 0; i < count; ++i) {
        c = s[i];
        if (c == '(' || c == ')' || c == '\\') {
            byteOut(p, '\\');
        }
        if (c < 32 || c >= 127) {
            byteOut(p, '\\');
            byteOut(p, (unsigned char)('0' + (c >> 6)));
            byteOut(p, (unsigned char)('0' + ((c >> 3) & 7)));
            byteOut(p, (unsigned char)('0' + (c & 7)));
        } else byteOut(p, c);
    }

    PdfRaw(p, ") Tj\n");
}
