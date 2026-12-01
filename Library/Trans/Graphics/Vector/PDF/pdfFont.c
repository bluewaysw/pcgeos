/* Native full TrueType embedding. Author: Codex/MeyerK.
 * Read only the metadata needed for simple SBCS PDF fonts. No font engine,
 * compression, subsetting, destination seek or complete-font buffer. */
#ifdef PDF_HOST_TEST
#include "Test/fontmock.h"
#else
#include <geos.h>
#include <heap.h>
#include <file.h>
#include <font.h>
#include <fontID.h>
#include <graphics.h>
#include <Ansi/string.h>
#endif
#include "pdfFont.h"

#pragma code_seg("pdfFont_TEXT")

enum { T_OS2, T_NAME, T_HEAD, T_HHEA, T_HMTX, T_MAXP,
       T_CMAP, T_POST, T_GLYF, T_LOCA, T_COUNT };
typedef struct { PdfDWord offset, length; } PdfTable;
typedef struct {
    PdfFontFace face;
    PdfWord fileH, emitted, units, glyphs, metrics, weight, flags, allocFailed;
    PdfFixed box[4], ascent, descent, capHeight, angle;
    char name[64];
    unsigned char valid[32];
    PdfWord widths[256];
    PdfTable tables[T_COUNT];
} PdfEmbeddedFont;

static const PdfDWord tags[T_COUNT] = {
    0x4f532f32UL, 0x6e616d65UL, 0x68656164UL, 0x68686561UL,
    0x686d7478UL, 0x6d617870UL, 0x636d6170UL, 0x706f7374UL,
    0x676c7966UL, 0x6c6f6361UL
};
static const PdfWord extendedUnicode[128] = {
#include <Internal/geosUnicode.h>
};

extern word _pascal PDFGETTTFFACE(word gs, PdfFontFace *faceP);

static PdfWord _pascal BigWord(const unsigned char *p)
{
    return (PdfWord)((PdfWord)p[0] << 8 | p[1]);
}

static PdfDWord _pascal BigDWord(const unsigned char *p)
{
    return (PdfDWord)BigWord(p) << 16 | BigWord(p + 2);
}

static PdfWord _pascal Unicode(PdfWord ch)
{
    if (ch < 32 || ch == 127) return 0;
    return ch < 128 ? ch : extendedUnicode[ch - 128];
}

/* OS/2 versions 0 and 1 assign no meaning to the high bits. Decline
 * conflicting low bits, even for old tables that permit a looser policy.
 * Preview & Print needs a read-only document policy that is not provided. */
static int _pascal EmbeddingPermitted(PdfWord version, PdfWord flags)
{
    if (version > 5 || (flags & 1)) return 0;
    if (version < 2) flags &= 15;
    if (flags & ~0x0108) return 0;
    return 1;
}

static int _pascal ReadAt(PdfEmbeddedFont *f, PdfDWord pos,
                          void *dataP, PdfWord count)
{
    if (pos > f->face.fileSize || count > f->face.fileSize - pos) return 0;
    return FilePos(f->fileH, pos, FILE_POS_START) == pos &&
           FileRead(f->fileH, dataP, count, 0) == count;
}

static PdfFixed _pascal Metric(PdfEmbeddedFont *f, PdfWord value)
{
    return (PdfFixed)(short)value * 1000L / f->units;
}

/* Only Adobe Latin names with an unambiguous Unicode cmap lookup are used.
 * The remaining GEOS mathematical characters use native outlines. */
static int _pascal LatinCode(PdfWord ch)
{
    switch (ch) {
    case 0xad: case 0xb0: case 0xb2: case 0xb3: case 0xb6:
    case 0xb7: case 0xb8: case 0xb9: case 0xba: case 0xbd:
    case 0xc3: case 0xc5: case 0xc6: case 0xd7:
        return 0;
    }
    return Unicode(ch) != 0;
}

