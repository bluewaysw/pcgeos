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

/* Leseanleitung: Diese Datei ist der portable Kern des Imports.
 * Sie liest XML byteweise aus OdtHostReadByte und meldet
 * Absaetze, Textlaeufe und Bilder an die OdtHost*-Funktionen;
 * wer diese Funktionen bereitstellt (GEOS-Teil in imptproc.goc
 * oder Host-Test), steht in odtscan.h. Kein XML-Parser: Der
 * Scanner erkennt Tags am '<', liest bis zum '>' und wertet
 * nur die Tags aus, die er kennt; alles andere wird ignoriert.
 * Dadurch ist der Speicherbedarf konstant, unabhaengig von der
 * Dokumentgroesse - wichtig auf GEOS mit knappem Speicher.
 * Drei Laeufe (Modi) teilen sich dieselbe Tag-Auswertung:
 * MODE_STYLES liest styles.xml und sammelt benannte Stile,
 * MODE_IMAGES ist der Bild-Vorscan ueber content.xml,
 * MODE_DOCUMENT der Hauptpass, der Text meldet und dabei auch
 * die Automatikstile aus content.xml mitliest.
 * Zustand: Die Stiltabellen (styles, listStyles) sind global
 * und ueberleben die Laeufe, weil styles.xml vor content.xml
 * gelesen wird. Der laufende Scan-Zustand (Absatz, Spans,
 * Listen, Tabelle, Bilder) steht in der Scanner-Struktur in
 * scanXml. Text wird in textBuf gesammelt und bei jedem
 * Tag-Wechsel als Lauf gemeldet (flushText).
 */
/* ODT-Import fuer GeoWrite (FreeGEOS) - Streaming-Scanner fuer
 * content.xml (und styles.xml fuer benannte Stile).
 * Kein XML-Parser noetig: Tags werden einzeln gelesen, unbekannte
 * uebersprungen. Speicherbedarf konstant (Stiltabellen fest).
 *
 * Umfang: Absaetze/Ueberschriften/Spans mit Formatierung, Listen
 * (Aufzaehlung + Nummerierung mit Zaehlern je Liste/Ebene),
 * Tabellen (eine Zeile = ein Absatz, Zellen per Tab getrennt,
 * Tabstopps aus den Spaltenbreiten, Kopfzeile fett) und Bilder
 * (draw:frame/draw:image als Inline-Grafik, Vorscan + Hauptpass).
 */
/* Nur string.h aus der C-Laufzeit: Der Scanner soll portabel
 * bleiben und auf dem Host genauso laufen wie in GEOS. Alle
 * GEOS-spezifischen Dinge (ZIP, Textobjekt, Bilder) bleiben
 * hinter den OdtHost*-Funktionen in odtscan.h.
 */
#include <string.h>
#include "odtscan.h"

/* Die drei Modi von scanXml. Die Zahlenwerte sind frei
 * gewaehlt; wichtig ist nur, dass handleTag und scanXml sie
 * gleich verstehen. MODE_STYLES und MODE_IMAGES melden keinen
 * Text, MODE_DOCUMENT meldet Text und Bilder an der Textstelle.
 */
/* Scan-Modi */
#define MODE_DOCUMENT 0
#define MODE_STYLES   1
#define MODE_IMAGES   2

/* Vorab-Deklarationen, weil GOC (der GEOS-C-Compiler) Funktionen
 * vor ihrer Verwendung deklariert sehen will und sich die
 * Funktionen gegenseitig aufrufen (scanXml ruft handleTag,
 * handleTag ruft beginPara usw.). Scanner wird hier nur als
 * unvollstaendiger Typ deklariert; seine Felder stehen weiter
 * unten, die Zeiger darauf funktionieren schon vorher.
 */
/* Prototypen (GOC braucht sie vor Verwendung) */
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

/* ---------- Zeichensatz: Unicode -> GEOS, Tabelle wie DOCX-Import
 * (Werte nach charset.goc des RTF-Translators) ---------- */
/* Einen Unicode-Codepoint in ein Byte des GEOS-Zeichensatzes
 * umsetzen. GEOS kennt nur 256 Zeichen, ODF-Text ist UTF-8;
 * alles, was es in GEOS nicht gibt, wird zu '?' statt zu
 * verschwinden. Ablauf: ASCII (0x20 bis 0x7E) geht unveraendert
 * durch, Tab/Zeilenumbruch ebenfalls, der Rest steht in der
 * Tabelle unten (lateinische Buchstaben mit Akzenten, Umlaute,
 * typografische Zeichen wie Anfuehrungszeichen und Gedanken-
 * strich). Die Tabelle ist aus dem RTF-Translator uebernommen
 * (charset.goc, wie beim DOCX-Import), nicht selbst erfunden.
 * Codepoint 0 liefert 0 = Zeichen weglassen.
 */
unsigned char OdtUnicodeToGeos(unsigned long cp)
{
    /* Werte aus Ansi1252ToGeos des RTF-Translators (charset.goc) */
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
        {0x20AC,0xDB},   /* Euro = C_EURO_CHAR in char.def */
    };
    unsigned i;
/* Schnellwege vor der Tabellensuche: druckbares ASCII und die
 * Steuerzeichen Tab/CR/LF, die im Text Bedeutung haben. Die
 * lineare Suche in der Tabelle ist bei etwa 100 Eintraegen
 * unkritisch, weil die meisten Zeichen ASCII sind und vorher
 * abgefangen werden.
 */
    if (cp >= 0x20 && cp < 0x7F) return (unsigned char)cp;
    if (cp == '\t' || cp == '\n' || cp == '\r') return (unsigned char)cp;
    for (i = 0; i < sizeof(tab)/sizeof(tab[0]); i++)
        if (tab[i].cp == cp) return tab[i].geos;
    if (cp == 0) return 0;
    return '?';
}

/* ---------- Stiltabelle ---------- */
/* Stiltabelle: feste Obergrenze statt dynamischem Speicher.
 * 160 Stile reichen fuer typische LibreOffice-Dokumente
 * (benannte plus Automatikstile); weitere Stile werden still
 * ignoriert, der Text erscheint dann unformatiert statt der
 * Import abzubrechen. Die Zahl ist eine Setzung ohne
 * dokumentierte Herleitung. Namen und Elternnamen sind auf
 * 39 Zeichen begrenzt; laengere Namen werden abgeschnitten
 * und dann beim Nachschlagen nicht gefunden.
 */
