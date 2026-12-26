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

/* DOC-Import (Word 97 bis 2003) fuer GeoWrite (FreeGEOS).
 * Lizenz: Apache 2.0. Hervorgegangen aus dem Word-Import fuer
 * GeoWorks 1 (geoworks-1-wordimport, core/dxold.c). Aufbau der Datei
 * nach [MS-DOC], [MS-CFB] und [MS-ODRAW].
 */
/* Leseanleitung: Wie eine .doc-Datei aufgebaut ist
 *
 * 1. Verbunddokument. Die Datei ist selbst ein kleines Dateisystem
 *    mit Sektoren zu 512 Byte, einer Belegungstabelle (FAT) und
 *    einem Verzeichnis. Die "Dateien" darin heissen Stroeme:
 *      WordDocument     Kopf (FIB), Text, Formatseiten
 *      0Table / 1Table  Stuecktabelle, Vorlagen, Listen
 *      Data             Bilder
 *    Stroeme unter 4096 Byte liegen in 64-Byte-Stuecken im
 *    "Mini-Strom". -> Abschnitt "Verbunddokument"
 *
 * 2. Der Text steht am Stueck, Absaetze enden mit Zeichen 13,
 *    Tabellenzellen und -zeilen mit Zeichen 7. Eine Zeichenstelle
 *    heisst cp. Wo cp in der Datei liegt, sagt die Stuecktabelle,
 *    denn Word haengt Aenderungen hinten an ("Schnellspeichern").
 *    Ein Stueck hat 8 oder 16 Bit je Zeichen. -> piece(), charAt()
 *
 * 3. Formate stehen getrennt vom Text in Formatseiten (FKP) zu
 *    512 Byte: Jede nennt Dateistellen (fc) und je Lauf eine Liste
 *    von Eigenschaften. -> findRun(), charFormat(), paraFormat()
 *
 * 4. Eine Eigenschaft (sprm) ist eine 16-Bit-Kennung plus Wert,
 *    z. B. 0835h = fett. Die Laenge steckt in den obersten drei
 *    Bit der Kennung; Unbekanntes laesst sich so ueberspringen.
 *    -> applyProps()
 *
 * Grenzen wie beim DOCX-Import: Keine Kopf-/Fusszeilen, Fussnoten
 * und Textfelder, keine Schriftart; Tabellenzeilen werden Absaetze
 * mit Tabstopps; Bilder nur als PNG und JPEG.
 *
 * Alle Zahlen in der Datei stehen mit dem niederwertigen Byte
 * zuerst. Sie werden byteweise zusammengesetzt, damit der Code auf
 * jedem Rechner gleich arbeitet.
 */
#include <string.h>
#include "docxscan.h"
#include "docold.h"

typedef unsigned char  OByte;
typedef unsigned short OWord;
#if defined(__WATCOMC__) || defined(__GEOS__)
typedef unsigned long  ODword;
typedef long           OLong;
#else                       /* PC-Test: long hat dort 64 Bit */
typedef unsigned int   ODword;
typedef int            OLong;
#endif

/* Obergrenzen. Feste Felder statt dynamischem Speicher, wie im
 * DOCX-Scanner; was darueber liegt, entfaellt oder ergibt
 * DOCOLD_TOOBIG. */
#define MAX_EXT     400   /* zusammenhaengende Stuecke je Strom */
#define MAX_FATSEC  300   /* Sektoren der FAT: reicht bis 19 MB */
#define MAX_OSTYLES 210   /* Formatvorlagen */
#define MAX_OLISTS  24    /* Listenarten (LSTF) */
#define MAX_OLFO    60    /* benutzte Listen (LFO) */
#define MAX_OCOLS   16    /* Tabellenspalten */
#define MAX_OPICS   32    /* Bilder, wie DOCX_MAX_IMAGES im Host */

/* Die Stroeme */
#define ST_WORD  0
#define ST_TABLE 1
#define ST_DATA  2
#define ST_MINI  3        /* Mini-Strom */
#define ST_MFAT  4        /* FAT des Mini-Stroms; beim Oeffnen das Verzeichnis */
#define ST_COUNT 5
/* Je Zweck ein eigener 512-Byte-Puffer, damit sich Text, Formate
 * und Tabellen beim Hin- und Herspringen nicht verdraengen */
#define CA_TEXT  0
#define CA_CHAR  1
#define CA_PARA  2
#define CA_TABLE 3
#define CA_PIECE 4
#define CA_DATA  5
#define CA_COUNT 6

#define NO_SECTOR 0xFFFFu
#define NO_POS    0xFFFFFFFFul

/* Ein Strom als Liste zusammenhaengender Sektoren. mini = 1: die
 * Stuecke haben 64 Byte und liegen im Mini-Strom. */
typedef struct {
    ODword size;
    OWord count;
    OByte mini;
    OWord at[MAX_EXT], len[MAX_EXT];
} OStream;
typedef struct {
    OByte stream;
    ODword page;                  /* Nummer der 512-Byte-Seite */
    OByte data[512];
} OCache;

/* Zeichenformat. set sagt, welche Bits von flags angegeben sind;
 * nicht angegebene gelten von der Vorlage weiter. */
#define CF_BOLD   0x20
#define CF_ITALIC 0x10
#define CF_UNDER  0x01
#define CF_HIDDEN 0x80
typedef struct {
    OByte flags, set;
    OByte size2;                  /* halbe Punkt, 0 = keine Angabe */
    OByte caps;                   /* 1 = Grossbuchstaben, 2 = nicht */
    DocxColor color;
} OChar;
/* Absatzformat, UNSET = keine Angabe */
#define UNSET 0x7FFF
typedef struct { short just, list, level; } OPara;
typedef struct { OWord base; OChar ch; OPara pa; } OStyle; /* base: Nummer + 1 */
typedef struct {
    ODword id;                    /* lsid */
    OByte fmt[9], start[9];       /* fmt: DOCX_FMT_* */
} OList;
typedef struct { OByte list, counter; } OLfo;              /* list 0xFF = keine */
typedef struct { OByte kind, stream; ODword pos, len; } OPic;