static int _pascal ReadName(PdfEmbeddedFont *f)
{
    unsigned char b[12], ch[2];
    PdfTable *t = &f->tables[T_NAME];
    PdfWord count, storage, i, platform, size, offset, j, priority, best = 0;

    if (t->length < 6 || !ReadAt(f, t->offset, b, 6) || BigWord(b) > 1) return 0;
    count = BigWord(b + 2);
    storage = BigWord(b + 4);
    if ((PdfDWord)count * 12 + 6 > t->length ||
        storage < (PdfDWord)count * 12 + 6 || storage > t->length) return 0;
    for (i = 0; i < count; ++i) {
        if (!ReadAt(f, t->offset + 6 + (PdfDWord)i * 12, b, 12)) return 0;
        platform = BigWord(b);
        priority = platform == 3 && BigWord(b + 2) == 1 ? 2 :
                   platform == 1 && BigWord(b + 2) == 0 ? 1 : 0;
        if (BigWord(b + 6) != 6 || priority <= best) continue;
        size = BigWord(b + 8);
        offset = BigWord(b + 10);
        if (!size || (platform == 3 && (size & 1)) ||
            (PdfDWord)storage + offset + size > t->length) return 0;
        size /= platform == 3 ? 2 : 1;
        if (size >= sizeof(f->name)) return 0;
        for (j = 0; j < size; ++j) {
            if (!ReadAt(f, t->offset + storage + offset +
                        (PdfDWord)j * (platform == 3 ? 2 : 1), ch,
                        platform == 3 ? 2 : 1)) return 0;
            if (platform == 3 && ch[0]) return 0;
            f->name[j] = ch[platform == 3 ? 1 : 0];
            if (f->name[j] < 33 || f->name[j] > 126 ||
                strchr("[](){}<>/%", f->name[j])) return 0;
        }
        f->name[size] = 0;
        best = priority;
    }
    return best != 0;
}

/* A validated format-4 table is at most 8 KB. Range offsets are relative
 * to their own word, not to the start of the glyph array. */
static PdfWord _pascal Glyph(const unsigned char *mapP, PdfWord length,
                             PdfWord unicode, PdfWord glyphs)
{
    PdfWord n = BigWord(mapP + 6) / 2, i, start, end, delta, range, glyph;
    PdfDWord pos;

    for (i = 0; i < n; ++i) {
        end = BigWord(mapP + 14 + 2 * i);
        if (unicode > end) continue;
        start = BigWord(mapP + 16 + 2 * n + 2 * i);
        if (unicode < start) return 0;
        delta = BigWord(mapP + 16 + 4 * n + 2 * i);
        range = BigWord(mapP + 16 + 6 * n + 2 * i);
        if (!range) glyph = (PdfWord)(unicode + delta);
        else {
            pos = 16UL + 6UL * n + 2UL * i + range + 2UL * (unicode - start);
            if (pos > length || 2 > length - pos) return 0;
            glyph = BigWord(mapP + (PdfWord)pos);
            if (glyph) glyph = (PdfWord)(glyph + delta);
        }
        return glyph < glyphs ? glyph : 0;
    }
    return 0;
}

