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

/* Overview: this file is the portable core of the import. It reads XML byte by
 * byte from OdtHostReadByte and reports paragraphs, text runs and images to the
 * OdtHost* functions, see odtscan.h. It is not an XML parser: it recognises tags
 * by '<', reads up to '>' and only evaluates the tags it knows; everything else
 * is ignored. So memory use is constant, whatever the size of the document. Three
 * passes (modes) share the same evaluation of tags: MODE_STYLES reads styles.xml
 * and collects named styles, MODE_IMAGES is the pre-scan of content.xml for
 * images, MODE_DOCUMENT the main pass, which reports text and also reads the
 * automatic styles in content.xml. The style tables (styles, listStyles) are
 * global and survive the passes, because styles.xml is read before content.xml.
 * The state of the current scan (paragraph, spans, lists, table, images) is in
 * the Scanner structure in scanXml. Text is collected in textBuf and reported as
 * a run at each tag (flushText). */
/* ODT import for GeoWrite (FreeGEOS) - streaming scanner for content.xml (and
 * styles.xml for named styles). No XML parser is needed: tags are read one by
 * one, unknown ones are skipped. Memory use is constant (fixed style tables).
 *
 * Supported: paragraphs/headings/spans with formatting, lists (bullets +
 * numbering with counters per list/level), tables (one row = one paragraph, cells
 * separated by tabs, tab stops from the column widths, bold header row) and
 * images (draw:frame/draw:image as inline graphics, pre-scan + main pass). */
/* Only string.h from the C runtime: the scanner shall stay portable. Everything
 * specific to GEOS (ZIP, text object, images) is behind the OdtHost* functions in
 * odtscan.h. */
#include <string.h>
#include "odtscan.h"

/* The three modes of scanXml. MODE_STYLES and MODE_IMAGES do not report text,
 * MODE_DOCUMENT reports text and images at their position in the text. */
/* scan modes */
#define MODE_DOCUMENT 0
#define MODE_STYLES   1
#define MODE_IMAGES   2

/* Forward declarations, because GOC wants functions declared before use and the
 * functions call each other (scanXml calls handleTag, handleTag calls beginPara
 * etc.). Scanner is only declared as an incomplete type here; its fields follow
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
int attrInt(const char *tag, const char *name, int dflt);
int parseSize(const char *v);
void parseColor(const char *v, OdtColor *col);
void handleTag(Scanner *s, char *tag, int mode);
int scanXml(int mode);
void beginPara(Scanner *s, char *tag, int heading);
void endPara(Scanner *s);
void formatListLabel(Scanner *s);

/* ---------- Character set: Unicode -> GEOS, same table as in the DOCX import
 * (values from charset.goc of the RTF translator) ---------- */
/* Convert a Unicode code point into a byte of the GEOS character set. ODF text is
 * UTF-8; whatever does not exist in GEOS becomes '?' instead of disappearing.
 * ASCII (0x20 to 0x7E), tab and line end pass unchanged, the rest is in the table
 * below (accented letters, umlauts, typographic characters such as quotation
 * marks and dashes). Code point 0 gives 0 = leave out. */
unsigned char OdtUnicodeToGeos(unsigned long cp)
{
    /* values from Ansi1252ToGeos of the RTF translator (charset.goc) */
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
    unsigned i;
/* Shortcuts before searching the table: printable ASCII and the control
 * characters tab/CR/LF. The linear search is fast enough with about 100 entries,
 * because most characters are ASCII. */
    if (cp >= 0x20 && cp < 0x7F) return (unsigned char)cp;
    if (cp == '\t' || cp == '\n' || cp == '\r') return (unsigned char)cp;
    for (i = 0; i < sizeof(tab)/sizeof(tab[0]); i++)
        if (tab[i].cp == cp) return tab[i].geos;
    if (cp == 0) return 0;
    return '?';
}

/* ---------- Style table ---------- */
/* Style table: fixed size instead of dynamic memory. 160 styles are enough for
 * typical LibreOffice documents (named plus automatic styles); further styles are
 * silently ignored, their text is unformatted. Names and parent names are limited
 * to 39 characters; longer names are truncated and not found when looked up. */
#define MAX_STYLES 160
/* A style (style:style) with everything the import uses: name and parent style
 * (style:parent-style-name) for inheritance, character attributes with "has"
 * flags (because "not set" has to be distinguished from "explicitly off", if a
 * child style switches off bold of its parent), font size in half points,
 * alignment, dimensions of tables (column width absolute/relative, table width)
 * and text colour. Everything else in ODF styles (font, spacing, margins) is
 * deliberately not stored. */
typedef struct {
    char name[40];
    char parent[40];
    int hasBold, bold, hasItalic, italic, hasUnder, under;
    int sizeHalfPoints;      /* 0 = not set */
    int hasJust, justification;
    int colWidthPt;          /* style:column-width, 0 = not set */
    long relColWidth;        /* style:rel-column-width, 0 = not set */
    int tableWidthPt;        /* style:width of a table */
    OdtColor color;          /* fo:color, state NONE = not set */
} OdtStyle;
/* The table itself and its number of entries. Global, because it has to survive
 * from the styles.xml pass to the content.xml pass; it is only cleared by
 * OdtScanReset before an import. */
static OdtStyle styles[MAX_STYLES];
static int nStyles;

/* ---------- List styles ---------- */
/* List styles (text:list-style) are kept apart from normal styles, because they
 * have one definition per level. 32 list styles with 10 levels each; ODF has at
 * most 10 list levels. */
#define MAX_LIST_STYLES 32
#define MAX_LIST_LEVELS 10
/* One level of a list style: bullet or numbering, number format ('1', 'a', 'A',
 * 'i', 'I'), start value, bullet as a GEOS byte and prefix/suffix around the
 * number (e.g. "(" and ")", at most 3 characters). seen tells whether this level
 * was defined in the document; missing levels use the next defined lower one
 * (formatListLabel). */
typedef struct {
    int isNumber;            /* 0 = bullet, 1 = numbering */
    int seen;
    char numFormat;          /* '1', 'a', 'A', 'i', 'I' */
    int startValue;          /* text:start-value, 0 = default (1) */
    unsigned char bullet;    /* GEOS byte of the bullet */
    char suffix[4];          /* style:num-suffix, e.g. "." */
    char prefix[4];          /* style:num-prefix */
} OdtListLevel;
/* A list style: name plus the ten level definitions. Lists in content.xml refer
 * to it by text:style-name. */
typedef struct {
    char name[40];
    OdtListLevel level[MAX_LIST_LEVELS];
} OdtListStyle;
static OdtListStyle listStyles[MAX_LIST_STYLES];
static int nListStyles;

/* Clear the tables: only the counters are set to 0, old entries are overwritten
 * when filling them. Necessary before each import, because the library stays
 * loaded. */
void OdtScanReset(void) { nStyles = 0; nListStyles = 0; }

/* Find a style by name. Returns a pointer into the table or 0 if there is no such
 * name (unknown style = no formatting, not an error). */
OdtStyle *findStyle(const char *name)
{
    int i;
    for (i = 0; i < nStyles; i++)
        if (!strcmp(styles[i].name, name)) return &styles[i];
    return 0;
}

/* Like findStyle, for list styles. An empty or missing name gives 0, because
 * there are lists without a style name; the definitions of the outer list apply
 * then. */
OdtListStyle *findListStyle(const char *name)
{
    int i;
    if (!name || !name[0]) return 0;
    for (i = 0; i < nListStyles; i++)
        if (!strcmp(listStyles[i].name, name)) return &listStyles[i];
    return 0;
}

