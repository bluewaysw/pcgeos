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

/* Leseanleitung: Diese Kopfdatei ist der Vertrag zwischen dem
 * portablen Scanner (odtscan.c, kennt nur XML und Stile) und dem
 * GEOS-Teil (imptproc.goc, kennt MiniZip, Textobjekt und Bilder).
 * Der Scanner liest Bytes ueber OdtHostReadByte und meldet
 * Absaetze, Textlaeufe und Bilder ueber die OdtHost*-Funktionen
 * zurueck; der GEOS-Teil stellt diese Funktionen bereit. Auf dem
 * Host (tests/hosttest.c) stellt ein Testprogramm dieselben
 * Funktionen bereit, deshalb ist der Scanner dort testbar.
 * Ablauf eines Imports: OdtScanReset, dann OdtScanStyles ueber
 * styles.xml, dann OdtScanImages als Vorscan ueber content.xml
 * (nur Bilder), dann OdtScanDocument als Hauptpass ueber
 * content.xml. Alle drei Scanner-Laeufe lesen denselben
 * Byte-Strom-Typ: jeweils genau eine XML-Datei aus dem ZIP.
 */
/* ODT-Import fuer GeoWrite (FreeGEOS) - Scanner-Kern.
 * Portables C (auch auf dem Host testbar), keine GEOS-Abhaengigkeiten.
 */
/* Include-Schutz: verhindert doppelte Deklarationen, weil
 * imptproc.goc diese Datei und danach odtscan.c einbindet.
 */
#ifndef ODTSCAN_H
#define ODTSCAN_H

/* Die folgenden Konstanten sind die gemeinsame Sprache fuer
 * Absatzausrichtung zwischen Scanner und Senke. Die Zahlenwerte
 * sind frei gewaehlt (nur Gleichheit zaehlt), sie stehen in
 * keiner Datei und duerfen sich aendern, solange beide Seiten
 * dieselbe Kopfdatei sehen.
 */
/* Ausrichtung */
#define ODT_JUST_LEFT    0
#define ODT_JUST_CENTER  1
#define ODT_JUST_RIGHT   2
#define ODT_JUST_FULL    3

/* Maximale Spalten einer Tabelle (Tabstopps = Spalten - 1) */
/* Obergrenzen und Zielmass der Tabellenabbildung: Eine
 * Tabellenzeile wird ein Absatz, die Zellen trennt je ein Tab,
 * also braucht man hoechstens Spalten-1 Tabstopps. 16 Spalten
 * sind eine bewusst kleine, feste Grenze (feste Arrays statt
 * dynamischem Speicher); breitere Tabellen werden abgeschnitten.
 * 468 Punkte Textbreite = US-Letter (612 pt) minus je 1 Zoll
 * (72 pt) Rand links und rechts; das passt zum Seitenlayout,
 * das imptproc.goc in den Transfer schreibt.
 */
#define ODT_MAX_COLS     16
/* Textbreite der Zielseite in Punkten (Letter, 1 Zoll Rand) */
#define ODT_TEXT_WIDTH_PT 468

/* Zustand einer Schriftfarbe (OdtColor.state):
 * NONE  = keine Angabe, die Farbe des Elternstils gilt weiter
 * AUTO  = ausdruecklich "automatisch": schwarz, auch wenn der
 *         Elternstil eine Farbe vorgibt
 * RGB   = Farbe steht in red/green/blue (je 0..255)
 */
#define ODT_COLOR_NONE   0
#define ODT_COLOR_AUTO   1
#define ODT_COLOR_RGB    2

typedef struct {
    unsigned char state;         /* ODT_COLOR_* */
    unsigned char red, green, blue;
} OdtColor;

/* Zeichenattribute eines Textlaufs: die drei Schriftschnitte,
 * die der Import uebernimmt, die Schriftfarbe, plus Schriftgroesse in halben
 * Punkten (ODF-ueblich, z. B. 24 = 12 pt). 0 bei der Groesse
 * heisst "nicht gesetzt", die Senke nimmt dann ihre
 * Standardgroesse. Weitere Eigenschaften (Schriftart,
 * Hoch-/Tiefstellung) werden bewusst nicht uebertragen.
 */
typedef struct {
    int bold, italic, underline;
    int sizeHalfPoints;      /* 0 = Standard */
    OdtColor color;          /* Schriftfarbe */
} OdtCharAttr;

/* Absatzattribute, die der Scanner bei jedem Absatzbeginn an
 * die Senke meldet. listLevel -1 bedeutet "kein Listenpunkt",
 * sonst ist es die 0-basierte Listenebene und listLabel enthaelt
 * das bereits fertig formatierte Label (z. B. "1. " oder das
 * Aufzaehlungszeichen plus Leerzeichen, schon im
 * GEOS-Zeichensatz). inTableCell kennzeichnet eine
 * Tabellenzeile (ein Absatz fuer die ganze Zeile), tableHeader
 * deren Kopfzeile. nTabStops/tabStops tragen die aus den
 * Spaltenbreiten berechneten Tabulatorpositionen in Punkten ab
 * linkem Textrand; die Senke rechnet sie in GEOS-Einheiten um.
 */
