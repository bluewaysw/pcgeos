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

/* gwexp.c - Kern des GeoWrite-Exports: durch den Text laufen.
 *
 * Leseanleitung:
 * Diese Datei wird nicht einzeln uebersetzt, sondern eingebunden,
 * unter FreeGEOS von exptproc.goc, im PC-Programm von out_docx.c
 * und out_odt.c. Vorher legt GW_ODT fest, welches Format entsteht.
 * Benutzt wird von aussen nur GwExportDocx bzw. GwExportOdt.
 *
 * Der Text wird zweimal gelesen (WalkPart):
 *   1. Durchgang: Formate sammeln. ODT braucht alle benutzten
 *      Formate als Vorlagen, bevor der Text kommt.
 *   2. Durchgang: schreiben.
 * Bilder kommen erst danach, weil in ein ZIP immer nur ein
 * Eintrag zur Zeit geschrieben werden kann.
 */
#include "gwexp.h"

/* Konstante Texte ins Code-Segment legen: Unter GEOS ist das
 * gemeinsame Datensegment (dgroup) knapp und immer im Speicher. */
#ifdef __GEOS__
#define GWCONST static const char __based(__segname("_CODE"))
#define GWFN    /* glue findet static-Funktionen nicht */
#else
#define GWCONST static const char
#define GWFN    static
#endif

#define GW_BUF        1024 /* Schreibpuffer */
#define GW_MAX_COMBO  500  /* verschiedene Absatzvorlagen */
#define GW_MAX_CHARS  400  /* verschiedene Zeichenvorlagen */
#define GW_MAX_IMAGES 200

/* Umbruch vor einem Absatz */
#define BRK_NONE  0
#define BRK_COL   1 /* Spalte (bei einer Spalte: Seite) */
#define BRK_PAGE  2 /* Seite (Abschnittswechsel) */
#define BRK_FIRST 3 /* kein Umbruch: Anfang des Haupttextes */
#define BRK_TOP   4 /* ebenso, Anfang eines anderen Teils */
/* Bei allen ausser BRK_NONE beginnt der Absatz ganz oben. Dort laesst
 * GeoWrite seinen Abstand nach oben weg, also auch der Export. */

/* Absatzvorlage: Absatzformat, Zeichenformat am Absatzanfang (gibt
 * leeren Absaetzen ihre Hoehe) und Umbruch davor. */
typedef struct {
    gwWord paraToken, charToken;
    gwByte breakBefore;
} GwParaStyle;

/* Arbeitsspeicher eines Exports, vom Host angefordert */
typedef struct {
    char buffer[GW_BUF];
    unsigned bufferLen;
    int error; /* GW_..., bleibt nach dem ersten Fehler */
    GwPage page;
    int part;
    int collecting; /* 1 = erster Durchgang */
    int paraOpen, runOpen;
    gwWord runCharToken;    /* Zeichenformat des offenen Laufs */
    int afterSpace;         /* ODT: letztes Zeichen war Leerzeichen */
    unsigned pendingSpaces; /* ODT: gesammelte Leerzeichen */
    gwWord loadedCharToken; /* Token zu ch, GW_NONE = keins geladen */
    GwChar charFormat;
    GwPara paraFormat;
    GwGraphic graphic;
    unsigned paraStyleCount, charStyleCount, imageCount;
    unsigned firstPartImage; /* erstes Bild des laufenden Teils */
    GwParaStyle paraStyles[GW_MAX_COMBO];
    gwWord charStyles[GW_MAX_CHARS];
    gwWord imageTokens[GW_MAX_IMAGES];
} GwState;

static GwState *state;

/* --- Ausgabe --- */

/* Schreibpuffer an den Host geben */
GWFN void FlushBuffer(void)
{
    if (state->bufferLen && !state->error &&
        !GwHostWrite(state->buffer, state->bufferLen))
        state->error = GW_EWRITE;
    state->bufferLen = 0;
}

/* ein Byte schreiben */
GWFN void PutChar(char c)
{
    if (state->bufferLen >= GW_BUF) FlushBuffer();
    state->buffer[state->bufferLen++] = c;
}