/* Apply a style (with its parents) to paragraph/character attributes. */
/* Apply a style with its parents to paragraph and character attributes. First the
 * parent style (recursively), then the style's own values, so the child wins.
 * Only properties that are set override (hasBold etc.). para may be 0 if only
 * character attributes are needed (spans, table cells). depth limits the
 * recursion to 6, so that a cycle of parents in a damaged document does not run
 * forever. */
void applyStyle(const char *name, OdtParaAttr *para, OdtCharAttr *ch, int depth)
{
    OdtStyle *st;
    if (!name || !name[0] || depth > 6) return;
    st = findStyle(name);
    if (!st) return;
    if (st->parent[0]) applyStyle(st->parent, para, ch, depth + 1);
    if (st->hasBold)   ch->bold = st->bold;
    if (st->hasItalic) ch->italic = st->italic;
    if (st->hasUnder)  ch->underline = st->under;
    if (st->sizeHalfPoints) ch->sizeHalfPoints = st->sizeHalfPoints;
    if (st->color.state != ODT_COLOR_NONE) ch->color = st->color;
    if (para && st->hasJust) para->justification = st->justification;
}

/* Column width of a style (with parents), 0 = unknown. */
/* Column width of a column style, with parents: absolute width in points as the
 * return value, or relative width (style:rel-column-width) in relOut if there is
 * no absolute one. 0/0 means unknown; computeTabStops then distributes the
 * columns evenly. The recursion is limited to 6 here as well. */
int styleColWidth(const char *name, long *relOut, int depth)
{
    OdtStyle *st;
    *relOut = 0;
    if (!name || !name[0] || depth > 6) return 0;
    st = findStyle(name);
    if (!st) return 0;
    if (st->colWidthPt) return st->colWidthPt;
    if (st->relColWidth) { *relOut = st->relColWidth; return 0; }
    return styleColWidth(st->parent, relOut, depth + 1);
}

/* Total width of a table from its style (style:width), with parents, 0 = unknown.
 * computeTabStops uses it as the target width, limited to the text width. */
int styleTableWidth(const char *name, int depth)
{
    OdtStyle *st;
    if (!name || !name[0] || depth > 6) return 0;
    st = findStyle(name);
    if (!st) return 0;
    if (st->tableWidthPt) return st->tableWidthPt;
    return styleTableWidth(st->parent, depth + 1);
}

/* Heading level from style name/parents (LibreOffice writes HTML h1 as text:p
 * with a heading style instead of text:h). 0 = none. */
/* Recognise the heading level by the style name: LibreOffice writes some headings
 * as text:p with a heading style instead of text:h with text:outline-level. Looks
 * for "Heading" or "berschrift" (German; the U umlaut is two bytes in UTF-8, so
 * search from the b on). The level is the last digit of the name (1..6),
 * otherwise 1. The parents are searched as well, because automatic styles are
 * based on named heading styles. This is a heuristic: a style called "Heading
 * note" would be taken for a heading. */
int styleHeadingLevel(const char *name, int depth)
{
    OdtStyle *st; const char *p; int lvl;
    if (!name || !name[0] || depth > 6) return 0;
    p = strstr(name, "Heading");
    if (!p) p = strstr(name, "berschrift");
    if (p) {
        char last = name[strlen(name) - 1];
        lvl = (last >= '1' && last <= '6') ? last - '0' : 1;
        return lvl;
    }
    st = findStyle(name);
    return st ? styleHeadingLevel(st->parent, depth + 1) : 0;
}

/* ---------- Scanner ---------- */
/* The complete state of a scan. scanXml has a single static instance and clears
 * it for each pass; the style tables are separate and global. */
struct Scanner {
/* pushback holds a byte that has been read but not processed yet (after an
 * invalid UTF-8 character); -2 means empty, because -1 already means "end of
 * file". para/baseChar are the attributes of the current paragraph, spanStack the
 * nested span formats (at most 8 deep; deeper spans are ignored and counted in
 * spanOverflow, so that their end tags do not reduce the depth, see handleTag).
 * inPara/paraHasText are used for blank lines, sawDocument tells whether there
 * was an ODF document at all. */
    int pushback;            /* -2 = empty */
    OdtParaAttr para;
    OdtCharAttr baseChar;    /* from the paragraph style */
    OdtCharAttr spanStack[8];
    int spanDepth;
    int spanOverflow;        /* ignored spans beyond the 8 levels */
    int inPara, paraHasText, sawDocument;
    int curStyle;            /* index in styles[], -1 = none */
    int curListStyle;        /* index in listStyles[], -1 = none */
/* Text buffer: characters are collected and reported as a run of uniform format.
 * Longer runs are reported in pieces. skipDepth counts nested areas whose content
 * does not belong to the text (annotations, change tracking, scripts, binary
 * image data, text frames, footnotes). frameDepth/frameW/frameH hold the
 * dimensions of nested draw:frame elements (4 levels), so that a draw:image
 * inside knows its display size. */
    char textBuf[256]; int textLen;
    /* skipping: annotations, change tracking, scripts, binary image data
     * (office:binary-data) */
    int skipDepth;
    /* images: draw:frame can be nested, remember the size per level */
    int frameDepth;
    int frameW[4], frameH[4];
/* List state: listDepth is the current nesting,
 * listStyleOf/listCounter/listStarted hold style, counter and whether it has
 * started for each level. pendingList/pendingLabel: a text:list-item announces
 * the next paragraph as a list item; the label is formatted at the list-item and
 * used at the start of the paragraph. lastListStyleOf/lastListCounter hold the
 * final state of closed lists, so that text:continue-numbering can continue a
 * later list with the same style. */
    /* lists: counter per level */
    int listDepth;
    OdtListStyle *listStyleOf[MAX_LIST_LEVELS];
    int listCounter[MAX_LIST_LEVELS];
    int listStarted[MAX_LIST_LEVELS];
    int pendingList;         /* next paragraph is a list item */
    char pendingLabel[16];
    /* continuation (text:continue-numbering): last state per level */
    OdtListStyle *lastListStyleOf[MAX_LIST_LEVELS];
    int lastListCounter[MAX_LIST_LEVELS];
/* Table state: only the outermost table (tableDepth 1) is represented as rows
 * with tab stops; nested tables are flattened into the cell. nCols and the column
 * widths come from the table:table-column elements before the rows, tableWidthPt
 * from the table style. inHeaderRows marks header rows (bold), inRow/rowHasText
 * the current row, cellIndex/cellParaCount the cell and its paragraphs,
 * inCoveredCell a cell covered by a merged cell (its content is suppressed, the
 * tab stays), cellRepeated repeated columns. */
    /* tables (only the outermost one is represented as rows) */
    int tableDepth;
    int inHeaderRows;
    int nCols;
    int colWidthPt[ODT_MAX_COLS];
    long colRelWidth[ODT_MAX_COLS];
    int tableWidthPt;
    int inRow, rowHasText, cellIndex, cellParaCount, inCoveredCell;
    int cellRepeated;
};

/* Next byte: first the one put back, otherwise from the byte source. -1 means end
 * of file. All reads of the scanner go through this function. */
int nextByte(Scanner *s)
{
    if (s->pushback != -2) { int c = s->pushback; s->pushback = -2; return c; }
    return OdtHostReadByte();
}
/* Put back a byte. One byte is enough, because only the handling of UTF-8 errors
 * has to return one. */
