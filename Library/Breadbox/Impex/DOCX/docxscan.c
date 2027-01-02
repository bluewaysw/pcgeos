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

/* DOCX import for GeoWrite (FreeGEOS) - streaming scanner for word/document.xml,
 * word/numbering.xml and word/_rels/document.xml.rels. No XML parser is needed:
 * tags are read one by one, unknown ones are skipped. Memory use is constant.
 *
 * Tables: each row becomes a paragraph, cells are separated by tabs, tab stops
 * come from w:tblGrid (twips -> points, scaled to the text width). Several
 * paragraphs in a cell are joined with spaces, nested tables are folded into the
 * cell as text. The header row (w:tblHeader or a first row with w:trPr) becomes
 * bold.
 *
 * Lists: w:numPr (numId/ilvl) + numbering.xml (abstractNum -> numFmt per level,
 * start values, lvlOverride). Counters are kept per list and level; deeper levels
 * are reset by each item of a higher one. Without numbering.xml: bullets.
 *
 * Images: a:blip r:embed or v:imagedata r:id, size from wp:extent/a:ext (EMU ->
 * points, 12700 EMU = 1 pt). Anchored (floating) images are inserted at their
 * text position like inline images. mc:Fallback is skipped (no duplicates). */
/* Overview:
 * - docxscan.c is the portable core of the import. It reads the XML files of a
 *   DOCX byte by byte and reports events to the host (see docxscan.h). It does
 *   not build a tree and only keeps the state of the current paragraph and run,
 *   so memory use is constant - which matters with the small heap and stack of
 *   GEOS.
 * - The entry point is scanLoop() at the bottom; the public functions
 *   DocxScanRels/DocxScanNumbering/DocxScanDocument call it with the right mode.
 * - scanLoop reads tags and text; handleTag() interprets each tag (paragraph,
 *   run, table, list, image, properties). Text between w:t tags goes through
 *   emitUtf8/emitEntity into the buffer and is passed to the host as GEOS text by
 *   flushText().
 * - The state is in the Scanner structure (static in scanLoop because the GEOS
 *   stack is small) plus the numbering.xml tables below, which have to survive
 *   both passes (pre-scan and main pass).
 * - What the scanner does not know, it skips. This is intended: DOCX contains a
 *   lot that GeoWrite cannot display (fonts, text boxes, footnotes ...), but the
 *   text itself should arrive.
 * - In GEOS the file is included directly by imptproc.goc (#include
 *   "docxscan.c"); on the host it is compiled as a module of its own for the
 *   tests. So there is no GEOS code here. */
#include <string.h>
#include "docxscan.h"

/* 468 pt = letter width 612 pt minus twice 72 pt margin. This is the text width
 * that AddPageLayout() in imptproc.goc writes into the transfer item; tables and
 * images are limited to it. If the page layout is changed there, this value has
 * to follow (and DOCX_TEXT_WIDTH in imptproc.goc). */
/* Text width of the page in points, see above. */
#define DOCX_TEXT_WIDTH_PT 468

/* Forward declarations of all internal functions. GOC needs them before the first
 * use. Scanner is only known as an incomplete type here; its fields follow
 * further below. */
/* Prototypes (GOC needs them before use) */
typedef struct Scanner Scanner;
int nextByte(Scanner *s);
void ungetByte(Scanner *s, int c);
void flushText(Scanner *s);
void emitGeos(Scanner *s, unsigned char g);
void emitUtf8(Scanner *s, int first);
void emitEntity(Scanner *s);
int attrGet(const char *tag, const char *name, char *out, int outSize);
int attrVal(const char *tag, char *out, int outSize);
long attrLong(const char *tag, const char *name, long dflt);
int attrValInt(const char *tag, int dflt);
int boolVal(const char *tag);
void parseColor(const char *val, DocxColor *col);
unsigned long styleHash(const char *id);
void styleColor(unsigned long id, DocxColor *col);
void handleTag(Scanner *s, char *tag);
void ensureRowPara(Scanner *s);
void emitPendingSep(Scanner *s);
void finalizeListPara(Scanner *s);
int scanLoop(int mode);

/* ---------- Character set: Unicode -> GEOS (values from charset.goc of the RTF
 * translator, Ansi1252ToGeos) ---------- */
/* Convert a Unicode code point into the one byte of the GEOS character set.
 * Returns 0 for "leave out" and '?' for anything that cannot be displayed. ASCII
 * and the control characters tab/line end pass unchanged. All others are in the
 * table tab: Unicode code point on the left, GEOS byte on the right. The values
 * are those of charset.goc of the RTF translator (Ansi1252ToGeos), so umlauts,
 * quotation marks and dashes look the same as in other imports. The search is
 * linear; the table is small and text is mostly ASCII. Greek letters or emoji,
 * for example, are not in the table and become '?' instead of aborting the
 * import. */
unsigned char DocxUnicodeToGeos(unsigned long cp)
{
    static const struct { unsigned short cp; unsigned char geos; } tab[] = {
        {0x00A0,0xCA},{0x00A1,0xC1},{0x00A2,0xA2},{0x00A3,0xA3},
        {0x00A4,0xDB},{0x00A5,0xB4},{0x00A6,0x7C},{0x00A7,0xA4},
        {0x00A8,0xFD},{0x00A9,0xA9},{0x00AA,0xBB},{0x00AB,0xC7},
        {0x00AC,0xC2},{0x00AD,0x1F},{0x00AE,0xA8},{0x00AF,0xF8},
        {0x00B0,0xA1},{0x00B1,0xB1},{0x00B4,0xAB},{0x00B5,0xB5},
        {0x00B6,0xA6},{0x00B7,0xE1},{0x00B8,0xFC},{0x00BA,0xBC},
        {0x00BB,0xC8},{0x00BF,0xC0},{0x00C0,0xCB},{0x00C1,0xE7},
        {0x00C2,0xE5},{0x00C3,0xCC},{0x00C4,0x80},{0x00C5,0x81},
        {0x00C6,0xAE},{0x00C7,0x82},{0x00C8,0xE9},{0x00C9,0x83},
        {0x00CA,0xE6},{0x00CB,0xE8},{0x00CC,0xED},{0x00CD,0xEA},
        {0x00CE,0xEB},{0x00CF,0xEC},{0x00D1,0x84},{0x00D2,0xF1},
        {0x00D3,0xEE},{0x00D4,0xEF},{0x00D5,0xCD},{0x00D6,0x85},
        {0x00D7,0x78},{0x00D8,0xAF},{0x00D9,0xF4},{0x00DA,0xF2},
        {0x00DB,0xF3},{0x00DC,0x86},{0x00DD,0xDF},{0x00DF,0xA7},
        {0x00E0,0x88},{0x00E1,0x87},{0x00E2,0x89},{0x00E3,0x8B},
        {0x00E4,0x8A},{0x00E5,0x8C},{0x00E6,0xBE},{0x00E7,0x8D},
        {0x00E8,0x8F},{0x00E9,0x8E},{0x00EA,0x90},{0x00EB,0x91},
        {0x00EC,0x93},{0x00ED,0x92},{0x00EE,0x94},{0x00EF,0x95},
        {0x00F1,0x96},{0x00F2,0x98},{0x00F3,0x97},{0x00F4,0x99},
        {0x00F5,0x9B},{0x00F6,0x9A},{0x00F7,0xD6},{0x00F8,0xBF},
        {0x00F9,0x9D},{0x00FA,0x9C},{0x00FB,0x9E},{0x00FC,0x9F},
        {0x00FD,0xDE},{0x00FF,0xD8},{0x0152,0xCE},{0x0153,0xCF},
        {0x0178,0xD9},{0x0192,0xC4},{0x02C6,0xF6},{0x02DC,0xF7},
        {0x2013,0xD0},{0x2014,0xD1},{0x2018,0xD4},{0x2019,0xD5},
        {0x201A,0xE2},{0x201C,0xD2},{0x201D,0xD3},{0x201E,0xE3},
        {0x2020,0xA0},{0x2021,0xE0},{0x2022,0xA5},{0x2026,0xC9},
        {0x2030,0xE4},{0x2039,0xDC},{0x203A,0xDD},{0x2122,0xAA},
        {0x20AC,0xDB},   /* euro = C_EURO_CHAR in char.def */
    };
/* First the fast path for ASCII (0x20..0x7E) and tab/CR/LF, then the table. 0x7F
 * (DEL) deliberately falls through and becomes '?'. */
    unsigned i;
    if (cp >= 0x20 && cp < 0x7F) return (unsigned char)cp;
    if (cp == '\t' || cp == '\n' || cp == '\r') return (unsigned char)cp;
    for (i = 0; i < sizeof(tab)/sizeof(tab[0]); i++)
        if (tab[i].cp == cp) return tab[i].geos;
    if (cp == 0) return 0;
    return '?';
}

