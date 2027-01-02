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

/* Overview: this header is the interface between the portable scanner (odtscan.c,
 * only knows XML and styles) and the GEOS part (imptproc.goc, knows MiniZip, text
 * object and images). The scanner reads bytes by OdtHostReadByte and reports
 * paragraphs, text runs and images through the OdtHost* functions provided by the
 * GEOS part. Import: OdtScanReset, then OdtScanStyles for styles.xml, then
 * OdtScanImages as a pre-scan of content.xml (images only), then OdtScanDocument
 * as the main pass of content.xml. Each pass reads exactly one XML file of the
 * ZIP. */
/* ODT import for GeoWrite (FreeGEOS) - scanner core. Portable C (can also be
 * tested on the host), no GEOS dependencies. */
/* Include guard: imptproc.goc includes this file and then odtscan.c. */
#ifndef ODTSCAN_H
#define ODTSCAN_H

/* Paragraph alignment, used by scanner and sink. The values are arbitrary. */
/* alignment */
#define ODT_JUST_LEFT    0
#define ODT_JUST_CENTER  1
#define ODT_JUST_RIGHT   2
#define ODT_JUST_FULL    3

/* maximum number of table columns (tab stops = columns - 1) */
/* Limits and target width for tables: a row becomes one paragraph with a tab
 * between cells, so at most columns-1 tab stops are needed. Wider tables than 16
 * columns are truncated. 468 points text width = US letter (612 pt) minus 1 inch
 * (72 pt) margin on both sides, matching the page layout that imptproc.goc writes
 * to the transfer item. */
#define ODT_MAX_COLS     16
/* text width of the target page in points (letter, margins of 1 inch) */
#define ODT_TEXT_WIDTH_PT 468

/* State of a text colour (OdtColor.state):
 * NONE  = not specified, the colour of the parent style applies
 * AUTO  = explicitly "automatic": black, even if the parent style has a colour
 * RGB   = the colour is in red/green/blue (0..255 each) */
#define ODT_COLOR_NONE   0
#define ODT_COLOR_AUTO   1
#define ODT_COLOR_RGB    2

typedef struct {
    unsigned char state;         /* ODT_COLOR_* */
    unsigned char red, green, blue;
} OdtColor;

/* Character attributes of a text run: bold, italic, underlined, the text colour
 * and the font size in half points (24 = 12 pt). Size 0 means "not set", the sink
 * uses its default. Other properties (font, superscript/subscript) are
 * deliberately not imported. */
typedef struct {
    int bold, italic, underline;
    int sizeHalfPoints;      /* 0 = default */
    OdtColor color;          /* text colour */
} OdtCharAttr;

/* Paragraph attributes reported to the sink at the start of each paragraph.
 * listLevel -1 means "no list item", otherwise it is the 0-based list level and
 * listLabel contains the complete label (e.g. "1. " or bullet plus space, already
 * in the GEOS character set). inTableCell marks a table row (one paragraph for
 * the whole row), tableHeader a header row. nTabStops/tabStops are the tab
 * positions calculated from the column widths, in points from the left edge of
 * the text; the sink converts them to GEOS units. */
typedef struct {
    int justification;       /* ODT_JUST_* */
    int headingLevel;        /* 0 = normal, 1..6 */
    int listLevel;           /* -1 = no list, otherwise 0.. */
    int inTableCell;         /* paragraph is a table row */
    int tableHeader;         /* header row of a table (bold) */
    char listLabel[16];      /* e.g. "1. " or bullet + " " */
    int nTabStops;           /* tab stops for table rows */
    int tabStops[ODT_MAX_COLS - 1]; /* positions in points from the left margin */
    OdtColor color;          /* colour of the paragraph style, for the list label */
} OdtParaAttr;

/* Direct host functions instead of function pointers: calls through function
 * pointers hang in GOC. */
/* Byte source of the scanner: returns the next byte of the open XML file or -1 at
 * the end of the file or after a read error (both are treated the same). The
 * caller has to open the ZIP entry before each pass. */
int OdtHostReadByte(void);
/* Events for the sink in the order of their occurrence: ParaBegin reports a new
 * paragraph with its attributes, TextRun a run of characters of uniform format
 * (GEOS character set, null-terminated), ParaEnd the end of the paragraph. The
 * pointers refer to memory of the scanner and are only valid during the call. */
void OdtHostParaBegin(const OdtParaAttr *para);
void OdtHostTextRun(const char *geosText, const OdtCharAttr *attr);
void OdtHostParaEnd(void);
/* Image in the main pass (same order as reported in the pre-scan).
 * widthPt/heightPt = display size from draw:frame, 0 = unknown. */
/* Image events, in two steps because of MiniZip: during a scan the ZIP reader
 * cannot switch to a Pictures/ entry without losing the XML stream. So the
 * pre-scan (OdtScanImages) only reports each image as a reference
 * (OdtHostImageRef with the ZIP path), the host decodes all images afterwards,
 * and the main pass reports the same images in exactly the same order as
 * OdtHostImage at the right position in the text. Pre-scan and main pass have to
 * count the same draw:image elements (also those in unsupported formats, which
 * stay as an empty place in the list). widthPt/heightPt are the display
 * dimensions from draw:frame in points, 0 means unknown. */
void OdtHostImage(int widthPt, int heightPt);
/* Image in the pre-scan: ZIP entry (xlink:href) + display size. The host
 * extracts/decodes the images in this order. */
void OdtHostImageRef(const char *href, int widthPt, int heightPt);

/* clear the style table (before styles.xml) */
/* The three passes and the reset. The reset clears both style tables, so that
 * remains of a previous import (the library stays loaded) do not affect the next
 * one. styles.xml is read before content.xml, because content.xml refers to named
 * styles in styles.xml; automatic styles are in content.xml itself and are read
 * in the main pass (but not in the pre-scan). */
void OdtScanReset(void);
/* Read styles.xml as a stream and collect the named styles (paragraph, character,
 * column and list styles). Returns 0 = ok. */
int OdtScanStyles(void);
/* Pre-scan of content.xml: only report image events (OdtHostImageRef), in exactly
 * the same order as in the main pass. */
int OdtScanImages(void);
/* Scan content.xml as a stream (automatic styles are read as well). Returns 0 =
 * ok, 1 = no office:document-content found. */
int OdtScanDocument(void);

/* One Unicode code point -> GEOS byte (0 = leave out). */
/* Character conversion. 0 means: leave out (only for code point 0); anything
 * unknown becomes '?', so that no text disappears silently. */
unsigned char OdtUnicodeToGeos(unsigned long cp);

#endif