void ungetByte(Scanner *s, int c) { s->pushback = c; }

/* The current character attributes: the topmost span if one is open, otherwise
 * those of the paragraph. Returns a pointer into the scanner, so that handleTag
 * can also change them. */
OdtCharAttr *curChar(Scanner *s)
{
    return s->spanDepth > 0 ? &s->spanStack[s->spanDepth - 1] : &s->baseChar;
}

/* Report the collected text to the sink as a run. Called at each tag, so that a
 * run never crosses a change of format. Sets paraHasText (and rowHasText in
 * tables), so that it is known that there was content. An empty buffer reports
 * nothing. */
void flushText(Scanner *s)
{
    if (s->textLen > 0) {
        s->textBuf[s->textLen] = 0;
        OdtHostTextRun(s->textBuf, curChar(s));
        s->textLen = 0;
        s->paraHasText = 1;
        if (s->inRow) s->rowHasText = 1;
    }
}
/* Put a GEOS byte into the text buffer; 0 is left out. If the buffer is almost
 * full, it is reported before. The reserve of 2 leaves space for the null
 * terminator in flushText. */
void emitGeos(Scanner *s, unsigned char g)
{
    if (g == 0) return;
    if (s->textLen >= (int)sizeof(s->textBuf) - 2) flushText(s);
    s->textBuf[s->textLen++] = (char)g;
}

/* Read a UTF-8 character and output it as a GEOS byte; first is the first byte,
 * already read. The start byte tells how many bytes follow (110xxxxx = 1,
 * 1110xxxx = 2, 11110xxx = 3), each contributing 6 bits (10xxxxxx). Invalid bytes
 * become '?'; a byte that is not a continuation byte is put back so that it is
 * not lost. */
void emitUtf8(Scanner *s, int first)
{
    unsigned long cp; int extra, i, c;
    if (first < 0x80) { emitGeos(s, OdtUnicodeToGeos(first)); return; }
    if ((first & 0xE0) == 0xC0) { cp = first & 0x1F; extra = 1; }
    else if ((first & 0xF0) == 0xE0) { cp = first & 0x0F; extra = 2; }
    else if ((first & 0xF8) == 0xF0) { cp = first & 0x07; extra = 3; }
    else { emitGeos(s, '?'); return; }
    for (i = 0; i < extra; i++) {
        c = nextByte(s);
        if (c < 0 || (c & 0xC0) != 0x80) { emitGeos(s, '?'); if (c >= 0) ungetByte(s, c); return; }
        cp = (cp << 6) | (c & 0x3F);
    }
    emitGeos(s, OdtUnicodeToGeos(cp));
}

/* Read an XML entity after the '&' up to the ';': the five predefined names (amp,
 * lt, gt, quot, apos) and numeric references (&#228; decimal, &#xE4; hexadecimal)
 * are converted to characters, everything else becomes '?'. The name is limited
 * to 15 characters; an entity that is longer or not closed by ';' is cut off and
 * the rest is read as normal text. */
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
        emitGeos(s, OdtUnicodeToGeos(cp));
    } else emitGeos(s, '?');
}

/* Get attribute name="value" from the contents of a tag (name with prefix). The
 * value stays UTF-8 (for href and bullet-char). */
/* Get the value of an attribute from the contents of a tag, e.g.
 * text:style-name="P1". This is a text search, not an XML parser: the name has to
 * be at the start or preceded by a space (so that "style-name" does not match
 * "parent-style-name") and directly followed by =". Returns 1 = found, value in
 * out (truncated to outSize-1). Limitations: only double quotes, only spaces as
 * separators and no entities in the value. This is sufficient for the output of
 * LibreOffice/OpenOffice. */
int attrGet(const char *tag, const char *name, char *out, int outSize)
{
    int nl = strlen(name); const char *p = tag; int n = 0;
    while ((p = strstr(p, name)) != 0) {
        if ((p == tag || p[-1] == ' ') && p[nl] == '=' && p[nl + 1] == '"') {
            p += nl + 2;
            while (*p && *p != '"' && n < outSize - 1) out[n++] = *p++;
            out[n] = 0;
            return 1;
        }
        p += nl;
    }
    return 0;
}
/* Read an attribute as an integer, with a default if it is missing or has no
 * digits. Other characters are skipped, a leading minus makes the number
 * negative. Used for levels, repetitions, start values and numbers of spaces. */
int attrInt(const char *tag, const char *name, int dflt)
{
    char buf[16]; int v = 0, i, any = 0, neg = 0;
    if (!attrGet(tag, name, buf, sizeof(buf))) return dflt;
    for (i = 0; buf[i]; i++) {
        if (buf[i] == '-' && !any) neg = 1;
        else if (buf[i] >= '0' && buf[i] <= '9') { v = v * 10 + buf[i] - '0'; any = 1; }
    }
    return any ? (neg ? -v : v) : dflt;
}
/* Length "16pt"/"2.5cm"/"0.65in"/"12" -> half points. Also used for images and
 * columns (result / 2 = points). */
/* Convert an ODF length to half points: "12pt", "2.5cm", "0.65in", "16" (no unit
 * = points) and percent (of 12 pt, for relative font sizes). Calculated in
 * thousandths of the unit to avoid floating point: 1 cm = 28.35 pt, 1 inch = 72
 * pt. Not supported: negative values and other units such as px or pc (treated as
 * points). */
int parseSize(const char *v)
{
    long whole = 0, frac = 0, fdiv = 1; const char *p = v;
    while (*p >= '0' && *p <= '9') whole = whole * 10 + (*p++ - '0');
    if (*p == '.') { p++; while (*p >= '0' && *p <= '9') {
        if (fdiv < 1000) { frac = frac * 10 + (*p - '0'); fdiv *= 10; }
        p++; } }
    /* value in thousandths of the unit */
    whole = whole * 1000 + frac * 1000 / fdiv;
    if (!strcmp(p, "cm")) whole = whole * 2835 / 100;        /* 1cm=28.35pt */
    else if (!strcmp(p, "mm")) whole = whole * 2835 / 1000;
    else if (!strcmp(p, "in")) whole = whole * 72;
    else if (!strcmp(p, "%")) whole = whole * 12 / 100;      /* of 12pt */
    /* otherwise pt (or no unit) */
    return (int)(whole * 2 / 1000);
}
/* Read a colour value from fo:color: "#" and six hex digits RRGGBB. Anything else
 * leaves col unchanged. Two colours are treated as "automatic":
 * - Black: it is the default of GeoWrite, so no unnecessary character formats are
 *   created.
 * - (Almost) white: used on a dark background in the original, e.g. in table
 *   headers. The background is not imported, so the text would be invisible on
 *   white paper. */
void parseColor(const char *v, OdtColor *col)
{
    unsigned char rgb[3]; int i, d;
    if (*v++ != '#') return;
    rgb[0] = rgb[1] = rgb[2] = 0;
    for (i = 0; i < 6; i++) {
        char c = v[i];
        if (c >= '0' && c <= '9') d = c - '0';
        else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
        else return;
        rgb[i / 2] = (unsigned char)(rgb[i / 2] * 16 + d);
    }
    if (v[6]) return;
    col->red = rgb[0]; col->green = rgb[1]; col->blue = rgb[2];
    col->state = ODT_COLOR_RGB;
    if ((!rgb[0] && !rgb[1] && !rgb[2]) ||
        (rgb[0] > 240 && rgb[1] > 240 && rgb[2] > 240))
        col->state = ODT_COLOR_AUTO;
}
/* First UTF-8 character of an attribute value -> GEOS byte. */
/* First UTF-8 character of an attribute value as a GEOS byte, for the bullet
 * (text:bullet-char). Decodes UTF-8 like emitUtf8, but from a string. An empty
 * value gives 0. */