/* List label: a bullet per level (approximated by the GEOS bytes A5/E1/2D) or
 * number/letter/roman numeral + ". " */
/* Build the visible label of a list item, e.g. bullet + space or "3. ". Input is
 * the complete DocxParaAttr (listKind/listFmt/listNumber/ listLevel from
 * finalizeListPara), output the null-terminated GEOS text in buf (at least 16
 * bytes) and its length; 0 means no label. Digits and letters are created
 * backwards in tmp (ones first), as their number is not known in advance, and
 * then copied to buf in reverse. Roman numerals are created forwards and copied
 * directly. */
int DocxFormatListPrefix(const DocxParaAttr *para, char *buf)
{
    int n = para->listNumber, len = 0, i;
    char tmp[16]; int tl = 0;
/* Bullet: the character changes with the level (0xA5 bullet, 0xE1 small dot, 0x2D
 * hyphen, as an approximation of the Word characters, not all of which exist in
 * GEOS). listLevel % 3 repeats them for deeper levels; a negative level (should
 * not happen) uses the first one. */
    if (para->listKind == DOCX_LIST_BULLET) {
        static const unsigned char bullets[3] = {0xA5, 0xE1, 0x2D};
        buf[0] = (char)bullets[para->listLevel < 0 ? 0 :
                               para->listLevel % 3];
        buf[1] = ' '; buf[2] = 0;
        return 2;
    }
    if (para->listKind != DOCX_LIST_NUMBER) { buf[0] = 0; return 0; }
    if (para->listFmt == DOCX_FMT_LOWER_LETTER ||
        para->listFmt == DOCX_FMT_UPPER_LETTER) {
        char base = para->listFmt == DOCX_FMT_LOWER_LETTER ? 'a' : 'A';
        if (n < 1) n = 1;
        while (n > 0) { n--; tmp[tl++] = (char)(base + n % 26); n /= 26; }
/* Roman numerals: subtract greedily from large to small (1000 M, 900 CM, ...),
 * which also gives the subtractive forms IV/IX/XL. Limited to 1..3999. The result
 * is in rev and is copied to tmp so that it reads forwards, converted to lower
 * case if required, then copied to buf and returned right away instead of being
 * reversed again below. */
    } else if (para->listFmt == DOCX_FMT_LOWER_ROMAN ||
               para->listFmt == DOCX_FMT_UPPER_ROMAN) {
        static const struct { int v; const char *s; } rom[] = {
            {1000,"M"},{900,"CM"},{500,"D"},{400,"CD"},{100,"C"},
            {90,"XC"},{50,"L"},{40,"XL"},{10,"X"},{9,"IX"},{5,"V"},
            {4,"IV"},{1,"I"}};
        char rev[16]; int rl = 0;
        if (n < 1) n = 1;
        if (n > 3999) n = 3999;
        for (i = 0; i < 13; i++)
            while (n >= rom[i].v) {
                const char *p = rom[i].s;
                while (*p) rev[rl++] = *p++;
                n -= rom[i].v;
            }
        while (rl > 0) tmp[tl++] = rev[--rl];
        if (para->listFmt == DOCX_FMT_LOWER_ROMAN)
            for (i = 0; i < tl; i++) tmp[i] = (char)(tmp[i] - 'A' + 'a');
        /* tmp reads forwards now; do not reverse below */
        for (i = 0; i < tl; i++) buf[len++] = tmp[i];
        buf[len++] = '.'; buf[len++] = ' '; buf[len] = 0;
        return len;
    } else { /* decimal */
        if (n < 0) n = 0;
        if (n == 0) tmp[tl++] = '0';
        while (n > 0) { tmp[tl++] = (char)('0' + n % 10); n /= 10; }
    }
    while (tl > 0) buf[len++] = tmp[--tl];
    buf[len++] = '.'; buf[len++] = ' '; buf[len] = 0;
    return len;
}

/* ---------- numbering.xml data (kept across the passes) --- */
/* Data from word/numbering.xml that has to survive the passes. Word distinguishes
 * two things:
 * - abstractNum: the template of a list - format (bullet/decimal/...) and start
 *   value for each level (0..8).
 * - num: a concrete list in the document (numId in w:numPr) that refers to a
 *   template and may override start values (lvlOverride/startOverride). The
 *   counter per level is kept here in NumDef because several lists can use the
 *   same template but have to count separately.
 * The limits (48 templates, 64 lists, 9 levels) are fixed arrays instead of
 * dynamic memory. Anything beyond is silently ignored and treated as a bullet
 * list (finalizeListPara). id/numId = -1 means "slot free"; DocxResetNumbering
 * and DocxScanNumbering reset all slots. numberingLoaded tells whether there was
 * a numbering.xml at all; without it every list is a bullet list. */
#define MAX_ABSTRACT 48
#define MAX_NUMS     64
#define MAX_LEVELS   9
typedef struct {
    int id;                       /* abstractNumId, -1 = free */
    unsigned char fmt[MAX_LEVELS];
    short start[MAX_LEVELS];
} AbstractNum;
typedef struct {
    int numId;                    /* -1 = free */
    int abstractId;
    short overrideStart[MAX_LEVELS]; /* -1 = none */
    short counter[MAX_LEVELS];
    unsigned char started[MAX_LEVELS];
} NumDef;
static AbstractNum abstracts[MAX_ABSTRACT];
static NumDef numDefs[MAX_NUMS];
static int numberingLoaded;

/* Find the template for abstractNumId; with create=1 occupy a free slot if
 * necessary. Returns 0 if not found and not created (or table full). Note: a new
 * slot keeps the format/start values that DocxScanNumbering has filled in before
 * (UNKNOWN/1); findAbstract only sets the id. */
AbstractNum *findAbstract(int id, int create)
{
    int i;
    for (i = 0; i < MAX_ABSTRACT; i++)
        if (abstracts[i].id == id) return &abstracts[i];
    if (!create) return 0;
    for (i = 0; i < MAX_ABSTRACT; i++)
        if (abstracts[i].id < 0) { abstracts[i].id = id; return &abstracts[i]; }
    return 0;
}
/* Like findAbstract, but for concrete lists (numId). When creating one,
 * abstractId (no template known yet) and all overrideStart (no start value of its
 * own) are set to -1; counter/started are already 0, because the tables are
 * static or have been reset by DocxScanDocument. */
NumDef *findNum(int numId, int create)
{
    int i, j;
    for (i = 0; i < MAX_NUMS; i++)
        if (numDefs[i].numId == numId) return &numDefs[i];
    if (!create) return 0;
    for (i = 0; i < MAX_NUMS; i++)
        if (numDefs[i].numId < 0) {
            numDefs[i].numId = numId;
            numDefs[i].abstractId = -1;
            for (j = 0; j < MAX_LEVELS; j++) numDefs[i].overrideStart[j] = -1;
            return &numDefs[i];
        }
    return 0;
}

/* ---------- styles.xml data (text colours only) ---------- */
/* Text colours of the styles in word/styles.xml. Word uses them for blue headings
 * and hyperlinks, for example, without any colour at the text itself. Only id
 * (w:styleId), base style (w:basedOn) and colour are kept per style. Instead of
 * the names the table holds a 32-bit hash (styleHash): 12 bytes per style, and
 * long names need not be truncated.
 * - styleDefaults: colour from w:docDefaults, applies to everything
 * - styleDefaultId: default paragraph style (w:default="1"), applies to
 *   paragraphs without w:pStyle
 * Styles beyond MAX_COLOR_STYLES are silently dropped, their text stays black. */
#define MAX_COLOR_STYLES 200
typedef struct {
    unsigned long id;             /* styleHash(w:styleId) */
    unsigned long base;           /* styleHash(w:basedOn), 0 = none */
    DocxColor color;
} ColorStyle;
static ColorStyle colorStyles[MAX_COLOR_STYLES];
static int colorStyleCount;
static DocxColor styleDefaults;
static unsigned long styleDefaultId;

/* Hash of a style name, h = h * 31 + character (written as shift and subtract). 0
 * means "no style" and is never returned. */
unsigned long styleHash(const char *id)
{
    unsigned long h = 7;
    while (*id) h = (h << 5) - h + (unsigned char)*id++;
    return h ? h : 1;
}

/* Get the text colour of style id into col. If the style has no colour of its
 * own, that of its base style applies, and so on (at most 10 levels, so that a
 * cycle in a broken file does not hang). col stays unchanged if nothing is found. */
