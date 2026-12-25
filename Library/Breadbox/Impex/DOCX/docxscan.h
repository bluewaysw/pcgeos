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

/* DOCX-Import fuer GeoWrite (FreeGEOS) - Scanner-Kern.
 * Portables C (auch auf dem Host testbar), keine GEOS-Abhaengigkeiten.
 *
 * Stufe 2/3 (15.12.2026): Bilder (r:embed + wp:extent), echte
 * Tabellen-Spalten (Zeile = Absatz, Zellen per Tab, Tabstopps aus
 * w:tblGrid), Listen mit numbering.xml (Aufzaehlung vs. Nummerierung
 * inkl. Zaehler je Liste/Ebene).
 *
 * Ablauf im Host (imptproc.goc bzw. tests/hosttest.c):
 *   1. word/_rels/document.xml.rels oeffnen, DocxScanRels()
 *      -> DocxHostRel(id, target) je Beziehung
 *   2. word/styles.xml oeffnen (falls vorhanden),
 *      DocxScanStyles() (Schriftfarben der Formatvorlagen);
 *      word/numbering.xml oeffnen (falls vorhanden),
 *      DocxScanNumbering()
 *   3. word/document.xml oeffnen, DocxScanDocument(1)
 *      (Vorscan: nur DocxHostImage-Ereignisse sammeln, weil MiniZip
 *      waehrend des Lesens nicht zu word/media/.. wechseln kann)
 *   4. Bilder extrahieren/dekodieren (Host)
 *   5. word/document.xml erneut oeffnen, DocxScanDocument(0)
 *      (Text + Bildereignisse in derselben Reihenfolge)
 */
/* Leseanleitung zu dieser Kopfdatei:
 * - docxscan.h ist der Vertrag zwischen dem portablen Scanner-Kern
 *   (docxscan.c) und seinem Host. Host ist in GEOS die Datei
 *   imptproc.goc, auf dem Entwicklungsrechner tests/hosttest.c.
 * - Der Scanner liest selbst keine Dateien und kennt kein GEOS.
 *   Er zieht die Bytes des gerade offenen ZIP-Eintrags ueber
 *   DocxHostReadByte() und meldet alles Gefundene ueber die
 *   DocxHost...-Rueckrufe an den Host zurueck (Absatzbeginn,
 *   Textlauf, Absatzende, Bild, Beziehung).
 * - Ablauf und Reihenfolge der Scans stehen im Kopfkommentar
 *   oben; die eigentliche Arbeit macht docxscan.c, das Einfuegen
 *   in GeoWrite macht imptproc.goc.
 * - Alle Strukturen hier sind bewusst einfache int-Felder: Der
 *   Scanner muss auch mit dem GEOS-C-Compiler (GOC-Umgebung)
 *   uebersetzbar bleiben, und der Host liest die Werte nur aus.
 */
#ifndef DOCXSCAN_H
#define DOCXSCAN_H

/* Die folgenden Konstantengruppen sind die gemeinsame Sprache
 * zwischen Scanner und Host. Der Scanner uebersetzt die
 * XML-Werte (z. B. w:jc w:val="center") in diese Zahlen, der
 * Host uebersetzt sie in GEOS-Absatz-/Zeichenattribute.
 * DOCX_JUST_FULL ist Blocksatz (Word: "both").
 * DOCX_LIST_... sagt, ob ein Absatz ein Listenpunkt ist und ob
 * er ein Aufzaehlungszeichen oder eine laufende Nummer bekommt.
 * DOCX_FMT_... ist das feinere Nummernformat aus numbering.xml
 * (w:numFmt): dezimal, Buchstaben oder roemische Zahlen, jeweils
 * klein/gross; NONE heisst "Ebene ohne sichtbares Zeichen".
 */
/* Ausrichtung */
#define DOCX_JUST_LEFT    0
#define DOCX_JUST_CENTER  1
#define DOCX_JUST_RIGHT   2
#define DOCX_JUST_FULL    3

/* Listenart */
#define DOCX_LIST_NONE    0
#define DOCX_LIST_BULLET  1
#define DOCX_LIST_NUMBER  2

/* Nummernformat (aus numbering.xml w:numFmt) */
#define DOCX_FMT_UNKNOWN      0
#define DOCX_FMT_BULLET       1
#define DOCX_FMT_DECIMAL      2
#define DOCX_FMT_LOWER_LETTER 3
#define DOCX_FMT_UPPER_LETTER 4
#define DOCX_FMT_LOWER_ROMAN  5
#define DOCX_FMT_UPPER_ROMAN  6
#define DOCX_FMT_NONE         7

#define DOCX_MAX_TABS     12   /* Tabstopps je Tabellenzeile */