unsigned char utf8FirstToGeos(const char *v)
{
    unsigned long cp; int extra, i;
    unsigned char first = (unsigned char)v[0];
    if (!first) return 0;
    if (first < 0x80) return OdtUnicodeToGeos(first);
    if ((first & 0xE0) == 0xC0) { cp = first & 0x1F; extra = 1; }
    else if ((first & 0xF0) == 0xE0) { cp = first & 0x0F; extra = 2; }
    else if ((first & 0xF8) == 0xF0) { cp = first & 0x07; extra = 3; }
    else return '?';
    for (i = 0; i < extra; i++) {
        unsigned char c = (unsigned char)v[1 + i];
        if ((c & 0xC0) != 0x80) return '?';
        cp = (cp << 6) | (c & 0x3F);
    }
    return OdtUnicodeToGeos(cp);
}

/* Collect the properties of a style:style. */
/* Collect the properties of a style:style: the property elements inside the style
 * (paragraph, text, column, table) are evaluated and stored in the current table
 * entry (curStyle). Alignment: center/end/right/justify, anything else is left.
 * Bold: "bold" or weight 600-900. Italic: italic/oblique. Underlined: anything
 * except "none". Font size by parseSize. Each property sets its has flag, so that
 * applyStyle can tell "set" from "inherited". */
void styleProps(Scanner *s, const char *name, char *tag)
{
    OdtStyle *st; char val[64];
    if (s->curStyle < 0) return;
    st = &styles[s->curStyle];
    if (!strcmp(name, "style:paragraph-properties")) {
        if (attrGet(tag, "fo:text-align", val, sizeof(val))) {
            st->hasJust = 1;
            st->justification = !strcmp(val, "center") ? ODT_JUST_CENTER :
                (!strcmp(val, "end") || !strcmp(val, "right")) ? ODT_JUST_RIGHT :
                !strcmp(val, "justify") ? ODT_JUST_FULL : ODT_JUST_LEFT;
        }
    } else if (!strcmp(name, "style:text-properties")) {
        if (attrGet(tag, "fo:font-weight", val, sizeof(val))) {
            st->hasBold = 1;
            st->bold = !strcmp(val, "bold") ||
                (val[0] >= '6' && val[0] <= '9' && val[1] == '0' && val[2] == '0');
        }
        if (attrGet(tag, "fo:font-style", val, sizeof(val))) {
            st->hasItalic = 1;
            st->italic = !strcmp(val, "italic") || !strcmp(val, "oblique");
        }
        if (attrGet(tag, "style:text-underline-style", val, sizeof(val)) ||
            attrGet(tag, "style:text-underline-type", val, sizeof(val))) {
            st->hasUnder = 1;
            st->under = strcmp(val, "none") != 0;
        }
        if (attrGet(tag, "fo:font-size", val, sizeof(val)))
            st->sizeHalfPoints = parseSize(val);
/* Text colour: fo:color="#rrggbb". LibreOffice writes
 * style:use-window-font-color="true" for "automatic", sometimes together with
 * fo:color; "automatic" wins then. */
        if (attrGet(tag, "fo:color", val, sizeof(val)))
            parseColor(val, &st->color);
        if (attrGet(tag, "style:use-window-font-color", val, sizeof(val)) &&
            !strcmp(val, "true"))
            st->color.state = ODT_COLOR_AUTO;
    } else if (!strcmp(name, "style:table-column-properties")) {
        if (attrGet(tag, "style:column-width", val, sizeof(val)))
            st->colWidthPt = parseSize(val) / 2;
        if (attrGet(tag, "style:rel-column-width", val, sizeof(val))) {
            long rel = 0; int i;
            for (i = 0; val[i] >= '0' && val[i] <= '9'; i++)
                rel = rel * 10 + val[i] - '0';
            st->relColWidth = rel;
        }
    } else if (!strcmp(name, "style:table-properties")) {
        if (attrGet(tag, "style:width", val, sizeof(val)))
            st->tableWidthPt = parseSize(val) / 2;
    }
}

/* Collect one level of a text:list-style. */
/* Collect one level of a text:list-style: bullet or number level with text:level
 * (1-based, stored 0-based). The level is cleared before, so a later definition
 * of the same level replaces the earlier one completely. The number format is the
 * first character of style:num-format ('1', 'a', 'A', 'i', 'I'); start value,
 * bullet and prefix/suffix come from the attributes. */
void listLevelProps(Scanner *s, const char *name, char *tag)
{
    OdtListLevel *lv; char val[64]; int lvl;
    if (s->curListStyle < 0) return;
    if (strcmp(name, "text:list-level-style-bullet") &&
        strcmp(name, "text:list-level-style-number")) return;
    lvl = attrInt(tag, "text:level", 1) - 1;
    if (lvl < 0 || lvl >= MAX_LIST_LEVELS) return;
    lv = &listStyles[s->curListStyle].level[lvl];
    memset(lv, 0, sizeof(*lv));
    lv->seen = 1;
    lv->isNumber = !strcmp(name, "text:list-level-style-number");
    lv->numFormat = '1';
    if (attrGet(tag, "style:num-format", val, sizeof(val)) && val[0])
        lv->numFormat = val[0];
    lv->startValue = attrInt(tag, "text:start-value", 0);
    if (attrGet(tag, "text:bullet-char", val, sizeof(val)))
        lv->bullet = utf8FirstToGeos(val);
    if (attrGet(tag, "style:num-suffix", val, sizeof(val)))
        strncpy(lv->suffix, val, 3);
    if (attrGet(tag, "style:num-prefix", val, sizeof(val)))
        strncpy(lv->prefix, val, 3);
}

/* Format a number as letters (1=a) or roman numerals. */
/* Format a list number: letters (a/A) as in spreadsheets (1=a, 26=z, 27=aa),
 * roman (i/I) with the usual subtractive pairs (limited to 3999) or decimal by
 * default. Values below 1 are raised to 1 for letters/roman; decimal may be 0 or
 * negative. out is not checked for length, callers provide enough space (16
 * bytes). */
void formatNumber(char *out, int value, char fmt)
{
    if (fmt == 'a' || fmt == 'A') {
        int n = value, i = 0; char tmp[8];
        if (n < 1) n = 1;
        while (n > 0 && i < 7) { n--; tmp[i++] = (char)((fmt == 'a' ? 'a' : 'A') + n % 26); n /= 26; }
        { int j; for (j = 0; j < i; j++) out[j] = tmp[i - 1 - j]; out[i] = 0; }
    } else if (fmt == 'i' || fmt == 'I') {
        static const struct { int v; const char *s; } roman[] = {
            {1000,"M"},{900,"CM"},{500,"D"},{400,"CD"},{100,"C"},{90,"XC"},
            {50,"L"},{40,"XL"},{10,"X"},{9,"IX"},{5,"V"},{4,"IV"},{1,"I"}
        };
        int i, n = value; char *p = out;
        if (n < 1) n = 1;
        if (n > 3999) n = 3999;
        for (i = 0; i < 13; i++)
            while (n >= roman[i].v) {
                const char *r = roman[i].s;
                while (*r) *p++ = (fmt == 'i' && *r >= 'A' && *r <= 'Z')
                                   ? (char)(*r++ + 32) : *r++;
                n -= roman[i].v;
            }
        *p = 0;
    } else {
        char tmp[12]; int i = 0, n = value;
        if (n == 0) { out[0] = '0'; out[1] = 0; return; }
        if (n < 0) { *out++ = '-'; n = -n; }
        while (n > 0 && i < 11) { tmp[i++] = (char)('0' + n % 10); n /= 10; }
        { int j; for (j = 0; j < i; j++) out[j] = tmp[i - 1 - j]; out[i] = 0; }
    }
}

