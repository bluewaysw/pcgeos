/*
 * Copyright 2026 JMGeithain
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/* gwexp.c - core of the GeoWrite export: walking through the text.
 *
 * Overview: This file is not compiled separately but included by exptproc.goc.
 * GW_ODT, defined before, determines which format is created. Only GwExportDocx
 * or GwExportOdt is used from outside.
 *
 * The text is read twice (WalkPart): 1st pass: collect the formats. ODT needs all
 * formats in use as styles
 *      before the text.
 *   2nd pass: write.
 * The images follow afterwards, because only one entry at a time can be written
 * to a ZIP. */
#include "gwexp.h"

/* Put constant texts into the code segment: in GEOS the common data segment
 * (dgroup) is small and always in memory. */
#ifdef __GEOS__
#define GWCONST static const char __based(__segname("_CODE"))
#define GWFN    /* glue does not find static functions */
#else
#define GWCONST static const char
#define GWFN    static
#endif

#define GW_BUF        1024 /* write buffer */
#define GW_MAX_COMBO  500  /* different paragraph styles */
#define GW_MAX_CHARS  400  /* different character styles */
#define GW_MAX_IMAGES 200

/* Break before a paragraph */
#define BRK_NONE  0
#define BRK_COL   1 /* column (page if there is a single column) */
#define BRK_PAGE  2 /* page (change of section) */
#define BRK_FIRST 3 /* no break: start of the main text */
#define BRK_TOP   4 /* same, start of another part */
/* For all except BRK_NONE the paragraph starts at the very top. GeoWrite omits
 * its space above there, and so does the export. */

/* Paragraph style: paragraph format, character format at the start of the
 * paragraph (gives empty paragraphs their height) and break before it. */
typedef struct {
    gwWord paraToken, charToken;
    gwByte breakBefore;
} GwParaStyle;

/* Working memory of an export, allocated by the host */
typedef struct {
    char buffer[GW_BUF];
    unsigned bufferLen;
    int error; /* GW_..., stays after the first error */
    GwPage page;
    int part;
    int collecting; /* 1 = first pass */
    int paraOpen, runOpen;
    gwWord runCharToken;    /* character format of the open run */
    int afterSpace;         /* ODT: last character was a space */
    unsigned pendingSpaces; /* ODT: collected spaces */
    gwWord loadedCharToken; /* token of charFormat, GW_NONE = none loaded */
    GwChar charFormat;
    GwPara paraFormat;
    GwGraphic graphic;
    unsigned paraStyleCount, charStyleCount, imageCount;
    unsigned firstPartImage; /* first image of the current part */
    GwParaStyle paraStyles[GW_MAX_COMBO];
    gwWord charStyles[GW_MAX_CHARS];
    gwWord imageTokens[GW_MAX_IMAGES];
} GwState;

static GwState *state;

/* --- Output --- */

/* pass the write buffer to the host */
GWFN void FlushBuffer(void)
{
    if (state->bufferLen && !state->error &&
        !GwHostWrite(state->buffer, state->bufferLen))
        state->error = GW_EWRITE;
    state->bufferLen = 0;
}

/* write one byte */
GWFN void PutChar(char c)
{
    if (state->bufferLen >= GW_BUF) FlushBuffer();
    state->buffer[state->bufferLen++] = c;
}

/* write text unchanged (complete XML) */
GWFN void PutText(const char *text)
{
    while (*text) PutChar(*text++);
}
/* integer, decimal */
GWFN void PutNumber(long value)
{
    char digits[24];
    int count = 0;
    if (value < 0) {
        PutChar('-');
        value = -value;
    }
    do {
        digits[count++] = (char)('0' + (int)(value % 10));
        value /= 10;
    } while (value);
    while (count) PutChar(digits[--count]);
}
/* byte or colour, hexadecimal */
GWFN void PutHexByte(gwByte value)
{
    int shift;
    for (shift = 4; shift >= 0; shift -= 4) {
        int digit = (value >> shift) & 15;
        PutChar((char)(digit < 10 ? '0' + digit : 'A' + digit - 10));
    }
}

/* colour as RRGGBB */
GWFN void PutColor(const GwColor *color)
{
    PutHexByte(color->red);
    PutHexByte(color->green);
    PutHexByte(color->blue);
}
/* attribute name="number" */
GWFN void PutAttrNumber(const char *name, long value)
{
    PutChar(' ');
    PutText(name);
    PutText("=\"");
    PutNumber(value);
    PutChar('"');
}

/* start a ZIP entry; returns 0 = do nothing more after an error */
GWFN int OpenEntry(const char *name, int uncompressed)
{
    if (state->error) return 0;
    if (!GwHostOpen(name, uncompressed)) state->error = GW_EWRITE;
    return !state->error;
}

/* finish the ZIP entry */
GWFN void CloseEntry(void)
{
    FlushBuffer();
    if (!GwHostClose() && !state->error) state->error = GW_EWRITE;
}

/* --- Character set --- */