/* Der ganze Zustand des Lesers, in einem Block vom Host */
typedef struct {
    OStream st[ST_COUNT];
    OCache ca[CA_COUNT];
    OWord fatSec[MAX_FATSEC], fatCount, fatPage;
    OByte fat[512];
    /* Text */
    ODword cp, ccp;               /* laufende Stelle, Ende des Haupttexts */
    ODword pcd; OWord pieces;     /* Stuecktabelle: Lage, Zahl */
    ODword p0, p1, pfc; OByte p8; /* laufendes Stueck: von, bis, Lage; 8 Bit */
    ODword bteChar, btePara; OWord nChar, nPara; /* Verzeichnisse der Formatseiten */
    ODword chEnd;                 /* bis hierher gilt run */
    ODword paEnd;                 /* Ende des laufenden Absatzes */
    /* Formate */
    OStyle style[MAX_OSTYLES]; OWord styles;
    OList list[MAX_OLISTS]; OWord lists;
    OLfo lfo[MAX_OLFO]; OWord lfos;
    OWord counter[MAX_OLFO][9];   /* 0xFFFF = noch nicht begonnen */
    OChar chBase, run;            /* Absatzvorlage; laufendes Zeichenformat */
    OPara pa;
    OByte inTable, rowEnd;        /* Eigenschaften des Absatzes */
    OByte special;                /* 1 = Sonderzeichen, 2 = Symbolschrift */
    ODword picPos;
    int grid[MAX_OCOLS]; int gridCount; /* Spaltenbreiten, Twips */
    /* Ablauf */
    OByte imagesOnly, inPara, inRow, rowText, paraText, cellState;
    int column;
    OWord field, fieldSkip;       /* Schachtelung der Felder */
    /* Bilder */
    ODword spa, drawing, drawingEnd; OWord anchors;
    OPic pic[MAX_OPICS]; int pics;
    /* gesammelter Text gleichen Formats */
    DocxCharAttr attr;
    char text[256]; int textLen;
} DocOld;
static DocOld *od;

/* Prototypen fuer gegenseitige Aufrufe */
OWord streamRead(OByte no, ODword pos, OByte *b, OWord n);
void useStyle(OWord id, OChar *ch, OPara *pa);

/* ---------- Verbunddokument ---------- */
OWord le16(const OByte *p) { return (OWord)(p[0] | ((OWord)p[1] << 8)); }
ODword le32(const OByte *p) { return le16(p) | ((ODword)le16(p + 2) << 16); }

/* Nachfolger eines Sektors laut FAT, NO_SECTOR = Ende der Kette.
 * Sektor n liegt in der Datei bei (n + 1) * 512, davor der Kopf. */
OWord nextSector(OWord sec)
{
    OWord page = sec >> 7; const OByte *p;
    if (page >= od->fatCount) return NO_SECTOR;
    if (od->fatPage != page) {
        od->fatPage = page;
        if (DocHostRead(((ODword)od->fatSec[page] + 1) << 9, od->fat, 512) < 512) {
            od->fatPage = NO_SECTOR;
            return NO_SECTOR;
        }
    }
    p = od->fat + ((sec & 127) << 2);
    return (p[2] | p[3]) ? NO_SECTOR : le16(p);
}
/* Kette ab sec als Strom no merken */
int openChain(OByte no, OWord sec, ODword size)
{
    OStream *s = &od->st[no];
    ODword left = (size + 511) >> 9; OWord k = 0;
    s->size = size; s->count = 0; s->mini = 0;
    while (left && sec < 0xFFF0u) {
        if (s->count && s->at[k] + s->len[k] == sec) s->len[k]++;
        else {
            if (s->count >= MAX_EXT) return DOCOLD_TOOBIG;
            k = s->count++;
            s->at[k] = sec; s->len[k] = 1;
        }
        left--;
        sec = nextSector(sec);
    }
    return DOCOLD_OK;
}
/* n Byte ab pos aus einem Strom lesen -> gelesene Zahl */
OWord streamRead(OByte no, ODword pos, OByte *b, OWord n)
{
    OStream *s = &od->st[no]; OWord got = 0, i;
    if (pos >= s->size) return 0;
    if (n > s->size - pos) n = (OWord)(s->size - pos);
    while (got < n) {
        ODword o = pos + got, len = 0; OWord m = n - got, r;
        OByte shift = s->mini ? 6 : 9;
        for (i = 0; i < s->count; i++) {
            len = (ODword)s->len[i] << shift;
            if (o < len) break;
            o -= len;
        }
        if (i == s->count) break;
        if (m > len - o) m = (OWord)(len - o);
        if (s->mini)
            r = streamRead(ST_MINI, ((ODword)s->at[i] << 6) + o, b + got, m);
        else
            r = (OWord)DocHostRead((((ODword)s->at[i] + 1) << 9) + o, b + got, (int)m);
        if (!r) break;
        got += r;
    }
    return got;
}
/* Ein Byte, Wort oder Doppelwort ueber einen der Puffer. Hinter dem
 * Ende eines Stroms kommen Nullen. */
OByte get8(OByte ca, OByte no, ODword pos)
{
    OCache *c = &od->ca[ca]; ODword page = pos >> 9;
    if (c->page != page || c->stream != no) {
        OWord n = streamRead(no, page << 9, c->data, 512);
        while (n < 512) c->data[n++] = 0;
        c->page = page; c->stream = no;
    }
    return c->data[(OWord)pos & 511];
}
OWord get16(OByte ca, OByte no, ODword pos)
{
    OWord v = get8(ca, no, pos);
    return (OWord)(v | ((OWord)get8(ca, no, pos + 1) << 8));
}
ODword get32(OByte ca, OByte no, ODword pos)
{
    ODword v = get16(ca, no, pos);
    return v | ((ODword)get16(ca, no, pos + 2) << 16);
}
/* Kurzformen fuer den Tabellenstrom */
#define TAB8(p)  get8(CA_TABLE, ST_TABLE, p)
#define TAB16(p) get16(CA_TABLE, ST_TABLE, p)
#define TAB32(p) get32(CA_TABLE, ST_TABLE, p)

/* Strom name (Kleinbuchstaben) im Wurzelverzeichnis suchen. Das
 * Verzeichnis ist ein Baum aus 128-Byte-Eintraegen: 44h linker,
 * 48h rechter Nachbar, 74h erster Sektor, 78h Laenge. Eingebettete
 * Dokumente liegen in Unterverzeichnissen (4Ch) und werden bewusst
 * nicht durchsucht. */
int findStream(OWord child, const char *name, OWord *start, ODword *size)
{
    OByte e[128]; OWord todo[40]; int n = 0, k, guard = 0;
    todo[n++] = child;
    while (n && guard++ < 2000) {
        OWord i = todo[--n];
        if (i == 0xFFFFu || streamRead(ST_MFAT, (ODword)i << 7, e, 128) < 128) continue;
        for (k = 0; name[k]; k++) {
            OByte c = e[2 * k];
            if (c >= 'A' && c <= 'Z') c += 32;
            if (c != (OByte)name[k] || e[2 * k + 1]) break;
        }
        if (!name[k] && !e[2 * k] && e[0x42] == 2) {
            *start = le16(e + 0x74); *size = le32(e + 0x78);
            return 1;
        }
        if (n < 38) { todo[n++] = le16(e + 0x44); todo[n++] = le16(e + 0x48); }
    }
    return 0;
}
/* Gefundenen Strom oeffnen, kleine ueber den Mini-Strom */
int openStream(OByte no, OWord sec, ODword size)
{
    OStream *s = &od->st[no];
    if (size >= 4096) return openChain(no, sec, size);
    s->size = size; s->mini = 1; s->count = 0;
    while (sec < 0xFFF0u && s->count < 64) {
        s->at[s->count] = sec; s->len[s->count++] = 1;
        sec = get16(CA_DATA, ST_MFAT, (ODword)sec << 2);
    }
    return DOCOLD_OK;
}
/* Kopf, FAT und Verzeichnis lesen, die Stroeme oeffnen, Fassung
 * pruefen */
