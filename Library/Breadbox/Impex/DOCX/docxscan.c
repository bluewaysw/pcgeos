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

/* DOCX-Import fuer GeoWrite (FreeGEOS) - Streaming-Scanner fuer
 * word/document.xml, word/numbering.xml und
 * word/_rels/document.xml.rels. Kein XML-Parser noetig: Tags werden
 * einzeln gelesen, unbekannte uebersprungen. Speicherbedarf konstant.
 *
 * Tabellen: jede Zeile wird ein Absatz, Zellen durch Tab getrennt,
 * Tabstopps aus w:tblGrid (Twips -> Punkt, auf Textbreite skaliert).
 * Mehrere Absaetze in einer Zelle werden mit Leerzeichen verbunden,
 * verschachtelte Tabellen als Text in die Zelle gefaltet.
 * Kopfzeile (w:tblHeader oder erste Zeile mit w:trPr) wird fett.
 *
 * Listen: w:numPr (numId/ilvl) + numbering.xml (abstractNum ->
 * numFmt je Ebene, Startwerte, lvlOverride). Zaehler je Liste/Ebene;
 * tiefere Ebenen werden bei jedem Punkt der hoeheren zurueckgesetzt.
 * Ohne numbering.xml: Aufzaehlungszeichen (wie bisher).
 *
 * Bilder: a:blip r:embed bzw. v:imagedata r:id, Groesse aus
 * wp:extent/a:ext (EMU -> Punkt, 12700 EMU = 1 pt). Verankerte
 * (floatende) Bilder werden wie Inline-Bilder an ihrer Textstelle
 * eingefuegt. mc:Fallback wird uebersprungen (keine Dubletten).
 */
/* Leseanleitung zu dieser Datei:
 * - docxscan.c ist der portable Kern des Imports: ein
 *   Streaming-Scanner, der die XML-Dateien eines DOCX byteweise
 *   liest und Ereignisse an den Host meldet (Vertrag in
 *   docxscan.h). Er baut keinen Baum und haelt nur den Zustand
 *   des aktuellen Absatzes/Laufs, daher konstanter Speicher -
 *   wichtig in GEOS mit seinem kleinen Heap und Stack.
 * - Einstieg ist scanLoop() ganz unten; die drei oeffentlichen
 *   Funktionen DocxScanRels/DocxScanNumbering/DocxScanDocument
 *   rufen ihn nur mit dem passenden Modus auf.
 * - scanLoop liest Tags und Text; handleTag() ist die grosse
 *   Weiche, die jedes Tag deutet (Absatz, Lauf, Tabelle, Liste,
 *   Bild, Eigenschaften). Text zwischen w:t-Tags laeuft ueber
 *   emitUtf8/emitEntity in den Puffer und wird mit flushText()
 *   als GEOS-Text an den Host gegeben.
 * - Der Zustand liegt in der Scanner-Struktur (static in
 *   scanLoop, weil der GEOS-Stack klein ist) plus den
 *   numbering.xml-Tabellen weiter unten, die ueber die beiden
 *   Paesse (Vorscan/Hauptlauf) erhalten bleiben muessen.
 * - Was der Scanner nicht kennt, ueberspringt er. Das ist
 *   Absicht: DOCX enthaelt viel, was GeoWrite nicht darstellen
 *   kann (Schriftarten, Textfelder, Fussnoten ...);
 *   der Text selbst soll trotzdem ankommen.
 * - Die Datei wird in GEOS direkt in imptproc.goc eingebunden
 *   (#include "docxscan.c"), auf dem Host als eigenes Modul
 *   fuer tests/hosttest.c uebersetzt. Darum kein GEOS-Code hier.
 */
#include <string.h>
#include "docxscan.h"

/* 468 pt = Letter-Breite 612 pt minus zweimal 72 pt Rand. Das
 * ist die Satzbreite, die AddPageLayout() in imptproc.goc in
 * den Transfer schreibt; Tabellen und Bilder werden auf diese
 * Breite begrenzt, damit nichts ueber den Rand laeuft. Wer das
 * Seitenlayout dort aendert, muss diesen Wert mitziehen (und
 * DOCX_TEXT_WIDTH in imptproc.goc).
 */
/* Textbreite der Seite in Punkt (Letter 612 - 2x72 Rand, wie
 * AddPageLayout in imptproc.goc). Tabellen/Bilder werden darauf
 * begrenzt. */
#define DOCX_TEXT_WIDTH_PT 468

/* Vorab-Deklarationen aller internen Funktionen. In reinem C
 * waeren sie teilweise entbehrlich, die GOC-Umgebung verlangt
 * sie aber vor der ersten Verwendung (gegenseitige Aufrufe wie
 * flushText <-> ensureRowPara inklusive). Scanner ist hier nur
 * als unvollstaendiger Typ bekannt; die Felder stehen weiter
 * unten bei der Strukturdefinition.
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

/* ---------- Zeichensatz: Unicode -> GEOS (Werte nach Vorlage
 * charset.goc des RTF-Translators, Ansi1252ToGeos) ---------- */
/* Zweck: einen Unicode-Codepoint in das eine Byte des
 * GEOS-Zeichensatzes wandeln (GEOS kennt kein Unicode, Text
 * ist 8-Bit). Eingabe cp, Rueckgabe das GEOS-Byte, 0 fuer
 * "weglassen", '?' fuer alles nicht Darstellbare.
 * Ablauf: ASCII und die Steuerzeichen Tab/Zeilenende gehen
 * unveraendert durch. Alles andere steht in der Tabelle tab:
 * links der Unicode-Codepoint, rechts das GEOS-Byte. Die
 * Werte stammen aus charset.goc des RTF-Translators
 * (Ansi1252ToGeos), also derselben Zuordnung, die GEOS auch
 * beim RTF-Import benutzt - so sehen Umlaute, Anfuehrungs-
 * zeichen, Gedankenstriche usw. in GeoWrite gleich aus wie
 * aus anderen Importen. Die Suche ist linear; die Tabelle
 * ist klein und Text ist ueberwiegend ASCII, das genuegt.
 * Nicht in der Tabelle: z. B. griechische Buchstaben oder
 * Emoji - die werden '?', statt den Import abzubrechen.
 */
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
        {0x20AC,0xDB},   /* Euro = C_EURO_CHAR in char.def */
    };
/* Ab hier die eigentliche Zuordnung: erst der schnelle Weg
 * fuer ASCII (0x20..0x7E) und Tab/CR/LF, dann die Tabelle.
 * Beachte: 0x7F (DEL) faellt bewusst durch und wird '?'.
 */
    unsigned i;
    if (cp >= 0x20 && cp < 0x7F) return (unsigned char)cp;
    if (cp == '\t' || cp == '\n' || cp == '\r') return (unsigned char)cp;
    for (i = 0; i < sizeof(tab)/sizeof(tab[0]); i++)
        if (tab[i].cp == cp) return tab[i].geos;
    if (cp == 0) return 0;
    return '?';
}

/* Listenpraefix: Aufzaehlung je Ebene (• ◦ ▪ als GEOS-Bytes
 * A5/E1/A0-Naeherung) oder Nummer/Buchstabe/Roemisch + ". " */