/* Build the label of the next list item (pendingLabel). Level = current list
 * depth - 1. */
/* Build the label of the next list item in pendingLabel. Uses the definition of
 * the level, or the next defined lower one, because not every list style defines
 * all levels. Numbering: prefix + formatted number + suffix (default "."), then a
 * space. Bullet: the character from the style, otherwise the GEOS bullet 0xA5; a
 * '?' from the character conversion is replaced by 0xA5 as well. */
void formatListLabel(Scanner *s)
{
    int lvl = s->listDepth > 0 ? s->listDepth - 1 : 0;
    OdtListStyle *ls = lvl < MAX_LIST_LEVELS ? s->listStyleOf[lvl] : 0;
    OdtListLevel *def = 0;
    char num[16];
    if (ls) {
        int i;
        /* find the level definition, or the next lower one */
        for (i = lvl; i >= 0; i--)
            if (ls->level[i].seen) { def = &ls->level[i]; break; }
    }
    if (def && def->isNumber) {
        formatNumber(num, s->listCounter[lvl], def->numFormat);
        strncpy(s->pendingLabel, def->prefix, 3);
        s->pendingLabel[3] = 0;
        strncat(s->pendingLabel, num, 10);
        if (def->suffix[0]) strncat(s->pendingLabel, def->suffix, 3);
        else strcat(s->pendingLabel, ".");
        strcat(s->pendingLabel, " ");
    } else {
        unsigned char b = (def && def->bullet) ? def->bullet : 0xA5; /* bullet */
        if (b == '?' ) b = 0xA5;
        s->pendingLabel[0] = (char)b;
        s->pendingLabel[1] = ' ';
        s->pendingLabel[2] = 0;
    }
}

/* Enter the tab stops of the current table into para: cumulative column widths,
 * scaled to the text width if necessary. */
/* Calculate the tab stops of a table row from the column widths: a row is one
 * paragraph with a tab between cells, so the k-th tab stop is at the sum of the
 * first k column widths. The target width is that of the table style, at most the
 * text width 468 pt. Cases: only relative widths -> distribute proportionally; no
 * widths -> evenly; some widths missing -> distribute the rest evenly (at least
 * 36 pt per missing column); sum too wide -> scale down. Then accumulate with at
 * least 24 pt per column and at least 8 pt between tab stops, so that no two
 * coincide. The values 36/24/8 are empirical. The result is in para, the sink
 * converts points to GEOS units. */
void computeTabStops(Scanner *s, OdtParaAttr *para)
{
    int widths[ODT_MAX_COLS];
    long sum = 0, relSum = 0;
    int i, n = s->nCols, pos = 0, target;
    para->nTabStops = 0;
    if (n < 2) return;
    if (n > ODT_MAX_COLS) n = ODT_MAX_COLS;
    for (i = 0; i < n; i++) {
        widths[i] = s->colWidthPt[i];
        sum += widths[i];
        relSum += s->colRelWidth[i];
    }
    target = s->tableWidthPt > 0 ? s->tableWidthPt : ODT_TEXT_WIDTH_PT;
    if (target > ODT_TEXT_WIDTH_PT) target = ODT_TEXT_WIDTH_PT;
    if (sum == 0 && relSum > 0) {
        for (i = 0; i < n; i++)
            widths[i] = (int)((long)target * s->colRelWidth[i] / relSum);
        sum = target;
    } else if (sum == 0) {
        for (i = 0; i < n; i++) widths[i] = target / n;
        sum = target;
    } else {
        /* distribute missing widths evenly over the rest */
        int missing = 0; long rest;
        for (i = 0; i < n; i++) if (!widths[i]) missing++;
        if (missing) {
            rest = target - sum;
            if (rest < missing * 36) rest = missing * 36;
            for (i = 0; i < n; i++)
                if (!widths[i]) widths[i] = (int)(rest / missing);
            sum = 0;
            for (i = 0; i < n; i++) sum += widths[i];
        }
        if (sum > ODT_TEXT_WIDTH_PT) {   /* too wide: scale down proportionally */
            for (i = 0; i < n; i++)
                widths[i] = (int)((long)widths[i] * ODT_TEXT_WIDTH_PT / sum);
        }
    }
    for (i = 0; i < n - 1; i++) {
        pos += widths[i] > 24 ? widths[i] : 24;
        if (i > 0 && pos <= para->tabStops[i - 1] + 8)
            pos = para->tabStops[i - 1] + 8;
        para->tabStops[i] = pos;
        para->nTabStops++;
    }
}

/* Start of a paragraph (text:p or text:h). In a table row the paragraph is only
 * the content of a cell, not a new GeoWrite paragraph; otherwise a paragraph with
 * its attributes is reported to the sink. heading tells whether it was a text:h;
 * the level comes from text:outline-level (limited to 1..6). The style
 * (text:style-name) supplies formatting and alignment by applyStyle and possibly
 * the heading level by styleHeadingLevel. A pending list item (pendingList) is
 * used with its level and label. */
void beginPara(Scanner *s, char *tag, int heading)
{
    char val[64];
    /* paragraph in a table cell: not a new paragraph, only character attributes;
     * further paragraphs of the cell are joined with " / " */
/* Cell: only set the character attributes (the paragraph attributes of the row
 * stay), header rows are bold. Further paragraphs of the same cell are joined
 * with " / ", because a cell cannot be a paragraph of its own in GeoWrite. A list
 * item in the cell writes its label as text. Nothing is output in covered cells
 * (inCoveredCell). */
    if (s->inRow) {
        memset(&s->baseChar, 0, sizeof(s->baseChar));
        s->spanDepth = 0; s->spanOverflow = 0;
        if (attrGet(tag, "text:style-name", val, sizeof(val)))
            applyStyle(val, 0, &s->baseChar, 0);
        if (s->inHeaderRows) s->baseChar.bold = 1;
        if (s->cellParaCount > 0 && !s->inCoveredCell) {
            emitGeos(s, ' '); emitGeos(s, '/'); emitGeos(s, ' ');
            flushText(s);
        }
        if (s->pendingList && !s->inCoveredCell) {
            int i;
            for (i = 0; s->pendingLabel[i]; i++)
                emitGeos(s, (unsigned char)s->pendingLabel[i]);
            flushText(s);
            s->pendingList = 0;
        }
        s->cellParaCount++;
        s->inPara = 1; s->paraHasText = 0;
        return;
    }
/* Normal case: reset the attributes, listLevel -1 for "no list", apply heading
 * level and style, use the list item and report the paragraph to the sink, which
 * only writes it at the first content. */
    memset(&s->para, 0, sizeof(s->para));
    memset(&s->baseChar, 0, sizeof(s->baseChar));
    s->spanDepth = 0; s->spanOverflow = 0;
    s->para.listLevel = -1;
    if (heading) {
        int lvl = attrInt(tag, "text:outline-level", 1);
        s->para.headingLevel = lvl < 1 ? 1 : lvl > 6 ? 6 : lvl;
    }
    if (attrGet(tag, "text:style-name", val, sizeof(val))) {
        applyStyle(val, &s->para, &s->baseChar, 0);
        s->para.color = s->baseChar.color;
        if (!s->para.headingLevel)
            s->para.headingLevel = styleHeadingLevel(val, 0);
    }
    if (s->pendingList) {
        s->para.listLevel = s->listDepth > 0 ? s->listDepth - 1 : 0;
        strncpy(s->para.listLabel, s->pendingLabel, 15);
        s->pendingList = 0;
    }
    s->inPara = 1; s->paraHasText = 0;
    OdtHostParaBegin(&s->para);
}

