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

/* DOCX import for GeoWrite (FreeGEOS) - scanner core. Portable C (can also be
 * tested on the host), no GEOS dependencies.
 *
 * Sequence in the host (imptproc.goc):
 *   1. open word/_rels/document.xml.rels, DocxScanRels()
 *      -> DocxHostRel(id, target) for each relationship
 *   2. open word/styles.xml (if present), DocxScanStyles() (text colours of
 *      the styles); open word/numbering.xml (if present),
 *      DocxScanNumbering()
 *   3. open word/document.xml, DocxScanDocument(1) (pre-scan: only collect
 *      DocxHostImage events, because MiniZip cannot switch to word/media/..
 *      while reading)
 *   4. extract/decode the images (host)
 *   5. open word/document.xml again, DocxScanDocument(0) (text + image
 *      events in the same order) */
/* Overview:
 * - docxscan.h is the interface between the portable scanner core (docxscan.c)
 *   and its host, which is imptproc.goc in GEOS.
 * - The scanner does not read files itself and does not know GEOS. It fetches the
 *   bytes of the open ZIP entry through DocxHostReadByte() and reports what it
 *   finds through the DocxHost... callbacks (start of paragraph, text run, end of
 *   paragraph, image, relationship).
 * - All structures are deliberately simple int fields: the scanner has to compile
 *   in the GOC environment as well, and the host only reads the values. */
#ifndef DOCXSCAN_H
#define DOCXSCAN_H

/* The following constants are the common language of scanner and host. The
 * scanner translates the XML values (e.g. w:jc w:val="center") into these
 * numbers, the host translates them into GEOS attributes. DOCX_JUST_FULL is
 * justified text (Word: "both"). DOCX_LIST_... tells whether a paragraph is a
 * list item and whether it has a bullet or a number. DOCX_FMT_... is the number
 * format from numbering.xml (w:numFmt): decimal, letters or roman numerals in
 * lower/upper case; NONE means "level without a visible label". */
/* alignment */
#define DOCX_JUST_LEFT    0
#define DOCX_JUST_CENTER  1
#define DOCX_JUST_RIGHT   2
#define DOCX_JUST_FULL    3

/* list type */
#define DOCX_LIST_NONE    0
#define DOCX_LIST_BULLET  1
#define DOCX_LIST_NUMBER  2

/* number format (from numbering.xml w:numFmt) */
#define DOCX_FMT_UNKNOWN      0
#define DOCX_FMT_BULLET       1
#define DOCX_FMT_DECIMAL      2
#define DOCX_FMT_LOWER_LETTER 3
#define DOCX_FMT_UPPER_LETTER 4
#define DOCX_FMT_LOWER_ROMAN  5
#define DOCX_FMT_UPPER_ROMAN  6
#define DOCX_FMT_NONE         7

#define DOCX_MAX_TABS     12   /* tab stops per table row */

/* State of a text colour (DocxColor.state):
 * NONE  = not specified, the colour of the style applies
 * AUTO  = explicitly "automatic": black, even if the style has a colour
 * RGB   = the colour is in red/green/blue (0..255 each) */
#define DOCX_COLOR_NONE   0
#define DOCX_COLOR_AUTO   1
#define DOCX_COLOR_RGB    2

typedef struct {
    unsigned char state;         /* DOCX_COLOR_* */
    unsigned char red, green, blue;
} DocxColor;

typedef struct {
/* DocxCharAttr: character format of a text run (w:r in Word).
 * bold/italic/underline are 0/1 switches from w:b, w:i, w:u. sizeHalfPoints is
 * the font size in half points as in w:sz (24 = 12 pt); 0 means "not specified,
 * the host uses its default". color is the text colour from w:color, the
 * character style (w:rStyle) or the paragraph style (w:pStyle). The font is
 * deliberately not imported, GeoWrite gets a uniform font (see DocxHostTextRun in
 * imptproc.goc). */
    int bold, italic, underline;
    int sizeHalfPoints;      /* 0 = default */
    DocxColor color;         /* text colour */
} DocxCharAttr;