/* Unicode character as UTF-8, one to three bytes */
GWFN void PutUtf8(gwWord code)
{
    if (code < 0x80)
        PutChar((char)code);
    else if (code < 0x800) {
        PutChar((char)(0xC0 | (code >> 6)));
        PutChar((char)(0x80 | (code & 0x3F)));
    } else {
        PutChar((char)(0xE0 | (code >> 12)));
        PutChar((char)(0x80 | ((code >> 6) & 0x3F)));
        PutChar((char)(0x80 | (code & 0x3F)));
    }
}
/* One GEOS character for XML. symbol = character of a symbol font: Word and
 * LibreOffice expect these from U+F000 on. */
GWFN void PutGeosChar(gwByte c, int isSymbolFont)
{
    if (isSymbolFont && c > 0x20) {
        PutUtf8((gwWord)(0xF000 | c));
        return;
    }
    switch (c) {
    case '&': PutText("&amp;"); return;
    case '<': PutText("&lt;"); return;
    case '>': PutText("&gt;"); return;
    case '"': PutText("&quot;"); return;
    case 0x1b: PutUtf8(0x2009); return; /* C_THINSPACE */
    case 0x1c: PutUtf8(0x2002); return; /* C_ENSPACE */
    case 0x1d: PutUtf8(0x2003); return; /* C_EMSPACE */
    case 0x1e: PutUtf8(0x2011); return; /* C_NONBRKHYPHEN */
    case 0x1f: PutUtf8(0x00AD); return; /* C_OPTHYPHEN */
    }
    if (c < 0x20 || c == 0x7f) return; /* control characters: not allowed in XML */
    PutUtf8(c < 0x80 ? c : GwUni[c - 0x80]);
}
/* text with XML escaping (font names, fixed texts) */
GWFN void PutEscaped(const char *text)
{
    while (*text) PutGeosChar((gwByte)*text++, 0);
}

/* --- Formats --- */

/* Get character format token into state->charFormat unless it is there already */
GWFN void LoadCharFormat(gwWord token)
{
    if (state->loadedCharToken == token) return;
    GwHostChar(token, &state->charFormat);
    state->loadedCharToken = token;
}

/* Find a character style, in the first pass also create it. If the table is full,
 * the first style is used: the text stays complete, only its appearance does not. */
GWFN unsigned FindCharStyle(gwWord token)
{
    unsigned index;
    for (index = 0; index < state->charStyleCount; index++)
        if (state->charStyles[index] == token) return index;
    if (state->collecting && index < GW_MAX_CHARS) {
        state->charStyles[index] = token;
        state->charStyleCount++;
        return index;
    }
    return 0;
}
/* the same for paragraph styles; if full: same one without character format */
GWFN unsigned FindParaStyle(gwWord paraToken, gwWord charToken, int breakBefore)
{
    unsigned index;
    for (index = 0; index < state->paraStyleCount; index++)
        if (state->paraStyles[index].paraToken == paraToken &&
            state->paraStyles[index].charToken == charToken &&
            state->paraStyles[index].breakBefore == (gwByte)breakBefore)
            return index;
    if (state->collecting && index < GW_MAX_COMBO) {
        state->paraStyles[index].paraToken = paraToken;
        state->paraStyles[index].charToken = charToken;
        state->paraStyles[index].breakBefore = (gwByte)breakBefore;
        state->paraStyleCount++;
        return index;
    }
    for (index = 0; index < state->paraStyleCount; index++)
        if (state->paraStyles[index].paraToken == paraToken &&
            state->paraStyles[index].breakBefore == (gwByte)breakBefore)
            return index;
    return 0;
}

GWFN void ConvertDir(int part);


/* --- Output format: provides the Be... functions --- */
#ifdef GW_ODT
#include "gwodt.c"
#else
#include "gwdocx.c"
#endif

/* --- Processing --- */

/* Start a paragraph and create or find its style */
GWFN void ParaStart(gwWord paraToken, gwWord charToken, int breakBefore)
{
    unsigned styleIndex = FindParaStyle(paraToken, charToken, breakBefore);
    state->paraOpen = 1;
    if (!state->collecting) BeParaStart(styleIndex, paraToken, charToken, breakBefore);
}
#define SHAPES(part, pos)
/* end the open text run, if any */
GWFN void RunEnd(void)
{
    if (state->runOpen && !state->collecting) BeRunEnd();
    state->runOpen = 0;
}

/* Start a text run in format charToken. If a run in this format is already open,
 * it just continues. */
GWFN void RunStart(gwWord charToken)
{
    unsigned styleIndex;
    if (state->runOpen && state->runCharToken == charToken) return;
    RunEnd();
    styleIndex = FindCharStyle(charToken);
    state->runOpen = 1;
    state->runCharToken = charToken;
    if (!state->collecting) {
        LoadCharFormat(charToken);
        BeRunStart(styleIndex);
    }
}

/* end text run and paragraph */
GWFN void ParaEnd(void)
{
    RunEnd();
    if (state->paraOpen && !state->collecting) BeParaEnd();
    state->paraOpen = 0;
}

/* Image or field. An image only gets its number in the second pass; the number
 * later determines the file name in the ZIP. */