/* Zweck: das sichtbare Zeichen vor einem Listenpunkt bauen,
 * z. B. Aufzaehlungszeichen + Leerzeichen oder "3. ".
 * Eingabe ist der fertige DocxParaAttr (listKind/listFmt/
 * listNumber/listLevel aus finalizeListPara), Ausgabe der
 * nullterminierte GEOS-Text in buf (mind. 16 Byte) und seine
 * Laenge; 0 heisst kein Praefix.
 * Die Ziffern/Buchstaben entstehen rueckwaerts in tmp (Einer
 * zuerst) und werden am Ende umgedreht nach buf kopiert -
 * der uebliche Trick, weil man die Stellenzahl vorher nicht
 * kennt. Roemische Zahlen sind die Ausnahme: Sie entstehen
 * vorwaerts und werden direkt kopiert (siehe dort).
 */
int DocxFormatListPrefix(const DocxParaAttr *para, char *buf)
{
    int n = para->listNumber, len = 0, i;
    char tmp[16]; int tl = 0;
/* Aufzaehlung: Das Zeichen wechselt mit der Ebene
 * (0xA5 Punkt, 0xE1 kleiner Punkt, 0x2D Bindestrich als
 * Naeherung fuer die Word-Zeichen, die GEOS nicht alle hat).
 * listLevel % 3 wiederholt die drei Zeichen fuer tiefere
 * Ebenen; ein negatives Level (sollte nicht vorkommen)
 * faellt auf das erste Zeichen zurueck.
 */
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
/* Roemische Zahlen: gierig von gross nach klein abziehen
 * (1000 M, 900 CM, ...), so entstehen auch die subtraktiven
 * Formen IV/IX/XL richtig. Begrenzt auf 1..3999, darueber
 * gibt es in dieser Schreibweise nichts mehr. Das Ergebnis
 * steht in rev und wird nach tmp umgedreht, damit es
 * vorwaerts lesbar ist; fuer Kleinschreibung danach noch
 * in Kleinbuchstaben wandeln. Weil tmp hier schon vorwaerts
 * ist, wird es sofort nach buf kopiert und zurueckgegeben,
 * statt unten noch einmal umgedreht zu werden.
 */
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
        /* tmp ist jetzt vorwaerts; unten nicht umdrehen */
        for (i = 0; i < tl; i++) buf[len++] = tmp[i];
        buf[len++] = '.'; buf[len++] = ' '; buf[len] = 0;
        return len;
    } else { /* dezimal */
        if (n < 0) n = 0;
        if (n == 0) tmp[tl++] = '0';
        while (n > 0) { tmp[tl++] = (char)('0' + n % 10); n /= 10; }
    }
    while (tl > 0) buf[len++] = tmp[--tl];
    buf[len++] = '.'; buf[len++] = ' '; buf[len] = 0;
    return len;
}

/* ---------- numbering.xml-Daten (bleiben ueber die Paesse) --- */
/* Daten aus word/numbering.xml, die ueber die Paesse hinweg
 * bleiben muessen. Word trennt zwei Dinge:
 * - abstractNum: die Vorlage einer Liste - je Ebene (0..8)
 *   das Format (bullet/decimal/...) und der Startwert.
 * - num: eine konkrete Liste im Dokument (numId aus w:numPr),
 *   die auf eine Vorlage zeigt und eigene Startwerte
 *   ueberschreiben kann (lvlOverride/startOverride). Der
 *   laufende Zaehler je Ebene liegt hier in NumDef, weil
 *   mehrere Listen dieselbe Vorlage benutzen koennen, aber
 *   getrennt zaehlen muessen.
 * Die Obergrenzen (48 Vorlagen, 64 Listen, 9 Ebenen) sind
 * feste Arrays statt dynamischem Speicher: In GEOS ist das
 * vorhersagbar, und mehr Listen hat ein normales Dokument
 * nicht. Was darueber liegt, wird still ignoriert bzw.
 * zaehlt als Aufzaehlung weiter (finalizeListPara).
 * id/numId = -1 heisst "Platz frei"; DocxResetNumbering und
 * DocxScanNumbering setzen alle Plaetze darauf zurueck.
 * numberingLoaded merkt, ob es ueberhaupt eine numbering.xml
 * gab; ohne sie bleibt jede Liste eine Aufzaehlung.
 */
#define MAX_ABSTRACT 48
#define MAX_NUMS     64
#define MAX_LEVELS   9
typedef struct {
    int id;                       /* abstractNumId, -1 = frei */
    unsigned char fmt[MAX_LEVELS];
    short start[MAX_LEVELS];
} AbstractNum;
typedef struct {
    int numId;                    /* -1 = frei */
    int abstractId;
    short overrideStart[MAX_LEVELS]; /* -1 = keiner */
    short counter[MAX_LEVELS];
    unsigned char started[MAX_LEVELS];
} NumDef;
static AbstractNum abstracts[MAX_ABSTRACT];
static NumDef numDefs[MAX_NUMS];
static int numberingLoaded;

/* Vorlage zur abstractNumId suchen; mit create=1 bei Bedarf
 * einen freien Platz belegen. Rueckgabe 0, wenn nicht
 * gefunden und nicht angelegt (oder Tabelle voll). Die
 * lineare Suche genuegt bei hoechstens 48 Eintraegen.
 * Wichtig: Ein neu belegter Platz behaelt die Format-/
 * Startwerte, die DocxScanNumbering vorher eingetragen hat
 * (UNKNOWN/1); findAbstract setzt nur die id.
 */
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
/* Wie findAbstract, aber fuer konkrete Listen (numId).
 * Beim Anlegen werden abstractId auf -1 (noch keine Vorlage
 * bekannt) und alle overrideStart auf -1 (kein eigener
 * Startwert) gesetzt; Zaehler/started stehen schon auf 0,
 * weil die Tabellen statisch und damit nullinitialisiert
 * sind bzw. DocxScanDocument sie zuruecksetzt.
 */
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

/* ---------- styles.xml-Daten (nur Schriftfarben) ---------- */
/* Schriftfarben der Formatvorlagen aus word/styles.xml. Word
 * faerbt damit z. B. Ueberschriften und Hyperlinks blau, ohne
 * dass am Text selbst eine Farbe steht.
 * Je Vorlage werden nur Kennung (w:styleId), Grundlage
 * (w:basedOn) und Farbe behalten. Statt der Namen steht eine
 * 32-Bit-Pruefzahl in der Tabelle (styleHash): 12 Byte je
 * Vorlage, und lange Namen muessen nicht gekuerzt werden.
 * - styleDefaults: Farbe aus w:docDefaults, gilt fuer alles
 * - styleDefaultId: Standard-Absatzvorlage (w:default="1"),
 *   gilt fuer Absaetze ohne w:pStyle
 * Mehr als MAX_COLOR_STYLES Vorlagen fallen still weg, der Text
 * bleibt dann schwarz.
 */
#define MAX_COLOR_STYLES 200
typedef struct {
    unsigned long id;             /* styleHash(w:styleId) */
    unsigned long base;           /* styleHash(w:basedOn), 0 = keine */
    DocxColor color;
} ColorStyle;
static ColorStyle colorStyles[MAX_COLOR_STYLES];
static int colorStyleCount;
static DocxColor styleDefaults;
static unsigned long styleDefaultId;

/* Pruefzahl eines Vorlagennamens, h = h * 31 + Zeichen (als
 * Schieben und Abziehen geschrieben). 0 heisst "keine Vorlage"
 * und kommt deshalb als Ergebnis nicht vor. */