/* End of a paragraph: report the text, then the end. An empty paragraph gets a
 * space as its content, so that the blank line is kept in GeoWrite. In a table
 * row only the paragraph of the cell ends, the row goes on. */
void endPara(Scanner *s)
{
    flushText(s);
    if (s->inRow) { s->inPara = 0; s->spanDepth = 0; s->spanOverflow = 0; return; }
    if (s->inPara) {
        if (!s->paraHasText) {           /* keep the blank line */
            emitGeos(s, ' '); flushText(s);
        }
        OdtHostParaEnd();
    }
    s->inPara = 0; s->spanDepth = 0; s->spanOverflow = 0;
}

/* Start a table row: a paragraph with tab stops. */
/* Start a table row: a paragraph with tab stops from the column widths, marked as
 * a table row, with the header flag. cellIndex starts at -1, so that the first
 * cell does not get a leading tab. The paragraph is reported to the sink at once
 * and written at its first content. */
void beginRow(Scanner *s)
{
    memset(&s->para, 0, sizeof(s->para));
    memset(&s->baseChar, 0, sizeof(s->baseChar));
    s->spanDepth = 0; s->spanOverflow = 0;
    s->para.listLevel = -1;
    s->para.inTableCell = 1;
    s->para.tableHeader = s->inHeaderRows;
    computeTabStops(s, &s->para);
    s->inRow = 1; s->rowHasText = 0; s->cellIndex = -1;
    s->inPara = 0;
    OdtHostParaBegin(&s->para);
}

/* End a row: report the text, keep an empty row by a space (like empty
 * paragraphs), report the end of the paragraph. */
void endRow(Scanner *s)
{
    flushText(s);
    if (!s->rowHasText) { emitGeos(s, ' '); flushText(s); }
    OdtHostParaEnd();
    s->inRow = 0; s->inPara = 0; s->spanDepth = 0; s->spanOverflow = 0;
}

/* Resolve percent encoding in href (Pictures/Bild%201.png). */
/* Resolve percent encoding in the image path: Pictures/Bild%201.png becomes
 * Pictures/Bild 1.png, the real name of the ZIP entry. Invalid sequences stay
 * unchanged. Written to the same buffer, because the result is never longer than
 * the input. */
void decodeHref(char *href)
{
    char *r = href, *w = href;
    while (*r) {
        if (r[0] == '%' && r[1] && r[2]) {
            int hi = r[1] >= '0' && r[1] <= '9' ? r[1] - '0' :
                     r[1] >= 'a' && r[1] <= 'f' ? r[1] - 'a' + 10 :
                     r[1] >= 'A' && r[1] <= 'F' ? r[1] - 'A' + 10 : -1;
            int lo = r[2] >= '0' && r[2] <= '9' ? r[2] - '0' :
                     r[2] >= 'a' && r[2] <= 'f' ? r[2] - 'a' + 10 :
                     r[2] >= 'A' && r[2] <= 'F' ? r[2] - 'A' + 10 : -1;
            if (hi >= 0 && lo >= 0) { *w++ = (char)(hi * 16 + lo); r += 3; continue; }
        }
        *w++ = *r++;
    }
    *w = 0;
}

/* Elements whose content does not belong to the text: annotations, change
 * tracking, scripts, embedded binary image data (office:binary-data; the images
 * come from Pictures/), embedded objects, text frames and footnotes. Their
 * content is skipped completely by skipDepth; images inside do not count either,
 * in pre-scan and main pass alike, so that the order of the images is right. */
int isSkipTag(const char *name)
{
    return !strcmp(name, "office:annotation") ||
           !strcmp(name, "text:tracked-changes") ||
           !strcmp(name, "office:scripts") ||
           !strcmp(name, "office:binary-data") ||
           !strcmp(name, "draw:object") ||
           !strcmp(name, "draw:text-box") ||
           !strcmp(name, "text:note");
}

/* Evaluate a tag, the heart of the scanner. tag is the text between '<' and '>'
 * (end tags start with '/'), mode the scan mode. First the element name is
 * extracted (up to the first space or '/'), then mode and name decide what
 * happens. The order of the checks matters: styles first (they also occur in
 * content.xml), then areas to skip, images, tables, lists, paragraphs/spans.
 * Unknown tags are ignored, but their text is read if it is inside a paragraph. */