int openCompound(void)
{
    OByte h[128]; OWord i, k, child, sec, miniSec; ODword size, fatN, next, miniSize; int err;
    if (DocHostRead(0, h, 0x4C) < 0x4C) return DOCOLD_NOTWORD;
    if (le32(h) != 0xE011CFD0ul || h[0x1E] != 9) return DOCOLD_NOTWORD;
    fatN = le32(h + 0x2C); next = le32(h + 0x44);
    if (fatN > MAX_FATSEC) return DOCOLD_TOOBIG;
    /* Lage der FAT-Sektoren: 109 im Kopf, weitere in einer Kette */
    for (i = 0; i < fatN && i < 109; i++) {
        OByte q[4];
        if (DocHostRead(0x4C + 4 * (ODword)i, q, 4) < 4) return DOCOLD_NOTWORD;
        od->fatSec[i] = le16(q);
    }
    while (i < fatN) {
        ODword b = (next + 1) << 9; OByte q[4];
        if (next > 0xFFF0u) return DOCOLD_NOTWORD;
        for (k = 0; k < 127 && i < fatN; k++, i++) {
            if (DocHostRead(b + 4 * (ODword)k, q, 4) < 4) return DOCOLD_NOTWORD;
            od->fatSec[i] = le16(q);
        }
        if (DocHostRead(b + 508, q, 4) < 4) break;
        next = le32(q);
    }
    od->fatCount = (OWord)fatN;
    /* Verzeichnis; sein erster Eintrag ist die Wurzel und nennt
     * zugleich den Mini-Strom */
    if ((err = openChain(ST_MFAT, le16(h + 0x30), 0x40000ul)) != 0) return err;
    { OByte e[128];
      if (streamRead(ST_MFAT, 0, e, 128) < 128) return DOCOLD_NOTWORD;
      child = le16(e + 0x4C); miniSec = le16(e + 0x74); miniSize = le32(e + 0x78); }
    {
        OWord secs[4]; ODword sizes[4]; int found[4];
        found[0] = findStream(child, "worddocument", &secs[0], &sizes[0]);
        found[1] = findStream(child, "1table", &secs[1], &sizes[1]);
        found[2] = findStream(child, "0table", &secs[2], &sizes[2]);
        found[3] = findStream(child, "data", &secs[3], &sizes[3]);
        if (!found[0]) return DOCOLD_NOTWORD;
        if ((err = openChain(ST_MINI, miniSec, miniSize)) != 0) return err;
        sec = le16(h + 0x3C); size = le32(h + 0x40) << 9;
        if ((err = openChain(ST_MFAT, sec, size)) != 0) return err;
        if ((err = openStream(ST_WORD, secs[0], sizes[0])) != 0) return err;
        /* FIB: Kennung, Fassung (0C1h = Word 97), Schalter */
        if (get16(CA_TEXT, ST_WORD, 0) != 0xA5EC) {
            /* A5DCh = Word 6/95 */
            return get16(CA_TEXT, ST_WORD, 0) == 0xA5DC ? DOCOLD_TOOOLD : DOCOLD_NOTWORD;
        }
        if (get16(CA_TEXT, ST_WORD, 2) < 0xC1) return DOCOLD_TOOOLD;
        k = get16(CA_TEXT, ST_WORD, 10);
        if (k & 0x0100) return DOCOLD_CRYPT;
        k = (k & 0x0200) ? 1 : 2;            /* welcher Tabellenstrom gilt */
        if (!found[k]) return DOCOLD_NOTWORD;
        if ((err = openStream(ST_TABLE, secs[k], sizes[k])) != 0) return err;
        if (found[3] && (err = openStream(ST_DATA, secs[3], sizes[3])) != 0) return err;
    }
    return DOCOLD_OK;
}

/* ---------- Eigenschaften ---------- */
void clearChar(OChar *c) { memset(c, 0, sizeof(OChar)); }
void clearPara(OPara *p) { p->just = p->list = p->level = UNSET; }

/* Die 16 festen Farben von Word 97 (ico); 0 = automatisch */
void setIco(DocxColor *col, OByte ico)
{
    static const OByte rgb[17][3] = {
        {0,0,0},{0,0,0},{0,0,255},{0,255,255},{0,255,0},{255,0,255},
        {255,0,0},{255,255,0},{255,255,255},{0,0,128},{0,128,128},
        {0,128,0},{128,0,128},{128,0,0},{128,128,0},{128,128,128},
        {192,192,192}};
    if (ico > 16) ico = 0;
    DocxSetColor(col, rgb[ico][0], rgb[ico][1], rgb[ico][2]);
}
/* Laenge des Werts der Eigenschaft op, dessen Bytes bei pos
 * beginnen. Steckt in den obersten drei Bit; 6 = Laenge steht
 * davor, mit zwei Ausnahmen. */
OWord propLen(OByte ca, OByte no, OWord op, ODword pos)
{
    switch (op >> 13) {
    case 0: case 1: return 1;
    case 2: case 4: case 5: return 2;
    case 3: return 4;
    case 7: return 3;
    }
    if (op == 0xD608) return get16(ca, no, pos) + 1;       /* Tabellenzeile */
    if (op == 0xC615 && get8(ca, no, pos) == 255) {        /* Tabulatoren, lang */
        OWord n = get8(ca, no, pos + 1);
        OWord m = get8(ca, no, pos + 2 + 4 * n);
        return 3 + 4 * n + 3 * m;
    }
    return get8(ca, no, pos) + 1;
}
/* Eine Liste von Eigenschaften (len Byte bei pos) auf Zeichen-
 * und/oder Absatzformat anwenden; ch oder pa darf 0 sein.
 * inText = 1: gehoert zum Text (nicht zu einer Vorlage), dann
 * zaehlen auch Tabellenangaben, Bilder und Zeichenvorlagen. */