static int _pascal ReadWidths(PdfEmbeddedFont *f)
{
    unsigned char b[8], *mapP;
    PdfTable *t = &f->tables[T_CMAP];
    PdfDWord offset = 0, sub, range;
    PdfWord count, i, length, n, start, end, previous = 0, gid, index;
    PdfDWord width;
    MemHandle mapH;
    int ok = 0;

    if (t->length < 4 || !ReadAt(f, t->offset, b, 4) || BigWord(b)) return 0;
    count = BigWord(b + 2);
    if ((PdfDWord)count * 8 + 4 > t->length) return 0;
    for (i = 0; i < count; ++i) {
        if (!ReadAt(f, t->offset + 4 + (PdfDWord)i * 8, b, 8)) return 0;
        if (BigWord(b) == 3 && BigWord(b + 2) == 1) {
            sub = BigDWord(b + 4);
            if (sub > t->length || 8 > t->length - sub) return 0;
            offset = sub;
            break;
        }
    }
    if (!offset || !ReadAt(f, t->offset + offset, b, 8) || BigWord(b) != 4) return 0;
    length = BigWord(b + 2);
    n = BigWord(b + 6) / 2;
    /* ATTENTION: larger cmaps use outlines. Extend this reader to scan
     * segments in bounded blocks if support above 8 KB is required. */
    if (length < 16 || length > 8192 || length > t->length - offset ||
        !n || (BigWord(b + 6) & 1) || 16UL + 8UL * n > length) return 0;
    mapH = MemAlloc(length, HF_DYNAMIC, HAF_ZERO_INIT | HAF_LOCK);
    if (!mapH) {
        f->allocFailed = 1;
        return 0;
    }
    mapP = MemDeref(mapH);
    if (!ReadAt(f, t->offset + offset, mapP, length) ||
        BigWord(mapP + 14 + 2 * n)) goto done;
    for (i = 0; i < n; ++i) {
        end = BigWord(mapP + 14 + 2 * i);
        start = BigWord(mapP + 16 + 2 * n + 2 * i);
        if (start > end || (i && start <= previous) ||
            (BigWord(mapP + 16 + 6 * n + 2 * i) & 1)) goto done;
        range = BigWord(mapP + 16 + 6 * n + 2 * i);
        if (range) {
            range += 16UL + 6UL * n + 2UL * i;
            if (range < 16UL + 8UL * n ||
                range + 2UL * (end - start) + 2 > length) goto done;
        }
        previous = end;
    }
    if (previous != 0xffff) goto done;
    for (i = 32; i < 256; ++i) {
        if (!LatinCode(i)) continue;
        gid = Glyph(mapP, length, Unicode(i), f->glyphs);
        if (!gid) continue;
        index = gid < f->metrics ? gid : f->metrics - 1;
        if (!ReadAt(f, f->tables[T_HMTX].offset + (PdfDWord)index * 4, b, 2)) goto done;
        width = ((PdfDWord)BigWord(b) * 1000 + f->units / 2) / f->units;
        if (width > 32767) goto done;
        f->widths[i] = (PdfWord)width;
        f->valid[i >> 3] |= (1 << (i & 7));
    }
    ok = 1;
done:
    MemFree(mapH);
    return ok;
}

#pragma code_seg("pdfFontInfo_TEXT")

/***********************************************************************
 * FUNCTION:    ReadFont
 * DESCRIPTION: Validate the metadata needed for full TrueType embedding.
 * PARAMETERS:  f = locked job entry with an open, write-denied source file.
 * RETURN:      Nonzero if the supported PDF encoding can be constructed.
 * STRATEGY:    Check extents before reads, then read fixed-size fields.
 * CAVEATS:     This is not a validator for glyph instruction programs.
 * AUTHOR:      Codex/MeyerK
 ***********************************************************************/