void handleTag(Scanner *s, char *tag, int mode)
{
    int endTag = (tag[0] == '/');
    char *name = tag + (endTag ? 1 : 0);
    char nameBuf[48]; int ni = 0;
    char val[128];
    while (name[ni] && name[ni] != ' ' && name[ni] != '/' && ni < 47) {
        nameBuf[ni] = name[ni]; ni++;
    }
    nameBuf[ni] = 0; name = nameBuf;

/* Document root seen: criterion for the success of the main pass. office:document
 * is the flat variant (a single XML file instead of a ZIP), which is accepted as
 * well. */
    if (!endTag && (!strcmp(name, "office:document-content") ||
                    !strcmp(name, "office:document")))
        s->sawDocument = 1;

/* Collect styles in every mode except the pre-scan for images. style:style opens
 * a table entry: a known name is cleared and filled again, because content.xml
 * may contain automatic styles with the same name as in styles.xml, and the later
 * definition shall win. If the table is full, curStyle stays -1 and the style is
 * ignored. text:list-style works the same for list styles. While a style is open,
 * all tags go to styleProps/listLevelProps only; the end tag closes it. In
 * MODE_STYLES this is all: styles.xml contains no document text. */
    /* --- Styles (styles.xml and automatic styles in content.xml) --- */
    if (mode != MODE_IMAGES) {
        if (!strcmp(name, "style:style")) {
            if (!endTag) {
                s->curStyle = -1;
                if (attrGet(tag, "style:name", val, sizeof(val)) && val[0]) {
                    OdtStyle *old = findStyle(val);
                    if (old) { memset(old, 0, sizeof(*old)); strncpy(old->name, val, 39); s->curStyle = (int)(old - styles); }
                    else if (nStyles < MAX_STYLES) {
                        memset(&styles[nStyles], 0, sizeof(OdtStyle));
                        strncpy(styles[nStyles].name, val, 39);
                        s->curStyle = nStyles++;
                    }
                    if (s->curStyle >= 0 &&
                        attrGet(tag, "style:parent-style-name", val, sizeof(val)))
                        strncpy(styles[s->curStyle].parent, val, 39);
                }
            } else s->curStyle = -1;
            return;
        }
        if (!strcmp(name, "text:list-style")) {
            if (!endTag) {
                s->curListStyle = -1;
                if (attrGet(tag, "style:name", val, sizeof(val)) && val[0]) {
                    OdtListStyle *old = findListStyle(val);
                    if (old) { memset(old, 0, sizeof(*old)); strncpy(old->name, val, 39); s->curListStyle = (int)(old - listStyles); }
                    else if (nListStyles < MAX_LIST_STYLES) {
                        memset(&listStyles[nListStyles], 0, sizeof(OdtListStyle));
                        strncpy(listStyles[nListStyles].name, val, 39);
                        s->curListStyle = nListStyles++;
                    }
                }
            } else s->curListStyle = -1;
            return;
        }
        if (s->curListStyle >= 0) {
            if (!endTag) listLevelProps(s, name, tag);
            return;
        }
        if (s->curStyle >= 0) {
            if (!endTag) styleProps(s, name, tag);
            return;
        }
    }
    if (mode == MODE_STYLES) return;

/* Count areas to skip: each opening skip tag increments skipDepth, each closing
 * one decrements it; while it is above 0, every tag is ignored. Names are not
 * compared, as valid ODF is well-formed. scanXml reports empty elements as start
 * plus end, so they cancel out. */
    /* --- Skipped areas --- */
    if (isSkipTag(name)) {
        if (!endTag) s->skipDepth++;
        else if (s->skipDepth) s->skipDepth--;
        return;
    }
    if (s->skipDepth > 0) return;

/* Images: draw:frame has the display dimensions (svg:width/height), the
 * draw:image inside the ZIP path (xlink:href). Frames can be nested, the
 * dimensions are kept per level (up to 4 deep, beyond that the top level is
 * reused). A draw:image without an internal path (external URL with ://, data:
 * URI or only binary data) is not reported, in pre-scan and main pass alike, so
 * that the order is right. The pre-scan passes the reference to OdtHostImageRef,
 * the main pass the event to OdtHostImage; paraHasText/rowHasText prevent a space
 * after the image. Other contents of frames (captions, text frames) are ignored.
 * In MODE_IMAGES nothing else follows. */
    /* --- Images --- */
    if (!strcmp(name, "draw:frame")) {
        if (!endTag) {
            int d = s->frameDepth < 4 ? s->frameDepth : 3;
            s->frameW[d] = s->frameH[d] = 0;
            if (attrGet(tag, "svg:width", val, sizeof(val)))
                s->frameW[d] = parseSize(val) / 2;
            if (attrGet(tag, "svg:height", val, sizeof(val)))
                s->frameH[d] = parseSize(val) / 2;
            s->frameDepth++;
        } else if (s->frameDepth) s->frameDepth--;
        return;
    }
    if (!endTag && !strcmp(name, "draw:image")) {
        int w = 0, h = 0;
        if (s->frameDepth > 0) {
            int d = s->frameDepth < 4 ? s->frameDepth - 1 : 3;
            w = s->frameW[d]; h = s->frameH[d];
        }
        if (attrGet(tag, "svg:width", val, sizeof(val))) w = parseSize(val) / 2;
        if (attrGet(tag, "svg:height", val, sizeof(val))) h = parseSize(val) / 2;
        if (attrGet(tag, "xlink:href", val, sizeof(val)) && val[0] &&
            !strstr(val, "://") && strncmp(val, "data:", 5)) {
            decodeHref(val);
            if (mode == MODE_IMAGES) OdtHostImageRef(val, w, h);
            else {
                OdtHostImage(w, h);
                s->paraHasText = 1;   /* no space after the image */
                if (s->inRow) s->rowHasText = 1;
            }
        }
        return;
    }
    if (s->frameDepth > 0) return;   /* other contents of frames */
    if (mode == MODE_IMAGES) return;

/* Tables: only the outermost table is represented. table:table resets column
 * counter and table width; the table:table-column elements before the rows supply
 * number and widths of the columns (with repetitions, limited to ODT_MAX_COLS).
 * table:table-header-rows marks header rows, table:table-row starts/ends a row as
 * a paragraph. Before each cell except the first there is a tab, which moves the
 * text to the next tab stop; repeated columns create the missing tabs at the end
 * of the cell. Covered cells (merged cells) only give their tab, no content.
 * Nested tables (tableDepth > 1) pass all these checks, and their paragraphs end
 * up flat in the outer cell. */
    /* --- Tables --- */
    if (!strcmp(name, "table:table")) {
        if (!endTag) {
            s->tableDepth++;
            if (s->tableDepth == 1) {
                s->nCols = 0; s->inHeaderRows = 0; s->tableWidthPt = 0;
                if (attrGet(tag, "table:style-name", val, sizeof(val)))
                    s->tableWidthPt = styleTableWidth(val, 0);
            }
        } else {
            if (s->tableDepth == 1 && s->inRow) endRow(s);
            if (s->tableDepth) s->tableDepth--;
        }
        return;
    }
    if (s->tableDepth == 1 && !strcmp(name, "table:table-column")) {
        if (!endTag && !s->inRow) {
            int rep = attrInt(tag, "table:number-columns-repeated", 1);
            int w = 0; long rel = 0; int i;
            if (attrGet(tag, "table:style-name", val, sizeof(val)))
                w = styleColWidth(val, &rel, 0);
            if (rep < 1) rep = 1;
            for (i = 0; i < rep && s->nCols < ODT_MAX_COLS; i++) {
                s->colWidthPt[s->nCols] = w;
                s->colRelWidth[s->nCols] = rel;
                s->nCols++;
            }
        }
        return;
    }
    if (s->tableDepth == 1 && !strcmp(name, "table:table-header-rows")) {
        s->inHeaderRows = !endTag;
        return;
    }
    if (s->tableDepth == 1 && !strcmp(name, "table:table-row")) {
        if (!endTag) { if (s->inRow) endRow(s); beginRow(s); }
        else if (s->inRow) endRow(s);
        return;
    }
    if (s->tableDepth == 1 && s->inRow &&
        (!strcmp(name, "table:table-cell") ||
         !strcmp(name, "table:covered-table-cell"))) {
        if (!endTag) {
            s->cellIndex++;
            s->cellParaCount = 0;
            s->inCoveredCell = !strcmp(name, "table:covered-table-cell");
            s->cellRepeated = attrInt(tag, "table:number-columns-repeated", 1);
            if (s->cellRepeated < 1) s->cellRepeated = 1;
            if (s->cellIndex > 0) { emitGeos(s, '\t'); flushText(s); }
        } else {
            int i;
            flushText(s);
            for (i = 1; i < s->cellRepeated; i++) {
                s->cellIndex++;
                emitGeos(s, '\t'); flushText(s);
            }
            s->cellRepeated = 1;
            s->inCoveredCell = 0;
        }
        return;
    }

/* Lists: text:list opens a level with its list style (without one that of the
 * outer list applies). text:continue-numbering continues the counter from the
 * final state of the last list of the same style on this level, which is
 * remembered when a list is closed. text:list-item counts: an explicit start
 * value wins, then the start value of the style for the first item, otherwise
 * count up; deeper levels are reset, so that sublists start again. Then the label
 * is formatted and the next paragraph announced as a list item. text:list-header
 * is an item without a label and withdraws this. Lists deeper than
 * MAX_LIST_LEVELS are not opened; their items go on counting on the deepest
 * level. */
    /* --- Lists --- */
    if (!strcmp(name, "text:list")) {
        if (!endTag) {
            if (s->listDepth < MAX_LIST_LEVELS) {
                int d = s->listDepth;
                OdtListStyle *ls = 0;
                if (attrGet(tag, "text:style-name", val, sizeof(val)))
                    ls = findListStyle(val);
                if (!ls && d > 0) ls = s->listStyleOf[d - 1];
                s->listStyleOf[d] = ls;
                s->listCounter[d] = 0;
                s->listStarted[d] = 0;
                if (attrGet(tag, "text:continue-numbering", val, sizeof(val)) &&
                    !strcmp(val, "true") && s->lastListStyleOf[d] == ls && ls) {
                    s->listCounter[d] = s->lastListCounter[d];
                    s->listStarted[d] = s->listCounter[d] != 0;
                }
                s->listDepth++;
            }
        } else if (s->listDepth > 0) {
            s->listDepth--;
            s->lastListStyleOf[s->listDepth] = s->listStyleOf[s->listDepth];
            s->lastListCounter[s->listDepth] = s->listCounter[s->listDepth];
        }
        return;
    }
    if (!endTag && !strcmp(name, "text:list-item")) {
        int lvl = s->listDepth > 0 ? s->listDepth - 1 : 0;
        int startVal = attrInt(tag, "text:start-value", 0);
        if (startVal) {
            s->listCounter[lvl] = startVal;
            s->listStarted[lvl] = 1;
        } else if (!s->listStarted[lvl]) {
            OdtListStyle *ls = s->listStyleOf[lvl];
            int sv = (ls && ls->level[lvl].seen) ? ls->level[lvl].startValue : 0;
            s->listCounter[lvl] = sv ? sv : 1;
            s->listStarted[lvl] = 1;
        } else s->listCounter[lvl]++;
        { int i; for (i = lvl + 1; i < MAX_LIST_LEVELS; i++) {
              s->listStarted[i] = 0; s->listCounter[i] = 0; } }
        s->pendingList = 1;
        formatListLabel(s);
        return;
    }
    if (!endTag && !strcmp(name, "text:list-header")) {
        s->pendingList = 0;
        return;
    }

/* Paragraphs and spans: text:p/text:h start and end paragraphs. text:span and
 * text:a (link; only its formatting counts, the target is not imported) push a
 * copy of the current character attributes and apply their style to it; the end
 * tag pops it. The text is reported before, so that no run crosses the change of
 * format. If the stack is full (8), the span is ignored but counted in
 * spanOverflow: its end tag then only decrements this counter and not the depth,
 * otherwise the format of the outer spans would end too early. text:tab,
 * text:line-break and text:s (spaces, number in text:c, limited to 64) create the
 * characters, but only inside a paragraph and not in covered cells. A line break
 * becomes '\r', i.e. the end of a paragraph: GeoWrite has no line break within a
 * paragraph and would not display '\n'. In tables this would tear the row apart,
 * so it becomes a space there. */
    /* --- Paragraphs and spans --- */
    if (!endTag && !strcmp(name, "text:p")) beginPara(s, tag, 0);
    else if (!endTag && !strcmp(name, "text:h")) beginPara(s, tag, 1);
    else if (endTag && (!strcmp(name, "text:p") || !strcmp(name, "text:h")))
        endPara(s);
    else if (!strcmp(name, "text:span") || !strcmp(name, "text:a")) {
        flushText(s);
        if (!endTag) {
            if (s->spanDepth < 8) {
                s->spanStack[s->spanDepth] = *curChar(s);
                s->spanDepth++;
                if (attrGet(tag, "text:style-name", val, sizeof(val)))
                    applyStyle(val, 0, curChar(s), 0);
                if (s->inRow && s->inHeaderRows) curChar(s)->bold = 1;
            } else s->spanOverflow++;   /* ignored, but counted */
        } else if (s->spanOverflow > 0) s->spanOverflow--;
        else if (s->spanDepth > 0) s->spanDepth--;
    }
    else if (!endTag && s->inPara && !s->inCoveredCell && !strcmp(name, "text:tab"))
        emitGeos(s, '\t');
    else if (!endTag && s->inPara && !s->inCoveredCell && !strcmp(name, "text:line-break"))
        emitGeos(s, s->inRow ? ' ' : '\r');
    else if (!endTag && s->inPara && !s->inCoveredCell && !strcmp(name, "text:s")) {
        int n = attrInt(tag, "text:c", 1), i;
        if (n > 64) n = 64;
        for (i = 0; i < n; i++) emitGeos(s, ' ');
    }
    /* anything else: ignore */
}