void applyProps(OByte ca, OByte no, ODword pos, OWord len, OChar *ch, OPara *pa, int inText)
{
    ODword end = pos + len;
    while (pos + 3 <= end) {
        OWord op = get16(ca, no, pos), n, v, i; OByte b, bit = 0;
        pos += 2;
        n = propLen(ca, no, op, pos);
        if (pos + n > end) return;
        b = get8(ca, no, pos);
        v = n > 1 ? get16(ca, no, pos) : b;
        if (ch) switch (op) {
        case 0x0835: bit = CF_BOLD; break;
        case 0x0836: bit = CF_ITALIC; break;
        case 0x083C: bit = CF_HIDDEN; break;
        case 0x0800:                       /* im Aenderungsmodus geloescht */
            if (b & 1) { ch->set |= CF_HIDDEN; ch->flags |= CF_HIDDEN; }
            break;
        case 0x083B: ch->caps = (b & 1) ? 1 : 2; break;    /* Grossbuchstaben */
        case 0x2A3E:                       /* unterstrichen, 0 = nicht */
            ch->set |= CF_UNDER; ch->flags &= (OByte)~CF_UNDER;
            if (b) ch->flags |= CF_UNDER;
            break;
        case 0x4A43:                       /* Schriftgroesse, halbe Punkt */
            if (v >= 8) ch->size2 = v > 250 ? 250 : (OByte)v;
            break;
        case 0x2A42: setIco(&ch->color, b); break;         /* feste Farbe */
        case 0x6870:                       /* Echtfarbe R, G, B, 0FFh = automatisch */
            if (get8(ca, no, pos + 3)) ch->color.state = DOCX_COLOR_AUTO;
            else DocxSetColor(&ch->color, b, get8(ca, no, pos + 1), get8(ca, no, pos + 2));
            break;
        case 0x4A30: if (inText) useStyle(v + 1, ch, 0); break;   /* Zeichenvorlage */
        case 0x0855: od->special = b; break;               /* Sonderzeichen */
        case 0x6A03: od->picPos = get32(ca, no, pos); break;      /* Lage des Bildes */
        case 0x6A09: if (inText) od->special = 2; break;   /* Symbolschrift */
        }
        if (bit) {              /* 80h = wie die Vorlage, 81h = umgekehrt */
            int on = b < 2 ? b : ((od->chBase.flags & bit) != 0) ^ (b & 1);
            ch->set |= bit; ch->flags &= (OByte)~bit;
            if (on) ch->flags |= bit;
        }
        if (pa) switch (op) {
        case 0x2403: case 0x2461:          /* Ausrichtung */
            pa->just = b == 1 ? DOCX_JUST_CENTER : b == 2 ? DOCX_JUST_RIGHT :
                       b >= 3 ? DOCX_JUST_FULL : DOCX_JUST_LEFT;
            break;
        case 0x260A: pa->level = b > 8 ? 8 : b; break;     /* Listenebene */
        case 0x460B: pa->list = v == 0x7FF ? 0 : (short)v; break; /* Liste, 0 = keine */
        case 0x2416: if (inText) od->inTable = b; break;   /* steht in einer Tabelle */
        case 0x2417: if (inText) od->rowEnd = b; break;    /* Ende einer Tabellenzeile */
        case 0xD608:                       /* Spaltengrenzen der Zeile, Twips */
            if (inText) {
                OWord k = get8(ca, no, pos + 2);
                if (k > MAX_OCOLS) k = MAX_OCOLS;
                od->gridCount = k;
                for (i = 0; i < k; i++)
                    od->grid[i] = (short)(get16(ca, no, pos + 5 + 2 * i) -
                                          get16(ca, no, pos + 3 + 2 * i));
            }
            break;
        case 0x6646: case 0x6645:          /* lange Liste, ausgelagert nach Data */
            if (inText && no != ST_DATA) {
                ODword q = get32(ca, no, pos);
                applyProps(CA_DATA, ST_DATA, q + 2, get16(CA_DATA, ST_DATA, q), ch, pa, inText);
            }
            break;
        }
        pos += n;
    }
}

/* ---------- Vorlagen und Listen ---------- */
/* Lage und Laenge der Tabelle k im Tabellenstrom, aus dem FIB */
ODword fibPos(int k) { return get32(CA_TEXT, ST_WORD, 0x9A + 8 * (ODword)k); }
ODword fibLen(int k) { return get32(CA_TEXT, ST_WORD, 0x9E + 8 * (ODword)k); }
#define FIB_STYLES   1
#define FIB_CHARBTE  12
#define FIB_PARABTE  13
#define FIB_PIECES   33
#define FIB_ANCHORS  40
#define FIB_DRAWING  50
#define FIB_LISTS    73
#define FIB_LFOS     74

/* Vorlage id (Nummer + 1, 0 = keine) mit allen Grundlagen anwenden,
 * die unterste Grundlage zuerst. Hoechstens 8 Stufen, damit ein
 * Kreis in einer kaputten Datei nicht haengen bleibt. */
void useStyle(OWord id, OChar *ch, OPara *pa)
{
    OWord chain[8]; int n = 0;
    while (id && id <= od->styles && n < 8) {
        chain[n++] = id - 1;
        id = od->style[id - 1].base;
    }
    while (n) {
        const OStyle *s = &od->style[chain[--n]];
        ch->flags = (ch->flags & (OByte)~s->ch.set) | (s->ch.flags & s->ch.set);
        ch->set |= s->ch.set;
        if (s->ch.size2) ch->size2 = s->ch.size2;
        if (s->ch.caps) ch->caps = s->ch.caps;
        if (s->ch.color.state != DOCX_COLOR_NONE) ch->color = s->ch.color;
        if (pa) {
            if (s->pa.just != UNSET) pa->just = s->pa.just;
            if (s->pa.list != UNSET) pa->list = s->pa.list;
            if (s->pa.level != UNSET) pa->level = s->pa.level;
        }
    }
}
/* Formatvorlagen (STSH): je Vorlage Laenge, fester Teil (base
 * Byte), Name, dann die Eigenschaften fuer Absatz und Zeichen,
 * jeweils auf gerader Stelle. */
void readStyles(void)
{
    ODword p = fibPos(FIB_STYLES), e = p + fibLen(FIB_STYLES); OWord count, i, fixed;
    if (!fibLen(FIB_STYLES)) return;
    count = TAB16(p + 2); fixed = TAB16(p + 4);
    p += 2 + (ODword)TAB16(p);
    for (i = 0; i < count && i < MAX_OSTYLES && p + 2 <= e; i++) {
        OWord len = TAB16(p), f, k; ODword q = p + 2, start = q, end = q + len;
        OStyle *s = &od->style[od->styles++];
        p = end;
        s->base = 0; clearChar(&s->ch); clearPara(&s->pa);
        if (len < 10) continue;                            /* unbenutzt */
        f = TAB16(q + 2);                                  /* Art, Grundlage */
        s->base = (f >> 4) == 0xFFF ? 0 : (f >> 4) + 1;
        q += fixed; q += 2 + 2 * ((ODword)TAB16(q) + 1);   /* Name */
        f &= 15;
        if (f != 1 && f != 2) continue;                    /* nur Absatz und Zeichen */
        if (f == 1) {
            if ((q - start) & 1) q++;
            k = TAB16(q); q += 2;
            if (k > 2 && q + k <= end) applyProps(CA_TABLE, ST_TABLE, q + 2, k - 2, 0, &s->pa, 0);
            q += k;
        }
        if ((q - start) & 1) q++;
        k = TAB16(q); q += 2;
        if (k && q + k <= end) applyProps(CA_TABLE, ST_TABLE, q, k, &s->ch, 0, 0);
    }
}
/* Listen: PlfLst beschreibt die Listenarten mit ihren Ebenen, PlfLfo
 * die im Text benutzten Listen (Nummer = pa.list), die auf eine
 * Listenart verweisen. Mehrere LFO derselben Art zaehlen gemeinsam
 * weiter, es sei denn, das LFO setzt einen eigenen Anfang. */