unsigned long styleHash(const char *id)
{
    unsigned long h = 7;
    while (*id) h = (h << 5) - h + (unsigned char)*id++;
    return h ? h : 1;
}

/* Schriftfarbe der Vorlage id nach col holen. Nennt die Vorlage
 * selbst keine Farbe, gilt die ihrer Grundlage usw. (hoechstens
 * 10 Stufen, damit eine fehlerhafte Datei mit einem Kreis nicht
 * haengen bleibt). Ohne Treffer bleibt col unveraendert.
 */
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

/* Farbe eintragen (auch fuer docold.c).
 * Zwei Farben werden als "automatisch" behandelt:
 * - Schwarz: ist die Standardfarbe von GeoWrite, so entstehen
 *   keine unnoetigen Zeichenformate.
 * - (Fast) Weiss: steht in Word auf dunklem Grund, z. B. in
 *   Tabellenkoepfen. Den Grund uebernimmt der Import nicht, der
 *   Text waere auf weissem Papier unsichtbar.
 */
void DocxSetColor(DocxColor *col, int red, int green, int blue)
{
    col->red = (unsigned char)red; col->green = (unsigned char)green;
    col->blue = (unsigned char)blue;
    col->state = DOCX_COLOR_RGB;
    if ((!red && !green && !blue) || (red > 240 && green > 240 && blue > 240))
        col->state = DOCX_COLOR_AUTO;
}

/* Farbwert aus w:color w:val lesen: "auto" oder sechs
 * Hexziffern RRGGBB. Alles andere laesst col unveraendert.
 */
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
/* Die Scan-Modi von scanLoop: Haupttext, Beziehungen
 * (document.xml.rels), Nummerierung (numbering.xml) und
 * Formatvorlagen (styles.xml, nur Farben).
 * Der Vorscan ist kein eigener Modus, sondern MODE_DOCUMENT
 * mit imagesOnly=1 (in scanLoop als mode 3 uebergeben).
 */
#define MODE_DOCUMENT 0
#define MODE_RELS     1
#define MODE_NUMBERING 2
#define MODE_STYLES   4      /* 3 ist der Vorscan, siehe scanLoop */

/* Der gesamte Zustand eines Scan-Durchlaufs. Alles, was der
 * Scanner sich zwischen zwei Tags merken muss, steht hier;
 * es gibt keine weiteren globalen Variablen ausser den
 * numbering-Tabellen oben.
 * - mode/imagesOnly: welcher Scan laeuft; imagesOnly ist der
 *   Vorscan, der nur Bilder meldet.
 * - pushback: 1-Byte-Rueckgabepuffer fuer nextByte/ungetByte,
 *   -2 heisst leer (-1 waere schon "Dateiende").
 * - para/run: Absatz- und Laufformat des aktuellen Absatzes
 *   bzw. Laufs (w:pPr bzw. w:rPr fuellen sie).
 * - inPara/inRun/inText: wo wir gerade sind. Nur Text
 *   innerhalb von w:t zaehlt; alles andere ist Markup.
 * - inParaPr/inRunPr und prDepth: in Eigenschaften-Bloecken
 *   (w:pPr, w:rPr, w:tblPr ...). prDepth zaehlt alle *Pr-
 *   Bloecke mit, damit z. B. ein w:tab in den Tabstopp-
 *   Definitionen nicht als Tab-Zeichen im Text landet.
 * - fallbackDepth: in mc:Fallback. Word legt dort eine
 *   Ersatzdarstellung desselben Bildes ab; ohne Ueberspringen
 *   kaeme jedes Bild doppelt.
 * - delDepth: in w:del (geloeschter Text der Aenderungs-
 *   verfolgung). Geloeschtes gehoert nicht ins Dokument.
 * - paraNumId/paraListFinalized/styleIsList: Listeninfo des
 *   aktuellen Absatzes; finalized verhindert, dass der
 *   Zaehler zweimal weiterzaehlt (pPr-Ende und Absatzende
 *   rufen beide finalizeListPara).
 * - Tabellenfelder: tableDepth (nur Ebene 1 wird Zeilen-
 *   Absatz, Verschachteltes wird Text), gridCols/gridCount
 *   (Spaltenbreiten aus w:tblGrid in Twips, 1/20 pt),
 *   cellWidths (Ersatz aus den w:tcW der ersten Zeile),
 *   firstRow/rowHeader/rowHasTrPr (Kopfzeile fett),
 *   rowStarted (Zeilen-Absatz schon gemeldet?),
 *   cellIndex/curSpan/prevSpan (Spaltenposition inkl.
 *   verbundener Zellen w:gridSpan), pendingTabs/pendingSpace
 *   (Trennzeichen, die erst bei Inhalt ausgegeben werden).
 * - extentWpt/extentHpt: Bildgroesse aus wp:extent/a:ext in
 *   Punkt, gemerkt bis zum folgenden a:blip/v:imagedata.
 * - curAbstractId/curLvl/curNumId/curOverrideLvl: Position
 *   im numbering.xml-Scan (in welcher Vorlage/Liste/Ebene).
 * - emptyTag: das aktuelle Tag ist ein leeres Element (<x/>),
 *   es folgt also kein End-Tag.
 * - paraColor: Schriftfarbe der Absatzvorlage; jeder Lauf des
 *   Absatzes beginnt damit.
 * - changeDepth: in w:rPrChange/w:pPrChange. Dort steht das
 *   alte Format vor einer verfolgten Aenderung; dessen Farbe
 *   darf die neue nicht ueberschreiben.
 * - curStyle/inDefaults/inCondFmt: Position im styles.xml-Scan
 *   (Index in colorStyles oder -1, in w:docDefaults, in den
 *   bedingten Formaten einer Tabellenvorlage).
 * - textBuf/textLen: Puffer fuer den laufenden Text; wird
 *   bei jedem Tag und bei Fuellung mit flushText abgegeben,
 *   damit der Host Text immer mit dem Format des Laufs
 *   bekommt, zu dem er gehoert.
 */
struct Scanner {
    int mode, imagesOnly;
    int pushback;            /* -2 = leer */
    DocxParaAttr para;
    DocxCharAttr run;
    int inPara, inRun, inText, inParaPr, inRunPr, sawDocument;
    int prDepth;             /* in irgendwelchen *Pr-Eigenschaften */
    int fallbackDepth;       /* mc:Fallback (Dubletten vermeiden) */
    int delDepth;            /* geloeschter Text (Aenderungsverfolgung) */
    /* Liste des aktuellen Absatzes */
    int paraNumId, paraListFinalized, styleIsList;
    /* Tabelle (nur aeusserste Ebene wird Zeilen-Absatz) */
    int tableDepth, inGrid, inTrPr, inTcPr;
    int gridCols[16], gridCount;         /* Twips */
    int firstRow, rowHeader, rowHasTrPr, rowStarted;
    int cellIndex, cellParaCount, curSpan, prevSpan;
    int pendingTabs;                     /* Tab-Trenner vor Zelle */
    int pendingSpace;                    /* Absatztrenner in Zelle */
    int cellWidths[16], cellWidthCount;  /* tcW der 1. Zeile, Twips */
    /* Bild */
    int extentWpt, extentHpt;
    /* numbering.xml-Scan */
    int curAbstractId, curLvl, curNumId, curOverrideLvl;
    /* Schriftfarbe */
    int emptyTag, changeDepth;
    DocxColor paraColor;
    int curStyle, inDefaults, inCondFmt;
    char textBuf[256]; int textLen;
};