void styleColor(unsigned long id, DocxColor *col)
{
    int depth, i;
    for (depth = 0; id && depth < 10; depth++) {
        for (i = 0; i < colorStyleCount; i++)
            if (colorStyles[i].id == id) break;
        if (i == colorStyleCount) return;
        if (colorStyles[i].color.state != DOCX_COLOR_NONE) {
            *col = colorStyles[i].color;
            return;
        }
        id = colorStyles[i].base;
    }
}

/* Set a colour (also used by docold.c). Two colours are treated as "automatic":
 * - Black: it is the default of GeoWrite, so no unnecessary character formats are
 *   created.
 * - (Almost) white: used by Word on a dark background, e.g. in table headers. The
 *   background is not imported, so the text would be invisible on white paper. */
void DocxSetColor(DocxColor *col, int red, int green, int blue)
{
    col->red = (unsigned char)red; col->green = (unsigned char)green;
    col->blue = (unsigned char)blue;
    col->state = DOCX_COLOR_RGB;
    if ((!red && !green && !blue) || (red > 240 && green > 240 && blue > 240))
        col->state = DOCX_COLOR_AUTO;
}

/* Read a colour value from w:color w:val: "auto" or six hex digits RRGGBB.
 * Anything else leaves col unchanged. */
void parseColor(const char *val, DocxColor *col)
{
    unsigned char rgb[3]; int i, d;
    if (!strcmp(val, "auto")) { col->state = DOCX_COLOR_AUTO; return; }
    rgb[0] = rgb[1] = rgb[2] = 0;
    for (i = 0; i < 6; i++) {
        char c = val[i];
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return;
        rgb[i / 2] = (unsigned char)(rgb[i / 2] * 16 + d);
    }
    if (val[6]) return;
    DocxSetColor(col, rgb[0], rgb[1], rgb[2]);
}

/* ---------- Scanner ---------- */
/* The scan modes of scanLoop: main text, relationships (document.xml.rels),
 * numbering (numbering.xml) and styles (styles.xml, colours only). The pre-scan
 * is not a mode of its own but MODE_DOCUMENT with imagesOnly=1 (passed to
 * scanLoop as mode 3). */
#define MODE_DOCUMENT 0
#define MODE_RELS     1
#define MODE_NUMBERING 2
#define MODE_STYLES   4      /* 3 is the pre-scan, see scanLoop */

/* The complete state of a scan. Everything the scanner has to remember between
 * two tags is here; apart from the numbering tables above there are no other
 * global variables.
 * - mode/imagesOnly: which scan is running; imagesOnly is the pre-scan, which
 *   only reports images.
 * - pushback: one-byte buffer for nextByte/ungetByte, -2 means empty (-1 would be
 *   "end of file").
 * - para/run: format of the current paragraph and run (from w:pPr/w:rPr).
 * - inPara/inRun/inText: where we are. Only text inside w:t counts, everything
 *   else is markup.
 * - inParaPr/inRunPr and prDepth: inside property blocks (w:pPr, w:rPr, w:tblPr
 *   ...). prDepth counts all *Pr blocks, so that a w:tab in a tab stop definition
 *   does not end up as a tab character in the text.
 * - fallbackDepth: inside mc:Fallback, where Word stores an alternative
 *   representation of the same image; it would be imported twice.
 * - delDepth: inside w:del (text deleted with change tracking).
 * - paraNumId/paraListFinalized/styleIsList: list data of the current paragraph;
 *   finalized keeps the counter from being advanced twice (both the end of pPr
 *   and of the paragraph call finalizeListPara).
 * - Table fields: tableDepth (only level 1 becomes row paragraphs, nested tables
 *   become text), gridCols/gridCount (column widths from w:tblGrid in twips, 1/20
 *   pt), cellWidths (fallback from the w:tcW of the first row),
 *   firstRow/rowHeader/rowHasTrPr (bold header row), rowStarted (row paragraph
 *   already reported?), cellIndex/curSpan/prevSpan (column position including
 *   merged cells, w:gridSpan), pendingTabs/pendingSpace (separators that are only
 *   output when content follows).
 * - extentWpt/extentHpt: image size from wp:extent/a:ext in points, kept until
 *   the following a:blip/v:imagedata.
 * - curAbstractId/curLvl/curNumId/curOverrideLvl: position in the numbering.xml
 *   scan.
 * - emptyTag: the current tag is an empty element (<x/>), so no end tag follows.
 * - paraColor: text colour of the paragraph style; each run of the paragraph
 *   starts with it.
 * - changeDepth: inside w:rPrChange/w:pPrChange, which hold the old format before
 *   a tracked change; its colour must not override the new one.
 * - curStyle/inDefaults/inCondFmt: position in the styles.xml scan (index in
 *   colorStyles or -1, inside w:docDefaults, inside the conditional formats of a
 *   table style).
 * - textBuf/textLen: buffer for the current text; passed on by flushText at each
 *   tag and when full, so that the host always gets text with the format of the
 *   run it belongs to. */
struct Scanner {
    int mode, imagesOnly;
    int pushback;            /* -2 = empty */
    DocxParaAttr para;
    DocxCharAttr run;
    int inPara, inRun, inText, inParaPr, inRunPr, sawDocument;
    int prDepth;             /* inside any *Pr properties */
    int fallbackDepth;       /* mc:Fallback (avoid duplicates) */
    int delDepth;            /* deleted text (change tracking) */
    /* list of the current paragraph */
    int paraNumId, paraListFinalized, styleIsList;
    /* table (only the outermost level becomes row paragraphs) */
    int tableDepth, inGrid, inTrPr, inTcPr;
    int gridCols[16], gridCount;         /* twips */
    int firstRow, rowHeader, rowHasTrPr, rowStarted;
    int cellIndex, cellParaCount, curSpan, prevSpan;
    int pendingTabs;                     /* tab before a cell */
    int pendingSpace;                    /* separator between paragraphs in a cell */
    int cellWidths[16], cellWidthCount;  /* tcW of the first row, twips */
    /* image */
    int extentWpt, extentHpt;
    /* numbering.xml scan */
    int curAbstractId, curLvl, curNumId, curOverrideLvl;
    /* text colour */
    int emptyTag, changeDepth;
    DocxColor paraColor;
    int curStyle, inDefaults, inCondFmt;
    char textBuf[256]; int textLen;
};

/* Get the next input byte: from the pushback buffer if there is one, otherwise
 * from the host (ZIP entry). -1 = end. ungetByte returns a byte; only emitUtf8
 * needs this, if a byte turns out not to belong to the UTF-8 sequence and has to
 * be processed normally. */
int nextByte(Scanner *s)
{
    if (s->pushback != -2) { int c = s->pushback; s->pushback = -2; return c; }
    return DocxHostReadByte();
}
void ungetByte(Scanner *s, int c) { s->pushback = c; }

/* Output separators (tab before a cell / space between paragraphs of a cell) only
 * when content really follows. */
/* Output the pending separators of a table: tabs before the next cell, spaces
 * between two paragraphs of a cell. This is only done when there is content, so
 * that empty cells/paragraphs do not create superfluous separators (exception:
 * empty cell, see the tc end tag in handleTag). A neutral character format is
 * used so that a tab does not inherit bold/italic from the neighbouring run.
 * Nothing is output in the pre-scan (imagesOnly), where only the order of the
 * images matters. */
void emitPendingSep(Scanner *s)
{
    static const DocxCharAttr plain = {0, 0, 0, 0};
    char sep[16]; int n = 0, i;
    if (s->imagesOnly) { s->pendingTabs = 0; s->pendingSpace = 0; return; }
    for (i = 0; i < s->pendingTabs && n < 15; i++) sep[n++] = '\t';
    if (s->pendingSpace && n < 15) sep[n++] = ' ';
    s->pendingTabs = 0; s->pendingSpace = 0;
    if (n > 0) { sep[n] = 0; DocxHostTextRun(sep, &plain); }
}

/* Pass the collected text to the host as one text run and empty the buffer.
 * Called before each tag, at the end of a run/paragraph and when the buffer is
 * full, so that the order of text, images and separators is kept and each run
 * keeps its format. Inside mc:Fallback and w:del the text is discarded. In a
 * table the row paragraph is reported first if necessary (ensureRowPara) and the
 * separators are output before this content (emitPendingSep). */
void flushText(Scanner *s)
{
    if (s->textLen > 0) {
        s->textBuf[s->textLen] = 0;
        if (!s->imagesOnly && !s->fallbackDepth && !s->delDepth) {
            if (s->tableDepth > 0) ensureRowPara(s);
            emitPendingSep(s);
            DocxHostTextRun(s->textBuf, &s->run);
        }
        s->textLen = 0;
    }
}
/* Put a complete GEOS byte into the text buffer; 0 means leave out
 * (DocxUnicodeToGeos). If the buffer is almost full it is flushed before. */