void readLists(void)
{
    ODword p = fibPos(FIB_LISTS), q; OWord n, i, k;
    if (!fibLen(FIB_LISTS) || !fibLen(FIB_LFOS)) return;
    n = TAB16(p); q = p + fibLen(FIB_LISTS);               /* die Ebenen folgen dahinter */
    for (i = 0; i < n; i++) {
        ODword f = p + 2 + 28 * (ODword)i; OList *l = 0; int lv, levels;
        levels = (get8(CA_PIECE, ST_TABLE, f + 26) & 1) ? 1 : 9;
        if (od->lists < MAX_OLISTS) {
            l = &od->list[od->lists++];
            l->id = get32(CA_PIECE, ST_TABLE, f);
            memset(l->fmt, DOCX_FMT_NONE, 9); memset(l->start, 1, 9);
        }
        for (lv = 0; lv < levels; lv++) {
            OWord cc = TAB8(q + 24), cp = TAB8(q + 25), chars, x, holders = 0;
            ODword t = q + 28 + cp + cc;                   /* Text der Ebene */
            chars = TAB16(t);
            if (l) {
                OByte nfc = TAB8(q + 4);
                l->start[lv] = TAB8(q);
                l->fmt[lv] = nfc == 23 ? DOCX_FMT_BULLET : nfc == 255 ? DOCX_FMT_NONE :
                             nfc == 1 ? DOCX_FMT_UPPER_ROMAN : nfc == 2 ? DOCX_FMT_LOWER_ROMAN :
                             nfc == 3 ? DOCX_FMT_UPPER_LETTER : nfc == 4 ? DOCX_FMT_LOWER_LETTER :
                             DOCX_FMT_DECIMAL;
                /* Zeichen 0..8 sind Platzhalter fuer Nummern; ohne
                 * einen zeigt die Ebene keine Nummer */
                for (k = 0; k < chars && k < 40; k++) {
                    x = TAB16(t + 2 + 2 * (ODword)k);
                    if (x < 9) holders++;
                }
                if (!holders && l->fmt[lv] != DOCX_FMT_BULLET) l->fmt[lv] = DOCX_FMT_NONE;
            }
            q = t + 2 + 2 * (ODword)chars;
            if (q > od->st[ST_TABLE].size) return;
        }
    }
    p = fibPos(FIB_LFOS); n = TAB16(p);
    for (i = 0; i < n && od->lfos < MAX_OLFO; i++) {
        ODword f = p + 4 + 16 * (ODword)i, id = TAB32(f); OLfo *u = &od->lfo[od->lfos];
        u->list = 0xFF; u->counter = (OByte)od->lfos; od->lfos++;
        for (k = 0; k < od->lists; k++) if (od->list[k].id == id) u->list = (OByte)k;
        if (!TAB8(f + 12))                                 /* kein eigener Anfang */
            for (k = 0; k + 1 < od->lfos; k++)
                if (od->lfo[k].list == u->list) { u->counter = od->lfo[k].counter; break; }
    }
}

/* ---------- Text und Formatseiten ---------- */
/* Stuecktabelle suchen (Clx: erst Eigenschaften, dann die Tabelle) */
int findPieces(void)
{
    ODword p = fibPos(FIB_PIECES), e = p + fibLen(FIB_PIECES);
    while (p + 5 <= e) {
        if (TAB8(p) == 1) { p += 3 + (ODword)TAB16(p + 1); continue; }
        if (TAB8(p) != 2) break;
        od->pieces = (OWord)((TAB32(p + 1) - 4) / 12); od->pcd = p + 5;
        return od->pieces != 0;
    }
    return 0;
}
#define PC32(p) get32(CA_PIECE, ST_TABLE, p)
/* Stueck, in dem cp liegt, zum laufenden machen (Halbierungssuche) */
int piece(ODword cp)
{
    OWord lo = 0, hi = od->pieces;
    if (cp >= od->p0 && cp < od->p1) return 1;
    while (hi - lo > 1) {
        OWord m = (lo + hi) >> 1;
        if (PC32(od->pcd + 4 * (ODword)m) <= cp) lo = m; else hi = m;
    }
    od->p0 = PC32(od->pcd + 4 * (ODword)lo);
    od->p1 = PC32(od->pcd + 4 * (ODword)lo + 4);
    od->pfc = PC32(od->pcd + 4 * ((ODword)od->pieces + 1) + 8 * (ODword)lo + 2);
    /* Bit 30: 8 Bit je Zeichen, dann steht die doppelte Lage da */
    od->p8 = (od->pfc & 0x40000000ul) != 0;
    if (od->p8) od->pfc = (od->pfc & 0x3FFFFFFFul) >> 1;
    return cp >= od->p0 && cp < od->p1;
}
/* Dateistelle (im Strom WordDocument) der Zeichenstelle cp */
ODword fcOf(ODword cp)
{
    ODword o = cp - od->p0;
    return od->pfc + (od->p8 ? o : o + o);
}
/* Zeichen bei cp als Unicode. 80h..9Fh der 8-Bit-Stuecke sind
 * Windows-Zeichen (Anfuehrungszeichen, Euro ...). */
OWord charAt(ODword cp)
{
    static const OWord win[32] = {
        0x20AC,0,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,
        0x0160,0x2039,0x0152,0,0x017D,0,0,0x2018,0x2019,0x201C,0x201D,
        0x2022,0x2013,0x2014,0x02DC,0x2122,0x0161,0x203A,0x0153,0,0x017E,0x0178};
    OWord c;
    if (!piece(cp)) return 0;
    if (!od->p8) return get16(CA_TEXT, ST_WORD, fcOf(cp));
    c = get8(CA_TEXT, ST_WORD, fcOf(cp));
    return c >= 0x80 && c < 0xA0 ? win[c - 0x80] : c;
}
/* Formatseite und Lauf zur Dateistelle fc suchen. bte = Verzeichnis
 * der Seiten, n = ihre Zahl. Rueckgabe Lage der Seite (0 = nichts
 * gefunden), *run = Nummer des Laufs, *end = dessen Ende. */