GWFN void PutGraphic(gwWord token, gwWord charToken)
{
    if (token == GW_NONE) return;
    GwHostGraphic(token, &state->graphic);
    if (state->graphic.kind == GWG_NOTHING) return;
    if (state->graphic.kind == GWG_IMAGE) {
        if (state->imageCount >= GW_MAX_IMAGES && !state->collecting) return;
        RunStart(charToken);
        if (state->collecting) return;
        state->imageTokens[state->imageCount++] = token;
        if (!state->graphic.width) state->graphic.width = 1;
        if (!state->graphic.height) state->graphic.height = 1;
        BeImage(state->imageCount);
        return;
    }
    RunStart(charToken);
    if (state->collecting) return;
    if (state->graphic.kind == GWG_TEXT) {
        const char *text = state->graphic.text;
        while (*text) BeChar((gwByte)*text++);
    } else
        BeField(charToken);
}

/* Walk through a part of the document. Break characters end the line in GEOS.
 * Here they end the paragraph and become a break before the next one. A break
 * right after the end of a paragraph does not create an empty paragraph. */
GWFN void ConvertDir(int part)
{
    GwRun run;
    int breakBefore = part == GW_BODY ? BRK_FIRST : BRK_TOP, anyPara = 0;
    gwWord paraToken = GW_NONE, charToken = GW_NONE;
    state->part = part;
    state->paraOpen = state->runOpen = 0;
    GwHostRewind(part);
    while (!state->error && GwHostNext(&run)) {
        const char *pos = run.text;
        unsigned remaining = run.length;
        paraToken = run.paraToken;
        charToken = run.charToken;
        for (; remaining; remaining--, pos++) {
            gwByte c = (gwByte)*pos;
            if (c == 0 || c == 0x19) continue; /* end, zero width */
            if (c == 0x0b || c == 0x0c) {      /* section, column */
                /* two breaks in a row or one at the very start: there is a page with an
                 * empty paragraph between them */
                if (!state->paraOpen && (breakBefore || !anyPara)) {
                    ParaStart(paraToken, charToken, breakBefore);
                    SHAPES(part, GwHostPos() + (unsigned long)(pos - run.text));
                }
                ParaEnd();
                breakBefore = c == 0x0b ? BRK_PAGE : BRK_COL;
                anyPara = 1;
                continue;
            }
            if (!state->paraOpen) {
                ParaStart(paraToken, charToken, breakBefore);
                breakBefore = BRK_NONE;
                anyPara = 1;
                SHAPES(part, GwHostPos() + (unsigned long)(pos - run.text));
            }
            if (c == '\r') {
                ParaEnd();
                continue;
            }
            if (c == 0x1a) {
                PutGraphic(run.graphicToken, charToken);
                continue;
            }
            RunStart(charToken);
            if (state->collecting) continue;
            if (c == '\t')
                BeTab();
            else if (c == '\n')
                BeLineBreak();
            else
                BeChar(c);
        }
    }
    /* Word and ODT require at least one paragraph per part; a break at the end of the
     * text needs one as well. */
    if (!state->paraOpen && (breakBefore || !anyPara)) {
        ParaStart(paraToken, charToken, breakBefore);
        SHAPES(part, 0xffffffffUL);
    }
    ParaEnd();
}

/* Write the whole document: first collect the formats, then all parts, and
 * finally the images. Returns GW_OK or an error. */
GWFN int ExportDocument(const GwPage *page)
{
    int result;
    unsigned imageNo;
    state = (GwState *)GwHostAlloc(sizeof(GwState));
    if (!state) return GW_EMEM;
    state->page = *page;
    if (!state->page.columns) state->page.columns = 1;
    state->loadedCharToken = GW_NONE;
    state->collecting = 1;
    if (page->hasHeader) ConvertDir(GW_HEADER);
    if (page->hasFooter) ConvertDir(GW_FOOTER);
    ConvertDir(GW_BODY);
    state->collecting = 0;
    BeDocument();
    /* Images: if one is missing, an empty dot takes its place, so that the reference
     * in the text stays valid. */
    for (imageNo = 0; imageNo < state->imageCount && !state->error; imageNo++) {
        char name[32];
        BeImageName(name, imageNo + 1);
        if (!OpenEntry(name, 1)) break;
        if (!GwHostImage(state->imageTokens[imageNo])) {
            GWCONST emptyPng[] =
                "\211PNG\r\n\032\n\0\0\0\rIHDR\0\0\0\001\0\0\0\001\010\004\0\0\0"
                "\265\034\014\002\0\0\0\013IDATx\332cd\370\017\0\001\005\001\001"
                "\047\030\343f\0\0\0\0IEND\256B`\202";
            unsigned byteNo;
            for (byteNo = 0; byteNo < sizeof(emptyPng) - 1; byteNo++)
                PutChar(emptyPng[byteNo]);
        }
        CloseEntry();
    }
    result = state->error;
    GwHostFree(state);
    state = 0;
    return result;
}

#ifdef GW_ODT
/* Entry point for ODT */
int GwExportOdt(const GwPage *page) { return ExportDocument(page); }
#else
/* Entry point for DOCX */
int GwExportDocx(const GwPage *page) { return ExportDocument(page); }
#endif