static int _pascal ReadFont(PdfEmbeddedFont *f)
{
    unsigned char b[64];
    PdfWord count, i, j, version, locaSize;
    PdfDWord tag, offset, length, last;

    if (!ReadAt(f, 0, b, 12) || BigDWord(b) != 0x00010000UL) return 0;
    count = BigWord(b + 4);
    if (!count || 12UL + 16UL * count > f->face.fileSize) return 0;
    for (i = 0; i < count; ++i) {
        if (!ReadAt(f, 12UL + 16UL * i, b, 16)) return 0;
        tag = BigDWord(b);
        offset = BigDWord(b + 8);
        length = BigDWord(b + 12);
        if (offset > f->face.fileSize || length > f->face.fileSize - offset ||
            (length && offset < 12UL + 16UL * count)) return 0;
        if (tag == 0x66766172UL || tag == 0x43464620UL || tag == 0x43464632UL) return 0;
        for (j = 0; j < T_COUNT; ++j) {
            if (tag != tags[j]) continue;
            if (f->tables[j].length || !length) return 0;
            f->tables[j].offset = offset;
            f->tables[j].length = length;
        }
    }
    for (i = 0; i < T_COUNT; ++i) {
        if (!f->tables[i].length) return 0;
        for (j = 0; j < i; ++j)
            if (f->tables[i].offset < f->tables[j].offset + f->tables[j].length &&
                f->tables[j].offset < f->tables[i].offset + f->tables[i].length) return 0;
    }
    if (f->tables[T_OS2].length < 68 ||
        !ReadAt(f, f->tables[T_OS2].offset, b, 64)) return 0;
    version = BigWord(b);
    if (!EmbeddingPermitted(version, BigWord(b + 8)) ||
        (version == 1 && f->tables[T_OS2].length < 86) ||
        (version >= 2 && f->tables[T_OS2].length < (version == 5 ? 100 : 96))) return 0;
    f->weight = BigWord(b + 4);
    if (!f->weight || f->weight > 1000) return 0;
    if (b[30] == 12 || b[32] == 5) return 0;
    f->flags = 32;
    if (b[32] == 2 && b[33] >= 2 && b[33] <= 10) f->flags |= 2;
    if (f->tables[T_HEAD].length < 54 ||
        !ReadAt(f, f->tables[T_HEAD].offset, b, 54) ||
        BigDWord(b + 12) != 0x5f0f3cf5UL) return 0;
    f->units = BigWord(b + 18);
    if (f->units < 16 || f->units > 16384 || BigWord(b + 52)) return 0;
    for (i = 0; i < 4; ++i) f->box[i] = Metric(f, BigWord(b + 36 + 2 * i));
    if (f->box[0] > f->box[2] || f->box[1] > f->box[3]) return 0;
    locaSize = BigWord(b + 50);
    if (locaSize > 1) return 0;
    locaSize = locaSize ? 4 : 2;
    if (f->tables[T_MAXP].length < 32 ||
        !ReadAt(f, f->tables[T_MAXP].offset, b, 6) ||
        BigDWord(b) != 0x00010000UL) return 0;
    f->glyphs = BigWord(b + 4);
    if (!f->glyphs || f->tables[T_LOCA].length < ((PdfDWord)f->glyphs + 1) * locaSize ||
        !ReadAt(f, f->tables[T_LOCA].offset + (PdfDWord)f->glyphs * locaSize, b, locaSize)) return 0;
    last = locaSize == 4 ? BigDWord(b) : (PdfDWord)BigWord(b) * 2;
    if (last > f->tables[T_GLYF].length) return 0;
    if (f->tables[T_HHEA].length < 36 ||
        !ReadAt(f, f->tables[T_HHEA].offset, b, 36)) return 0;
    f->ascent = Metric(f, BigWord(b + 4));
    f->descent = Metric(f, BigWord(b + 6));
    f->metrics = BigWord(b + 34);
    if (!f->metrics || f->metrics > f->glyphs ||
        4UL * f->metrics + 2UL * (f->glyphs - f->metrics) > f->tables[T_HMTX].length) return 0;
    /* ATTENTION: OS/2 0/1 has no cap height. Estimate it from the ascent.
     * Read the H glyph bounds to replace this estimate if required. */
    f->capHeight = f->ascent;
    if (version >= 2) {
        if (!ReadAt(f, f->tables[T_OS2].offset + 88, b, 2)) return 0;
        if ((short)BigWord(b) > 0) f->capHeight = Metric(f, BigWord(b));
    }
    if (f->tables[T_POST].length < 32 ||
        !ReadAt(f, f->tables[T_POST].offset, b, 16)) return 0;
    f->angle = (PdfFixed)BigDWord(b + 4);
    if (f->angle || (f->face.style & TS_ITALIC)) f->flags |= 64;
    if (BigDWord(b + 12)) f->flags |= 1;
    return ReadName(f) && ReadWidths(f);
}