ODword findRun(OByte ca, ODword bte, OWord n, ODword fc, OWord *run, ODword *end)
{
    OWord lo = 0, hi = n, m, count; ODword page;
    *end = NO_POS;
    if (!n) return 0;
    while (hi - lo > 1) {
        m = (lo + hi) >> 1;
        if (TAB32(bte + 4 * (ODword)m) <= fc) lo = m; else hi = m;
    }
    page = (TAB32(bte + 4 * ((ODword)n + 1) + 4 * (ODword)lo) & 0x3FFFFFul) << 9;
    count = get8(ca, ST_WORD, page + 511);                 /* letztes Byte: Zahl der Laeufe */
    if (!count || count > 101) return 0;
    lo = 0; hi = count;
    while (hi - lo > 1) {
        m = (lo + hi) >> 1;
        if (get32(ca, ST_WORD, page + 4 * (ODword)m) <= fc) lo = m; else hi = m;
    }
    *run = lo; *end = get32(ca, ST_WORD, page + 4 * (ODword)lo + 4);
    if (*end <= fc) { *end = NO_POS; return 0; }
    return page;
}
/* Zeichenformat bei cp nach od->run, gueltig bis od->chEnd */
void charFormat(ODword cp)
{
    OWord k; ODword fc, end, page, n;
    piece(cp); fc = fcOf(cp);
    od->run = od->chBase; od->special = 0; od->picPos = NO_POS;
    od->chEnd = od->p1;
    page = findRun(CA_CHAR, od->bteChar, od->nChar, fc, &k, &end);
    if (page) {
        ODword t = page + 4 * ((ODword)get8(CA_CHAR, ST_WORD, page + 511) + 1) + k;
        OWord o = 2 * (OWord)get8(CA_CHAR, ST_WORD, t);
        if (o) applyProps(CA_CHAR, ST_WORD, page + o + 1, get8(CA_CHAR, ST_WORD, page + o), &od->run, 0, 1);
        n = end - fc;
        if (!od->p8) n = (n + 1) >> 1;
        if (n < od->p1 - cp) od->chEnd = cp + n;
    }
    if (od->chEnd <= cp) od->chEnd = cp + 1;
}
/* Ende des Absatzes suchen, der bei cp beginnt (-> od->paEnd), und
 * sein Format nach od->chBase und od->pa holen. Das Format haengt
 * an der Absatzmarke, also am letzten Zeichen. */
void paraFormat(ODword cp)
{
    OWord k; ODword fc, end, page;
    od->paEnd = od->ccp;
    for (; cp < od->ccp; cp++) {
        OWord c = charAt(cp);
        if (c == 13 || c == 7) { od->paEnd = cp + 1; break; }
        if (c == 12) {      /* Umbruch: Absatzende nur, wenn das Format hier endet */
            fc = fcOf(cp);
            if (findRun(CA_PARA, od->btePara, od->nPara, fc, &k, &end) &&
                end <= fc + (od->p8 ? 1 : 2)) { od->paEnd = cp + 1; break; }
        }
    }
    if (cp >= od->ccp) cp = od->ccp - 1;
    piece(cp); fc = fcOf(cp);
    clearChar(&od->chBase); od->chBase.size2 = 20;         /* Vorgabe von Word: 10 Punkt */
    clearPara(&od->pa); od->inTable = od->rowEnd = 0;
    page = findRun(CA_PARA, od->btePara, od->nPara, fc, &k, &end);
    if (page) {
        ODword t = page + 4 * ((ODword)get8(CA_PARA, ST_WORD, page + 511) + 1) + 13 * (ODword)k;
        OWord o = 2 * (OWord)get8(CA_PARA, ST_WORD, t), n;
        if (o) {            /* Laenge in Worten, Vorlage, Eigenschaften */
            n = get8(CA_PARA, ST_WORD, page + o++);
            if (!n) n = 2 * (OWord)get8(CA_PARA, ST_WORD, page + o++);
            else n = 2 * n - 1;
            useStyle(get16(CA_PARA, ST_WORD, page + o) + 1, &od->chBase, &od->pa);
            if (n > 2) applyProps(CA_PARA, ST_WORD, page + o + 2, n - 2, 0, &od->pa, 1);
            return;
        }
    }
    useStyle(1, &od->chBase, &od->pa);                     /* Vorlage "Standard" */
}

/* ---------- Bilder ---------- */
/* Zwischen p und e nach PNG- oder JPEG-Daten suchen. Zeichnungen
 * bestehen aus Saetzen: 2 Byte Fassung, 2 Byte Art, 4 Byte Laenge. */
int findBlip(OByte no, ODword p, ODword e, OPic *pic)
{
    int guard = 0;
    pic->kind = DOCOLD_PIC_NONE;
    while (p + 8 <= e && guard++ < 60) {
        OWord ver = get16(CA_DATA, no, p), type = get16(CA_DATA, no, p + 2);
        ODword len = get32(CA_DATA, no, p + 4);
        p += 8;
        if (type == 0xF007) {               /* Eintrag, das Bild folgt darin */
            p += 36 + (ODword)get8(CA_DATA, no, p + 33);
            continue;
        }
        if (type >= 0xF01A && type <= 0xF02A) {
            if (type == 0xF01E || type == 0xF01D || type == 0xF02A) {
                OWord head = ((ver >> 4) & 1) ? 33 : 17;   /* zwei oder eine Kennung */
                if (len <= head) return 0;
                pic->kind = type == 0xF01E ? DOCOLD_PIC_PNG : DOCOLD_PIC_JPEG;
                pic->stream = no; pic->pos = p + head; pic->len = len - head;
                return 1;
            }
            return 0;                       /* EMF, WMF, PICT, DIB */
        }
        if (len > e - p) return 0;
        p += len;
    }
    return 0;
}
/* Verankerte Bilder (Zeichen 8 im Text): Die Stelle fuehrt ueber die
 * Ankertabelle zur Kennung einer Form, die Form (Satz F00Ah, danach
 * ihre Eigenschaften F00Bh) nennt mit Eigenschaft 104h die Nummer
 * des Bildes im gemeinsamen Bildspeicher. */
OWord shapeImage(ODword id)                 /* -> Bildnummer, 0 = keine */
{
    ODword p = od->drawing, shape = 0; int guard = 0;
    if (!p) return 0;
    p += 8 + TAB32(p + 4);                  /* hinter den gemeinsamen Teil */
    while (p + 8 < od->drawingEnd && guard++ < 6000) {
        OWord ver = TAB16(p), type = TAB16(p + 2), k; ODword len;
        if (type == 0x02F0 || (type & 0xFF00) != 0xF000) { /* ein Byte vor jeder Zeichnung */
            if (TAB16(p + 3) == 0xF002) { p++; continue; }
            return 0;
        }
        len = TAB32(p + 4); p += 8;
        if (type >= 0xF002 && type <= 0xF004) continue;    /* Behaelter: hinein */
        if (type == 0xF00A) shape = TAB32(p);
        if (type == 0xF00B && shape == id) {
            for (k = 0; k < (ver >> 4) && 6 * (ODword)k < len; k++)
                if ((TAB16(p + 6 * (ODword)k) & 0x3FFF) == 0x104)
                    return TAB16(p + 6 * (ODword)k + 2);
            return 0;
        }
        p += len;
    }
    return 0;
}
ODword storeEntry(OWord n)                  /* Eintrag n im Bildspeicher -> Lage */
{
    ODword p = od->drawing, e; int guard = 0;
    if (!p || !n) return 0;
    e = p + 8 + TAB32(p + 4); p += 8;
    while (p + 8 < e && guard++ < 1000) {
        OWord type = TAB16(p + 2);
        if (type == 0xF001) { p += 8; continue; }
        if (type == 0xF007 && !--n) return p + 8;
        p += 8 + TAB32(p + 4);
    }
    return 0;
}

/* ---------- Ausgabe an den Host ---------- */
void flushOld(void)
{
    if (!od->textLen) return;
    od->text[od->textLen] = 0; od->textLen = 0;
    if (od->imagesOnly) return;
    DocxHostTextRun(od->text, &od->attr);
    od->paraText = od->rowText = 1;
}
/* Ein GEOS-Zeichen mit Format f ausgeben (0 = ohne Format, fuer
 * Trenner). Gesammelt wird, bis sich das Format aendert. */