void emitGeos(Scanner *s, unsigned char g)
{
    if (g == 0) return;
    if (s->textLen >= (int)sizeof(s->textBuf) - 2) flushText(s);
    s->textBuf[s->textLen++] = (char)g;
}

/* Decode a UTF-8 sequence starting with its first byte and output it. */
/* Decode a UTF-8 sequence whose first byte has already been read, and output the
 * character as a GEOS byte. The top bits of the first byte tell how many
 * continuation bytes (10xxxxxx) follow; their 6 bits each are appended to the
 * code point. Invalid input (wrong start byte, missing continuation byte) becomes
 * '?' and the scanner goes on instead of rejecting the document. A byte that did
 * not belong to the sequence is returned by ungetByte. */
void emitUtf8(Scanner *s, int first)
{
    unsigned long cp; int extra, i, c;
    if (first < 0x80) { emitGeos(s, DocxUnicodeToGeos(first)); return; }
    if ((first & 0xE0) == 0xC0) { cp = first & 0x1F; extra = 1; }
    else if ((first & 0xF0) == 0xE0) { cp = first & 0x0F; extra = 2; }
    else if ((first & 0xF8) == 0xF0) { cp = first & 0x07; extra = 3; }
    else { emitGeos(s, '?'); return; }
    for (i = 0; i < extra; i++) {
        c = nextByte(s);
        if (c < 0 || (c & 0xC0) != 0x80) { emitGeos(s, '?'); if (c >= 0) ungetByte(s, c); return; }
        cp = (cp << 6) | (c & 0x3F);
    }
    emitGeos(s, DocxUnicodeToGeos(cp));
}

/* Resolve an entity after '&' (up to ';') and output it. */
/* Resolve an XML entity after the '&' (up to the ';') and output it as a GEOS
 * byte: the five predefined ones (amp/lt/gt/quot/apos) and numeric ones (&#228;
 * or &#xE4;), which go through DocxUnicodeToGeos. Unknown entities become '?', as
 * do names longer than 15 characters. */
void emitEntity(Scanner *s)
{
    char name[16]; int n = 0, c;
    while ((c = nextByte(s)) >= 0 && c != ';' && n < 15) name[n++] = (char)c;
    name[n] = 0;
    if (!strcmp(name, "amp")) emitGeos(s, '&');
    else if (!strcmp(name, "lt")) emitGeos(s, '<');
    else if (!strcmp(name, "gt")) emitGeos(s, '>');
    else if (!strcmp(name, "quot")) emitGeos(s, '"');
    else if (!strcmp(name, "apos")) emitGeos(s, '\'');
    else if (name[0] == '#') {
        unsigned long cp = 0; const char *p = name + 1; int hex = (*p == 'x' || *p == 'X');
        if (hex) p++;
        for (; *p; p++) {
            cp = cp * (hex ? 16 : 10) +
                 (*p >= '0' && *p <= '9' ? *p - '0' :
                  *p >= 'a' && *p <= 'f' ? *p - 'a' + 10 :
                  *p >= 'A' && *p <= 'F' ? *p - 'A' + 10 : 0);
        }
        emitGeos(s, DocxUnicodeToGeos(cp));
    } else emitGeos(s, '?');
}

/* Get attribute name="..." (or name='...') from the contents of a tag. The name
 * must be at a word boundary (preceded by a space), so that "Id" does not match
 * "r:id" and "Target" does not match "TargetMode". */
/* Get the value of an attribute from the contents of a tag, e.g. w:val="center"
 * or r:embed="rId5". Returns 1 and the value in out (null-terminated, limited to
 * outSize), otherwise 0. This is a text search, not an XML parser: the name must
 * be at a word boundary and directly followed by =" or =' (generators may use
 * either). Limitation: an attribute value that happens to contain ' name="..."'
 * could match; this does not occur in the attributes read here (ids, numbers,
 * style names). */
int attrGet(const char *tag, const char *name, char *out, int outSize)
{
    int nl = (int)strlen(name), n = 0;
    const char *p = tag;
    while ((p = strstr(p, name)) != 0) {
        if ((p == tag || p[-1] == ' ' || p[-1] == '\t') &&
            p[nl] == '=' && (p[nl + 1] == '"' || p[nl + 1] == '\'')) {
            char quote = p[nl + 1];
            p += nl + 2;
            while (*p && *p != quote && n < outSize - 1) out[n++] = *p++;
            out[n] = 0;
            return 1;
        }
        p++;
    }
    return 0;
}
/* Shorthand for the most frequent attribute: w:val, or val without a namespace
 * (some generators omit the prefix). attrLong/attrValInt below read numbers:
 * attrLong converts the digits (with an optional minus) of the given attribute
 * and skips anything else; without digits the default dflt applies. attrValInt
 * does the same for w:val/val. */
int attrVal(const char *tag, char *out, int outSize)
{
    if (attrGet(tag, "w:val", out, outSize)) return 1;
    return attrGet(tag, "val", out, outSize);
}
long attrLong(const char *tag, const char *name, long dflt)
{
    char buf[24]; long v = 0; int i, any = 0, neg = 0;
    if (!attrGet(tag, name, buf, sizeof(buf))) return dflt;
    for (i = 0; buf[i]; i++) {
        if (buf[i] == '-' && !any) neg = 1;
        else if (buf[i] >= '0' && buf[i] <= '9') {
            v = v * 10 + buf[i] - '0'; any = 1;
        }
    }
    return any ? (neg ? -v : v) : dflt;
}
int attrValInt(const char *tag, int dflt)
{
    return (int)attrLong(tag, "w:val", attrLong(tag, "val", dflt));
}
/* Boolean value of a switch such as w:b or w:tblHeader: without w:val the element
 * means "on" (Word just writes <w:b/>), with w:val="false"/"0"/ "off" it means
 * "off", so that a run can switch off bold inherited from the style. Anything
 * else counts as on. */
int boolVal(const char *tag)  /* w:b / w:b w:val="false" */
{
    char buf[16];
    if (!attrVal(tag, buf, sizeof(buf))) return 1;
    return strcmp(buf, "false") && strcmp(buf, "0") && strcmp(buf, "off");
}

/* Calculate the tab stops: the position of a column boundary is the sum of the
 * widths before it, converted from twips to points. If the table is wider than
 * the text (468 pt), all positions are scaled down so that the last column still
 * fits on the page. The minimum distance is 6 pt per column, the maximum position
 * 12 pt before the right margin, so that narrow or broken values do not give
 * useless tab stops; these limits are empirical. Only strictly increasing
 * positions are used, because GeoWrite expects tab stops in ascending order. */
void DocxSetTabs(DocxParaAttr *para, const int *widths, int n)
{
    long total = 0, cum = 0; int i;
    for (i = 0; i < n; i++) total += widths[i];
    if (n >= 2 && total > 0) {
        for (i = 0; i < n - 1 && para->tabCount < DOCX_MAX_TABS; i++) {
            long posTwips = cum + widths[i];
            long posPt = posTwips / 20;
            if (total / 20 > DOCX_TEXT_WIDTH_PT)
                posPt = posPt * DOCX_TEXT_WIDTH_PT / (total / 20);
            if (posPt < 6) posPt = 6 * (i + 1);
            if (posPt > DOCX_TEXT_WIDTH_PT - 12)
                posPt = DOCX_TEXT_WIDTH_PT - 12;
            if (para->tabCount == 0 || posPt > para->tabPos[para->tabCount - 1])
                para->tabPos[para->tabCount++] = (int)posPt;
            cum += widths[i];
        }
    }
}

/* Report a table row as a paragraph (at its first content), with tab stops from
 * tblGrid or the tcW of the first row, scaled to the text width. */
/* Report the current table row to the host as a paragraph as soon as its first
 * content (text or image) is due. Before that it is not known whether the row has
 * any content and whether it is a header row; rowStarted makes sure that it is
 * only reported once. There are no paragraphs in the pre-scan, where the function
 * returns immediately. The paragraph gets isTableRow/inTableCell (host: no list
 * label, set tab stops) and forceBold for a header row: either w:tblHeader or, as
 * an approximation, the first row if it has properties (w:trPr). This is a
 * heuristic, not a Word rule; it covers the usual tables with a formatted first
 * row. */