#define MAX_STYLES 160
/* Ein Stil (style:style) mit allem, was der Import davon
 * uebernimmt: Name und Elternstil (style:parent-style-name)
 * fuer die Vererbungskette, Zeichenattribute mit
 * "gesetzt"-Flags (hasBold usw., weil "nicht gesetzt" von
 * "ausdruecklich aus" unterschieden werden muss, wenn ein
 * Kindstil die fette Schrift des Elternstils abschaltet),
 * Schriftgroesse in halben Punkten, Ausrichtung und die
 * Tabellenmasse (Spaltenbreite absolut/relativ,
 * Tabellenbreite) und die Schriftfarbe. Alles andere aus
 * ODF-Stilen (Schriftart, Abstaende, Raender) wird bewusst nicht gespeichert.
 */
typedef struct {
    char name[40];
    char parent[40];
    int hasBold, bold, hasItalic, italic, hasUnder, under;
    int sizeHalfPoints;      /* 0 = nicht gesetzt */
    int hasJust, justification;
    int colWidthPt;          /* style:column-width, 0 = nicht gesetzt */
    long relColWidth;        /* style:rel-column-width, 0 = nicht gesetzt */
    int tableWidthPt;        /* style:width einer Tabelle */
    OdtColor color;          /* fo:color, state NONE = nicht gesetzt */
} OdtStyle;
/* Die Tabelle selbst plus Fuellstand. static/global, weil sie
 * vom styles.xml-Lauf in den content.xml-Lauf ueberleben muss;
 * geleert wird sie nur durch OdtScanReset vor einem Import.
 */
static OdtStyle styles[MAX_STYLES];
static int nStyles;

/* ---------- Listenstile ---------- */
/* Listenstile (text:list-style) getrennt von den normalen
 * Stilen, weil sie eine andere Struktur haben: je Ebene eine
 * Definition. 32 Listenstile mit je 10 Ebenen sind feste
 * Obergrenzen wie bei den Stilen; ODF kennt hoechstens 10
 * Listenebenen, darum passt MAX_LIST_LEVELS dazu.
 */
#define MAX_LIST_STYLES 32
#define MAX_LIST_LEVELS 10
/* Eine Ebene eines Listenstils: Aufzaehlung oder Nummerierung,
 * Zahlenformat ('1', 'a', 'A', 'i', 'I'), Startwert,
 * Aufzaehlungszeichen als GEOS-Byte und Praefix/Suffix um die
 * Nummer (z. B. "(" und ")"). seen sagt, ob diese Ebene im
 * Dokument definiert war; fehlende Ebenen fallen auf die
 * naechsttiefere definierte zurueck (formatListLabel).
 * Praefix/Suffix sind auf 3 Zeichen begrenzt.
 */
typedef struct {
    int isNumber;            /* 0 = Aufzaehlung, 1 = Nummerierung */
    int seen;
    char numFormat;          /* '1', 'a', 'A', 'i', 'I' */
    int startValue;          /* text:start-value, 0 = Standard (1) */
    unsigned char bullet;    /* GEOS-Byte des Aufzaehlungszeichens */
    char suffix[4];          /* style:num-suffix, z. B. "." */
    char prefix[4];          /* style:num-prefix */
} OdtListLevel;
/* Ein Listenstil: Name plus die zehn Ebenendefinitionen.
 * Listen in content.xml verweisen per text:style-name darauf.
 */
typedef struct {
    char name[40];
    OdtListLevel level[MAX_LIST_LEVELS];
} OdtListStyle;
static OdtListStyle listStyles[MAX_LIST_STYLES];
static int nListStyles;

/* Tabellen leeren: Nur die Zaehler werden auf 0 gesetzt, die
 * alten Eintraege werden beim Fuellen ueberschrieben. Muss vor
 * jedem Import laufen, weil die Library geladen bleibt.
 */
void OdtScanReset(void) { nStyles = 0; nListStyles = 0; }

/* Stil per Namen suchen, linear durch die Tabelle. Rueckgabe
 * ist ein Zeiger in die Tabelle oder 0, wenn es den Namen
 * nicht gibt (unbekannter Stil = keine Formatierung, kein
 * Fehler). Der Zeiger bleibt gueltig, solange die Tabelle
 * nicht neu gefuellt wird.
 */
OdtStyle *findStyle(const char *name)
{
    int i;
    for (i = 0; i < nStyles; i++)
        if (!strcmp(styles[i].name, name)) return &styles[i];
    return 0;
}

/* Wie findStyle, fuer Listenstile. Leerer oder fehlender Name
 * liefert gleich 0, weil Listen ohne Stilnamen vorkommen und
 * dann die Ebenendefinition der aeusseren Liste gilt.
 */
OdtListStyle *findListStyle(const char *name)
{
    int i;
    if (!name || !name[0]) return 0;
    for (i = 0; i < nListStyles; i++)
        if (!strcmp(listStyles[i].name, name)) return &listStyles[i];
    return 0;
}

/* Stil (mit Elternkette) auf Absatz-/Zeichenattribute anwenden. */
/* Einen Stil samt Elternkette auf Absatz- und Zeichenattribute
 * anwenden. Reihenfolge ist der Kern der Vererbung: erst der
 * Elternstil (rekursiv), dann die eigenen Werte, so gewinnt
 * das Kind. Nur gesetzte Eigenschaften ueberschreiben
 * (hasBold usw.), ungesetzte erben weiter. para darf 0 sein,
 * wenn nur Zeichenattribute gebraucht werden (Spans,
 * Tabellenzellen). depth begrenzt die Rekursion auf 6, damit
 * eine zyklische Elternkette in einem defekten Dokument nicht
 * endlos laeuft; tiefere Ketten werden abgeschnitten.
 */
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

/* Spaltenbreite eines Stils (mit Elternkette), 0 = unbekannt. */
/* Spaltenbreite eines Spaltenstils, mit Elternkette: absolute
 * Breite in Punkten als Rueckgabe, oder relative Breite
 * (style:rel-column-width) ueber relOut, wenn es keine
 * absolute gibt. 0/0 heisst unbekannt; computeTabStops
 * verteilt dann gleichmaessig. Auch hier Rekursionsgrenze 6.
 */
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