/* The scan loop for all three modes: read byte by byte, recognise tags and pass
 * them to handleTag, output text characters in the main pass. Returns 0 in the
 * main pass if an ODF document was seen, otherwise 1; the other passes always
 * return 0. The scanner state is a static structure (stack too small) and is
 * cleared for each pass; the style tables are kept on purpose. */
int scanXml(int mode)
{
    static Scanner s; int c; /* static: the GEOS stack is small */
    memset(&s, 0, sizeof(s));
    s.pushback = -2;
    s.para.listLevel = -1;
    s.curStyle = -1;
    s.curListStyle = -1;

/* Main loop up to the end of the file. '<' starts a tag, which is collected up to
 * the '>'; quotes are tracked so that a '>' in an attribute value does not end
 * the tag. The tag buffer holds 1023 characters; longer tags are truncated.
 * Processing instructions (<?...?>) and declarations/comments (<!...>) are
 * skipped; a comment with a '>' inside would end early, but does not occur in ODF
 * files from LibreOffice. */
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
/* Empty element (<text:tab/>): pass it to handleTag as start and end tag, so that
 * all counters (skip depth, frames, spans) stay balanced. In the main pass the
 * text is reported before each tag, so that runs do not cross tags. */
            if (n > 0 && tag[n - 1] == '/') {
                /* empty element: report start and end tag */
                tag[n - 1] = 0;
                if (mode == MODE_DOCUMENT) flushText(&s);
                handleTag(&s, tag, mode);
                { static char endTag[1030]; endTag[0] = '/';
                  strncpy(endTag + 1, tag, sizeof(endTag) - 2);
                  endTag[sizeof(endTag) - 1] = 0;
                  handleTag(&s, endTag, mode); }
            } else {
                if (mode == MODE_DOCUMENT) flushText(&s);
                handleTag(&s, tag, mode);
            }
/* Text characters only in the main pass, inside a paragraph, outside of skipped
 * areas, styles, frames and covered cells. '&' starts an entity, line ends in the
 * XML source are only formatting and are discarded, everything else is a UTF-8
 * character. Text outside of paragraphs (white space between elements) is
 * ignored. */
        } else if (mode == MODE_DOCUMENT && s.inPara && !s.skipDepth &&
                   s.curStyle < 0 && s.curListStyle < 0 &&
                   s.frameDepth == 0 && !s.inCoveredCell) {
            if (c == '&') emitEntity(&s);
            else if (c == '\r' || c == '\n') { /* XML white space in the paragraph */ }
            else emitUtf8(&s, c);
        }
    }
/* At the end of the file finish what is open: end an unfinished table row
 * properly, otherwise report the remaining text. A paragraph that was not closed
 * does not get a ParaEnd; its text has already been written then. */
    if (mode == MODE_DOCUMENT) {
        if (s.inRow) endRow(&s);
        else flushText(&s);
    }
    return mode == MODE_DOCUMENT ? (s.sawDocument ? 0 : 1) : 0;
}

/* The three public passes in odtscan.h as thin wrappers around scanXml. The
 * caller has to open the right ZIP entry before: styles.xml for OdtScanStyles,
 * content.xml for the other two. See odtscan.h for the order. */
int OdtScanStyles(void) { return scanXml(MODE_STYLES); }
int OdtScanImages(void) { return scanXml(MODE_IMAGES); }
int OdtScanDocument(void) { return scanXml(MODE_DOCUMENT); }