/* Zustand einer Schriftfarbe (DocxColor.state):
 * NONE  = keine Angabe, die Farbe der Formatvorlage gilt weiter
 * AUTO  = ausdruecklich "automatisch": schwarz, auch wenn die
 *         Formatvorlage eine Farbe vorgibt
 * RGB   = Farbe steht in red/green/blue (je 0..255)
 */
#define DOCX_COLOR_NONE   0
#define DOCX_COLOR_AUTO   1
#define DOCX_COLOR_RGB    2

typedef struct {
    unsigned char state;         /* DOCX_COLOR_* */
    unsigned char red, green, blue;
} DocxColor;

typedef struct {
/* DocxCharAttr: Zeichenformat eines Textlaufs (w:r in Word).
 * bold/italic/underline sind 0/1-Schalter aus w:b, w:i, w:u.
 * sizeHalfPoints ist die Schriftgroesse in halben Punkt, so wie
 * Word sie in w:sz ablegt (24 = 12 pt); 0 bedeutet "keine Angabe,
 * Host nimmt seine Standardgroesse". color ist die Schriftfarbe
 * aus w:color, der Zeichenvorlage (w:rStyle) oder der Absatz-
 * vorlage (w:pStyle). Die Schriftart wird bewusst nicht
 * uebernommen, GeoWrite bekommt eine einheitliche Schrift (siehe
 * DocxHostTextRun in imptproc.goc).
 */
    int bold, italic, underline;
    int sizeHalfPoints;      /* 0 = Standard */
    DocxColor color;         /* Schriftfarbe */
} DocxCharAttr;

typedef struct {
/* DocxParaAttr: Absatzformat, das der Scanner dem Host bei
 * DocxHostParaBegin() meldet. Wichtig: Dieselbe Struktur wird
 * mehrfach gemeldet, wenn sich die Eigenschaften waehrend des
 * Lesens von w:pPr noch ergaenzen (Ausrichtung, Ueberschrift,
 * Liste); die letzte Meldung vor dem ersten Inhalt gilt.
 * - headingLevel: 0 = Fliesstext, 1..6 = Ueberschrift (aus dem
 *   Absatzstil Heading1..6 bzw. Ueberschrift1..6). Der Host macht
 *   daraus groessere, fette Schrift; eine echte GeoWrite-
 *   Formatvorlage wird nicht angelegt.
 * - listLevel/listKind/listFmt/listNumber: Listenebene und das
 *   in finalizeListPara() (docxscan.c) aus numbering.xml
 *   ermittelte Format samt laufender Nummer dieses Punktes.
 * - inTableCell/isTableRow: Der Absatz ist eine Tabellenzeile;
 *   die Zellen stehen als tab-getrennter Text darin.
 * - forceBold: Kopfzeile einer Tabelle, ganzen Absatz fett.
 * - tabCount/tabPos: Tabstopps der Tabellenspalten in Punkt ab
 *   Zeilenanfang, aus w:tblGrid bzw. den Zellenbreiten der
 *   ersten Zeile berechnet (ensureRowPara in docxscan.c).
 *   Hoechstens DOCX_MAX_TABS Spalten bekommen einen Tabstopp;
 *   weitere Zellen laufen am rechten Rand weiter.
 */
    int justification;       /* DOCX_JUST_* */
    int headingLevel;        /* 0 = normal, 1..6 */
    int listLevel;           /* -1 = keine Liste, sonst 0..8 */
    int listKind;            /* DOCX_LIST_* */
    int listFmt;             /* DOCX_FMT_* */
    int listNumber;          /* laufende Nummer (bei NUMBER) */
    int inTableCell;         /* 1 = Absatz ist eine Tabellenzeile */
    int isTableRow;
    int forceBold;           /* Kopfzeile einer Tabelle */
    int tabCount;            /* Tabstopps fuer die Spalten */
    int tabPos[DOCX_MAX_TABS]; /* Positionen in Punkt ab Zeilenanfang */
    DocxColor color;         /* Farbe der Absatzmarke, gilt fuer das
                              * Listenzeichen (wie in Word) */
} DocxParaAttr;

/* Direkte Host-Funktionen statt Funktionszeigern:
 * Funktionszeiger-Aufrufe haengen in GOC (verifiziert 15.12.2026). */