/* Gesamtbreite einer Tabelle aus ihrem Stil (style:width),
 * mit Elternkette, 0 = unbekannt. Dient computeTabStops als
 * Zielbreite, wird aber auf die Textbreite begrenzt.
 */
int styleTableWidth(const char *name, int depth)
{
    OdtStyle *st;
    if (!name || !name[0] || depth > 6) return 0;
    st = findStyle(name);
    if (!st) return 0;
    if (st->tableWidthPt) return st->tableWidthPt;
    return styleTableWidth(st->parent, depth + 1);
}

/* Ueberschriften-Ebene aus Stilname/Elternkette (LibreOffice schreibt
 * HTML-h1 als text:p mit Heading-Stil statt text:h). 0 = keine. */
/* Ueberschriften-Ebene aus dem Stilnamen erkennen: LibreOffice
 * schreibt manche Ueberschriften als text:p mit Heading-Stil
 * statt als text:h mit text:outline-level. Gesucht wird
 * "Heading" oder "berschrift" (das Ue von "Ueberschrift" steht
 * in UTF-8 als zwei Bytes im Namen, darum erst ab dem b
 * suchen). Die Ebene ist die letzte Ziffer des Namens (1..6),
 * sonst 1. Gefunden wird auch ueber die Elternkette, weil
 * Automatikstile auf benannten Heading-Stilen aufbauen.
 * Heuristik, keine ODF-Regel: Ein Stil namens "Heading Notiz"
 * wuerde faelschlich als Ueberschrift gelten.
 */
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
/* Der komplette laufende Zustand eines Scan-Laufs. scanXml
 * legt eine einzige statische Instanz an und nullt sie bei
 * jedem Lauf; die Stiltabellen sind davon getrennt global.
 * Gruppen: pushback (ein zurueckgelegtes Byte), Absatz- und
 * Zeichenattribute mit Span-Stapel, Stil-Sammelzustand
 * (curStyle/curListStyle als Indizes, -1 = keiner), Textpuffer,
 * Ueberspring-Tiefe, Bildrahmen, Listen-Zaehler und
 * Tabellen-Zustand. Die Felder werden bei den Gruppen unten
 * einzeln erklaert.
 */
struct Scanner {
/* pushback haelt ein Byte, das schon gelesen, aber noch nicht
 * verarbeitet ist (nach einem ungueltigen UTF-8-Zeichen).
 * -2 heisst leer, weil -1 schon "Dateiende" bedeutet.
 * para/baseChar sind die Attribute des laufenden Absatzes,
 * spanStack die geschachtelten Span-Formatierungen (hoechstens
 * 8 tief; tiefere Spans werden ignoriert und in spanOverflow
 * mitgezaehlt, damit ihre End-Tags die Tiefe nicht senken,
 * siehe handleTag).
 * inPara/paraHasText steuern Leerzeilen, sawDocument merkt,
 * ob ueberhaupt ein ODF-Dokument gesehen wurde (Erfolgskriterium
 * des Hauptpasses).
 */
    int pushback;            /* -2 = leer */
    OdtParaAttr para;
    OdtCharAttr baseChar;    /* aus Absatzstil */
    OdtCharAttr spanStack[8];
    int spanDepth;
    int spanOverflow;        /* ignorierte Spans jenseits der 8 Ebenen */
    int inPara, paraHasText, sawDocument;
    int curStyle;            /* Index in styles[], -1 = keiner */
    int curListStyle;        /* Index in listStyles[], -1 = keiner */
/* Textpuffer: Zeichen werden gesammelt und als Lauf gleicher
 * Formatierung gemeldet, statt jedes Zeichen einzeln zu
 * schicken. 256 Byte sind eine Setzung; laengere Laeufe werden
 * in Stuecken gemeldet, was fuer die Senke gleich aussieht.
 * skipDepth zaehlt geschachtelte Bereiche, deren Inhalt nicht
 * in den Text gehoert (Anmerkungen, Aenderungsverfolgung,
 * Skripte, Bild-Binaerdaten, Textrahmen, Fussnoten).
 * frameDepth/frameW/frameH merken die Masse geschachtelter
 * draw:frame-Elemente (4 Ebenen), damit draw:image darin seine
 * Anzeigegroesse kennt.
 */
    char textBuf[256]; int textLen;
    /* Ueberspringen: Anmerkungen, Aenderungsverfolgung, Skripte,
     * Bild-Binaerdaten (office:binary-data) */
    int skipDepth;
    /* Bilder: draw:frame schachtelt, Groesse je Ebene merken */
    int frameDepth;
    int frameW[4], frameH[4];
/* Listen-Zustand: listDepth ist die aktuelle Schachtelung,
 * listStyleOf/listCounter/listStarted je Ebene der Stil, der
 * laufende Zaehler und ob er schon begonnen hat.
 * pendingList/pendingLabel: Ein text:list-item meldet den
 * naechsten Absatz als Listenpunkt an, das Label wird schon
 * beim list-item formatiert und beim Absatzbeginn uebernommen.
 * lastListStyleOf/lastListCounter merken den Endstand
 * geschlossener Listen, damit text:continue-numbering eine
 * spaetere Liste mit demselben Stil fortsetzen kann.
 */
    /* Listen: Zaehler je Ebene */
    int listDepth;
    OdtListStyle *listStyleOf[MAX_LIST_LEVELS];
    int listCounter[MAX_LIST_LEVELS];
    int listStarted[MAX_LIST_LEVELS];
    int pendingList;         /* naechster Absatz ist Listenpunkt */
    char pendingLabel[16];
    /* Fortsetzung (text:continue-numbering): letzter Stand je Ebene */
    OdtListStyle *lastListStyleOf[MAX_LIST_LEVELS];
    int lastListCounter[MAX_LIST_LEVELS];
/* Tabellen-Zustand: Nur die aeusserste Tabelle (tableDepth 1)
 * wird als Zeilen mit Tabstopps abgebildet; verschachtelte
 * Tabellen werden in die Zelle abgeflacht. nCols und die
 * Spaltenbreiten kommen aus den table:table-column-Angaben
 * vor den Zeilen, tableWidthPt aus dem Tabellenstil.
 * inHeaderRows markiert Kopfzeilen (fett), inRow/rowHasText
 * die laufende Zeile, cellIndex/cellParaCount die Zelle und
 * ihre Absaetze, inCoveredCell eine von einer verbundenen
 * Zelle verdeckte Zelle (Inhalt wird unterdrueckt, der
 * Tabulator bleibt), cellRepeated wiederholte Spalten.
 */
    /* Tabellen (nur aeusserste wird als Zeilen abgebildet) */
    int tableDepth;
    int inHeaderRows;
    int nCols;
    int colWidthPt[ODT_MAX_COLS];
    long colRelWidth[ODT_MAX_COLS];
    int tableWidthPt;
    int inRow, rowHasText, cellIndex, cellParaCount, inCoveredCell;
    int cellRepeated;
};