typedef struct {
/* DocxParaAttr: paragraph format which the scanner reports to the host by
 * DocxHostParaBegin(). Note: the structure is reported several times while the
 * properties are completed during reading of w:pPr (alignment, heading, list);
 * the last report before the first content is valid.
 * - headingLevel: 0 = body text, 1..6 = heading (from the paragraph style). The
 *   host turns it into a larger bold font; no GeoWrite style is created.
 * - listLevel/listKind/listFmt/listNumber: list level, and the format and number
 *   of this item as found by finalizeListPara() (docxscan.c) in numbering.xml.
 * - inTableCell/isTableRow: the paragraph is a table row; it contains the cells
 *   as tab-separated text.
 * - forceBold: header row of a table, the whole paragraph is bold.
 * - tabCount/tabPos: tab stops of the table columns in points from the start of
 *   the line, calculated from w:tblGrid or the cell widths of the first row
 *   (ensureRowPara in docxscan.c). At most DOCX_MAX_TABS columns get a tab stop. */
    int justification;       /* DOCX_JUST_* */
    int headingLevel;        /* 0 = normal, 1..6 */
    int listLevel;           /* -1 = no list, otherwise 0..8 */
    int listKind;            /* DOCX_LIST_* */
    int listFmt;             /* DOCX_FMT_* */
    int listNumber;          /* current number (for NUMBER) */
    int inTableCell;         /* 1 = paragraph is a table row */
    int isTableRow;
    int forceBold;           /* header row of a table */
    int tabCount;            /* tab stops for the columns */
    int tabPos[DOCX_MAX_TABS]; /* positions in points from the start of the line */
    DocxColor color;         /* colour of the paragraph mark, used for the list label
                              * (as in Word) */
} DocxParaAttr;

/* Direct host functions instead of function pointers: calls through function
 * pointers hang in GOC. */
/* Callbacks to be provided by the host. They are direct functions instead of
 * function pointers, because calls through function pointers across the GOC/C
 * boundary hang in GEOS.
 * - DocxHostReadByte: next byte of the open ZIP entry, or -1 at the end. The
 *   scanner reads strictly forwards.
 * - DocxHostParaBegin: a paragraph starts, or its properties have changed (copy
 *   the structure, the pointer is only valid during the call).
 * - DocxHostTextRun: a piece of GEOS text (already converted from UTF-8 to the
 *   GEOS character set, null-terminated) with its character format.
 * - DocxHostParaEnd: end of the paragraph. The GEOS host does not need it (it
 *   inserts the separator at the next paragraph).
 * - DocxHostImage: image at this position in the text. rid refers to the
 *   relationship (r:embed or r:id), the dimensions come from wp:extent and may be
 *   0.
 * - DocxHostRel: a relationship Id -> Target from
 *   word/_rels/document.xml.rels, e.g. rId5 -> media/image1.png. */
int DocxHostReadByte(void);   /* next byte of the open entry, -1 = end */
void DocxHostParaBegin(const DocxParaAttr *para);
void DocxHostTextRun(const char *geosText, const DocxCharAttr *attr);
void DocxHostParaEnd(void);
/* Image at this position in the text. rid = r:embed/r:id, widthPt/heightPt from
 * wp:extent (0 = unknown, the host uses the bitmap dimensions). */
void DocxHostImage(const char *rid, int widthPt, int heightPt);
/* relationship from document.xml.rels: Id -> Target (e.g. media/image1.png) */
void DocxHostRel(const char *id, const char *target);

/* Scans; the host opens the right ZIP entry before, and DocxHostReadByte supplies
 * its bytes. Returns 0 = ok, otherwise an error code (1 = no valid document). */
/* The scan entry points. DocxScanDocument is the only one to check for a valid
 * document: it must have seen a w:document element, otherwise this was probably
 * not the main part of a DOCX. Call DocxResetNumbering() before the optional
 * numbering scan, so that no lists of a previous import go on counting.
 * imagesOnly=1 is the pre-scan, which only reports images and leaves out text and
 * lists. */
int DocxScanRels(void);
void DocxResetStyles(void);    /* before the optional DocxScanStyles */
int DocxScanStyles(void);      /* word/styles.xml: text colours only */
void DocxResetNumbering(void); /* before the optional DocxScanNumbering */
int DocxScanNumbering(void);
int DocxScanDocument(int imagesOnly);

/* Common helpers for docxscan.c and docold.c: DocxSetColor sets a colour; black
 * and (almost) white become "automatic" (see docxscan.c for the reason).
 * DocxSetTabs calculates the tab stops of a table row (para->tabCount, tabPos)
 * from n column widths in twips. */
void DocxSetColor(DocxColor *col, int red, int green, int blue);
void DocxSetTabs(DocxParaAttr *para, const int *widths, int n);

/* DocxFormatListPrefix builds the visible label of a list item from
 * listKind/listFmt/listNumber/listLevel (bullet or "3. ", "b. ", "IV. "). The
 * host inserts it as normal text at the start of the paragraph; so GeoWrite does
 * not get a real list but fixed text with an indent. */
/* Build a list label as GEOS bytes, e.g. "<A5> " or "3. ". Returns the length (0
 * = no label). buf has at least 16 bytes. */
int DocxFormatListPrefix(const DocxParaAttr *para, char *buf);

/* DocxUnicodeToGeos converts a Unicode code point into the one byte of the GEOS
 * character set. 0 means "leave out" (only for code point 0), anything unknown
 * becomes '?', so that the reader sees that there was a character. */
/* One Unicode code point -> GEOS byte (0 = leave out). */
unsigned char DocxUnicodeToGeos(unsigned long cp);

#endif