/* Text unveraendert schreiben (fertiges XML) */
GWFN void PutText(const char *text)
{
    while (*text) PutChar(*text++);
}
/* ganze Zahl dezimal */
GWFN void PutNumber(long value)
{
    char digits[24];
    int count = 0;
    if (value < 0) {
        PutChar('-');
        value = -value;
    }
    do {
        digits[count++] = (char)('0' + (int)(value % 10));
        value /= 10;
    } while (value);
    while (count) PutChar(digits[--count]);
}
/* Byte bzw. Farbe hexadezimal */
GWFN void PutHexByte(gwByte value)
{
    int shift;
    for (shift = 4; shift >= 0; shift -= 4) {
        int digit = (value >> shift) & 15;
        PutChar((char)(digit < 10 ? '0' + digit : 'A' + digit - 10));
    }
}

/* Farbe als RRGGBB */
GWFN void PutColor(const GwColor *color)
{
    PutHexByte(color->red);
    PutHexByte(color->green);
    PutHexByte(color->blue);
}
/* Attribut name="zahl" */
GWFN void PutAttrNumber(const char *name, long value)
{
    PutChar(' ');
    PutText(name);
    PutText("=\"");
    PutNumber(value);
    PutChar('"');
}

/* ZIP-Eintrag beginnen; Rueckgabe 0 = nach einem Fehler nichts mehr tun */
GWFN int OpenEntry(const char *name, int uncompressed)
{
    if (state->error) return 0;
    if (!GwHostOpen(name, uncompressed)) state->error = GW_EWRITE;
    return !state->error;
}

/* ZIP-Eintrag abschliessen */
GWFN void CloseEntry(void)
{
    FlushBuffer();
    if (!GwHostClose() && !state->error) state->error = GW_EWRITE;
}

/* --- Zeichensatz --- */

/* Unicode-Zeichen als UTF-8, ein bis drei Bytes */
GWFN void PutUtf8(gwWord code)
{
    if (code < 0x80)
        PutChar((char)code);
    else if (code < 0x800) {
        PutChar((char)(0xC0 | (code >> 6)));
        PutChar((char)(0x80 | (code & 0x3F)));
    } else {
        PutChar((char)(0xE0 | (code >> 12)));
        PutChar((char)(0x80 | ((code >> 6) & 0x3F)));
        PutChar((char)(0x80 | (code & 0x3F)));
    }
}
/* Ein GEOS-Zeichen fuer XML. symbol = Zeichen einer Symbolschrift:
 * Word und LibreOffice erwarten sie ab U+F000. */
GWFN void PutGeosChar(gwByte c, int isSymbolFont)
{
    if (isSymbolFont && c > 0x20) {
        PutUtf8((gwWord)(0xF000 | c));
        return;
    }
    switch (c) {
    case '&': PutText("&amp;"); return;
    case '<': PutText("&lt;"); return;
    case '>': PutText("&gt;"); return;
    case '"': PutText("&quot;"); return;
    case 0x1b: PutUtf8(0x2009); return; /* C_THINSPACE */
    case 0x1c: PutUtf8(0x2002); return; /* C_ENSPACE */
    case 0x1d: PutUtf8(0x2003); return; /* C_EMSPACE */
    case 0x1e: PutUtf8(0x2011); return; /* C_NONBRKHYPHEN */
    case 0x1f: PutUtf8(0x00AD); return; /* C_OPTHYPHEN */
    }
    if (c < 0x20 || c == 0x7f) return; /* Steuerzeichen: nicht in XML */
    PutUtf8(c < 0x80 ? c : GwUni[c - 0x80]);
}
/* Text mit XML-Maskierung (Schriftnamen, feste Texte) */
GWFN void PutEscaped(const char *text)
{
    while (*text) PutGeosChar((gwByte)*text++, 0);
}

/* --- Formate --- */

/* Zeichenformat token nach state->charFormat holen, wenn es dort noch
 * nicht steht */
GWFN void LoadCharFormat(gwWord token)
{
    if (state->loadedCharToken == token) return;
    GwHostChar(token, &state->charFormat);
    state->loadedCharToken = token;
}

/* Zeichenvorlage suchen, im ersten Durchgang auch anlegen. Ist die
 * Tabelle voll, gilt die erste Vorlage: Der Text bleibt vollstaendig,
 * nur sein Aussehen nicht. */