/* Naechstes Byte: erst das zurueckgelegte, sonst frisch von der
 * Bytequelle. -1 heisst Dateiende. Alle Lesezugriffe des
 * Scanners laufen hierdurch, damit pushback ueberall wirkt.
 */
int nextByte(Scanner *s)
{
    if (s->pushback != -2) { int c = s->pushback; s->pushback = -2; return c; }
    return OdtHostReadByte();
}
/* Ein Byte zuruecklegen. Nur ein Byte Platz; mehr braucht der
 * Scanner nicht, weil nur die UTF-8-Fehlerbehandlung ein
 * fremdes Byte zurueckgeben muss.
 */
void ungetByte(Scanner *s, int c) { s->pushback = c; }

/* Die gerade gueltigen Zeichenattribute: oberster Span, wenn
 * einer offen ist, sonst die des Absatzes. Rueckgabe ist ein
 * Zeiger in den Scanner, damit handleTag ihn auch veraendern
 * kann (Span-Stil anwenden).
 */
OdtCharAttr *curChar(Scanner *s)
{
    return s->spanDepth > 0 ? &s->spanStack[s->spanDepth - 1] : &s->baseChar;
}

/* Gesammelten Text als Lauf an die Senke melden. Wird bei
 * jedem Tag-Wechsel gerufen, damit ein Lauf nie ueber eine
 * Formatierungsgrenze hinweg reicht. Setzt paraHasText (und
 * in Tabellen rowHasText), damit Leerzeilen-/Leerzeilen-Logik
 * weiss, dass Inhalt da war. Leerer Puffer meldet nichts.
 */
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
/* Ein GEOS-Byte in den Textpuffer legen; 0 wird weggelassen
 * (so meldet OdtUnicodeToGeos "weglassen"). Ist der Puffer
 * fast voll, wird er vorher gemeldet. Die Reserve von 2
 * laesst Platz fuer die Nullterminierung in flushText.
 */
void emitGeos(Scanner *s, unsigned char g)
{
    if (g == 0) return;
    if (s->textLen >= (int)sizeof(s->textBuf) - 2) flushText(s);
    s->textBuf[s->textLen++] = (char)g;
}

/* Ein UTF-8-Zeichen lesen und als GEOS-Byte ausgeben; first ist
 * das schon gelesene erste Byte. Die Bitmuster der
 * Startbytes sagen, wie viele Folgebytes kommen (110xxxxx =
 * 1, 1110xxxx = 2, 11110xxx = 3), jedes Folgebyte traegt 6 Bit
 * bei (10xxxxxx). Ungueltige Startbytes oder Folgebytes werden
 * zu '?'; ein fremdes Byte, das kein Folgebyte ist, wird
 * zurueckgelegt, damit es nicht verloren geht. Am Dateiende
 * mitten im Zeichen gibt es ebenfalls '?'.
 */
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

/* Eine XML-Entity nach dem '&' lesen, bis zum ';': die fuenf
 * vordefinierten Namen (amp, lt, gt, quot, apos) und numerische
 * Verweise (&#228; dezimal, &#xE4; hexadezimal) werden in
 * Zeichen umgesetzt, alles andere wird zu '?'. Der Name ist
 * auf 15 Zeichen begrenzt; eine laengere oder nicht mit ';'
 * geschlossene Entity wird abgeschnitten und der Rest als
 * normaler Text gelesen. Numerische Verweise laufen ueber
 * OdtUnicodeToGeos, Umlaute kommen also richtig an.
 */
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

/* Attribut name="wert" aus Tag-Inhalt holen (Name mit Praefix).
 * Der Wert bleibt UTF-8 (fuer href und bullet-char). */
/* Einen Attributwert aus dem Tag-Inhalt holen, z. B.
 * text:style-name="P1". Kein XML-Parser, nur Textsuche: Der
 * Name muss am Anfang oder nach einem Leerzeichen stehen
 * (damit "style-name" nicht in "parent-style-name" trifft)
 * und direkt von =" gefolgt sein. Rueckgabe 1 = gefunden,
 * Wert in out (abgeschnitten auf outSize-1). Grenzen dieser
 * einfachen Suche: nur doppelte Anfuehrungszeichen, nur
 * Leerzeichen als Trenner (kein Tab/Zeilenumbruch vor dem
 * Attribut) und keine Entity-Aufloesung im Wert. Fuer die
 * Ausgabe von LibreOffice/OpenOffice reicht das; hand-
 * geschriebenes XML mit anderen Schreibweisen kann Attribute
 * verlieren.
 */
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
/* Attribut als ganze Zahl lesen, mit Standardwert, wenn es
 * fehlt oder keine Ziffern enthaelt. Nicht-Ziffern werden
 * uebersprungen, ein Minus am Anfang macht die Zahl negativ.
 * Benutzt fuer Ebenen, Wiederholungen, Startwerte und
 * Leerzeichen-Anzahlen.
 */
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
/* Laenge "16pt"/"2.5cm"/"0.65in"/"12" -> halbe Punkte.
 * Auch fuer Bild- und Spaltenmasse (Ergebnis / 2 = Punkte). */