void putOld(unsigned char g, const OChar *f)
{
    DocxCharAttr a;
    if (!g || od->imagesOnly) return;
    memset(&a, 0, sizeof(a));
    if (f) {
        a.bold = (f->flags & CF_BOLD) != 0;
        a.italic = (f->flags & CF_ITALIC) != 0;
        a.underline = (f->flags & CF_UNDER) != 0;
        a.sizeHalfPoints = f->size2;
        a.color = f->color;
    }
    if (od->textLen >= (int)sizeof(od->text) - 1 ||
        (od->textLen && memcmp(&a, &od->attr, sizeof(a)))) flushOld();
    od->attr = a;
    od->text[od->textLen++] = (char)g;
}
/* Unicode-Zeichen mit dem laufenden Format ausgeben */
void putUnicode(OWord u)
{
    if (u >= 0xDC00 && u < 0xE000) return;                 /* zweite Haelfte eines Paars */
    if (u >= 0xF000 && u < 0xF100) { putOld(0xA5, &od->run); return; } /* Symbolschrift */
    if (od->run.caps == 1) {
        if ((u >= 'a' && u <= 'z') || (u >= 0xE0 && u <= 0xFE && u != 0xF7)) u -= 32;
    }
    putOld(DocxUnicodeToGeos(u), &od->run);
}
/* Bild melden. Vorscan und Hauptlauf melden dieselben Bilder in
 * derselben Reihenfolge; nur der Vorscan merkt sich ihre Lage. */
void putImage(const OPic *pic, ODword w20, ODword h20)     /* Masse in Twips */
{
    char id[8]; int i = 0, n = od->pics;
    if (od->imagesOnly) {
        if (n >= MAX_OPICS) return;
        od->pic[od->pics++] = *pic;
    }
    flushOld();
    id[i++] = '#';
    if (n > 9) id[i++] = (char)('0' + n / 10 % 10);
    id[i++] = (char)('0' + n % 10); id[i] = 0;
    if (w20 > 30000) w20 = 30000;
    if (h20 > 30000) h20 = 30000;
    DocxHostImage(id, (int)((w20 + 10) / 20), (int)((h20 + 10) / 20));
    od->paraText = od->rowText = 1;
}
/* Bild im Text (Zeichen 1): od->picPos zeigt auf einen Kopf im Strom
 * Data: Laenge, Kopflaenge, Art, bei 1Ch/1Eh die Groesse in Twips,
 * bei 20h/22h die Vergroesserung in Promille */
void inlineImage(void)
{
    ODword s = od->picPos, p, e; OPic pic;
    if (s >= od->st[ST_DATA].size) return;
    e = s + get32(CA_DATA, ST_DATA, s);
    if (e > od->st[ST_DATA].size) e = od->st[ST_DATA].size;
    p = s + get16(CA_DATA, ST_DATA, s + 4);
    if (get16(CA_DATA, ST_DATA, s + 6) == 0x66)            /* Name der Bilddatei */
        p += 1 + (ODword)get8(CA_DATA, ST_DATA, p);
    if (get16(CA_DATA, ST_DATA, p + 2) == 0xF004)          /* Form ueberspringen */
        p += 8 + get32(CA_DATA, ST_DATA, p + 4);
    if (!findBlip(ST_DATA, p, e, &pic)) return;
    putImage(&pic,
        (ODword)get16(CA_DATA, ST_DATA, s + 0x1C) * get16(CA_DATA, ST_DATA, s + 0x20) / 1000,
        (ODword)get16(CA_DATA, ST_DATA, s + 0x1E) * get16(CA_DATA, ST_DATA, s + 0x22) / 1000);
}
void anchoredImage(ODword cp)
{
    OWord i, n; ODword q, f; OPic pic; OLong w, h;
    for (i = 0; i < od->anchors; i++) if (TAB32(od->spa + 4 * (ODword)i) == cp) break;
    if (i == od->anchors) return;
    q = od->spa + 4 * ((ODword)od->anchors + 1) + 26 * (ODword)i;
    n = shapeImage(TAB32(q));
    if (!n || !(f = storeEntry(n))) return;
    f = TAB32(f + 28);                      /* Lage des Bildes in WordDocument */
    if (f >= od->st[ST_WORD].size || !findBlip(ST_WORD, f, od->st[ST_WORD].size, &pic)) return;
    w = (OLong)(TAB32(q + 12) - TAB32(q + 4)); h = (OLong)(TAB32(q + 16) - TAB32(q + 8));
    if (w <= 0 || h <= 0) w = h = 0;
    putImage(&pic, (ODword)w, (ODword)h);
}

/* ---------- Ablauf ---------- */
/* Listenangaben des Absatzes nach a, Zaehler weiterzaehlen */
void listAttr(DocxParaAttr *a)
{
    const OList *l; const OLfo *u; OWord *c; int lv, k;
    a->listLevel = -1;
    if (od->pa.list == UNSET || od->pa.list <= 0 || od->pa.list > (short)od->lfos) return;
    u = &od->lfo[od->pa.list - 1];
    if (u->list == 0xFF) return;
    l = &od->list[u->list]; lv = od->pa.level == UNSET ? 0 : od->pa.level;
    a->listFmt = l->fmt[lv];
    if (a->listFmt == DOCX_FMT_NONE) return;
    a->listLevel = lv;
    a->listKind = a->listFmt == DOCX_FMT_BULLET ? DOCX_LIST_BULLET : DOCX_LIST_NUMBER;
    c = od->counter[u->counter];
    c[lv] = c[lv] == 0xFFFF ? l->start[lv] : c[lv] + 1;
    for (k = lv + 1; k < 9; k++) c[k] = 0xFFFF;            /* tiefere Ebenen neu */
    a->listNumber = c[lv];
    /* das Listenzeichen hat die Farbe der Absatzmarke */
    charFormat(od->paEnd - 1); od->chEnd = 0;
    a->color = od->run.color;
}
/* Tabellenzeile beginnen. Die Spaltenbreiten stehen erst an der
 * Marke am Zeilenende, der Host braucht sie aber vor dem Text: also
 * bis dorthin vorauslesen und danach den Absatz erneut einlesen. */
void beginRowOld(ODword cp)
{
    DocxParaAttr a; ODword at = cp; int guard = 0;
    od->gridCount = 0;
    while (at < od->ccp && guard++ < 1000) {
        paraFormat(at);
        if (!od->inTable || od->rowEnd) break;
        at = od->paEnd;
    }
    paraFormat(cp);
    memset(&a, 0, sizeof(a));
    a.listLevel = -1; a.inTableCell = a.isTableRow = 1;
    DocxSetTabs(&a, od->grid, od->gridCount);
    od->inRow = 1; od->rowText = 0; od->column = 0; od->cellState = 0;
    if (!od->imagesOnly) DocxHostParaBegin(&a);
}
void endRowOld(void)
{
    if (!od->inRow) return;
    flushOld();
    if (!od->rowText) { putOld(' ', 0); flushOld(); }
    if (!od->imagesOnly) DocxHostParaEnd();
    od->inRow = 0;
}
/* Absatz bei cp beginnen. cellState: 0 = neue Zelle, 2 = in der
 * Zelle stand schon ein Absatz (wird mit Leerzeichen angehaengt). */