/***********************************************************************
 * FUNCTION:    PdfFontRegister
 * DESCRIPTION: Reserve a PDF resource for a verified physical font face.
 * PARAMETERS:  p = job; gs = resolved GState; fontID/style = effective font.
 * RETURN:      PDF resource number, or 0xffff for native outline fallback.
 * STRATEGY:    Reuse a job entry or validate a write-denied source file.
 * CAVEATS:     Keep the file open until its page stream has closed.
 * AUTHOR:      Codex/MeyerK
 ***********************************************************************/
PdfWord _pascal PdfFontRegister(PdfDocument *p, PdfWord gs,
                                PdfWord fontID, PdfWord style)
{
    PdfFontFace face;
    PdfEmbeddedFont *f;
    MemHandle fontH;
    PdfWord i, result = 0xffff;

    style &= TS_BOLD | TS_ITALIC;
    if (p->lastFontValid && p->lastFontID == fontID && p->lastFontStyle == style)
        return p->lastFontResult;
    if ((fontID & 0x0e00) == FG_SYMBOL) goto done;
    if (!PDFGETTTFFACE(gs, &face) || face.synthetic) goto done;
    if (!memchr(face.fileName, 0, sizeof(face.fileName)) ||
        !memchr(face.family, 0, sizeof(face.family))) goto done;
    for (i = 0; face.family[i]; ++i)
        if ((unsigned char)face.family[i] < 32 || (unsigned char)face.family[i] > 126) goto done;
    if (!face.family[0] || !face.fileName[0]) goto done;
    for (i = 0; i < p->fontCount; ++i) {
        f = MemLock(p->fontH[i]);
        if (f->face.fileSize == face.fileSize && f->face.magic == face.magic &&
            f->face.style == face.style && !strcmp(f->face.fileName, face.fileName) &&
            !strcmp(f->face.family, face.family)) result = PDF_FONT_COUNT + i;
        MemUnlock(p->fontH[i]);
        if (result != 0xffff) goto done;
    }
    /* ATTENTION: at most 32 faces per job. Additional faces use outlines.
     * Increase the registry and object range together to raise this limit. */
    if (p->fontCount == PDF_MAX_EMBEDDED_FONTS) goto done;
    fontH = MemAlloc(sizeof(*f), HF_DYNAMIC, HAF_ZERO_INIT | HAF_LOCK);
    if (!fontH) {
        p->error = PDF_LIMIT_ERROR;
        goto done;
    }
    f = MemDeref(fontH);
    f->face = face;
    FilePushDir();
    if (FileSetCurrentPath(SP_FONT, "TTF"))
        f->fileH = FileOpen(face.fileName, FILE_ACCESS_R | FILE_DENY_W);
    FilePopDir();
    if (!f->fileH || f->fileH == 0xffff || FileSize(f->fileH) != face.fileSize || !ReadFont(f)) {
        if (f->allocFailed) p->error = PDF_LIMIT_ERROR;
        if (f->fileH && f->fileH != 0xffff) FileClose(f->fileH, 0);
        MemFree(fontH);
        goto done;
    }
    p->fontH[p->fontCount] = fontH;
    result = PDF_FONT_COUNT + p->fontCount++;
    MemUnlock(fontH);
done:
    p->lastFontValid = 1;
    p->lastFontID = fontID;
    p->lastFontStyle = style;
    p->lastFontResult = result;
    return result;
}

PdfWord _pascal PdfFontCharacter(PdfDocument *p, PdfWord font, unsigned char ch)
{
    PdfEmbeddedFont *f;
    PdfWord valid;

    if (font < PDF_FONT_COUNT || font - PDF_FONT_COUNT >= p->fontCount) return 0;
    f = MemLock(p->fontH[font - PDF_FONT_COUNT]);
    valid = f->valid[ch >> 3] & (1 << (ch & 7));
    MemUnlock(p->fontH[font - PDF_FONT_COUNT]);
    return valid;
}

#pragma code_seg("pdfFontWrite_TEXT")