/* Eine ODF-Laenge in halbe Punkte umrechnen: "12pt", "2.5cm",
 * "0.65in", "16" (ohne Einheit = Punkte) und Prozent (von
 * 12 pt, fuer relative Schriftgroessen). Halbe Punkte, weil
 * Schriftgroessen so gespeichert werden; wer Punkte braucht,
 * teilt durch 2. Gerechnet wird in Tausendsteln der Einheit,
 * um ohne Gleitkomma auszukommen: 1 cm = 28,35 pt, 1 Zoll =
 * 72 pt. Nachkommastellen jenseits der dritten werden
 * abgeschnitten. Nicht behandelt: negative Werte und andere
 * Einheiten wie px oder pc (sie fallen auf Punkte zurueck).
 */
int parseSize(const char *v)
{
    long whole = 0, frac = 0, fdiv = 1; const char *p = v;
    while (*p >= '0' && *p <= '9') whole = whole * 10 + (*p++ - '0');
    if (*p == '.') { p++; while (*p >= '0' && *p <= '9') {
        if (fdiv < 1000) { frac = frac * 10 + (*p - '0'); fdiv *= 10; }
        p++; } }
    /* Wert in Tausendstel der Einheit */
    whole = whole * 1000 + frac * 1000 / fdiv;
    if (!strcmp(p, "cm")) whole = whole * 2835 / 100;        /* 1cm=28.35pt */
    else if (!strcmp(p, "mm")) whole = whole * 2835 / 1000;
    else if (!strcmp(p, "in")) whole = whole * 72;
    else if (!strcmp(p, "%")) whole = whole * 12 / 100;      /* von 12pt */
    /* sonst pt (oder ohne Einheit) */
    return (int)(whole * 2 / 1000);
}
/* Farbwert aus fo:color lesen: "#" und sechs Hexziffern
 * RRGGBB. Alles andere laesst col unveraendert.
 * Zwei Farben werden als "automatisch" behandelt:
 * - Schwarz: ist die Standardfarbe von GeoWrite, so entstehen
 *   keine unnoetigen Zeichenformate.
 * - (Fast) Weiss: steht im Original auf dunklem Grund, z. B. in
 *   Tabellenkoepfen. Den Grund uebernimmt der Import nicht, der
 *   Text waere auf weissem Papier unsichtbar.
 */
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
/* Erstes UTF-8-Zeichen eines Attributwerts -> GEOS-Byte. */
/* Erstes UTF-8-Zeichen eines Attributwerts als GEOS-Byte,
 * fuer das Aufzaehlungszeichen (text:bullet-char). Gleiche
 * UTF-8-Zerlegung wie emitUtf8, aber aus einem String statt
 * aus dem Strom. Leerer Wert liefert 0.
 */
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

/* Eigenschaften eines style:style einsammeln. */
/* Eigenschaften eines style:style einsammeln: Die
 * Eigenschafts-Elemente innerhalb des Stils (Absatz-, Text-,
 * Spalten-, Tabellen-Eigenschaften) werden hier ausgewertet
 * und in den aktuellen Tabelleneintrag (curStyle) geschrieben.
 * Ausrichtung: center/end/right/justify, alles andere links.
 * Fett: "bold" oder Gewicht 600-900. Kursiv: italic/oblique.
 * Unterstrichen: alles ausser "none". Schriftgroesse ueber
 * parseSize. Spaltenbreite absolut und relativ, Tabellenbreite
 * absolut. Jede Eigenschaft setzt ihr has-Flag, damit
 * applyStyle "gesetzt" von "geerbt" unterscheiden kann.
 */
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
/* Schriftfarbe: fo:color="#rrggbb". LibreOffice schreibt fuer
 * "automatisch" style:use-window-font-color="true", manchmal
 * zusammen mit einem fo:color; dann gewinnt "automatisch".
 */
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

/* Eine Ebene eines text:list-style einsammeln. */
/* Eine Ebene eines text:list-style einsammeln: Bullet- oder
 * Number-Ebene mit text:level (1-basiert, hier 0-basiert
 * gespeichert). Die Ebene wird vorher genullt, eine spaetere
 * Definition derselben Ebene ersetzt die fruehere komplett.
 * Nummernformat ist das erste Zeichen von style:num-format
 * ('1', 'a', 'A', 'i', 'I'), Startwert, Aufzaehlungszeichen
 * und Praefix/Suffix kommen aus den Attributen.
 */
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

/* Zahl als Buchstaben (1=a) oder roemisch formatieren. */
/* Eine Listennummer formatieren: Buchstaben (a/A) wie in
 * Tabellenkalkulationen (1=a, 26=z, 27=aa, ohne Nullziffer),
 * roemisch (i/I) mit den ueblichen Abzugspaaren (IV, IX, XL
 * usw., begrenzt auf 3999) oder dezimal als Standard. Werte
 * unter 1 werden bei Buchstaben/roemisch auf 1 angehoben,
 * dezimal darf auch 0 oder negativ sein (Startwert 0 in
 * einer Liste). Geschrieben wird ohne Laengenpruefung in out;
 * die Aufrufer geben genug Platz (16 Byte).
 */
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

/* Beschriftung des naechsten Listenpunkts bauen (pendingLabel).
 * Ebene = aktuelle Listentiefe - 1. */
/* Beschriftung des naechsten Listenpunkts in pendingLabel
 * bauen: Ebene ist die aktuelle Listentiefe minus 1. Die
 * Ebenendefinition wird gesucht, notfalls die naechsttiefere
 * definierte, weil nicht jeder Listenstil alle Ebenen
 * definiert. Nummerierung: Praefix + formatierte Zahl +
 * Suffix (Standard "."), dann ein Leerzeichen. Aufzaehlung:
 * das Zeichen aus dem Stil, sonst das GEOS-Aufzaehlungszeichen
 * 0xA5; ein '?' aus der Zeichensatz-Umsetzung faellt ebenfalls
 * auf 0xA5 zurueck. Das Label ist schon GEOS-Text und wird
 * beim Absatzbeginn uebernommen.
 */
void formatListLabel(Scanner *s)
{
    int lvl = s->listDepth > 0 ? s->listDepth - 1 : 0;
    OdtListStyle *ls = lvl < MAX_LIST_LEVELS ? s->listStyleOf[lvl] : 0;
    OdtListLevel *def = 0;
    char num[16];
    if (ls) {
        int i;
        /* Ebenendefinition suchen, notfalls naechsttiefere */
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
        unsigned char b = (def && def->bullet) ? def->bullet : 0xA5; /* Bullet */
        if (b == '?' ) b = 0xA5;
        s->pendingLabel[0] = (char)b;
        s->pendingLabel[1] = ' ';
        s->pendingLabel[2] = 0;
    }
}