typedef struct {
    int justification;       /* ODT_JUST_* */
    int headingLevel;        /* 0 = normal, 1..6 */
    int listLevel;           /* -1 = keine Liste, sonst 0.. */
    int inTableCell;         /* Absatz ist eine Tabellenzeile */
    int tableHeader;         /* Kopfzeile einer Tabelle (fett) */
    char listLabel[16];      /* z. B. "1. " oder Aufzaehlungszeichen + " " */
    int nTabStops;           /* Tabstopps fuer Tabellenzeilen */
    int tabStops[ODT_MAX_COLS - 1]; /* Positionen in Punkten ab linkem Rand */
    OdtColor color;          /* Farbe des Absatzstils, fuer das Listenlabel */
} OdtParaAttr;

/* Direkte Host-Funktionen statt Funktionszeigern:
 * Funktionszeiger-Aufrufe haengen in GOC (verifiziert 15.12.2026). */
/* Bytequelle des Scanners: liefert das naechste Byte der gerade
 * geoeffneten XML-Datei oder -1 am Dateiende bzw. bei einem
 * Lesefehler (beides wird gleich behandelt: Strom zu Ende).
 * Der Aufrufer muss vor jedem Scan-Lauf den gewuenschten
 * ZIP-Eintrag oeffnen; der Scanner weiss nicht, welche Datei
 * er gerade liest, nur der Modus (Stile/Bilder/Dokument)
 * unterscheidet die Laeufe.
 */
int OdtHostReadByte(void);
/* Senken-Ereignisse in der Reihenfolge ihres Auftretens:
 * ParaBegin meldet einen neuen Absatz mit seinen Attributen,
 * TextRun einen zusammenhaengenden Lauf gleich formatierter
 * Zeichen (GEOS-Zeichensatz, nullterminiert) innerhalb des
 * Absatzes, ParaEnd das Absatzende. Der Zeiger para bzw.
 * geosText zeigt in Scanner-Speicher und ist nur waehrend des
 * Aufrufs gueltig; wer die Werte braucht, kopiert sie.
 */
void OdtHostParaBegin(const OdtParaAttr *para);
void OdtHostTextRun(const char *geosText, const OdtCharAttr *attr);
void OdtHostParaEnd(void);
/* Bild im Hauptpass (Reihenfolge wie im Vorscan gemeldet).
 * widthPt/heightPt = Anzeigegroesse aus draw:frame, 0 = unbekannt. */
/* Bild-Ereignisse, zweistufig wegen MiniZip: Waehrend eines
 * stromweisen Scans kann der ZIP-Leser nicht zu einem
 * Pictures/-Eintrag springen, ohne den XML-Strom zu verlieren.
 * Darum meldet der Vorscan (OdtScanImages) jedes Bild nur als
 * Referenz (OdtHostImageRef mit ZIP-Pfad), der Host dekodiert
 * alle Bilder danach, und der Hauptpass meldet dieselben Bilder
 * in exakt derselben Reihenfolge als OdtHostImage an der
 * richtigen Textstelle. Diese Reihenfolge-Gleichheit ist die
 * zentrale Invariante: Vorscan und Hauptpass muessen dieselben
 * draw:image-Elemente zaehlen (auch uebersprungene Formate
 * zaehlen mit, sie bleiben als Leerplatz in der Reihe).
 * widthPt/heightPt sind die Anzeigemasse aus draw:frame in
 * Punkten, 0 heisst unbekannt.
 */
void OdtHostImage(int widthPt, int heightPt);
/* Bild im Vorscan: ZIP-Eintrag (xlink:href) + Anzeigegroesse.
 * Der Host extrahiert/dekodiert die Bilder in dieser Reihenfolge,
 * weil MiniZip waehrend des Hauptpasses nicht umspringen kann. */
void OdtHostImageRef(const char *href, int widthPt, int heightPt);

/* Stiltabelle leeren (vor styles.xml). */
/* Die drei Scan-Laeufe plus Reset. Reset leert Stiltabelle und
 * Listenstil-Tabelle, damit Reste eines vorigen Imports (die
 * Library bleibt geladen) nicht in den naechsten hineinwirken.
 * styles.xml wird vor content.xml gelesen, weil content.xml
 * benannte Stile aus styles.xml per Namen referenziert;
 * Automatikstile stehen dagegen in content.xml selbst und
 * werden im Hauptpass (und schon im Vorscan nicht) mitgelesen.
 */
void OdtScanReset(void);
/* styles.xml stromweise lesen und benannte Stile sammeln
 * (Absatz-/Zeichen-/Spalten- und Listenstile).
 * Rueckgabe 0 = ok (auch wenn Datei fehlt, entscheidet Aufrufer). */
int OdtScanStyles(void);
/* content.xml Vorscan: nur Bildereignisse melden (OdtHostImageRef),
 * in exakt derselben Reihenfolge wie der Hauptpass sie meldet. */
int OdtScanImages(void);
/* content.xml stromweise scannen (Automatikstile werden mitgelesen).
 * Rueckgabe 0 = ok, 1 = kein office:document-content gefunden. */
int OdtScanDocument(void);

/* Ein Unicode-Codepoint -> GEOS-Byte (0 = weglassen). */
/* Zeichensatz-Umsetzung einzeln aufrufbar, damit Host-Tests sie
 * direkt pruefen koennen. Rueckgabe 0 heisst: Zeichen weglassen
 * (nur fuer Codepoint 0); alles Unbekannte wird zu '?', damit
 * kein Text still verschwindet.
 */
unsigned char OdtUnicodeToGeos(unsigned long cp);

#endif