GWFN unsigned FindCharStyle(gwWord token)
{
    unsigned index;
    for (index = 0; index < state->charStyleCount; index++)
        if (state->charStyles[index] == token) return index;
    if (state->collecting && index < GW_MAX_CHARS) {
        state->charStyles[index] = token;
        state->charStyleCount++;
        return index;
    }
    return 0;
}
/* ebenso fuer Absatzvorlagen; voll: gleiche ohne Zeichenformat */
GWFN unsigned FindParaStyle(gwWord paraToken, gwWord charToken, int breakBefore)
{
    unsigned index;
    for (index = 0; index < state->paraStyleCount; index++)
        if (state->paraStyles[index].paraToken == paraToken &&
            state->paraStyles[index].charToken == charToken &&
            state->paraStyles[index].breakBefore == (gwByte)breakBefore)
            return index;
    if (state->collecting && index < GW_MAX_COMBO) {
        state->paraStyles[index].paraToken = paraToken;
        state->paraStyles[index].charToken = charToken;
        state->paraStyles[index].breakBefore = (gwByte)breakBefore;
        state->paraStyleCount++;
        return index;
    }
    for (index = 0; index < state->paraStyleCount; index++)
        if (state->paraStyles[index].paraToken == paraToken &&
            state->paraStyles[index].breakBefore == (gwByte)breakBefore)
            return index;
    return 0;
}

GWFN void ConvertDir(int part);


/* --- Ausgabeformat: stellt die Be...-Funktionen bereit --- */
#ifdef GW_ODT
#include "gwodt.c"
#else
#include "gwdocx.c"
#endif

/* --- Durchlauf --- */

/* Absatz beginnen und seine Vorlage anlegen oder heraussuchen */
GWFN void ParaStart(gwWord paraToken, gwWord charToken, int breakBefore)
{
    unsigned styleIndex = FindParaStyle(paraToken, charToken, breakBefore);
    state->paraOpen = 1;
    if (!state->collecting) BeParaStart(styleIndex, paraToken, charToken, breakBefore);
}
#define SHAPES(part, pos)
/* offenen Textlauf beenden, wenn es einen gibt */
GWFN void RunEnd(void)
{
    if (state->runOpen && !state->collecting) BeRunEnd();
    state->runOpen = 0;
}

/* Textlauf im Format charToken beginnen. Ist schon einer in diesem
 * Format offen, geht er einfach weiter. */
GWFN void RunStart(gwWord charToken)
{
    unsigned styleIndex;
    if (state->runOpen && state->runCharToken == charToken) return;
    RunEnd();
    styleIndex = FindCharStyle(charToken);
    state->runOpen = 1;
    state->runCharToken = charToken;
    if (!state->collecting) {
        LoadCharFormat(charToken);
        BeRunStart(styleIndex);
    }
}

/* Textlauf und Absatz beenden */
GWFN void ParaEnd(void)
{
    RunEnd();
    if (state->paraOpen && !state->collecting) BeParaEnd();
    state->paraOpen = 0;
}

/* Bild oder Feld. Ein Bild bekommt seine Nummer erst im zweiten
 * Durchgang; sie bestimmt spaeter den Dateinamen im ZIP. */
GWFN void PutGraphic(gwWord token, gwWord charToken)
{
    if (token == GW_NONE) return;
    GwHostGraphic(token, &state->graphic);
    if (state->graphic.kind == GWG_NOTHING) return;
    if (state->graphic.kind == GWG_IMAGE) {
        if (state->imageCount >= GW_MAX_IMAGES && !state->collecting) return;
        RunStart(charToken);
        if (state->collecting) return;
        state->imageTokens[state->imageCount++] = token;
        if (!state->graphic.width) state->graphic.width = 1;
        if (!state->graphic.height) state->graphic.height = 1;
        BeImage(state->imageCount);
        return;
    }
    RunStart(charToken);
    if (state->collecting) return;
    if (state->graphic.kind == GWG_TEXT) {
        const char *text = state->graphic.text;
        while (*text) BeChar((gwByte)*text++);
    } else
        BeField(charToken);
}

/* Einen Teil des Dokuments durchlaufen.
 * Umbruchzeichen beenden in GEOS die Zeile. Hier beenden sie den
 * Absatz und werden zum Umbruch vor dem naechsten. Folgt ein Umbruch
 * gleich auf einen Absatzwechsel, entsteht dadurch kein leerer Absatz. */