/* Tabstopps der aktuellen Tabelle in para eintragen: kumulative
 * Spaltenbreiten, auf die Textbreite skaliert, falls noetig. */
/* Tabstopps einer Tabellenzeile aus den Spaltenbreiten
 * berechnen: Eine Zeile ist ein Absatz, die Zellen trennt je
 * ein Tab, also steht der k-te Tabstopp an der Summe der
 * ersten k Spaltenbreiten. Zielbreite ist die Tabellenbreite
 * aus dem Stil, hoechstens die Textbreite 468 pt. Faelle:
 * nur relative Breiten -> anteilig auf die Zielbreite
 * verteilen; gar keine Breiten -> gleichmaessig; einzelne
 * fehlende Breiten -> Rest gleichmaessig verteilen (mindestens
 * 36 pt je fehlender Spalte); Summe zu breit -> proportional
 * stauchen. Danach kumulieren, mit Mindestbreite 24 pt je
 * Spalte und mindestens 8 pt Abstand zum vorigen Tabstopp,
 * damit keine zwei Tabstopps aufeinanderfallen. Die Werte
 * 36/24/8 sind Setzungen ohne dokumentierte Herleitung.
 * Ergebnis steht in para, die Senke rechnet Punkte in
 * GEOS-Einheiten um.
 */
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
        /* Fehlende Breiten gleichmaessig auf den Rest verteilen */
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
        if (sum > ODT_TEXT_WIDTH_PT) {   /* zu breit: proportional stauchen */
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

/* Absatzbeginn (text:p oder text:h). Zwei Wege: In einer
 * Tabellenzeile ist der Absatz nur Zelleninhalt, kein neuer
 * GeoWrite-Absatz; ausserhalb wird ein Absatz mit Attributen
 * an die Senke gemeldet. heading sagt, ob es ein text:h war;
 * die Ebene kommt aus text:outline-level (auf 1..6 begrenzt).
 * Der Stil (text:style-name) liefert Formatierung und
 * Ausrichtung ueber applyStyle und ggf. die Ueberschriften-
 * Ebene ueber styleHeadingLevel. Ein angemeldeter Listenpunkt
 * (pendingList) wird mit Ebene und Label uebernommen.
 */
void beginPara(Scanner *s, char *tag, int heading)
{
    char val[64];
    /* Absatz in einer Tabellenzelle: kein neuer Absatz, nur
     * Zeichenattribute; Folgeabsaetze derselben Zelle werden
     * mit " / " aneinandergehaengt (dokumentierte Vereinfachung). */
/* Zellenweg: Nur Zeichenattribute neu setzen (Absatzattribute
 * der Zeile bleiben), Kopfzeile macht fett. Folgeabsaetze
 * derselben Zelle werden mit " / " aneinandergehaengt, weil
 * eine Zelle in GeoWrite kein eigener Absatz sein kann
 * (dokumentierte Vereinfachung). Ein Listenpunkt in der Zelle
 * schreibt sein Label als Text. In verdeckten Zellen
 * (inCoveredCell) wird nichts davon ausgegeben.
 */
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
/* Normaler Weg: Attribute frisch aufsetzen, listLevel -1 als
 * "keine Liste", Ueberschriften-Ebene und Stil anwenden,
 * Listenpunkt uebernehmen und den Absatz an die Senke melden.
 * Geschrieben wird dort erst beim ersten Inhalt.
 */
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

/* Absatzende: Text melden, dann der Senke das Ende sagen.
 * Ein leerer Absatz bekommt ein Leerzeichen als Inhalt, damit
 * die Leerzeile in GeoWrite erhalten bleibt und nicht mit dem
 * naechsten Absatz verschmilzt. In einer Tabellenzeile endet
 * nur der Zellenabsatz, die Zeile laeuft weiter.
 */
void endPara(Scanner *s)
{
    flushText(s);
    if (s->inRow) { s->inPara = 0; s->spanDepth = 0; s->spanOverflow = 0; return; }
    if (s->inPara) {
        if (!s->paraHasText) {           /* Leerzeile erhalten */
            emitGeos(s, ' '); flushText(s);
        }
        OdtHostParaEnd();
    }
    s->inPara = 0; s->spanDepth = 0; s->spanOverflow = 0;
}

/* Tabellenzeile beginnen: ein Absatz mit Tabstopps. */
/* Tabellenzeile beginnen: ein Absatz mit Tabstopps aus den
 * Spaltenbreiten, als Tabellenzeile markiert, Kopfzeilen-Flag
 * uebernommen. cellIndex startet bei -1, damit die erste Zelle
 * keinen fuehrenden Tabulator bekommt. Der Absatz wird sofort
 * an die Senke gemeldet, geschrieben wird beim ersten Inhalt.
 */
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

/* Zeile beenden: Text melden, leere Zeile mit einem
 * Leerzeichen erhalten (wie leere Absaetze), Absatzende an
 * die Senke. Danach ist kein Absatz offen, bis die naechste
 * Zeile oder ein normaler Absatz beginnt.
 */
void endRow(Scanner *s)
{
    flushText(s);
    if (!s->rowHasText) { emitGeos(s, ' '); flushText(s); }
    OdtHostParaEnd();
    s->inRow = 0; s->inPara = 0; s->spanDepth = 0; s->spanOverflow = 0;
}

/* Prozent-Kodierung in href aufloesen (Pictures/Bild%201.png). */
/* Prozent-Kodierung im Bildpfad aufloesen: Aus
 * Pictures/Bild%201.png wird Pictures/Bild 1.png, der echte
 * ZIP-Eintragsname. Zwei Hexadezimalziffern nach dem '%'
 * ergeben ein Byte; ungueltige Folgen bleiben unveraendert.
 * Geschrieben wird in denselben Puffer, weil das Ergebnis nie
 * laenger ist als die Eingabe.
 */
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

/* Elemente, deren Inhalt nicht in den Text gehoert:
 * Anmerkungen, Aenderungsverfolgung, Skripte, eingebettete
 * Bild-Binaerdaten (office:binary-data, die Bilder kommen aus
 * Pictures/), eingebettete Objekte, Textrahmen und Fussnoten.
 * Ihr Inhalt wird ueber skipDepth komplett uebersprungen,
 * auch Bilder darin zaehlen nicht mit - in Vorscan und
 * Hauptpass gleich, damit die Bildreihenfolge stimmt.
 */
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

/* Ein Tag auswerten, das Herz des Scanners. tag ist der Inhalt
 * zwischen '<' und '>' (End-Tags beginnen mit '/'), mode der
 * Scan-Modus. Zuerst wird der Elementname herausgeloest (bis
 * zum ersten Leerzeichen oder '/'), dann entscheiden Modus und
 * Name, was geschieht. Die Reihenfolge der Pruefungen ist
 * wichtig: Stile zuerst (sie stehen auch in content.xml),
 * dann Ueberspring-Bereiche, Bilder, Tabellen, Listen,
 * Absaetze/Spans. Unbekannte Tags werden ignoriert, ihr
 * Textinhalt wird aber gelesen, wenn er in einem Absatz steht.
 */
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

/* Dokumentwurzel gesehen: Erfolgskriterium des Hauptpasses.
 * office:document ist die flache Variante (einzelne XML-Datei
 * statt ZIP), wird hier mit akzeptiert.
 */
    if (!endTag && (!strcmp(name, "office:document-content") ||
                    !strcmp(name, "office:document")))
        s->sawDocument = 1;

/* Stile sammeln, in jedem Modus ausser dem Bild-Vorscan (der
 * braucht keine Stile und soll schnell sein). style:style
 * oeffnet einen Tabelleneintrag: Ein schon bekannter Name wird
 * genullt und neu gefuellt, weil content.xml Automatikstile
 * gleichen Namens wie styles.xml-Stile enthalten kann und die
 * spaetere Definition gewinnen soll. Ist die Tabelle voll,
 * bleibt curStyle -1 und der Stil wird ignoriert. Der
 * Elternstil wird gleich mitgespeichert. text:list-style
 * genauso fuer Listenstile. Solange ein Stil offen ist, gehen
 * alle Tags an styleProps/listLevelProps und sonst nirgends
 * hin; das End-Tag schliesst den Sammelzustand. Im
 * MODE_STYLES ist danach Schluss: styles.xml enthaelt keinen
 * Dokumenttext.
 */
    /* --- Stile (styles.xml und Automatikstile in content.xml) --- */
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

/* Ueberspring-Bereiche zaehlen: Jedes oeffnende Skip-Tag
 * erhoeht skipDepth, jedes schliessende senkt sie; solange sie
 * groesser 0 ist, wird jedes Tag ignoriert. Gezaehlt wird ohne
 * Namensvergleich, eine falsch geschachtelte Datei koennte den
 * Zustand also verstellen; gueltiges ODF ist wohlgeformt.
 * Leere Elemente meldet scanXml als Start plus Ende, sie
 * gleichen sich aus.
 */
    /* --- Uebersprungene Bereiche --- */
    if (isSkipTag(name)) {
        if (!endTag) s->skipDepth++;
        else if (s->skipDepth) s->skipDepth--;
        return;
    }
    if (s->skipDepth > 0) return;

/* Bilder: draw:frame traegt die Anzeigemasse (svg:width/
 * height), draw:image darin den ZIP-Pfad (xlink:href).
 * Rahmen schachteln, die Masse je Ebene werden gemerkt (bis 4
 * tief, darueber wird die oberste Ebene wiederverwendet).
 * Ein draw:image ohne internen Pfad (externe URL mit ://,
 * data:-URI oder nur Binaerdaten) wird nicht gemeldet - in
 * Vorscan und Hauptpass gleich, damit die Reihenfolge stimmt.
 * Im Vorscan geht die Referenz an OdtHostImageRef, im
 * Hauptpass das Ereignis an OdtHostImage; paraHasText/
 * rowHasText verhindern ein Leerzeichen hinter dem Bild.
 * Sonstiger Rahmeninhalt (Bildunterschriften, Textrahmen)
 * wird ignoriert. Im MODE_IMAGES ist nach den Bildern Schluss.
 */
    /* --- Bilder --- */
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
                s->paraHasText = 1;   /* kein Leerzeichen hinterm Bild */
                if (s->inRow) s->rowHasText = 1;
            }
        }
        return;
    }
    if (s->frameDepth > 0) return;   /* sonstiger Rahmeninhalt */
    if (mode == MODE_IMAGES) return;