/* Naechstes Eingabebyte holen: erst den Rueckgabepuffer
 * leeren, sonst den Host fragen (ZIP-Eintrag). -1 = Ende.
 * ungetByte legt ein Byte zurueck; gebraucht wird das nur
 * in emitUtf8, wenn ein Byte doch nicht zur UTF-8-Sequenz
 * gehoerte und normal weiterverarbeitet werden muss.
 */
int nextByte(Scanner *s)
{
    if (s->pushback != -2) { int c = s->pushback; s->pushback = -2; return c; }
    return DocxHostReadByte();
}
void ungetByte(Scanner *s, int c) { s->pushback = c; }

/* Trennzeichen (Tab vor Zelle / Leerzeichen zwischen Zellabsaetzen)
 * erst ausgeben, wenn wirklich Inhalt folgt. */
/* Zweck: vorgemerkte Trennzeichen einer Tabelle ausgeben -
 * Tabs vor der naechsten Zelle, Leerzeichen zwischen zwei
 * Absaetzen derselben Zelle. Sie werden erst hier, also bei
 * wirklichem Inhalt, ausgegeben, damit leere Zellen/Absaetze
 * keine ueberfluessigen Trenner erzeugen (Ausnahme: leere
 * Zelle, siehe tc-Endtag in handleTag). Ausgegeben wird mit
 * neutralem Zeichenformat, damit ein Tab nicht fett/kursiv
 * des Nachbarlaufs erbt. Im Vorscan (imagesOnly) faellt alles
 * weg, dort zaehlt nur die Bildreihenfolge.
 */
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

/* Zweck: den gesammelten Textpuffer als einen Textlauf an
 * den Host geben und leeren. Aufgerufen vor jedem Tag, am
 * Lauf-/Absatzende und wenn der Puffer voll ist - so bleibt
 * die Reihenfolge Text/Bild/Trennzeichen erhalten und jeder
 * Lauf behaelt sein Format.
 * In mc:Fallback und w:del wird der Text verworfen statt
 * gemeldet. In einer Tabelle wird vorher sichergestellt,
 * dass der Zeilen-Absatz gemeldet ist (ensureRowPara) und
 * die Trennzeichen vor diesem Inhalt stehen (emitPendingSep).
 */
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
/* Ein fertiges GEOS-Byte in den Textpuffer legen; 0 heisst
 * weglassen (DocxUnicodeToGeos). Ist der Puffer fast voll,
 * wird er vorher abgegeben - ein Zeichen geht dabei nie
 * verloren, der Host bekommt nur zwei Laeufe statt einem.
 */
void emitGeos(Scanner *s, unsigned char g)
{
    if (g == 0) return;
    if (s->textLen >= (int)sizeof(s->textBuf) - 2) flushText(s);
    s->textBuf[s->textLen++] = (char)g;
}

/* UTF-8-Sequenz ab erstem Byte dekodieren und ausgeben. */
/* Zweck: eine UTF-8-Sequenz dekodieren, deren erstes Byte
 * schon gelesen ist, und das Zeichen als GEOS-Byte ausgeben.
 * DOCX-XML ist UTF-8; GEOS-Text ist 8-Bit, darum dieser
 * Schritt fuer jedes Textzeichen.
 * Ablauf: Aus den obersten Bits des ersten Bytes ergibt sich,
 * wie viele Folgebytes (je 10xxxxxx) noch kommen; ihre
 * jeweils 6 Nutzbits werden an den Codepoint angehaengt.
 * Ungueltiges (falsches Startbyte, fehlendes Folgebyte)
 * wird zu '?' und der Scanner macht weiter, statt das ganze
 * Dokument abzulehnen. Ein Byte, das nicht zur Sequenz
 * passte, geht per ungetByte zurueck in den Strom.
 */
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

/* Entity nach '&' aufloesen (bis ';'), ausgeben. */
/* Zweck: eine XML-Entity nach dem '&' aufloesen (bis zum
 * ';') und als GEOS-Byte ausgeben: die fuenf vordefinierten
 * (amp/lt/gt/quot/apos) und numerische (&#228; bzw. &#xE4;),
 * die ueber DocxUnicodeToGeos laufen. Unbekannte Entities
 * werden '?'. Der Name ist auf 15 Zeichen begrenzt; laengere
 * sind in DOCX nicht zu erwarten und wuerden als '?' enden.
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
        emitGeos(s, DocxUnicodeToGeos(cp));
    } else emitGeos(s, '?');
}

/* Attribut name="..." (oder name='...') aus Tag-Inhalt holen.
 * Der Name muss an einer Wortgrenze stehen (Leerzeichen davor),
 * damit z. B. "Id" nicht in "r:id" oder "Target" nicht in
 * "TargetMode" trifft. */
/* Zweck: den Wert eines Attributs aus dem Tag-Inhalt holen,
 * z. B. w:val="center" oder r:embed="rId5". Rueckgabe 1 und
 * Wert in out (nullterminiert, auf outSize begrenzt), sonst 0.
 * Das ist bewusst kein XML-Parser, sondern eine Textsuche mit
 * zwei Schutzregeln: Der Name muss an einer Wortgrenze
 * stehen (Taganfang oder Leerzeichen/Tab davor) und direkt
 * von =" oder =' gefolgt sein. So trifft "Id" nicht das
 * "id" in "r:id" und "Target" nicht "TargetMode". Beide
 * Anfuehrungszeichen werden akzeptiert, weil Generatoren
 * beide schreiben duerfen.
 * Grenze des Verfahrens: Ein Attributwert, der zufaellig
 * ' name="..."' enthaelt, koennte falsch treffen; in den
 * hier gelesenen Attributen (IDs, Zahlen, Stilnamen) kommt
 * das praktisch nicht vor.
 */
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
/* Kurzform fuer das haeufigste Attribut: w:val, ersatzweise
 * val ohne Namensraum (manche Generatoren lassen das Praefix
 * weg). attrLong/attrValInt darunter lesen Zahlenwerte:
 * attrLong sucht das genannte Attribut und wandelt die
 * Ziffern (mit optionalem Minus) in eine Zahl; alles andere
 * im Wert wird uebersprungen, ohne Ziffern gilt der
 * Vorgabewert dflt. attrValInt ist dasselbe fuer w:val/val.
 */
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
/* Wahrheitswert eines Schalters wie w:b oder w:tblHeader:
 * Ohne w:val heisst das Element "an" (Word schreibt dann nur
 * <w:b/>), mit w:val="false"/"0"/"off" heisst es "aus" -
 * so kann ein Lauf eine vom Stil geerbte Fettschrift wieder
 * abschalten. Alles andere gilt als an.
 */
int boolVal(const char *tag)  /* w:b / w:b w:val="false" */
{
    char buf[16];
    if (!attrVal(tag, buf, sizeof(buf))) return 1;
    return strcmp(buf, "false") && strcmp(buf, "0") && strcmp(buf, "off");
}