void ensureRowPara(Scanner *s)
{
    DocxParaAttr pa; int n;
    int *widths;
    if (s->rowStarted || s->imagesOnly) return;
    s->rowStarted = 1;
    memset(&pa, 0, sizeof(pa));
    pa.listLevel = -1;
    pa.inTableCell = 1;
    pa.isTableRow = 1;
    pa.forceBold = s->rowHeader || (s->firstRow && s->rowHasTrPr);
/* Choose the column widths: preferably w:tblGrid (the column definitions of the
 * table), otherwise the w:tcW widths of the first row, both in twips (1/20
 * point). With less than two columns there are no tab stops; a single-column
 * table is just text. */
    if (s->gridCount >= 2) { widths = s->gridCols; n = s->gridCount; }
    else { widths = s->cellWidths; n = s->cellWidthCount; }
    DocxSetTabs(&pa, widths, n);
    DocxHostParaBegin(&pa);
}

/* Complete the list data of the paragraph (after pPr): format from numbering.xml,
 * advance the counter, report the attributes again. */
/* Complete the list data of a paragraph once its properties (w:pPr) have been
 * read, and report the result again as DocxHostParaBegin. Only now numId and
 * level are known, so only now numbering.xml can be consulted and the counter
 * advanced. This happens once per paragraph (paraListFinalized) and never in the
 * pre-scan (which must not count, or the main pass would show wrong numbers). A
 * paragraph that is a list only by its style (styleIsList, e.g. ListParagraph
 * without w:numPr) gets level 0. Without numbering.xml or without a match it
 * stays a bullet. Otherwise the format of the level decides: NONE = no label,
 * bullet = bullet, anything else a number. The first item of a level starts at
 * the start value (lvlOverride before abstractNum start before 1), each further
 * one counts up by one. Deeper levels are reset, so that a sublist starts again
 * after the next item of the higher level, as in Word. Levels above 8 are limited
 * to 8. */
void finalizeListPara(Scanner *s)
{
    int lvl = s->para.listLevel;
    if (s->paraListFinalized || s->imagesOnly) return;
    s->paraListFinalized = 1;
/* w:numId w:val="0" explicitly means "no list": Word and LibreOffice use it to
 * switch off the list of the style for a paragraph (often headings). */
    if (s->paraNumId == 0) {
        s->para.listLevel = -1;
        DocxHostParaBegin(&s->para);
        return;
    }
    if (lvl < 0 && s->styleIsList) {
        lvl = 0;
        s->para.listLevel = 0;
    }
    if (lvl < 0) return;
    if (lvl >= MAX_LEVELS) lvl = MAX_LEVELS - 1;
    s->para.listKind = DOCX_LIST_BULLET;   /* default without numbering */
    s->para.listFmt = DOCX_FMT_BULLET;
    if (s->paraNumId >= 0 && numberingLoaded) {
        NumDef *num = findNum(s->paraNumId, 1);
        AbstractNum *abs = num ? findAbstract(num->abstractId, 0) : 0;
        int fmt = abs ? abs->fmt[lvl] : DOCX_FMT_UNKNOWN;
        if (fmt == DOCX_FMT_NONE) {
            s->para.listKind = DOCX_LIST_NONE;
            s->para.listFmt = fmt;
        } else if (fmt != DOCX_FMT_UNKNOWN && fmt != DOCX_FMT_BULLET) {
            int i;
            s->para.listKind = DOCX_LIST_NUMBER;
            s->para.listFmt = fmt;
            if (!num->started[lvl]) {
                int start = num->overrideStart[lvl];
                if (start < 0 && abs) start = abs->start[lvl];
                num->counter[lvl] = (short)(start > 0 ? start : 1);
                num->started[lvl] = 1;
            } else {
                num->counter[lvl]++;
            }
            s->para.listNumber = num->counter[lvl];
            for (i = lvl + 1; i < MAX_LEVELS; i++) num->started[i] = 0;
        }
    }
    DocxHostParaBegin(&s->para);
}

/* Report an image tag: a:blip with r:embed (DrawingML, the usual case) or
 * v:imagedata with r:id (older VML), together with the size remembered from
 * wp:extent/a:ext. The size is reset afterwards so that the next image does not
 * inherit it. Nothing is reported inside mc:Fallback and w:del. The text buffer
 * is flushed before, and in tables the row paragraph and separators are output,
 * so that the image ends up at the right position in the text. Whether the image
 * can be decoded is up to the host; the scanner only reports the relationship. */
void handleImageTag(Scanner *s, char *tag, const char *attrName)
{
    char rid[64];
    if (s->fallbackDepth || s->delDepth) return;
    if (!attrGet(tag, attrName, rid, sizeof(rid)) || !rid[0]) return;
    flushText(s);
    if (!s->imagesOnly && s->tableDepth > 0) {
        ensureRowPara(s);
        emitPendingSep(s);
    }
    DocxHostImage(rid, s->extentWpt, s->extentHpt);
    s->extentWpt = 0; s->extentHpt = 0;
}

/* Interpret a single tag. Input is the contents of the tag without the angle
 * brackets, e.g. 'w:p', '/w:p' (end tag) or 'w:jc w:val="center"'. scanLoop has
 * already turned empty elements (<w:br/>) into start tags. The name is extracted
 * up to the first space or slash. The namespace prefix (w:, a:, wp: ...) is
 * removed, because only the local name matters and generators may choose the
 * prefixes. The only exception is mc:Fallback, which has to be recognised as a
 * whole. Then the function branches by scan mode: relationships, numbering,
 * styles or main text. Unknown tags fall through and are ignored. */