/* Tabellen: Nur die aeusserste Tabelle wird abgebildet.
 * table:table setzt beim Oeffnen Spaltenzaehler und
 * Tabellenbreite zurueck; table:table-column-Angaben vor den
 * Zeilen liefern Anzahl und Breiten der Spalten (mit
 * Wiederholungen, begrenzt auf ODT_MAX_COLS).
 * table:table-header-rows markiert Kopfzeilen,
 * table:table-row beginnt/beendet eine Zeile als Absatz.
 * Zellen: Vor jeder Zelle ausser der ersten steht ein
 * Tabulator, der den Text zum naechsten Tabstopp schiebt;
 * wiederholte Spalten erzeugen am Zellenende die fehlenden
 * Tabulatoren. Verdeckte Zellen (verbundene Zellen) liefern
 * nur ihren Tabulator, keinen Inhalt. Verschachtelte Tabellen
 * (tableDepth > 1) fallen durch alle diese Pruefungen und
 * ihre Zellenabsaetze landen flach in der aeusseren Zelle.
 */
    /* --- Tabellen --- */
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

/* Listen: text:list oeffnet eine Ebene mit ihrem Listenstil
 * (ohne eigenen Stil gilt der der aeusseren Liste).
 * text:continue-numbering setzt den Zaehler vom Endstand der
 * letzten Liste gleichen Stils auf dieser Ebene fort. Beim
 * Schliessen wird der Endstand fuer eine moegliche Fortsetzung
 * gemerkt. text:list-item zaehlt: ausdruecklicher Startwert
 * gewinnt, sonst Startwert des Stils beim ersten Punkt, sonst
 * hochzaehlen; tiefere Ebenen werden zurueckgesetzt, damit
 * Unterlisten neu beginnen. Dann wird das Label formatiert
 * und der naechste Absatz als Listenpunkt angemeldet.
 * text:list-header ist ein Punkt ohne Label und meldet die
 * Anmeldung wieder ab. Listen tiefer als MAX_LIST_LEVELS
 * werden nicht geoeffnet; ihre Punkte zaehlen auf der
 * tiefsten Ebene weiter.
 */
    /* --- Listen --- */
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

