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

/* gwexp.h - export of GeoWrite text to DOCX and ODT, common core.
 *
 * Overview:
 * - gwexp.c   walks through the text and splits it into paragraphs, text
 *             runs, tabs, fields and images.
 * - gwdocx.c  writes them as WordprocessingML (*.docx).
 * - gwodt.c   writes them as OpenDocument text (*.odt).
 * - The core does not know where the text comes from and where the bytes go. It
 *   calls the GwHost... functions below, which are in exptproc.goc.
 * Portable C (C89), int may have 16 bits. gwexp.c, gwexp.h and gwutil.c are the
 * same in the DOCX and ODT translators. */
#ifndef GWEXP_H
#define GWEXP_H

typedef unsigned char gwByte;
typedef unsigned short gwWord;

#define GW_NONE     0xffff /* token "none", like CA_NULL_ELEMENT */
#define GW_MAX_TABS 25     /* like VIS_TEXT_MAX_TABS */

/* Parts of the document, written in this order */
#define GW_HEADER 0
#define GW_FOOTER 1
#define GW_BODY   2

/* Return values of GwExport */
#define GW_OK     0
#define GW_EWRITE 1 /* write error, e.g. disk full */
#define GW_EMEM   2 /* out of memory */

/* GwChar.flags; the lower seven bits are the same as TextStyle */
#define GWC_UNDERLINE 0x0001
#define GWC_STRIKE    0x0002
#define GWC_SUB       0x0004
#define GWC_SUPER     0x0008
#define GWC_ITALIC    0x0010
#define GWC_BOLD      0x0020
#define GWC_OUTLINE   0x0040
#define GWC_ALLCAP    0x0100
#define GWC_SMALLCAP  0x0200
#define GWC_HIDDEN    0x0400
#define GWC_BG        0x0800 /* background is valid */
#define GWC_BOXED     0x1000

/* Colour, components 0..255 */
typedef struct {
    gwByte red, green, blue;
} GwColor;

/* Character format (from VisTextCharAttr) */
typedef struct {
    char font[40];       /* font name for the PC */
    gwByte family;       /* FF_...: 0 serif, 1 sans, 2 script, 3 ornament, 4 symbol, 5
                          * mono */
    gwWord halfPoints;   /* font size in half points */
    gwWord flags;        /* GWC_... */
    int spacing;         /* track kerning in 1/20 point */
    gwByte widthPercent; /* character width in percent, 0 = 100 */
    GwColor color, background;
} GwChar;

/* Tab stop; position counts from the left edge of the column */
typedef struct {
    gwWord position; /* 1/8 point */
    gwByte type;     /* 0 left, 1 centre, 2 right, 3 decimal */
    gwByte leader;   /* 0 none, 1 dots, 2 line, 3 bold dots */
    char anchor;     /* character for decimal tabs */
} GwTab;

/* GwPara.flags */
#define GWP_KEEPNEXT 0x01
#define GWP_KEEPTOG  0x02
#define GWP_COLBREAK 0x04 /* break before the paragraph */
#define GWP_BG       0x08 /* background is valid */
/* GwPara.border */
#define GWB_LEFT   0x01
#define GWB_TOP    0x02
#define GWB_RIGHT  0x04
#define GWB_BOTTOM 0x08
#define GWB_DOUBLE 0x10
#define GWB_INNER  0x20 /* line between the paragraphs as well */

/* Paragraph format (from VisTextParaAttr); units 1/8 point */
typedef struct {
    gwByte justify; /* 0 left, 1 right, 2 centre, 3 full */
    gwByte flags, border;
    gwWord leftMargin, rightMargin, firstLine; /* firstLine = start of the first line */
    gwWord lineSpacing;                        /* 256 = single */
    gwWord lineHeight;                         /* fixed line height, 0 = none */
    gwWord spaceAbove, spaceBelow;             /* space before and after */
    gwByte borderWidth, borderSpace;
    GwColor borderColor, background;
    gwByte tabCount;
    GwTab tabs[GW_MAX_TABS];
} GwPara;

/* Graphic in the text: image or field */
#define GWG_NOTHING 0 /* is left out */
#define GWG_IMAGE   1
#define GWG_FIELD   2
#define GWG_TEXT    3 /* fixed text in text[] */
/* GwGraphic.field, numbers like VisTextVariableType */
#define GWF_PAGE     0
#define GWF_PAGES    2
#define GWF_SECTION  4
#define GWF_CREATED  6
#define GWF_MODIFIED 7
#define GWF_NOW      8
typedef struct {
    gwByte kind;          /* GWG_... */
    gwByte field;         /* GWF_... */
    gwWord format;        /* VisTextNumberType or DateTimeFormat */
    gwWord width, height; /* image size in points */
    char text[24];
} GwGraphic;

/* Page; width/height in points, everything else in 1/8 point */
typedef struct {
    gwWord width, height;
    gwByte landscape;
    gwWord columns, columnSpace;
    gwByte columnRule; /* line between the columns */
    gwWord leftMargin, rightMargin, topMargin, bottomMargin;
    gwWord defaultTab;
    gwByte hasHeader, hasFooter;
    gwWord headerPos, footerPos; /* distance of the header from the top and of the
                                  * footer from the bottom, 0 = unknown */
    gwByte titlePage;            /* first page without header and footer */
} GwPage;

/* A piece of text with a uniform format */
typedef struct {
    const char *text; /* GEOS character set, not null-terminated */
    unsigned length;
    gwWord charToken, paraToken, graphicToken; /* tokens: character, paragraph, graphic */
} GwRun;

/* --- to be provided by the host --- */
void GwHostRewind(int part); /* go to the start of the part */
int GwHostNext(GwRun *run);  /* 1 = piece, 0 = end */
void GwHostChar(gwWord token, GwChar *format);
void GwHostPara(gwWord token, GwPara *format);
void GwHostGraphic(gwWord token, GwGraphic *graphic);
int GwHostImage(gwWord token);                      /* PNG into the open entry, 1 = ok, 0
                                                     * = no image */
int GwHostOpen(const char *name, int uncompressed); /* start a ZIP entry */
int GwHostWrite(const char *bytes, unsigned count);
int GwHostClose(void);
void *GwHostAlloc(unsigned size); /* filled with zeros */
void GwHostFree(void *memory);

/* --- Entry points --- */
int GwExportDocx(const GwPage *page);
int GwExportOdt(const GwPage *page);

/* Helpers for the hosts */
gwByte GwMaskPercent(gwByte mask);            /* SystemDrawMask -> 0..100 */
void GwBlend(GwColor *color, gwByte percent); /* blend with white */
const char *GwPcFont(gwWord fontID);          /* PC name or 0 */
#ifndef __GEOS__                              /* in the same module there */
extern const gwWord GwUni[128];               /* GEOS character -> Unicode */
#endif
#endif