void PdfFontResources(PdfDocument *p)
{
    PdfWord i;

    for (i = 0; i < p->fontCount; ++i) {
        PdfRaw(p, "/F");
        PdfUnsigned(p, PDF_FONT_COUNT + i);
        PdfRaw(p, " ");
        PdfReference(p, PDF_FIRST_FONT_OBJECT + 4 * i);
    }
}

static void _pascal HexWord(PdfDocument *p, PdfWord value, PdfWord digits)
{
    static const char hex[] = "0123456789ABCDEF";
    char out[4];
    PdfWord i;

    for (i = 0; i < digits; ++i) {
        out[digits - i - 1] = hex[value & 15];
        value >>= 4;
    }
    PdfWriteBytes(p, out, digits);
}

static void _pascal WriteName(PdfDocument *p, const char *nameP)
{
    unsigned char ch;

    PdfRaw(p, "/");
    while ((ch = *nameP++) != 0) {
        if (ch == '#') {
            PdfRaw(p, "#23");
        } else PdfWriteBytes(p, &ch, 1);
    }
}

/***********************************************************************
 * FUNCTION:    WriteFont
 * DESCRIPTION: Write one full font, descriptor, encoding and Unicode map.
 * PARAMETERS:  p = job; f = locked entry; id = first of four object IDs;
 *              bufferP = locked 1 KB input buffer.
 * STRATEGY:    Stream the source file between its metadata objects.
 * CAVEATS:     A source read error must fail the already-referenced job.
 * AUTHOR:      Codex/MeyerK
 ***********************************************************************/