/* Rueckrufe, die der Host bereitstellen muss. Sie sind direkte
 * Funktionen statt Funktionszeigern, weil Funktionszeiger-
 * Aufrufe ueber die GOC/C-Grenze in GEOS haengen bleiben
 * (verifiziert 15.12.2026, siehe Kommentar weiter unten).
 * - DocxHostReadByte: naechstes Byte des offenen ZIP-Eintrags
 *   oder -1 am Ende. Der Scanner liest streng vorwaerts; es gibt
 *   kein Zurueckspulen ausser seinem eigenen 1-Byte-Puffer.
 * - DocxHostParaBegin: Absatz beginnt bzw. seine Eigenschaften
 *   haben sich geaendert (Struktur kopieren, Zeiger nur fuer
 *   den Aufruf gueltig).
 * - DocxHostTextRun: ein Stueck fertiger GEOS-Text (bereits aus
 *   UTF-8 in den GEOS-Zeichensatz gewandelt, nullterminiert)
 *   mit seinem Zeichenformat.
 * - DocxHostParaEnd: Absatz zu Ende. Der GEOS-Host braucht das
 *   nicht (er setzt den Trenner beim naechsten Absatz), der
 *   Host-Test nutzt es fuer seine Ausgabe.
 * - DocxHostImage: Bild an genau dieser Stelle im Textfluss.
 *   rid verweist auf die Beziehung (r:embed bzw. r:id), die
 *   Masse stammen aus wp:extent und koennen 0 sein.
 * - DocxHostRel: eine Beziehung Id -> Target aus
 *   word/_rels/document.xml.rels, z. B. rId5 -> media/image1.png.
 */
int DocxHostReadByte(void);   /* naechstes Byte des offenen Eintrags, -1 = Ende */
void DocxHostParaBegin(const DocxParaAttr *para);
void DocxHostTextRun(const char *geosText, const DocxCharAttr *attr);
void DocxHostParaEnd(void);
/* Bild an dieser Stelle im Textfluss. rid = r:embed/r:id,
 * widthPt/heightPt aus wp:extent (0 = unbekannt, Host nimmt
 * dann die Bitmap-Masse). */
void DocxHostImage(const char *rid, int widthPt, int heightPt);
/* Beziehung aus document.xml.rels: Id -> Target (z. B. media/image1.png) */
void DocxHostRel(const char *id, const char *target);

/* Scans; der Host oeffnet vorher den passenden ZIP-Eintrag und
 * DocxHostReadByte liefert dessen Bytes.
 * Rueckgabe 0 = ok, sonst Fehlercode (1 = kein gueltiges Dokument). */
/* Die Scan-Einstiege. Vor jedem Aufruf oeffnet der Host
 * den passenden Eintrag im ZIP; DocxHostReadByte liefert dann
 * dessen Bytes. Rueckgabe 0 = in Ordnung, 1 = kein gueltiges
 * Dokument (nur DocxScanDocument prueft das: Es muss ein
 * w:document-Element gesehen haben, sonst war es wohl kein
 * DOCX-Hauptteil).
 * DocxResetNumbering() vor dem optionalen Nummerierungs-Scan
 * aufrufen, damit keine Listen eines vorherigen Imports
 * weiterzaehlen. imagesOnly=1 ist der Vorscan, der nur
 * Bildereignisse meldet und Text/Listen auslaesst.
 */
int DocxScanRels(void);
void DocxResetStyles(void);    /* vor optionalem DocxScanStyles */
int DocxScanStyles(void);      /* word/styles.xml: nur Schriftfarben */
void DocxResetNumbering(void); /* vor optionalem DocxScanNumbering */
int DocxScanNumbering(void);
int DocxScanDocument(int imagesOnly);

/* Gemeinsame Hilfen fuer docxscan.c und docold.c:
 * DocxSetColor traegt eine Farbe ein; Schwarz und (fast) Weiss
 * werden "automatisch" (Begruendung in docxscan.c).
 * DocxSetTabs berechnet aus n Spaltenbreiten in Twips die Tabstopps
 * einer Tabellenzeile (para->tabCount, tabPos). */
void DocxSetColor(DocxColor *col, int red, int green, int blue);
void DocxSetTabs(DocxParaAttr *para, const int *widths, int n);

/* DocxFormatListPrefix baut aus listKind/listFmt/listNumber/
 * listLevel das sichtbare Zeichen vor einem Listenpunkt
 * (Aufzaehlungszeichen oder "3. ", "b. ", "IV. "). Der Host
 * fuegt es als normalen Text am Absatzanfang ein; GeoWrite
 * bekommt also keine echte Liste, sondern festen Text mit
 * Einzug. buf muss mindestens 16 Byte gross sein.
 */
/* Listenpraefix als GEOS-Bytes bauen, z. B. "<A5> " oder "3. ".
 * Rueckgabe: Laenge (0 = kein Praefix). buf mind. 16 Byte. */
int DocxFormatListPrefix(const DocxParaAttr *para, char *buf);

/* DocxUnicodeToGeos wandelt einen Unicode-Codepoint in das
 * eine Byte des GEOS-Zeichensatzes. Rueckgabe 0 heisst
 * "weglassen" (nur fuer Codepoint 0), alles Unbekannte wird
 * zu '?', damit der Leser sieht, dass dort ein Zeichen stand.
 */
/* Ein Unicode-Codepoint -> GEOS-Byte (0 = weglassen). */
unsigned char DocxUnicodeToGeos(unsigned long cp);

#endif