void beginParaOld(ODword cp)
{
    DocxParaAttr a;
    paraFormat(cp);
    od->inPara = 1; od->chEnd = 0; od->paraText = 0;
    memset(&a, 0, sizeof(a));
    if (od->inTable) {
        if (!od->inRow && !od->rowEnd) beginRowOld(cp);
        if (od->rowEnd) return;
        if (od->cellState == 2) putOld(' ', 0);
        else if (od->column++) putOld('\t', 0);
        od->cellState = 1;
        listAttr(&a);
        if (a.listLevel >= 0) {             /* Listenzeichen als Text in die Zelle */
            char prefix[16]; int i; OChar f = od->chBase;
            f.color = a.color; f.flags = 0;
            DocxFormatListPrefix(&a, prefix);
            for (i = 0; prefix[i]; i++) putOld((unsigned char)prefix[i], &f);
        }
        return;
    }
    endRowOld();                            /* kaputte Tabelle ohne Zeilenende */
    a.justification = od->pa.just == UNSET ? DOCX_JUST_LEFT : od->pa.just;
    listAttr(&a);
    if (!od->imagesOnly) DocxHostParaBegin(&a);
}
/* Absatz beenden; c ist sein letztes Zeichen (7 = Zellenende) */
void endParaOld(OWord c)
{
    od->inPara = 0;
    if (od->inTable) {
        if (od->rowEnd) endRowOld();
        else od->cellState = c == 7 ? 0 : 2;
        return;
    }
    flushOld();
    if (!od->paraText) { putOld(' ', &od->chBase); flushOld(); } /* Leerzeile erhalten */
    if (!od->imagesOnly) DocxHostParaEnd();
}
/* Den Haupttext durchlaufen und melden */
void DocOldScan(int imagesOnly)
{
    int i, k;
    od->imagesOnly = (OByte)imagesOnly;
    if (imagesOnly) {
        od->pics = 0;
        if (!od->st[ST_DATA].size && !od->anchors) return; /* keine Bilder: Lauf sparen */
    }
    for (i = 0; i < MAX_OLFO; i++) for (k = 0; k < 9; k++) od->counter[i][k] = 0xFFFF;
    od->inPara = od->inRow = 0; od->field = od->fieldSkip = 0; od->textLen = 0;
    if (!imagesOnly) od->pics = 0;
    for (od->cp = 0; od->cp < od->ccp; od->cp++) {
        ODword cp = od->cp; OWord c; int last;
        if (!od->inPara) beginParaOld(cp);
        c = charAt(cp);
        last = cp + 1 >= od->paEnd;
        if (last && (c == 13 || c == 7 || c == 12)) { endParaOld(c); continue; }
        if (cp >= od->chEnd) charFormat(cp);
        /* Felder: 13h Anweisung 14h Ergebnis 15h. Die Anweisung
         * (z. B. HYPERLINK "...") weglassen, das Ergebnis behalten. */
        if (c == 0x13) { od->field++; if (!od->fieldSkip) od->fieldSkip = od->field; }
        else if (c == 0x14) { if (od->fieldSkip == od->field) od->fieldSkip = 0; }
        else if (c == 0x15) {
            if (od->fieldSkip == od->field) od->fieldSkip = 0;
            if (od->field) od->field--;
        }
        else if (od->fieldSkip || (od->run.flags & CF_HIDDEN)) ;
        else if (od->special == 1 && c < 0x20 && c != 9 && c != 11 && c != 12) {
            if (c == 1) inlineImage();
            else if (c == 8) anchoredImage(cp);
        }
        else if (od->special == 2) putOld(0xA5, &od->run); /* Zeichen einer Symbolschrift */
        else if (c == 9) putOld(od->inTable ? ' ' : '\t', &od->run);
        else if (c == 11 || c == 12) putOld(od->inTable ? ' ' : '\r', &od->run); /* Umbruch */
        else if (c == 30) putOld('-', &od->run);           /* geschuetzter Bindestrich */
        else if (c >= 0x20) putUnicode(c);
        if (last) endParaOld(13);                          /* Text ohne Absatzmarke am Ende */
    }
    endRowOld();
}

int DocOldOpen(int probeOnly)
{
    int err, i;
    od = (DocOld *)DocHostAlloc((unsigned)sizeof(DocOld));
    if (!od) return DOCOLD_NOMEM;
    memset(od, 0, sizeof(DocOld));
    for (i = 0; i < CA_COUNT; i++) od->ca[i].page = NO_POS;
    od->fatPage = NO_SECTOR;
    if ((err = openCompound()) != 0 || probeOnly) return err;
    od->ca[CA_DATA].page = NO_POS;
    od->ccp = get32(CA_TEXT, ST_WORD, 0x4C);
    od->bteChar = fibPos(FIB_CHARBTE); od->btePara = fibPos(FIB_PARABTE);
    if (fibLen(FIB_CHARBTE) >= 12) od->nChar = (OWord)((fibLen(FIB_CHARBTE) - 4) >> 3);
    if (fibLen(FIB_PARABTE) >= 12) od->nPara = (OWord)((fibLen(FIB_PARABTE) - 4) >> 3);
    if (!findPieces()) return DOCOLD_NOTWORD;
    /* nicht ueber das Ende der Stuecktabelle hinaus lesen */
    { ODword all = PC32(od->pcd + 4 * (ODword)od->pieces); if (od->ccp > all) od->ccp = all; }
    if (od->ccp > od->st[ST_WORD].size) return DOCOLD_NOTWORD;
    if (fibLen(FIB_ANCHORS) > 34 && fibLen(FIB_DRAWING) > 16) {
        od->spa = fibPos(FIB_ANCHORS); od->anchors = (OWord)((fibLen(FIB_ANCHORS) - 4) / 30);
        od->drawing = fibPos(FIB_DRAWING); od->drawingEnd = od->drawing + fibLen(FIB_DRAWING);
    }
    readStyles(); readLists();
    return DOCOLD_OK;
}
void DocOldClose(void) { if (od) DocHostFree(); od = 0; }

int DocOldImageKind(int index)
{ return od && index >= 0 && index < od->pics ? od->pic[index].kind : DOCOLD_PIC_NONE; }

int DocOldImageRead(int index, unsigned long offset, void *buf, int n)
{
    const OPic *p;
    if (!od || index < 0 || index >= od->pics) return 0;
    p = &od->pic[index];
    if (offset >= p->len) return 0;
    if ((ODword)n > p->len - (ODword)offset) n = (int)(p->len - (ODword)offset);
    return (int)streamRead(p->stream, p->pos + (ODword)offset, (OByte *)buf, (OWord)n);
}
