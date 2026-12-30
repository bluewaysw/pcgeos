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

/* gwexp.h - Export von GeoWrite-Text nach DOCX und ODT, gemeinsamer Kern.
 *
 * Leseanleitung:
 * - gwexp.c   laeuft durch den Text und zerlegt ihn in Absaetze,
 *             Textlaeufe, Tabs, Felder und Bilder.
 * - gwdocx.c  schreibt daraus WordprocessingML (*.docx).
 * - gwodt.c   schreibt daraus OpenDocument-Text (*.odt).
 * - Woher der Text kommt und wohin die Bytes gehen, weiss der Kern
 *   nicht. Dafuer ruft er die GwHost...-Funktionen unten auf.
 *   Unter FreeGEOS stehen sie in exptproc.goc, im PC-Programm
 *   gw2doc in gwzip.c.
 * Portables C (C89), int darf 16 Bit haben.
 */
#ifndef GWEXP_H
#define GWEXP_H

typedef unsigned char gwByte;
typedef unsigned short gwWord;

#define GW_NONE     0xffff /* Token "nichts", wie CA_NULL_ELEMENT */
#define GW_MAX_TABS 25     /* wie VIS_TEXT_MAX_TABS */

/* Teile des Dokuments, in dieser Reihenfolge geschrieben */
#define GW_HEADER 0
#define GW_FOOTER 1
#define GW_BODY   2

/* Rueckgabewerte von GwExport */
#define GW_OK     0
#define GW_EWRITE 1 /* Schreibfehler, z. B. Datentraeger voll */
#define GW_EMEM   2 /* zu wenig Speicher */

/* GwChar.flags; die unteren sieben Bits entsprechen TextStyle */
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
#define GWC_BG        0x0800 /* bg gilt */
#define GWC_BOXED     0x1000

/* Farbe, je Anteil 0..255 */
typedef struct {
    gwByte red, green, blue;
} GwColor;

/* Zeichenformat (aus VisTextCharAttr) */
typedef struct {
    char font[40];       /* Schriftname fuer den PC */
    gwByte family;       /* FF_...: 0 Serif, 1 Sans, 2 Schreibschrift,
                                 * 3 Zier, 4 Symbol, 5 Schreibmaschine */
    gwWord halfPoints;   /* Schriftgroesse in halben Punkt */
    gwWord flags;        /* GWC_... */
    int spacing;         /* Laufweite in 1/20 Punkt */
    gwByte widthPercent; /* Zeichenbreite in Prozent, 0 = 100 */
    GwColor color, background;
} GwChar;

/* Tabstopp; pos zaehlt ab dem linken Spaltenrand */
typedef struct {
    gwWord position; /* 1/8 Punkt */
    gwByte type;     /* 0 links, 1 Mitte, 2 rechts, 3 dezimal */
    gwByte leader;   /* 0 nichts, 1 Punkte, 2 Linie, 3 Punkte dick */
    char anchor;     /* Zeichen beim Dezimaltab */
} GwTab;

/* GwPara.flags */
#define GWP_KEEPNEXT 0x01
#define GWP_KEEPTOG  0x02
#define GWP_COLBREAK 0x04 /* Umbruch vor dem Absatz */
#define GWP_BG       0x08 /* bg gilt */
/* GwPara.border */
#define GWB_LEFT   0x01
#define GWB_TOP    0x02
#define GWB_RIGHT  0x04
#define GWB_BOTTOM 0x08
#define GWB_DOUBLE 0x10
#define GWB_INNER  0x20 /* Linie auch zwischen den Absaetzen */

/* Absatzformat (aus VisTextParaAttr); Masse in 1/8 Punkt */
typedef struct {
    gwByte justify; /* 0 links, 1 rechts, 2 Mitte, 3 Block */
    gwByte flags, border;
    gwWord leftMargin, rightMargin, firstLine; /* first = Beginn der ersten Zeile */
    gwWord lineSpacing;                        /* 256 = einfach */
    gwWord lineHeight;                         /* feste Zeilenhoehe, 0 = keine */
    gwWord spaceAbove, spaceBelow;             /* Abstand davor und danach */
    gwByte borderWidth, borderSpace;
    GwColor borderColor, background;
    gwByte tabCount;
    GwTab tabs[GW_MAX_TABS];
} GwPara;

/* Grafik im Text: Bild oder Feld */
#define GWG_NOTHING 0 /* wird ausgelassen */
#define GWG_IMAGE   1
#define GWG_FIELD   2
#define GWG_TEXT    3 /* fester Text in text[] */
/* GwGraphic.field, Zahlen wie VisTextVariableType */
#define GWF_PAGE     0
#define GWF_PAGES    2
#define GWF_SECTION  4
#define GWF_CREATED  6
#define GWF_MODIFIED 7
#define GWF_NOW      8
typedef struct {
    gwByte kind;          /* GWG_... */
    gwByte field;         /* GWF_... */
    gwWord format;        /* VisTextNumberType oder DateTimeFormat */
    gwWord width, height; /* Bildgroesse in Punkt */
    char text[24];
} GwGraphic;

/* Seite; w/h in Punkt, alles andere in 1/8 Punkt */
typedef struct {
    gwWord width, height;
    gwByte landscape;
    gwWord columns, columnSpace;
    gwByte columnRule; /* Linie zwischen den Spalten */
    gwWord leftMargin, rightMargin, topMargin, bottomMargin;
    gwWord defaultTab;
    gwByte hasHeader, hasFooter;
    gwWord headerPos, footerPos; /* Abstand der Kopfzeile von oben und der
                                 * Fusszeile von unten, 0 = unbekannt */
    gwByte titlePage;            /* erste Seite ohne Kopf- und Fusszeile */
} GwPage;

/* Ein Stueck Text mit einheitlichem Format */
typedef struct {
    const char *text; /* GEOS-Zeichensatz, nicht nullterminiert */
    unsigned length;
    gwWord charToken, paraToken, graphicToken; /* Tokens: Zeichen, Absatz, Grafik */
} GwRun;

/* --- vom Host bereitzustellen --- */
void GwHostRewind(int part); /* an den Anfang des Teils */
int GwHostNext(GwRun *run);  /* 1 = Stueck, 0 = Ende */
void GwHostChar(gwWord token, GwChar *format);
void GwHostPara(gwWord token, GwPara *format);
void GwHostGraphic(gwWord token, GwGraphic *graphic);
int GwHostImage(gwWord token);                      /* PNG in den offenen Eintrag,
                                             * 1 = ok, 0 = kein Bild */
int GwHostOpen(const char *name, int uncompressed); /* ZIP-Eintrag beginnen */
int GwHostWrite(const char *bytes, unsigned count);
int GwHostClose(void);
void *GwHostAlloc(unsigned size); /* mit Nullen gefuellt */
void GwHostFree(void *memory);

/* --- Einstieg --- */
int GwExportDocx(const GwPage *page);
int GwExportOdt(const GwPage *page);

/* Hilfen fuer die Hosts */
gwByte GwMaskPercent(gwByte mask);            /* SystemDrawMask -> 0..100 */
void GwBlend(GwColor *color, gwByte percent); /* mit Weiss mischen */
const char *GwPcFont(gwWord fontID);          /* PC-Name oder 0 */
#ifndef __GEOS__                              /* dort im selben Modul */
extern const gwWord GwUni[128];               /* GEOS-Zeichen -> Unicode */
#endif
#endif