/* Tabstopps berechnen: Die Position der Spaltengrenze ist
 * die Summe der Breiten davor, von Twips in Punkt geteilt.
 * Ist die Tabelle breiter als die Satzbreite (468 pt),
 * werden alle Positionen proportional gestaucht, damit die
 * letzte Spalte noch auf die Seite passt. Mindestabstand
 * 6 pt je Spalte und hoechstens bis 12 pt vor dem rechten
 * Rand, damit schmale/kaputte Angaben keine unbrauchbaren
 * Tabstopps geben; diese Grenzwerte sind Erfahrungswerte.
 * Nur streng wachsende Positionen werden uebernommen, weil
 * GeoWrite Tabstopps in aufsteigender Reihenfolge erwartet.
 * cum laeuft als Summe der bisherigen Breiten mit; beachte,
 * dass es erst nach der Positionsberechnung erhoeht wird,
 * posTwips also die Grenze hinter Spalte i ist.
 */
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

/* Tabellenzeile als Absatz melden (beim ersten Inhalt), Tabstopps
 * aus tblGrid bzw. tcW der ersten Zeile, auf Textbreite skaliert. */
/* Zweck: die aktuelle Tabellenzeile als Absatz an den Host
 * melden, sobald ihr erster Inhalt ansteht (Text oder Bild).
 * Vorher ist nicht bekannt, ob die Zeile ueberhaupt Inhalt
 * hat und ob sie Kopfzeile ist; rowStarted sorgt dafuer,
 * dass die Meldung nur einmal je Zeile kommt. Im Vorscan
 * gibt es keine Absaetze, dort kehrt die Funktion sofort
 * zurueck.
 * Der Absatz bekommt isTableRow/inTableCell gesetzt (Host:
 * kein Listenpraefix, Tabstopps setzen) und forceBold fuer
 * die Kopfzeile: entweder ausdruecklich w:tblHeader oder -
 * als Naeherung - die erste Zeile, wenn sie Eigenschaften
 * (w:trPr) hat. Diese Heuristik ist eine Annahme, kein
 * Word-Standard; sie trifft die ueblichen Tabellen mit
 * formatierter erster Zeile.
 */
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
/* Spaltenbreiten waehlen: bevorzugt w:tblGrid (die
 * Spaltendefinition der Tabelle), sonst die w:tcW-Breiten
 * der ersten Zeile. Beides in Twips (1/20 Punkt). Mit
 * weniger als zwei Spalten gibt es keine Tabstopps; eine
 * einspaltige Tabelle ist einfach Text.
 */
    if (s->gridCount >= 2) { widths = s->gridCols; n = s->gridCount; }
    else { widths = s->cellWidths; n = s->cellWidthCount; }
    DocxSetTabs(&pa, widths, n);
    DocxHostParaBegin(&pa);
}

/* Liste des Absatzes abschliessen (nach pPr): Format aus
 * numbering.xml, Zaehler fortschreiben, Attribute erneut melden. */
/* Zweck: die Listenangaben eines Absatzes abschliessen,
 * sobald seine Eigenschaften (w:pPr) komplett gelesen sind,
 * und das Ergebnis erneut als DocxHostParaBegin melden.
 * Erst hier stehen numId und Ebene fest, also kann erst hier
 * in numbering.xml nachgeschlagen und der Zaehler
 * fortgeschrieben werden.
 * Ablauf: Nur einmal je Absatz (paraListFinalized), nie im
 * Vorscan (der darf nicht zaehlen, sonst stuende der
 * Hauptlauf bei falschen Nummern). Ein Absatz, der nur ueber
 * seinen Stil als Liste erkennbar ist (styleIsList, z. B.
 * ListParagraph ohne w:numPr), wird Ebene 0. Ohne
 * numbering.xml oder ohne Treffer bleibt es bei der Vorgabe
 * Aufzaehlung. Mit Treffer entscheidet das Format der Ebene:
 * NONE = kein Zeichen, bullet = Aufzaehlung, sonst Nummer
 * mit Zaehler: Erster Punkt einer Ebene startet beim
 * Startwert (lvlOverride vor abstractNum-Start vor 1),
 * jeder weitere zaehlt eins hoch. Tiefere Ebenen werden
 * zurueckgesetzt, damit eine Unterliste beim naechsten
 * Oberpunkt wieder von vorn beginnt - so zaehlt auch Word.
 * Ebenen ueber 8 werden auf 8 begrenzt (Word kennt 0..8).
 */