void handleTag(Scanner *s, char *tag)
{
    /* tag without < > ; leading '/' = end tag, '/' at the end = empty */
    int endTag = (tag[0] == '/');
    char *name = tag + (endTag ? 1 : 0);
    char nameBuf[32]; int ni = 0;
    char val[96];
    while (name[ni] && name[ni] != ' ' && name[ni] != '/' &&
           name[ni] != '\t' && ni < 31) {
        nameBuf[ni] = name[ni]; ni++;
    }
    nameBuf[ni] = 0; name = nameBuf;
    /* Remove the namespace prefix (w:p -> p), unless the prefix carries the meaning
     * (mc:Fallback). */
    if (!strcmp(name, "mc:Fallback")) {
        if (!endTag) s->fallbackDepth++;
        else if (s->fallbackDepth) s->fallbackDepth--;
        return;
    }
    { char *colon = strchr(name, ':'); if (colon) name = colon + 1; }

/* Relationships (word/_rels/document.xml.rels): each Relationship element gives
 * Id and Target, which are passed to DocxHostRel. The host remembers them so that
 * it can find media/image1.png in the ZIP for r:embed="rId5" later.
 * TargetMode="External" is not evaluated here; the host recognises external
 * targets by the target itself (ResolveMediaPath in imptproc.goc). */
    if (s->mode == MODE_RELS) {
        if (!endTag && !strcmp(name, "Relationship")) {
            char id[64], target[160];
            if (attrGet(tag, "Id", id, sizeof(id)) &&
                attrGet(tag, "Target", target, sizeof(target)))
                DocxHostRel(id, target);
        }
        return;
    }
/* Numbering (word/numbering.xml): the scanner keeps track of the current template
 * (abstractNum), list (num) and level (lvl/lvlOverride) and fills in the tables:
 * - abstractNumId in a num block connects list and template.
 * - numFmt per level is mapped to the DOCX_FMT_... values; unknown formats (e.g.
 *   Japanese numbers) become decimal instead of losing the list. The substring
 *   check for "Roman"/"Letter" is a safety net for variants.
 * - start is the start value of the level in the template, startOverride the one
 *   of a concrete list (takes precedence in finalizeListPara).
 * Note that "num" is also used in other contexts; it is only a concrete list
 * outside of an abstractNum (curAbstractId < 0). */
    if (s->mode == MODE_NUMBERING) {
        if (!endTag && !strcmp(name, "abstractNum"))
            s->curAbstractId = (int)attrLong(tag, "w:abstractNumId", -1);
        else if (endTag && !strcmp(name, "abstractNum"))
            s->curAbstractId = -1;
        else if (!endTag && !strcmp(name, "num") && s->curAbstractId < 0)
            s->curNumId = (int)attrLong(tag, "w:numId", -1);
        else if (endTag && !strcmp(name, "num"))
            s->curNumId = -1;
        else if (!endTag && !strcmp(name, "lvl") && s->curAbstractId >= 0)
            s->curLvl = (int)attrLong(tag, "w:ilvl", 0);
        else if (!endTag && !strcmp(name, "lvlOverride"))
            s->curOverrideLvl = (int)attrLong(tag, "w:ilvl", 0);
        else if (!endTag && !strcmp(name, "abstractNumId") &&
                 s->curNumId >= 0) {
            NumDef *num = findNum(s->curNumId, 1);
            if (num) num->abstractId = attrValInt(tag, -1);
        }
        else if (!endTag && !strcmp(name, "numFmt") &&
                 s->curAbstractId >= 0 && attrVal(tag, val, sizeof(val))) {
            AbstractNum *abs = findAbstract(s->curAbstractId, 1);
            int fmt = DOCX_FMT_UNKNOWN;
            if (!strcmp(val, "bullet")) fmt = DOCX_FMT_BULLET;
            else if (!strcmp(val, "decimal") ||
                     !strcmp(val, "decimalZero")) fmt = DOCX_FMT_DECIMAL;
            else if (!strcmp(val, "lowerLetter")) fmt = DOCX_FMT_LOWER_LETTER;
            else if (!strcmp(val, "upperLetter")) fmt = DOCX_FMT_UPPER_LETTER;
            else if (!strcmp(val, "lowerRoman")) fmt = DOCX_FMT_LOWER_ROMAN;
            else if (!strcmp(val, "upperRoman")) fmt = DOCX_FMT_UPPER_ROMAN;
            else if (!strcmp(val, "none")) fmt = DOCX_FMT_NONE;
            else if (strstr(val, "Roman")) fmt = DOCX_FMT_UPPER_ROMAN;
            else if (strstr(val, "Letter")) fmt = DOCX_FMT_LOWER_LETTER;
            else fmt = DOCX_FMT_DECIMAL;  /* other number formats */
            if (abs && s->curLvl >= 0 && s->curLvl < MAX_LEVELS)
                abs->fmt[s->curLvl] = (unsigned char)fmt;
        }
        else if (!endTag && !strcmp(name, "start") &&
                 s->curAbstractId >= 0) {
            AbstractNum *abs = findAbstract(s->curAbstractId, 1);
            if (abs && s->curLvl >= 0 && s->curLvl < MAX_LEVELS)
                abs->start[s->curLvl] = (short)attrValInt(tag, 1);
        }
        else if (!endTag && !strcmp(name, "startOverride") &&
                 s->curNumId >= 0) {
            NumDef *num = findNum(s->curNumId, 1);
            if (num && s->curOverrideLvl >= 0 &&
                s->curOverrideLvl < MAX_LEVELS)
                num->overrideStart[s->curOverrideLvl] =
                    (short)attrValInt(tag, 1);
        }
        return;
    }

/* Styles (word/styles.xml): create an entry in colorStyles for each w:style and
 * fill in w:basedOn and w:color. A w:color outside of w:style belongs to
 * w:docDefaults. The conditional formats of table styles (w:tblStylePr, e.g. a
 * white header row) are ignored. */
    if (s->mode == MODE_STYLES) {
        if (!strcmp(name, "docDefaults")) s->inDefaults = !endTag;
        else if (!strcmp(name, "tblStylePr")) {
            if (!s->emptyTag) s->inCondFmt = !endTag;
        }
        else if (!strcmp(name, "style")) {
            s->curStyle = -1;
            if (!endTag && colorStyleCount < MAX_COLOR_STYLES &&
                attrGet(tag, "w:styleId", val, sizeof(val))) {
                ColorStyle *st = &colorStyles[colorStyleCount];
                memset(st, 0, sizeof(ColorStyle));
                st->id = styleHash(val);
                s->curStyle = colorStyleCount++;
                if (attrGet(tag, "w:default", val, sizeof(val)) &&
                    (!strcmp(val, "1") || !strcmp(val, "true")) &&
                    attrGet(tag, "w:type", val, sizeof(val)) &&
                    !strcmp(val, "paragraph"))
                    styleDefaultId = st->id;
            }
        }
        else if (!endTag && !s->inCondFmt && attrVal(tag, val, sizeof(val))) {
            if (!strcmp(name, "basedOn")) {
                if (s->curStyle >= 0)
                    colorStyles[s->curStyle].base = styleHash(val);
            } else if (!strcmp(name, "color")) {
                if (s->curStyle >= 0)
                    parseColor(val, &colorStyles[s->curStyle].color);
                else if (s->inDefaults) parseColor(val, &styleDefaults);
            }
        }
        return;
    }

/* Empty containers (<w:rPr/>, <w:shd .../>, <w:del .../>) have no end tag. The
 * counters prDepth/delDepth below would be incremented but never decremented for
 * them; after that all tabs and line breaks (prDepth) or even all remaining text
 * (delDepth) would be lost. They contain nothing, so skip them. */
    if (s->emptyTag &&
        (!strcmp(name, "shd") || !strcmp(name, "del") ||
         !strcmp(name, "rPr") || !strcmp(name, "pPr") ||
         !strcmp(name, "tblPr") || !strcmp(name, "tcPr") ||
         !strcmp(name, "sectPr") || !strcmp(name, "numPr") ||
         !strcmp(name, "rPrChange") || !strcmp(name, "pPrChange")))
        return;

/* Main text (word/document.xml). The order of the branches matters: property
 * blocks (pPr/rPr/tblPr/sectPr/numPr/shd) and table tags are checked before the
 * general paragraph and run tags, and tags with the same local name in different
 * namespaces (e.g. a:ext and wp:extent) are treated together. sawDocument
 * remembers whether there was a document element at all; scanLoop turns this into
 * its error result. */
    /* ---- document.xml ---- */
    if (!endTag && !strcmp(name, "document")) s->sawDocument = 1;
    else if (!strcmp(name, "del")) {
        if (!endTag) s->delDepth++;
        else if (s->delDepth) s->delDepth--;
    }
    else if (!strcmp(name, "rPrChange") || !strcmp(name, "pPrChange")) {
        if (!endTag) s->changeDepth++;
        else if (s->changeDepth) s->changeDepth--;
    }
/* Start/end of a table. Only the outermost table (tableDepth 0 -> 1) resets the
 * column/row state and is converted to row paragraphs. A nested table is folded
 * into the surrounding cell as text: pendingSpace separates it from the previous
 * contents, its rows and cells do not create paragraphs (the tr/tc branches below
 * require tableDepth == 1), but its text goes through flushText as usual. */
    else if (!strcmp(name, "tbl")) {
        if (!endTag) {
            if (s->tableDepth == 0) {
                s->gridCount = 0; s->cellWidthCount = 0;
                s->firstRow = 1; s->rowStarted = 0;
                s->pendingTabs = 0; s->pendingSpace = 0;
            } else if (!s->imagesOnly) {
                s->pendingSpace = 1;  /* nested: fold as text */
            }
            s->tableDepth++;
        } else if (s->tableDepth) {
            s->tableDepth--;
            if (s->tableDepth == 0) s->pendingSpace = 0;
        }
    }
    else if (!strcmp(name, "tblGrid")) s->inGrid = !endTag;
    else if (!endTag && s->inGrid && !strcmp(name, "gridCol")) {
        if (s->gridCount < 16)
            s->gridCols[s->gridCount++] =
                (int)attrLong(tag, "w:w", attrLong(tag, "w", 0));
    }
/* Start/end of a row of the outermost table. The row state is reset at the start.
 * At the end an empty row is kept as an empty paragraph (report the row paragraph
 * with a space as its content, so that the host creates it); otherwise only the
 * end of the paragraph is reported. firstRow is cleared afterwards, so that the
 * header heuristic and the collection of tcW only apply to row 1. */
    else if (!strcmp(name, "tr") && s->tableDepth == 1) {
        if (!endTag) {
            s->cellIndex = 0; s->prevSpan = 1;
            s->rowHeader = 0; s->rowHasTrPr = 0; s->rowStarted = 0;
            s->pendingTabs = 0; s->pendingSpace = 0;
        } else {
            if (!s->imagesOnly) {
                if (!s->rowStarted) {
                    /* keep an empty row as an empty paragraph */
                    ensureRowPara(s);
                    { static const DocxCharAttr plain = {0,0,0,0};
                      DocxHostTextRun(" ", &plain); }
                }
                DocxHostParaEnd();
            }
            s->firstRow = 0;
        }
    }
    else if (!strcmp(name, "trPr") && s->tableDepth == 1) {
        s->inTrPr = !endTag;
        if (!endTag) s->rowHasTrPr = 1;
        s->prDepth += endTag ? -1 : 1;
        if (s->prDepth < 0) s->prDepth = 0;
    }
    else if (!endTag && s->inTrPr && !strcmp(name, "tblHeader"))
        s->rowHeader = boolVal(tag);
/* Start/end of a cell. Before each cell except the first, as many tabs are queued
 * as the previous cell had columns (prevSpan from w:gridSpan), so that the text
 * ends up at the tab stop of its column even after merged cells. At the end of
 * the cell a pending tab is output even without content, so that an empty cell
 * does not shift the following columns. cellIndex counts columns, not cells. */
    else if (!strcmp(name, "tc") && s->tableDepth == 1) {
        if (!endTag) {
            s->cellParaCount = 0; s->curSpan = 1;
            if (s->cellIndex > 0) s->pendingTabs = s->prevSpan;
        } else {
            /* empty cell: output the tab anyway, so that the following columns are at
             * their tab stops */
            if (s->pendingTabs > 0 && !s->imagesOnly) {
                ensureRowPara(s);
                emitPendingSep(s);
            }
            s->pendingTabs = 0; s->pendingSpace = 0;
            s->prevSpan = s->curSpan;
            s->cellIndex += s->curSpan;
        }
    }
    else if (!strcmp(name, "tcPr") && s->tableDepth == 1) {
        s->inTcPr = !endTag;
        s->prDepth += endTag ? -1 : 1;
        if (s->prDepth < 0) s->prDepth = 0;
    }
    else if (!endTag && s->inTcPr && !strcmp(name, "gridSpan"))
        s->curSpan = attrValInt(tag, 1) > 0 ? attrValInt(tag, 1) : 1;
    else if (!endTag && s->inTcPr && !strcmp(name, "tcW")) {
        if (s->firstRow && s->cellWidthCount < 16 &&
            attrGet(tag, "w:type", val, sizeof(val)) &&
            !strcmp(val, "dxa"))
            s->cellWidths[s->cellWidthCount++] =
                (int)attrLong(tag, "w:w", 0);
    }
/* Start of a paragraph. In a table cell this is not a new GeoWrite paragraph:
 * several paragraphs of a cell are joined with a space (pendingSpace from the
 * second one on). Outside of a table a real paragraph starts: reset the
 * properties (listLevel -1 = no list, no numId) and report it with the initial
 * values at once; w:pPr reports the completed values again, and the host uses the
 * last report before the first content. Nothing is reported in the pre-scan.
 * paraColor starts with the colour of the default paragraph style; a w:pStyle
 * replaces it below. */
    else if (!endTag && !strcmp(name, "p")) {
        s->paraColor = styleDefaults;
        styleColor(styleDefaultId, &s->paraColor);
        if (s->tableDepth > 0) {
            /* paragraph in a table cell: not a paragraph of its own, join following
             * ones with a space */
            if (s->cellParaCount > 0) s->pendingSpace = 1;
            s->cellParaCount++;
            s->inPara = 1;
        } else {
            memset(&s->para, 0, sizeof(s->para));
            s->para.listLevel = -1;
            s->paraNumId = -1;
            s->paraListFinalized = 0;
            s->styleIsList = 0;
            s->para.color = s->paraColor;
            s->inPara = 1;
            if (!s->imagesOnly) DocxHostParaBegin(&s->para);
        }
    }
    else if (endTag && !strcmp(name, "p")) {
        flushText(s);
        if (s->tableDepth == 0 && s->inPara) {
            finalizeListPara(s);
            if (!s->imagesOnly) DocxHostParaEnd();
        }
        s->inPara = 0;
    }
/* Paragraph properties: inParaPr enables jc/pStyle/ilvl/numId below, prDepth is
 * counted as well (see tab/br below). At the end of w:pPr the list data of the
 * paragraph is complete, so finalizeListPara is called - but only outside of
 * tables, where there are no list paragraphs. rPr is the same for the run
 * (b/i/u/sz). tblPr/sectPr/numPr/shd are only counted so that their contents are
 * not mistaken for text or tabs; the import does not need their values. */
    else if (!strcmp(name, "pPr")) {
        s->inParaPr = !endTag;
        s->prDepth += endTag ? -1 : 1;
        if (s->prDepth < 0) s->prDepth = 0;
        if (endTag && s->tableDepth == 0) finalizeListPara(s);
    }
    else if (!strcmp(name, "rPr")) {
        s->inRunPr = !endTag;
        s->prDepth += endTag ? -1 : 1;
        if (s->prDepth < 0) s->prDepth = 0;
    }
    else if (!strcmp(name, "tblPr") || !strcmp(name, "sectPr") ||
             !strcmp(name, "numPr") || !strcmp(name, "shd")) {
        s->prDepth += endTag ? -1 : 1;
        if (s->prDepth < 0) s->prDepth = 0;
    }
/* Start/end of a run (w:r). The character format starts afresh for each run,
 * because Word describes each run by its own w:rPr; only the colour starts with
 * that of the paragraph style. At the end of the run the text is flushed while
 * the format is still that of this run. w:t enables the actual text; only there
 * scanLoop may collect characters. */
    else if (!endTag && !strcmp(name, "r")) {
        memset(&s->run, 0, sizeof(s->run)); s->inRun = 1;
        s->run.color = s->paraColor;
    }
    else if (endTag && !strcmp(name, "r")) { flushText(s); s->inRun = 0; }
    else if (!strcmp(name, "t")) {
        if (!endTag) s->inText = 1;
        else { flushText(s); s->inText = 0; }
    }
    /* Image: remember the size (wp:extent / a:ext in EMU), then blip */
/* Remember the image size: wp:extent (inline/anchored) or a:ext (shape) give
 * width/height in EMU; 12700 EMU are 1 point. The values stay in the scanner
 * until the following a:blip/v:imagedata uses them (handleImageTag). drawing/pict
 * reset them, so that a new drawing does not inherit the size of the previous
 * one. Anchored (floating) images are not treated specially: they end up at their
 * text position like inline images. */
    else if (!endTag && (!strcmp(name, "extent") || !strcmp(name, "ext"))) {
        long cx = attrLong(tag, "cx", 0), cy = attrLong(tag, "cy", 0);
        if (cx > 0) s->extentWpt = (int)(cx / 12700);
        if (cy > 0) s->extentHpt = (int)(cy / 12700);
    }
    else if (!endTag && !strcmp(name, "blip"))
        handleImageTag(s, tag, "r:embed");
    else if (!endTag && !strcmp(name, "imagedata"))
        handleImageTag(s, tag, "r:id");
    else if (!endTag && (!strcmp(name, "drawing") || !strcmp(name, "pict"))) {
        s->extentWpt = 0; s->extentHpt = 0;
    }
    /* tab/br only in the text of a run: <w:tabs><w:tab .../></w:tabs> in the
     * paragraph properties just defines tab stops and must not create tab characters
     * (Word/LibreOffice write this for lists). */
/* A tab in the text becomes '\t' in the text buffer, a line break '\r': GeoWrite
 * has no line break within a paragraph and would not display '\n'. In tables this
 * would tear the row apart, so it becomes a space there. The prDepth check is
 * important, see above. */
    else if (!endTag && s->prDepth == 0 && !strcmp(name, "tab"))
        emitGeos(s, '\t');
    else if (!endTag && s->prDepth == 0 &&
             (!strcmp(name, "br") || !strcmp(name, "cr")))
        emitGeos(s, s->tableDepth > 0 ? ' ' : '\r');
/* Alignment from w:jc: center/right/end/both are mapped to the DOCX_JUST_...
 * values, anything else (left, start, distribute ...) stays left-aligned. The
 * paragraph is reported again after each change, so that the host is up to date
 * before content follows. The alignment of paragraphs in table cells is not used;
 * the row gets its format from ensureRowPara. */
    else if (s->inParaPr && s->tableDepth == 0 && !endTag &&
             !strcmp(name, "jc")) {
        if (attrVal(tag, val, sizeof(val))) {
            if (!strcmp(val, "center")) s->para.justification = DOCX_JUST_CENTER;
            else if (!strcmp(val, "right") || !strcmp(val, "end")) s->para.justification = DOCX_JUST_RIGHT;
            else if (!strcmp(val, "both")) s->para.justification = DOCX_JUST_FULL;
        }
        if (!s->imagesOnly) DocxHostParaBegin(&s->para);
    }
/* Paragraph style from w:pStyle: Heading1..6 (also in lower case and as
 * "berschrift...", as Word stores the German style name without its U+00DC)
 * becomes the heading level; the digit is the last character of the style name,
 * without a digit it is level 1. A style with "List"/"list" in its name (e.g.
 * ListParagraph, ListBullet) marks the paragraph as a list item even without
 * w:numPr; a digit at the end gives the level (ListBullet2 -> level 1). The text
 * colour of all styles, including those not mentioned here (Quote, Title, custom
 * ones) and those in table cells, is taken from styles.xml (styleColor), their
 * other formatting is not. */
    else if (s->inParaPr && !endTag && !strcmp(name, "pStyle")) {
        int have = attrVal(tag, val, sizeof(val));
        if (have && !s->changeDepth) {
            s->paraColor = styleDefaults;
            styleColor(styleHash(val), &s->paraColor);
            if (s->tableDepth == 0) s->para.color = s->paraColor;
        }
        if (have && s->tableDepth == 0) {
            if (!strncmp(val, "Heading", 7) || !strncmp(val, "heading", 7) ||
                !strncmp(val, "berschrift", 10)) {
                char last = val[strlen(val) - 1];
                s->para.headingLevel = (last >= '1' && last <= '6') ? last - '0' : 1;
                if (!s->imagesOnly) DocxHostParaBegin(&s->para);
            } else if (strstr(val, "List") || strstr(val, "list")) {
                /* e.g. ListParagraph/ListBullet without numPr */
                char last = val[strlen(val) - 1];
                s->styleIsList = 1;
                if (last >= '1' && last <= '9' && s->para.listLevel < 0)
                    s->para.listLevel = last - '1';
            }
        }
    }
/* List level (w:ilvl) and list id (w:numId) from w:numPr. They are only evaluated
 * by finalizeListPara at the end of pPr, because their order in the XML is not
 * fixed. A numId without ilvl means level 0. */
    else if (s->inParaPr && s->tableDepth == 0 && !endTag &&
             !strcmp(name, "ilvl")) {
        s->para.listLevel = attrValInt(tag, 0);
    }
    else if (s->inParaPr && s->tableDepth == 0 && !endTag &&
             !strcmp(name, "numId")) {
        s->paraNumId = attrValInt(tag, -1);
        if (s->para.listLevel < 0) s->para.listLevel = 0;
    }
/* Character format of the run from w:rPr: bold (w:b), italic (w:i), underlined
 * (w:u, unless w:val="none") and font size (w:sz in half points). boolVal takes
 * w:val="false" as off. The font (w:rFonts) and everything else is ignored;
 * GeoWrite gets a uniform font (see imptproc.goc). Text colour: w:rStyle
 * (character style, e.g. Hyperlink) always precedes w:color in the XML, so the
 * value at the text wins. A w:rPr inside w:pPr describes the paragraph mark; its
 * colour is used for the list label. */
    else if (s->inRunPr && !endTag && !s->changeDepth &&
             (!strcmp(name, "color") || !strcmp(name, "rStyle"))) {
        DocxColor *col = s->inParaPr ? &s->para.color : &s->run.color;
        if (attrVal(tag, val, sizeof(val))) {
            if (name[0] == 'c') parseColor(val, col);
            else styleColor(styleHash(val), col);
        }
    }
    else if (s->inRunPr && !endTag && !strcmp(name, "b"))
        s->run.bold = boolVal(tag);
    else if (s->inRunPr && !endTag && !strcmp(name, "i"))
        s->run.italic = boolVal(tag);
    else if (s->inRunPr && !endTag && !strcmp(name, "u")) {
        s->run.underline = attrVal(tag, val, sizeof(val)) ? strcmp(val, "none") != 0 : 1;
    }
    else if (s->inRunPr && !endTag && !strcmp(name, "sz"))
        s->run.sizeHalfPoints = attrValInt(tag, 0);
    /* anything else: ignore */
}