static void _pascal WriteFont(PdfDocument *p, PdfEmbeddedFont *f,
                              PdfWord id, unsigned char *bufferP)
{
    PdfWord i, count, j;
    PdfDWord start, pos;
    unsigned char ch;

    PdfObject(p, id);
    PdfRaw(p, "<< /Type /Font /Subtype /TrueType /BaseFont ");
    WriteName(p, f->name);
    PdfRaw(p, " /FirstChar 32 /LastChar 255 /Widths [");
    for (i = 32; i < 256; ++i) {
        PdfUnsigned(p, f->widths[i]);
        PdfRaw(p, " ");
    }
    PdfRaw(p, "] /Encoding << /BaseEncoding /MacRomanEncoding /Differences "
              "[202 /nbspace 219 /Euro 222 /yacute /Yacute] >> /FontDescriptor ");
    PdfReference(p, id + 1);
    PdfRaw(p, "/ToUnicode ");
    PdfReference(p, id + 3);
    PdfRaw(p, ">>\nendobj\n");
    PdfObject(p, id + 1);
    PdfRaw(p, "<< /Type /FontDescriptor /FontName ");
    WriteName(p, f->name);
    PdfRaw(p, " /FontFamily (");
    for (i = 0; f->face.family[i]; ++i) {
        ch = f->face.family[i];
        if (ch == '(' || ch == ')' || ch == '\\') PdfRaw(p, "\\");
        PdfWriteBytes(p, &ch, 1);
    }
    PdfRaw(p, ") /Flags ");
    PdfUnsigned(p, f->flags);
    PdfRaw(p, " /FontWeight ");
    PdfUnsigned(p, f->weight);
    PdfRaw(p, " /FontBBox [");
    for (i = 0; i < 4; ++i) PdfInteger(p, f->box[i]);
    PdfRaw(p, "] /ItalicAngle ");
    PdfNumber(p, f->angle);
    PdfRaw(p, "/Ascent ");
    PdfInteger(p, f->ascent);
    PdfRaw(p, "/Descent ");
    PdfInteger(p, f->descent);
    PdfRaw(p, "/CapHeight ");
    PdfInteger(p, f->capHeight);
    /* ATTENTION: SFNT has no stem-thickness field. Estimate from the weight.
     * Glyph stem analysis is required for an exact value. */
    PdfRaw(p, "/StemV ");
    PdfUnsigned(p, 50 + f->weight / 10);
    PdfRaw(p, " /FontFile2 ");
    PdfReference(p, id + 2);
    PdfRaw(p, ">>\nendobj\n");

    PdfObject(p, id + 2);
    PdfRaw(p, "<< /Length ");
    PdfUnsigned(p, f->face.fileSize);
    PdfRaw(p, " /Length1 ");
    PdfUnsigned(p, f->face.fileSize);
    PdfRaw(p, " >>\nstream\n");
    for (pos = 0; pos < f->face.fileSize && !p->error; pos += count) {
        count = f->face.fileSize - pos > 1024 ? 1024 : (PdfWord)(f->face.fileSize - pos);
        if (!ReadAt(f, pos, bufferP, count)) {
            p->error = PDF_IO_ERROR;
            return;
        }
        PdfWriteBytes(p, bufferP, count);
    }
    PdfRaw(p, "\nendstream\nendobj\n");

    /* Count the fixed CMap layout before serialization. Its bounded size
     * avoids another length object or a retained stream buffer. */
    count = 0;
    for (i = 32; i < 256; ++i) if (f->valid[i >> 3] & (1 << (i & 7))) ++count;
    PdfObject(p, id + 3);
    PdfRaw(p, "<< /Length ");
    /* Each bfchar entry is exactly 12 bytes: <xx> <xxxx> plus newline.
     * Count the fixed strings and the decimal block headers below. */
    start = (PdfDWord)strlen("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
        "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
        "/CMapName /GEOSSBCS def\n/CMapType 2 def\n1 begincodespacerange\n<00> <FF>\nendcodespacerange\n") +
        strlen("endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n") + 12UL * count;
    for (i = count; i; i -= j) {
        j = i > 100 ? 100 : i;
        start += strlen(" beginbfchar\nendbfchar\n") + (j == 100 ? 3 : j >= 10 ? 2 : 1);
    }
    PdfUnsigned(p, start);
    PdfRaw(p, " >>\nstream\n/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
        "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
        "/CMapName /GEOSSBCS def\n/CMapType 2 def\n1 begincodespacerange\n<00> <FF>\nendcodespacerange\n");
    i = 32;
    while (count) {
        j = count > 100 ? 100 : count;
        PdfUnsigned(p, j);
        PdfRaw(p, " beginbfchar\n");
        count -= j;
        while (j) {
            if (f->valid[i >> 3] & (1 << (i & 7))) {
                PdfRaw(p, "<");
                HexWord(p, i, 2);
                PdfRaw(p, "> <");
                HexWord(p, Unicode(i), 4);
                PdfRaw(p, ">\n");
                --j;
            }
            ++i;
        }
        PdfRaw(p, "endbfchar\n");
    }
    PdfRaw(p, "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\nendstream\nendobj\n");
}

void PdfFontWritePending(PdfDocument *p)
{
    PdfWord i;
    PdfEmbeddedFont *f;
    MemHandle bufferH = 0;
    unsigned char *bufferP = (void*)0;

    for (i = 0; i < p->fontCount && !p->error; ++i) {
        f = MemLock(p->fontH[i]);
        if (!f->emitted) {
            if (!bufferH) {
                bufferH = MemAlloc(1024, HF_DYNAMIC, HAF_ZERO_INIT | HAF_LOCK);
                if (bufferH) bufferP = MemDeref(bufferH);
                else p->error = PDF_LIMIT_ERROR;
            }
            if (!p->error) WriteFont(p, f, PDF_FIRST_FONT_OBJECT + 4 * i, bufferP);
            FileClose(f->fileH, 0);
            f->fileH = 0;
            f->emitted = 1;
        }
        MemUnlock(p->fontH[i]);
    }
    if (bufferH) MemFree(bufferH);
}

void PdfFontDestroy(PdfDocument *p)
{
    PdfWord i;
    PdfEmbeddedFont *f;

    for (i = 0; i < p->fontCount; ++i) {
        f = MemLock(p->fontH[i]);
        if (f->fileH) FileClose(f->fileH, 0);
        MemFree(p->fontH[i]);
    }
    p->fontCount = 0;
}