void finalizeListPara(Scanner *s)
{
    int lvl = s->para.listLevel;
    if (s->paraListFinalized || s->imagesOnly) return;
    s->paraListFinalized = 1;
/* w:numId w:val="0" heisst "ausdruecklich keine Liste": Word und
 * LibreOffice schalten damit bei einem Absatz (oft Ueberschriften)
 * die Liste der Vorlage ab. */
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
    s->para.listKind = DOCX_LIST_BULLET;   /* Vorgabe ohne numbering */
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

/* Zweck: ein Bild-Tag melden - a:blip mit r:embed (DrawingML,
 * der Normalfall) oder v:imagedata mit r:id (aelteres VML).
 * Die vorher gemerkte Groesse aus wp:extent/a:ext geht mit;
 * danach wird sie zurueckgesetzt, damit das naechste Bild
 * nicht die Masse des vorigen erbt.
 * In mc:Fallback und w:del wird nichts gemeldet (Ersatzbild
 * bzw. geloeschtes Bild). Vor dem Bild wird der Textpuffer
 * abgegeben und in Tabellen Zeilen-Absatz plus Trennzeichen
 * sichergestellt, damit das Bild an der richtigen Stelle im
 * Textfluss landet. Ob das Bild dekodierbar ist, entscheidet
 * spaeter der Host; der Scanner meldet nur die Beziehung.
 */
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

/* Zweck: ein einzelnes Tag deuten - die zentrale Weiche des
 * Scanners. Eingabe ist der Tag-Inhalt ohne die spitzen
 * Klammern, z. B. 'w:p', '/w:p' (End-Tag) oder
 * 'w:jc w:val="center"'. Leere Elemente (<w:br/>) hat
 * scanLoop vorher in Start-Tags verwandelt.
 * Zuerst wird der Name bis zum ersten Leerzeichen/Schraeg-
 * strich ausgeschnitten. Das Namensraum-Praefix (w:, a:, wp:
 * ...) wird abgeschnitten, weil nur der lokale Name die
 * Bedeutung traegt und Generatoren die Praefixe frei waehlen
 * duerfen. Einzige Ausnahme: mc:Fallback muss als Ganzes
 * erkannt werden, weil es auch ein w:fallback geben koennte
 * und nur die Markup-Compatibility-Variante die Dublette ist.
 * Danach verzweigt die Funktion nach Scan-Modus: Beziehungen,
 * Nummerierung oder Haupttext. Unbekannte Tags fallen am
 * Ende einfach durch und werden ignoriert.
 */
void handleTag(Scanner *s, char *tag)
{
    /* tag ohne < > ; fuehrendes '/' = End-Tag, '/' am Ende = leer */
    int endTag = (tag[0] == '/');
    char *name = tag + (endTag ? 1 : 0);
    char nameBuf[32]; int ni = 0;
    char val[96];
    while (name[ni] && name[ni] != ' ' && name[ni] != '/' &&
           name[ni] != '\t' && ni < 31) {
        nameBuf[ni] = name[ni]; ni++;
    }
    nameBuf[ni] = 0; name = nameBuf;
    /* Namensraum-Praefix abschneiden (w:p -> p), ausser wo der
     * Praefix die Bedeutung traegt (mc:Fallback). */
    if (!strcmp(name, "mc:Fallback")) {
        if (!endTag) s->fallbackDepth++;
        else if (s->fallbackDepth) s->fallbackDepth--;
        return;
    }
    { char *colon = strchr(name, ':'); if (colon) name = colon + 1; }

/* Modus Beziehungen (word/_rels/document.xml.rels): Jedes
 * Relationship-Element liefert Id und Target; beides geht an
 * DocxHostRel. Der Host merkt sich die Zuordnung, damit er
 * spaeter zu r:embed="rId5" die Datei media/image1.png im
 * ZIP findet. TargetMode="External" wird hier nicht
 * ausgewertet; externe Ziele erkennt der Host am Ziel selbst
 * (ResolveMediaPath in imptproc.goc).
 */
    if (s->mode == MODE_RELS) {
        if (!endTag && !strcmp(name, "Relationship")) {
            char id[64], target[160];
            if (attrGet(tag, "Id", id, sizeof(id)) &&
                attrGet(tag, "Target", target, sizeof(target)))
                DocxHostRel(id, target);
        }
        return;
    }
/* Modus Nummerierung (word/numbering.xml): Der Scanner
 * merkt sich, in welcher Vorlage (abstractNum), Liste (num)
 * und Ebene (lvl/lvlOverride) er gerade ist, und traegt die
 * gefundenen Werte in die Tabellen ein:
 * - abstractNumId im num-Block verbindet Liste und Vorlage.
 * - numFmt je Ebene wird auf die DOCX_FMT_...-Werte
 *   abgebildet; unbekannte Zaehlformate (z. B. japanische
 *   Zahlen) werden dezimal, statt die Liste zu verlieren.
 *   Die Teilstring-Pruefung auf "Roman"/"Letter" faengt
 *   Varianten wie "upperLetter" schon oben ab und dient als
 *   Netz fuer Schreibweisen mit Zusatz.
 * - start ist der Startwert der Ebene in der Vorlage,
 *   startOverride der eigene Startwert einer konkreten
 *   Liste (geht in finalizeListPara vor).
 * Achtung bei "num": Das Element heisst auch in anderen
 * Zusammenhaengen so; nur ausserhalb einer abstractNum
 * (curAbstractId < 0) ist es eine konkrete Liste.
 */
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
            else fmt = DOCX_FMT_DECIMAL;  /* sonstige Zaehlformate */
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

/* Modus Formatvorlagen (word/styles.xml): je w:style einen
 * Eintrag in colorStyles anlegen und w:basedOn und w:color
 * eintragen. w:color ausserhalb eines w:style gehoert zu
 * w:docDefaults. Die bedingten Formate der Tabellenvorlagen
 * (w:tblStylePr, z. B. weisse Kopfzeile) bleiben aussen vor.
 */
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

/* Leere Behaelter (<w:rPr/>, <w:shd .../>, <w:del .../>) haben
 * kein End-Tag. Die Zaehler prDepth/delDepth unten wuerden fuer
 * sie nur hoch- und nie wieder heruntergezaehlt; danach fehlten
 * alle Tabs und Zeilenumbrueche (prDepth) oder sogar der ganze
 * weitere Text (delDepth). Sie enthalten nichts, also weg.
 */
    if (s->emptyTag &&
        (!strcmp(name, "shd") || !strcmp(name, "del") ||
         !strcmp(name, "rPr") || !strcmp(name, "pPr") ||
         !strcmp(name, "tblPr") || !strcmp(name, "tcPr") ||
         !strcmp(name, "sectPr") || !strcmp(name, "numPr") ||
         !strcmp(name, "rPrChange") || !strcmp(name, "pPrChange")))
        return;

/* Modus Haupttext (word/document.xml). Die Reihenfolge der
 * Zweige ist wichtig: Eigenschaften-Bloecke (pPr/rPr/tblPr/
 * sectPr/numPr/shd) und Tabellen-Tags werden vor den
 * allgemeinen Absatz-/Lauf-Tags geprueft, und Tags mit
 * gleichem lokalen Namen aus verschiedenen Namensraeumen
 * (z. B. a:ext und wp:extent) werden gemeinsam behandelt.
 * sawDocument merkt sich, ob ueberhaupt ein document-Element
 * kam; scanLoop macht daraus die Fehler-Rueckgabe.
 */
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
/* Tabellenanfang/-ende. Nur die aeusserste Tabelle
 * (tableDepth 0 -> 1) setzt Spalten/Zeilen-Zustand zurueck
 * und wird in Zeilen-Absaetze umgesetzt. Eine verschachtelte
 * Tabelle wird als Text in die umgebende Zelle gefaltet:
 * pendingSpace trennt sie vom bisherigen Zellinhalt, ihre
 * Zeilen/Zellen erzeugen keine eigenen Absaetze (die
 * tr/tc-Zweige unten verlangen tableDepth == 1), ihr Text
 * laeuft aber normal durch flushText.
 */
    else if (!strcmp(name, "tbl")) {
        if (!endTag) {
            if (s->tableDepth == 0) {
                s->gridCount = 0; s->cellWidthCount = 0;
                s->firstRow = 1; s->rowStarted = 0;
                s->pendingTabs = 0; s->pendingSpace = 0;
            } else if (!s->imagesOnly) {
                s->pendingSpace = 1;  /* verschachtelt: als Text falten */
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
/* Zeilenanfang/-ende der aeussersten Tabelle. Am Anfang wird
 * der Zeilenzustand zurueckgesetzt (Spalte 0, noch keine
 * Kopfzeile, Absatz noch nicht gemeldet). Am Ende: Eine
 * voellig leere Zeile wird als leerer Absatz erhalten
 * (Zeilen-Absatz melden und ein Leerzeichen als Inhalt,
 * damit der Host den Absatz auch anlegt), sonst nur das
 * Absatzende melden. firstRow faellt danach weg, damit
 * Kopfzeilen-Heuristik und tcW-Sammlung nur fuer Zeile 1
 * gelten.
 */
    else if (!strcmp(name, "tr") && s->tableDepth == 1) {
        if (!endTag) {
            s->cellIndex = 0; s->prevSpan = 1;
            s->rowHeader = 0; s->rowHasTrPr = 0; s->rowStarted = 0;
            s->pendingTabs = 0; s->pendingSpace = 0;
        } else {
            if (!s->imagesOnly) {
                if (!s->rowStarted) {
                    /* leere Zeile als leerer Absatz erhalten */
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
/* Zellenanfang/-ende. Vor jeder Zelle ausser der ersten
 * werden so viele Tabs vorgemerkt, wie die vorige Zelle
 * Spalten breit war (prevSpan aus w:gridSpan): Der Text der
 * Zelle landet damit am Tabstopp seiner Spalte, auch wenn
 * davor verbundene Zellen lagen. Am Zellenende wird ein
 * noch offener Tab auch ohne Inhalt ausgegeben, damit eine
 * leere Zelle die folgenden Spalten nicht verschiebt.
 * cellIndex zaehlt in Spalten, nicht in Zellen.
 */
    else if (!strcmp(name, "tc") && s->tableDepth == 1) {
        if (!endTag) {
            s->cellParaCount = 0; s->curSpan = 1;
            if (s->cellIndex > 0) s->pendingTabs = s->prevSpan;
        } else {
            /* leere Zelle: Tab trotzdem ausgeben, damit die
             * folgenden Spalten an ihrem Tabstopp landen */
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
/* Absatzanfang. In einer Tabellenzelle ist das kein neuer
 * GeoWrite-Absatz: Mehrere Absaetze derselben Zelle werden
 * mit einem Leerzeichen verbunden (pendingSpace ab dem
 * zweiten). Ausserhalb einer Tabelle beginnt ein echter
 * Absatz: Eigenschaften zuruecksetzen (listLevel -1 = keine
 * Liste, keine numId) und sofort mit den Anfangswerten
 * melden; w:pPr meldet danach die ergaenzten Werte erneut,
 * der Host nimmt die letzte Meldung vor dem ersten Inhalt.
 * Im Vorscan wird nichts gemeldet.
 * paraColor beginnt mit der Farbe der Standard-Absatzvorlage;
 * ein w:pStyle ersetzt sie unten.
 */
    else if (!endTag && !strcmp(name, "p")) {
        s->paraColor = styleDefaults;
        styleColor(styleDefaultId, &s->paraColor);
        if (s->tableDepth > 0) {
            /* Absatz in Tabellenzelle: kein eigener Absatz,
             * Folgeabsaetze mit Leerzeichen verbinden */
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
/* Absatz-Eigenschaften: inParaPr schaltet die Auswertung von
 * jc/pStyle/ilvl/numId unten frei, prDepth zaehlt mit (siehe
 * tab/br unten). Am Ende von w:pPr ist die Liste des
 * Absatzes vollstaendig bekannt, also finalizeListPara -
 * aber nur ausserhalb von Tabellen, dort gibt es keine
 * Listen-Absaetze. rPr darunter ist dasselbe fuer den Lauf
 * (b/i/u/sz), tblPr/sectPr/numPr/shd werden nur mitgezaehlt,
 * damit ihre Inhalte nicht als Text oder Tab missdeutet
 * werden; ihre Werte selbst braucht der Import nicht.
 */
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
/* Laufanfang/-ende (w:r): Das Zeichenformat wird je Lauf neu
 * begonnen, weil Word jeden Lauf mit seinen eigenen w:rPr
 * beschreibt und nichts vom vorigen Lauf erbt; nur die Farbe
 * beginnt mit der der Absatzvorlage. Am Laufende
 * wird der Text abgegeben, solange das Format noch das
 * dieses Laufs ist. w:t darunter schaltet den eigentlichen
 * Text frei; nur dort darf scanLoop Zeichen sammeln.
 */
    else if (!endTag && !strcmp(name, "r")) {
        memset(&s->run, 0, sizeof(s->run)); s->inRun = 1;
        s->run.color = s->paraColor;
    }
    else if (endTag && !strcmp(name, "r")) { flushText(s); s->inRun = 0; }
    else if (!strcmp(name, "t")) {
        if (!endTag) s->inText = 1;
        else { flushText(s); s->inText = 0; }
    }
    /* Bild: Groesse merken (wp:extent / a:ext in EMU), dann blip */
/* Bildgroesse merken: wp:extent (inline/verankert) oder
 * a:ext (Form) geben Breite/Hoehe in EMU an; 12700 EMU sind
 * 1 Punkt. Die Werte bleiben im Scanner, bis das folgende
 * a:blip/v:imagedata sie abholt (handleImageTag). drawing/
 * pict darunter setzen die Masse zurueck, damit eine neue
 * Zeichnung nicht die Groesse der vorigen erbt. Verankerte
 * (floatende) Bilder bekommen keine Sonderbehandlung: Sie
 * landen an ihrer Textstelle wie Inline-Bilder.
 */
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
    /* tab/br nur im Lauftext: <w:tabs><w:tab .../></w:tabs> in den
     * Absatz-Eigenschaften definiert nur Tabstopps und darf keine
     * Tab-Zeichen erzeugen (Word/LibreOffice schreiben das bei
     * Listen so). */
/* Tab im Lauftext wird das Zeichen '\t' im Textpuffer, ein
 * Zeilenumbruch '\r': GeoWrite kennt keinen Umbruch innerhalb
 * eines Absatzes, '\n' zeigte es gar nicht an. In Tabellen waere
 * damit die Zeile zerrissen, dort wird er ein Leerzeichen. Die prDepth-Pruefung ist
 * wichtig: In den Absatz-Eigenschaften definiert
 * <w:tabs><w:tab .../></w:tabs> nur Tabstopps und darf kein
 * Tab-Zeichen erzeugen (Word/LibreOffice schreiben das bei
 * Listen so - das war ein echter Fehler im LibreOffice-Test).
 */
    else if (!endTag && s->prDepth == 0 && !strcmp(name, "tab"))
        emitGeos(s, '\t');
    else if (!endTag && s->prDepth == 0 &&
             (!strcmp(name, "br") || !strcmp(name, "cr")))
        emitGeos(s, s->tableDepth > 0 ? ' ' : '\r');
/* Ausrichtung aus w:jc: center/right/end/both werden auf die
 * DOCX_JUST_...-Werte abgebildet, alles andere (left, start,
 * distribute ...) bleibt linksbuendig. Nach jeder Aenderung
 * wird der Absatz erneut gemeldet, damit der Host den
 * aktuellen Stand hat, bevor Inhalt kommt. In Tabellen wird
 * die Ausrichtung der Zellabsaetze nicht uebernommen; die
 * Zeile bekommt das Format aus ensureRowPara.
 */
    else if (s->inParaPr && s->tableDepth == 0 && !endTag &&
             !strcmp(name, "jc")) {
        if (attrVal(tag, val, sizeof(val))) {
            if (!strcmp(val, "center")) s->para.justification = DOCX_JUST_CENTER;
            else if (!strcmp(val, "right") || !strcmp(val, "end")) s->para.justification = DOCX_JUST_RIGHT;
            else if (!strcmp(val, "both")) s->para.justification = DOCX_JUST_FULL;
        }
        if (!s->imagesOnly) DocxHostParaBegin(&s->para);
    }
/* Absatzstil aus w:pStyle: Heading1..6 (auch kleingeschrieben
 * und als "berschrift..." ohne Umlaut, wie Word den deutschen
 * Stilnamen ohne U+00DC ablegt) wird Ueberschriftenebene;
 * die Ziffer ist das letzte Zeichen des Stilnamens, ohne
 * Ziffer gilt Ebene 1. Ein Stil mit "List"/"list" im Namen
 * (z. B. ListParagraph, ListBullet) markiert den Absatz als
 * Listenpunkt, auch wenn kein w:numPr folgt; eine Ziffer am
 * Ende wird als Ebene gelesen (ListBullet2 -> Ebene 1).
 * Von allen Stilen, auch den hier nicht genannten (Quote,
 * Title, eigene) und denen in Tabellenzellen, wird die
 * Schriftfarbe aus styles.xml uebernommen (styleColor), ihre
 * uebrige Formatierung nicht.
 */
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
                /* z. B. ListParagraph/ListBullet ohne numPr */
                char last = val[strlen(val) - 1];
                s->styleIsList = 1;
                if (last >= '1' && last <= '9' && s->para.listLevel < 0)
                    s->para.listLevel = last - '1';
            }
        }
    }
/* Listenebene (w:ilvl) und Listen-ID (w:numId) aus w:numPr.
 * Beide stehen in den Absatz-Eigenschaften; ausgewertet
 * werden sie erst in finalizeListPara am pPr-Ende, weil ihre
 * Reihenfolge im XML nicht fest ist. Eine numId ohne ilvl
 * bedeutet Ebene 0.
 */
    else if (s->inParaPr && s->tableDepth == 0 && !endTag &&
             !strcmp(name, "ilvl")) {
        s->para.listLevel = attrValInt(tag, 0);
    }
    else if (s->inParaPr && s->tableDepth == 0 && !endTag &&
             !strcmp(name, "numId")) {
        s->paraNumId = attrValInt(tag, -1);
        if (s->para.listLevel < 0) s->para.listLevel = 0;
    }
/* Zeichenformat des Laufs aus w:rPr: fett (w:b), kursiv
 * (w:i), unterstrichen (w:u, ausser w:val="none") und
 * Schriftgroesse (w:sz in halben Punkt). boolVal wertet
 * w:val="false" als aus. Schriftart (w:rFonts) und alles
 * Weitere wird ignoriert; GeoWrite bekommt eine einheitliche
 * Schrift (siehe imptproc.goc).
 * Schriftfarbe: w:rStyle (Zeichenvorlage, z. B. Hyperlink)
 * steht im XML immer vor w:color, die Angabe am Text gewinnt
 * also. Ein w:rPr innerhalb von w:pPr beschreibt die Absatz-
 * marke; deren Farbe bekommt das Listenzeichen.
 */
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
    /* alles andere: ignorieren */
}

/* Zweck: einen kompletten Scan-Durchlauf fahren - Bytes
 * lesen, Tags und Text trennen, handleTag aufrufen.
 * Eingabe mode: MODE_RELS, MODE_NUMBERING, MODE_STYLES, MODE_DOCUMENT
 * oder 3 fuer den Vorscan (Dokument, nur Bilder).
 * Rueckgabe 0 = in Ordnung, 1 = kein w:document gesehen
 * (nur im Dokument-Modus; rels/numbering sind optional und
 * melden immer 0).
 * Der Scanner-Zustand ist static, weil die Struktur mit
 * Textpuffer fuer den kleinen GEOS-Stack zu gross ist; ein
 * gleichzeitiger zweiter Scan ist nicht vorgesehen (Impex
 * ruft den Translator einzeln auf).
 * Anfangswerte: kein Rueckgabebyte, keine Liste, keine
 * aktuelle Vorlage/Liste, Spaltenbreite 1.
 */
int scanLoop(int mode)
{
    static Scanner s; int c; /* static: GEOS-Stack ist klein */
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

/* Hauptschleife ueber den Byte-Strom. Bei '<' beginnt ein
 * Tag: Es wird bis zum '>' gelesen, wobei ein '>' innerhalb
 * von Anfuehrungszeichen (Attributwert) nicht zaehlt. Der
 * Tag-Puffer ist 1024 Byte; laengere Tags werden abgeschnitten
 * weiterverarbeitet (die gesuchten Attribute stehen vorne).
 * <?xml ...?> und <!-- ... --> / <!DOCTYPE ...> werden
 * uebersprungen. Ein Schraegstrich am Ende (<w:br/>) wird
 * entfernt, damit leere Elemente wie Start-Tags behandelt
 * werden - fuer die hier gelesenen Elemente ist das richtig,
 * weil ihr Ende nichts ausloest. Vor jedem Tag wird der
 * Textpuffer abgegeben, damit Reihenfolge und Format stimmen.
 * Ausserhalb von Tags zaehlen nur Zeichen innerhalb von w:t
 * im Dokument-Modus: '&' beginnt eine Entity, alles andere
 * ist UTF-8-Text. Text ausserhalb von w:t (Einrueckung,
 * Kommentare, andere Elemente) wird ignoriert.
 * Endet der Strom mitten in einem Tag, bricht die Schleife
 * ab; der Rest gilt als nicht vorhanden.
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
            /* leeres Element <w:br/> wie Start-Tag behandeln */
            s.emptyTag = n > 0 && tag[n - 1] == '/';
            if (s.emptyTag) tag[n - 1] = 0;
            flushText(&s);
            handleTag(&s, tag);
        } else if (s.inText && s.mode == MODE_DOCUMENT) {
            if (c == '&') emitEntity(&s);
            else emitUtf8(&s, c);
        }
        /* Text ausserhalb w:t ignorieren */
    }
    flushText(&s);
    if (s.mode == MODE_DOCUMENT) return s.sawDocument ? 0 : 1;
    return 0;
}

/* Die oeffentlichen Einstiege (Vertrag in docxscan.h).
 * DocxScanRels liest die Beziehungen, DocxResetNumbering
 * leert die Listen-Tabellen vor einem Import,
 * DocxScanNumbering liest numbering.xml und DocxScanDocument
 * den Haupttext (imagesOnly=1: Vorscan nur fuer Bilder).
 */
int DocxScanRels(void) { return scanLoop(MODE_RELS); }

/* Farbtabelle der Formatvorlagen leeren. Vor jedem Import
 * aufrufen, damit ohne styles.xml keine Farben eines vorherigen
 * Dokuments weiterwirken. */
void DocxResetStyles(void)
{
    colorStyleCount = 0;
    styleDefaultId = 0;
    memset(&styleDefaults, 0, sizeof(styleDefaults));
}
/* Schriftfarben der Formatvorlagen aus styles.xml einlesen. */
int DocxScanStyles(void) { return scanLoop(MODE_STYLES); }

/* Listen-Tabellen leeren: alle Plaetze frei (-1) und
 * numberingLoaded aus. Aufrufen, bevor optional
 * DocxScanNumbering laeuft, damit ohne numbering.xml keine
 * Listen eines vorherigen Imports weiterwirken.
 */
void DocxResetNumbering(void)
{
    int i;
    numberingLoaded = 0;
    for (i = 0; i < MAX_ABSTRACT; i++) abstracts[i].id = -1;
    for (i = 0; i < MAX_NUMS; i++) numDefs[i].numId = -1;
}

/* Nummerierung einlesen: Vorher alle Vorlagen auf Format
 * UNKNOWN und Start 1 zuruecksetzen und alle Listen
 * freigeben, damit Reste eines frueheren Imports nicht in
 * Ebenen stehen bleiben, die diese numbering.xml gar nicht
 * definiert. numberingLoaded wird gesetzt, bevor gelesen
 * wird; auch eine leere/kaputte numbering.xml gilt damit als
 * "vorhanden", liefert aber nur UNKNOWN-Formate, also
 * Aufzaehlungen wie ohne Datei.
 */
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

/* Haupttext scannen. Vor dem Hauptlauf (imagesOnly=0) werden
 * die Zaehler aller Listen zurueckgesetzt, damit Vorscan und
 * Hauptlauf - und ein zweiter Import - gleich zaehlen. Der
 * Vorscan selbst zaehlt nicht, weil finalizeListPara dort
 * abgeschaltet ist; er muss die Zaehler also auch nicht
 * anfassen.
 */
int DocxScanDocument(int imagesOnly)
{
    /* Zaehler je Liste zuruecksetzen, damit Vorscan und Hauptlauf
     * (und ein zweiter Import) gleich zaehlen. Der Vorscan selbst
     * zaehlt nicht (finalizeListPara ist dort abgeschaltet). */
    int i, j;
    if (!imagesOnly)
        for (i = 0; i < MAX_NUMS; i++)
            for (j = 0; j < MAX_LEVELS; j++) numDefs[i].started[j] = 0;
    return scanLoop(imagesOnly ? 3 : MODE_DOCUMENT);
}