/* Run a complete scan: read bytes, separate tags and text, call handleTag. mode
 * is MODE_RELS, MODE_NUMBERING, MODE_STYLES, MODE_DOCUMENT or 3 for the pre-scan
 * (document, images only). Returns 0 = ok, 1 = no w:document seen (document mode
 * only; the other files are optional and always give 0). The scanner state is
 * static, because the structure with its text buffer is too large for the small
 * GEOS stack; Impex calls the translator one at a time, so there is no second
 * scan at the same time. */
int scanLoop(int mode)
{
    static Scanner s; int c; /* static: the GEOS stack is small */
    int imagesOnly = (mode == 3);
    memset(&s, 0, sizeof(s));
    s.mode = imagesOnly ? MODE_DOCUMENT : mode;
    s.imagesOnly = imagesOnly;
    s.pushback = -2;
    s.para.listLevel = -1;
    s.paraNumId = -1;
    s.curAbstractId = -1; s.curNumId = -1; s.curLvl = 0;
    s.curStyle = -1;
    s.curOverrideLvl = 0; s.prevSpan = 1; s.curSpan = 1;

/* Main loop over the byte stream. '<' starts a tag, which is read up to the '>';
 * a '>' inside quotation marks (attribute value) does not count. The tag buffer
 * has 1024 bytes; longer tags are truncated (the attributes we need are at the
 * front). <?xml ...?>, <!-- ... --> and <!DOCTYPE ...> are skipped. A slash at
 * the end (<w:br/>) is removed so that empty elements are treated like start
 * tags. The text buffer is flushed before each tag, so that order and format are
 * right. Outside of tags only characters inside w:t in document mode count: '&'
 * starts an entity, everything else is UTF-8 text. Other text (indentation,
 * comments, other elements) is ignored. If the stream ends inside a tag, the loop
 * stops. */
    while ((c = nextByte(&s)) >= 0) {
        if (c == '<') {
            static char tag[1024]; int n = 0; int quote = 0;
            while ((c = nextByte(&s)) >= 0) {
                if (c == '"') quote = !quote;
                if (c == '>' && !quote) break;
                if (n < (int)sizeof(tag) - 1) tag[n++] = (char)c;
            }
            if (c < 0) break;
            tag[n] = 0;
            if (tag[0] == '?' || tag[0] == '!') continue;
            /* treat an empty element <w:br/> like a start tag */
            s.emptyTag = n > 0 && tag[n - 1] == '/';
            if (s.emptyTag) tag[n - 1] = 0;
            flushText(&s);
            handleTag(&s, tag);
        } else if (s.inText && s.mode == MODE_DOCUMENT) {
            if (c == '&') emitEntity(&s);
            else emitUtf8(&s, c);
        }
        /* ignore text outside of w:t */
    }
    flushText(&s);
    if (s.mode == MODE_DOCUMENT) return s.sawDocument ? 0 : 1;
    return 0;
}