GWFN void ConvertDir(int part)
{
    GwRun run;
    int breakBefore = part == GW_BODY ? BRK_FIRST : BRK_TOP, anyPara = 0;
    gwWord paraToken = GW_NONE, charToken = GW_NONE;
    state->part = part;
    state->paraOpen = state->runOpen = 0;
    GwHostRewind(part);
    while (!state->error && GwHostNext(&run)) {
        const char *pos = run.text;
        unsigned remaining = run.length;
        paraToken = run.paraToken;
        charToken = run.charToken;
        for (; remaining; remaining--, pos++) {
            gwByte c = (gwByte)*pos;
            if (c == 0 || c == 0x19) continue; /* Ende, Nullbreite */
            if (c == 0x0b || c == 0x0c) {      /* Abschnitt, Spalte */
                /* zwei Umbrueche hintereinander oder einer ganz vorn:
                 * dazwischen liegt eine Seite mit leerem Absatz */
                if (!state->paraOpen && (breakBefore || !anyPara)) {
                    ParaStart(paraToken, charToken, breakBefore);
                    SHAPES(part, GwHostPos() + (unsigned long)(pos - run.text));
                }
                ParaEnd();
                breakBefore = c == 0x0b ? BRK_PAGE : BRK_COL;
                anyPara = 1;
                continue;
            }
            if (!state->paraOpen) {
                ParaStart(paraToken, charToken, breakBefore);
                breakBefore = BRK_NONE;
                anyPara = 1;
                SHAPES(part, GwHostPos() + (unsigned long)(pos - run.text));
            }
            if (c == '\r') {
                ParaEnd();
                continue;
            }
            if (c == 0x1a) {
                PutGraphic(run.graphicToken, charToken);
                continue;
            }
            RunStart(charToken);
            if (state->collecting) continue;
            if (c == '\t')
                BeTab();
            else if (c == '\n')
                BeLineBreak();
            else
                BeChar(c);
        }
    }
    /* Word und ODT verlangen mindestens einen Absatz je Teil; ein
     * Umbruch am Textende braucht ebenfalls einen. */
    if (!state->paraOpen && (breakBefore || !anyPara)) {
        ParaStart(paraToken, charToken, breakBefore);
        SHAPES(part, 0xffffffffUL);
    }
    ParaEnd();
}

/* Das ganze Dokument schreiben: erst Formate sammeln, dann alle Teile,
 * zum Schluss die Bilder. Rueckgabe GW_OK oder Fehler. */
GWFN int ExportDocument(const GwPage *page)
{
    int result;
    unsigned imageNo;
    state = (GwState *)GwHostAlloc(sizeof(GwState));
    if (!state) return GW_EMEM;
    state->page = *page;
    if (!state->page.columns) state->page.columns = 1;
    state->loadedCharToken = GW_NONE;
    state->collecting = 1;
    if (page->hasHeader) ConvertDir(GW_HEADER);
    if (page->hasFooter) ConvertDir(GW_FOOTER);
    ConvertDir(GW_BODY);
    state->collecting = 0;
    BeDocument();
    /* Bilder: fehlt eins, kommt ein leerer Punkt an seine Stelle,
     * damit der Verweis im Text gueltig bleibt. */
    for (imageNo = 0; imageNo < state->imageCount && !state->error; imageNo++) {
        char name[32];
        BeImageName(name, imageNo + 1);
        if (!OpenEntry(name, 1)) break;
        if (!GwHostImage(state->imageTokens[imageNo])) {
            GWCONST emptyPng[] =
                "\211PNG\r\n\032\n\0\0\0\rIHDR\0\0\0\001\0\0\0\001\010\004\0\0\0"
                "\265\034\014\002\0\0\0\013IDATx\332cd\370\017\0\001\005\001\001"
                "\047\030\343f\0\0\0\0IEND\256B`\202";
            unsigned byteNo;
            for (byteNo = 0; byteNo < sizeof(emptyPng) - 1; byteNo++)
                PutChar(emptyPng[byteNo]);
        }
        CloseEntry();
    }
    result = state->error;
    GwHostFree(state);
    state = 0;
    return result;
}

#ifdef GW_ODT
/* Einstieg fuer ODT */
int GwExportOdt(const GwPage *page) { return ExportDocument(page); }
#else
/* Einstieg fuer DOCX */
int GwExportDocx(const GwPage *page) { return ExportDocument(page); }
#endif