/* Absaetze und Spans: text:p/text:h beginnen und beenden
 * Absaetze. text:span und text:a (Link, nur die Formatierung
 * zaehlt, das Ziel wird nicht uebernommen) schieben eine Kopie
 * der aktuellen Zeichenattribute auf den Stapel und wenden
 * ihren Stil darauf an; das End-Tag nimmt sie wieder herunter.
 * Vorher wird der Text gemeldet, damit kein Lauf ueber die
 * Formatgrenze reicht. Ist der Stapel voll (8), wird der Span
 * ignoriert, aber in spanOverflow mitgezaehlt: Sein End-Tag
 * senkt dann nur diesen Zaehler und nicht die Tiefe, sonst
 * wuerde die Formatierung der aeusseren Spans zu frueh
 * abfallen (Regressionstest t14). text:tab,
 * text:line-break und text:s (Leerzeichen, Anzahl in text:c,
 * begrenzt auf 64) erzeugen die entsprechenden Zeichen, aber
 * nur in einem Absatz und nicht in verdeckten Zellen.
 * Ein Umbruch wird '\r', also ein Absatzende: GeoWrite kennt
 * keinen Umbruch innerhalb eines Absatzes, '\n' zeigte es gar
 * nicht an. In Tabellen waere damit die Zeile zerrissen, dort
 * wird er ein Leerzeichen.
 */
    /* --- Absaetze und Spans --- */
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
            } else s->spanOverflow++;   /* ignoriert, aber mitgezaehlt */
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
    /* alles andere: ignorieren */
}

/* Die Scan-Schleife fuer alle drei Modi: Byte fuer Byte lesen,
 * Tags erkennen und an handleTag geben, Textzeichen im
 * Hauptpass ausgeben. Rueckgabe: im Hauptpass 0, wenn ein
 * ODF-Dokument gesehen wurde, sonst 1; Stile- und Bildlauf
 * liefern immer 0, ihr Erfolg ist nicht entscheidend.
 * Der Scanner-Zustand ist eine statische Struktur (Stack zu
 * klein) und wird bei jedem Lauf genullt; die Stiltabellen
 * bleiben absichtlich stehen.
 */
int scanXml(int mode)
{
    static Scanner s; int c; /* static: GEOS-Stack ist klein */
    memset(&s, 0, sizeof(s));
    s.pushback = -2;
    s.para.listLevel = -1;
    s.curStyle = -1;
    s.curListStyle = -1;

/* Hauptschleife bis zum Dateiende. Ein '<' beginnt ein Tag:
 * Bis zum '>' wird gesammelt, Anfuehrungszeichen werden
 * mitgezaehlt, damit ein '>' in einem Attributwert das Tag
 * nicht beendet. Der Tag-Puffer fasst 1023 Zeichen; laengere
 * Tags werden abgeschnitten, Attribute dahinter gehen
 * verloren. Verarbeitungsanweisungen (<?...?>) und
 * Deklarationen/Kommentare (<!...>) werden uebersprungen;
 * ein Kommentar mit '>' darin wuerde frueh enden, der Rest
 * als Text gelesen - in ODF-Dateien aus LibreOffice kommen
 * solche Kommentare nicht vor.
 */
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
/* Leeres Element (<text:tab/>): als Start- und End-Tag an
 * handleTag melden, damit alle Zaehlungen (Skip-Tiefe,
 * Rahmen, Spans) ausgeglichen bleiben. Vor jedem Tag wird im
 * Hauptpass der Text gemeldet, damit Laeufe nicht ueber
 * Tag-Grenzen reichen.
 */
            if (n > 0 && tag[n - 1] == '/') {
                /* leeres Element: Start- und End-Tag melden */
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
/* Textzeichen nur im Hauptpass, in einem Absatz, ausserhalb
 * von Skip-Bereichen, Stilen, Rahmen und verdeckten Zellen.
 * '&' beginnt eine Entity, Zeilenumbrueche im XML-Quelltext
 * sind nur Formatierung und werden verworfen (echte
 * Leerzeichen stehen als text:s oder im Text), alles andere
 * ist ein UTF-8-Zeichen. Text ausserhalb von Absaetzen
 * (Zwischenraum zwischen Elementen) wird ignoriert.
 */
        } else if (mode == MODE_DOCUMENT && s.inPara && !s.skipDepth &&
                   s.curStyle < 0 && s.curListStyle < 0 &&
                   s.frameDepth == 0 && !s.inCoveredCell) {
            if (c == '&') emitEntity(&s);
            else if (c == '\r' || c == '\n') { /* XML-Whitespace im Absatz */ }
            else emitUtf8(&s, c);
        }
    }
/* Am Dateiende offene Reste schliessen: eine nicht beendete
 * Tabellenzeile ordentlich beenden, sonst den letzten Text
 * melden. Ein nicht geschlossener Absatz bekommt kein
 * ParaEnd mehr; der Text ist dann schon geschrieben.
 */
    if (mode == MODE_DOCUMENT) {
        if (s.inRow) endRow(&s);
        else flushText(&s);
    }
    return mode == MODE_DOCUMENT ? (s.sawDocument ? 0 : 1) : 0;
}

/* Die drei oeffentlichen Laeufe aus odtscan.h als duenne
 * Huellen um scanXml mit dem jeweiligen Modus. Der Aufrufer
 * muss vorher den passenden ZIP-Eintrag geoeffnet haben:
 * styles.xml fuer OdtScanStyles, content.xml fuer die beiden
 * anderen. Reihenfolge und Invarianten stehen in odtscan.h.
 */
int OdtScanStyles(void) { return scanXml(MODE_STYLES); }
int OdtScanImages(void) { return scanXml(MODE_IMAGES); }
int OdtScanDocument(void) { return scanXml(MODE_DOCUMENT); }