/* The public entry points (see docxscan.h). DocxScanRels reads the relationships,
 * DocxResetNumbering clears the list tables before an import, DocxScanNumbering
 * reads numbering.xml and DocxScanDocument the main text (imagesOnly=1: pre-scan
 * for images only). */
int DocxScanRels(void) { return scanLoop(MODE_RELS); }

/* Clear the colour table of the styles. To be called before each import, so that
 * without styles.xml no colours of a previous document remain. */
void DocxResetStyles(void)
{
    colorStyleCount = 0;
    styleDefaultId = 0;
    memset(&styleDefaults, 0, sizeof(styleDefaults));
}
/* Read the text colours of the styles from styles.xml. */
int DocxScanStyles(void) { return scanLoop(MODE_STYLES); }

/* Clear the list tables: all slots free (-1), numberingLoaded off. To be called
 * before the optional DocxScanNumbering, so that without numbering.xml no lists
 * of a previous import remain. */
void DocxResetNumbering(void)
{
    int i;
    numberingLoaded = 0;
    for (i = 0; i < MAX_ABSTRACT; i++) abstracts[i].id = -1;
    for (i = 0; i < MAX_NUMS; i++) numDefs[i].numId = -1;
}

/* Read the numbering. All templates are first reset to format UNKNOWN and start 1
 * and all lists are freed, so that nothing of a previous import remains in levels
 * which this numbering.xml does not define. numberingLoaded is set before
 * reading; an empty or broken numbering.xml counts as present but only gives
 * UNKNOWN formats, that is bullets. */
int DocxScanNumbering(void)
{
    int i, j;
    for (i = 0; i < MAX_ABSTRACT; i++) {
        abstracts[i].id = -1;
        for (j = 0; j < MAX_LEVELS; j++) {
            abstracts[i].fmt[j] = DOCX_FMT_UNKNOWN;
            abstracts[i].start[j] = 1;
        }
    }
    for (i = 0; i < MAX_NUMS; i++) numDefs[i].numId = -1;
    numberingLoaded = 1;
    return scanLoop(MODE_NUMBERING);
}

/* Scan the main text. Before the main pass (imagesOnly=0) the counters of all
 * lists are reset, so that a second import counts the same. The pre-scan does not
 * count (finalizeListPara is disabled there) and leaves them alone. */
int DocxScanDocument(int imagesOnly)
{
    /* Reset the counters of each list, see above. */
    int i, j;
    if (!imagesOnly)
        for (i = 0; i < MAX_NUMS; i++)
            for (j = 0; j < MAX_LEVELS; j++) numDefs[i].started[j] = 0;
    return scanLoop(imagesOnly ? 3 : MODE_DOCUMENT);
}
