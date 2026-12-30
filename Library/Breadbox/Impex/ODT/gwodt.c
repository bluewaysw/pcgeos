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

/* gwodt.c - Ausgabe als OpenDocument-Text (ODT, ISO/IEC 26300).
 * Wird von gwexp.c eingebunden.
 *
 * Leseanleitung:
 * Ein ODT ist ein ZIP mit diesen Teilen:
 *   mimetype               muss als erstes und ungepackt darin stehen
 *   styles.xml             Seitenformat, Kopf- und Fusszeile
 *   content.xml            der Text
 *   Pictures/imageN.png    die Bilder
 *   META-INF/manifest.xml  Verzeichnis aller Teile
 * ODT kennt keine Formate direkt am Text, nur Vorlagen. Darum stehen
 * vor dem Text "automatische Vorlagen": T0, T1 ... fuer Zeichen und
 * P0, P1 ... fuer Absaetze (die Nummern aus FindCharStyle/FindParaStyle).
 * styles.xml und content.xml brauchen sie jeweils selbst.
 * Alle Masse werden in Punkt geschrieben.
 */

GWCONST odtNs[] =
    " xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\""
    " xmlns:style=\"urn:oasis:names:tc:opendocument:xmlns:style:1.0\""
    " xmlns:text=\"urn:oasis:names:tc:opendocument:xmlns:text:1.0\""
    " xmlns:draw=\"urn:oasis:names:tc:opendocument:xmlns:drawing:1.0\""
    " xmlns:number=\"urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0\""
    " xmlns:fo=\"urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0\""
    " xmlns:svg=\"urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0\""
    " xmlns:xlink=\"http://www.w3.org/1999/xlink\" office:version=\"1.2\">";
GWCONST xmlHead[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

/* Name des Bildes imageNo im ZIP, z. B. Pictures/image1.png */
GWFN void BeImageName(char *out, unsigned imageNo)
{
    GWCONST base[] = "Pictures/image";
    int length;
    for (length = 0; base[length]; length++) out[length] = base[length];
    if (imageNo > 99) out[length++] = (char)('0' + imageNo / 100);
    if (imageNo > 9) out[length++] = (char)('0' + imageNo / 10 % 10);
    out[length++] = (char)('0' + imageNo % 10);
    out[length++] = '.';
    out[length++] = 'p';
    out[length++] = 'n';
    out[length++] = 'g';
    out[length] = 0;
}

/* Attribut mit einem Mass; v in 1/8 Punkt, geschrieben als "12.375pt" */
GWFN void PutAttrPoints(const char *name, long eighths)
{
    int fraction;
    PutChar(' ');
    PutText(name);
    PutText("=\"");
    if (eighths < 0) {
        PutChar('-');
        eighths = -eighths;
    }
    PutNumber(eighths / 8);
    fraction = (int)(eighths % 8) * 125;
    if (fraction) {
        PutChar('.');
        PutChar((char)('0' + fraction / 100));
        PutChar((char)('0' + fraction / 10 % 10));
        PutChar((char)('0' + fraction % 10));
    }
    PutText("pt\"");
}

/* Attribut mit einer Farbe: name="#RRGGBB" */
GWFN void PutAttrColor(const char *name, const GwColor *color)
{
    PutChar(' ');
    PutText(name);
    PutText("=\"#");
    PutColor(color);
    PutChar('"');
}


/* Zeichenformat state->charFormat als style:text-properties. forParagraph = in einer
 * Absatzvorlage: nur Schrift und Groesse, denn alles Weitere wuerde
 * sich auf jeden Text im Absatz vererben. */
GWFN void PutTextProps(int forParagraph)
{
    const GwChar *format = &state->charFormat;
    /* fo:font-family will Namen mit Leerzeichen in Hochkommas */
    PutText("<style:text-properties fo:font-family=\"'");
    PutEscaped(format->font);
    PutText("'\"");
    if (format->family == 4) PutText(" style:font-charset=\"x-symbol\"");
    PutAttrPoints("fo:font-size", format->halfPoints * 4L);
    if (forParagraph) {
        PutText("/>");
        return;
    }
    PutAttrColor("fo:color", &format->color);
    if (format->flags & GWC_BOLD) PutText(" fo:font-weight=\"bold\"");
    if (format->flags & GWC_ITALIC) PutText(" fo:font-style=\"italic\"");
    if (format->flags & GWC_UNDERLINE)
        PutText(
            " style:text-underline-style=\"solid\" style:text-underline-width=\"auto\""
            " style:text-underline-color=\"font-color\"");
    if (format->flags & GWC_STRIKE) PutText(" style:text-line-through-style=\"solid\"");
    if (format->flags & GWC_OUTLINE) PutText(" style:text-outline=\"true\"");
    if (format->flags & GWC_ALLCAP) PutText(" fo:text-transform=\"uppercase\"");
    if (format->flags & GWC_SMALLCAP) PutText(" fo:font-variant=\"small-caps\"");
    if (format->flags & GWC_HIDDEN) PutText(" text:display=\"none\"");
    if (format->flags & GWC_SUPER)
        PutText(" style:text-position=\"super 58%\"");
    else if (format->flags & GWC_SUB)
        PutText(" style:text-position=\"sub 58%\"");
    if (format->flags & GWC_BOXED) PutText(" fo:border=\"0.5pt solid #000000\"");
    if (format->flags & GWC_BG) PutAttrColor("fo:background-color", &format->background);
    if (format->widthPercent && format->widthPercent != 100) {
        PutText(" style:text-scale=\"");
        PutNumber(format->widthPercent);
        PutText("%\"");
    }
    if (format->spacing) { /* 1/20 Punkt */
        int spacing = format->spacing;
        PutText(" fo:letter-spacing=\"");
        if (spacing < 0) {
            PutChar('-');
            spacing = -spacing;
        }
        PutNumber(spacing / 20);
        PutChar('.');
        PutChar((char)('0' + spacing % 20 / 2));
        PutText(spacing % 2 ? "5pt\"" : "pt\"");
    }
    PutText("/>");
}

/* Rahmenlinie einer Seite (GWB_...), wenn der Absatz dort eine hat */
GWFN void PutBorder(int side, const char *name)
{
    const GwPara *para = &state->paraFormat;
    int width = para->borderWidth < 2 ? 2 : para->borderWidth;
    if (!(para->border & side)) return;
    if (para->border & GWB_DOUBLE) width *= 3; /* zwei Linien und Luecke */
    PutChar(' ');
    PutText(name);
    PutText("=\"");
    PutNumber(width / 8);
    PutChar('.');
    PutChar((char)('0' + width % 8 * 10 / 8));
    PutText(para->border & GWB_DOUBLE ? "pt double #" : "pt solid #");
    PutColor(&para->borderColor);
    PutChar('"');
}

/* Absatzvorlage P<i> */
GWFN void PutParaStyle(unsigned index)
{
    GwPara *para = &state->paraFormat;
    int breakBefore = state->paraStyles[index].breakBefore,
        isBodyStart = breakBefore == BRK_FIRST, tabNo;
    GwHostPara(state->paraStyles[index].paraToken, para);
    if (breakBefore) para->spaceAbove = 0;
    if (breakBefore >= BRK_FIRST) breakBefore = BRK_NONE;
    PutText("<style:style style:name=\"P");
    PutNumber(index);
    if (isBodyStart && state->page.titlePage)
        PutText("\" style:master-page-name=\"Erste");
    PutText("\" style:family=\"paragraph\"><style:paragraph-properties");
    PutAttrPoints("fo:margin-left", para->leftMargin);
    PutAttrPoints("fo:margin-right", para->rightMargin);
    PutAttrPoints("fo:text-indent", (long)para->firstLine - para->leftMargin);
    PutAttrPoints("fo:margin-top", para->spaceAbove);
    PutAttrPoints("fo:margin-bottom", para->spaceBelow);
    if (para->lineHeight)
        PutAttrPoints("fo:line-height", para->lineHeight);
    else {
        PutText(" fo:line-height=\"");
        PutNumber((para->lineSpacing * 100L + 128) / 256);
        PutText("%\"");
    }
    PutText(" fo:text-align=\"");
    PutText(para->justify == 1   ? "end"
            : para->justify == 2 ? "center"
            : para->justify == 3 ? "justify"
                                 : "start");
    PutText("\"");
    if (para->flags & GWP_KEEPNEXT) PutText(" fo:keep-with-next=\"always\"");
    if (para->flags & GWP_KEEPTOG) PutText(" fo:keep-together=\"always\"");
    if (!breakBefore && (para->flags & GWP_COLBREAK)) breakBefore = BRK_COL;
    if (breakBefore == BRK_COL && state->page.columns < 2) breakBefore = BRK_PAGE;
    if (breakBefore)
        PutText(breakBefore == BRK_PAGE ? " fo:break-before=\"page\""
                                        : " fo:break-before=\"column\"");
    if (para->border & 0x0f) {
        PutBorder(GWB_LEFT, "fo:border-left");
        PutBorder(GWB_RIGHT, "fo:border-right");
        PutBorder(GWB_TOP, "fo:border-top");
        PutBorder(GWB_BOTTOM, "fo:border-bottom");
        PutAttrPoints("fo:padding", para->borderSpace);
        PutText(para->border & GWB_INNER ? " style:join-border=\"false\""
                                         : " style:join-border=\"true\"");
    }
    if (para->flags & GWP_BG) PutAttrColor("fo:background-color", &para->background);
    PutChar('>');
    if (para->tabCount) {
        /* ODT zaehlt Tabstopps ab dem Absatzeinzug, GEOS ab dem Rand */
        PutText("<style:tab-stops>");
        for (tabNo = 0; tabNo < para->tabCount; tabNo++) {
            const GwTab *tab = &para->tabs[tabNo];
            PutText("<style:tab-stop");
            PutAttrPoints("style:position", (long)tab->position - para->leftMargin);
            if (tab->type == 1) PutText(" style:type=\"center\"");
            if (tab->type == 2) PutText(" style:type=\"right\"");
            if (tab->type == 3) {
                PutText(" style:type=\"char\" style:char=\"");
                PutGeosChar((gwByte)(tab->anchor > ' ' ? tab->anchor : ','), 0);
                PutChar('"');
            }
            if (tab->leader)
                PutText(tab->leader == 2
                            ? " style:leader-style=\"solid\" style:leader-text=\"_\""
                            : " style:leader-style=\"dotted\" style:leader-text=\".\"");
            PutText("/>");
        }
        PutText("</style:tab-stops>");
    }
    PutText("</style:paragraph-properties>");
    LoadCharFormat(state->paraStyles[index].charToken);
    PutTextProps(1);
    PutText("</style:style>");
}

/* Datumsteil: Name eines number:...-Elements, bei lng die lange Form */
GWFN void PutDatePart(const char *name, int isLong)
{
    PutText("<number:");
    PutText(name);
    if (isLong) PutText(" number:style=\"long\"");
    PutText("/>");
}

/* fester Text innerhalb einer Datumsvorlage */
GWFN void PutDateText(const char *text)
{
    PutText("<number:text>");
    PutText(text);
    PutText("</number:text>");
}
/* Datumsvorlagen D0 bis D20, Nummern wie DateTimeFormat */
GWFN void PutDateStyles(void)
{
    int format;
    for (format = 0; format <= 20; format++) {
        int isTime = format >= 15;
        PutText(isTime ? "<number:time-style style:name=\"D"
                       : "<number:date-style style:name=\"D");
        PutNumber(format);
        PutText("\">");
        if (format <= 1 || format == 6) {
            PutDatePart("day-of-week", 1);
            PutDateText(", ");
        }
        if (format <= 3 || format == 6 || format == 7) {
            PutDatePart("day", 0);
            PutDateText(". ");
        }
        if (format <= 3 || format == 6 || format == 7 || format == 9 || format == 12)
            PutText("<number:month number:style=\"long\" number:textual=\"true\"/>");
        if (format <= 3 || format == 9) {
            PutDateText(" ");
            PutDatePart("year", 1);
        }
        if (format == 4 || format == 5 || format == 8) {
            PutDatePart("day", 1);
            PutDateText(".");
            PutDatePart("month", 1);
            PutDateText(".");
            if (format != 8) PutDatePart("year", 1);
        }
        if (format == 10) {
            PutDatePart("month", 1);
            PutDateText(".");
            PutDatePart("year", 1);
        }
        if (format == 11) PutDatePart("year", 1);
        if (format == 13) PutDatePart("day", 0);
        if (format == 14) PutDatePart("day-of-week", 1);
        if (isTime) {
            if (format != 18) PutDatePart("hours", 1);
            if (format != 18 && format != 17) PutDateText(":");
            if (format != 17) PutDatePart("minutes", 1);
            if (format == 15 || format == 18 || format == 19) {
                PutDateText(":");
                PutDatePart("seconds", 1);
            }
        }
        PutText(isTime ? "</number:time-style>" : "</number:date-style>");
    }
}

/* automatische Vorlagen fuer Text; Vorlagen, die der jeweilige Teil
 * nicht benutzt, stoeren nicht */
GWFN void PutAutoStyles(void)
{
    unsigned index;
    for (index = 0; index < state->paraStyleCount && !state->error; index++)
        PutParaStyle(index);
    for (index = 0; index < state->charStyleCount && !state->error; index++) {
        PutText("<style:style style:name=\"T");
        PutNumber(index);
        PutText("\" style:family=\"text\">");
        LoadCharFormat(state->charStyles[index]);
        PutTextProps(0);
        PutText("</style:style>");
    }
    PutDateStyles();
}

/* Absatz beginnen; sein Aussehen steht in der Vorlage P<styleIndex> */
GWFN void BeParaStart(unsigned styleIndex, gwWord paraToken, gwWord charToken,
                      int breakBefore)
{
    (void)paraToken;
    (void)charToken;
    (void)breakBefore;
    PutText("<text:p text:style-name=\"P");
    PutNumber(styleIndex);
    PutText("\">");
    state->afterSpace = 1; /* fuehrende Leerzeichen zaehlen sonst nicht */
    state->pendingSpaces = 0;
}
/* Mehrere Leerzeichen fasst ODT zu einem zusammen; ab dem zweiten
 * stehen sie als text:s mit Anzahl. */
GWFN void PutPendingSpaces(void)
{
    if (state->pendingSpaces) {
        PutText("<text:s");
        PutAttrNumber("text:c", state->pendingSpaces);
        PutText("/>");
        state->pendingSpaces = 0;
    }
}

/* Absatz beenden */
GWFN void BeParaEnd(void) { PutText("</text:p>"); }

/* Textlauf in der Vorlage T<styleIndex> beginnen */
GWFN void BeRunStart(unsigned styleIndex)
{
    PutText("<text:span text:style-name=\"T");
    PutNumber(styleIndex);
    PutText("\">");
}

/* Textlauf beenden */
GWFN void BeRunEnd(void)
{
    PutPendingSpaces();
    PutText("</text:span>");
}

/* Tabulator */
GWFN void BeTab(void)
{
    PutPendingSpaces();
    PutText("<text:tab/>");
    state->afterSpace = 1;
}

/* Zeilenwechsel im Absatz */
GWFN void BeLineBreak(void)
{
    PutPendingSpaces();
    PutText("<text:line-break/>");
    state->afterSpace = 1;
}

/* ein Zeichen; Leerzeichen zaehlt PutPendingSpaces zusammen */
GWFN void BeChar(gwByte c)
{
    if (c == ' ') {
        if (state->afterSpace)
            state->pendingSpaces++;
        else {
            PutChar(' ');
            state->afterSpace = 1;
        }
        return;
    }
    PutPendingSpaces();
    state->afterSpace = 0;
    PutGeosChar(c, state->charFormat.family == 4);
}

/* Seitenzahl, Datum oder Uhrzeit als Feld */
GWFN void BeField(gwWord charToken)
{
    const char *tag = "text:page-number";
    int isDate = 0;
    (void)charToken;
    PutPendingSpaces();
    state->afterSpace = 0;
    switch (state->graphic.field) {
    case GWF_PAGES: tag = "text:page-count"; break;
    case GWF_SECTION: PutChar('1'); return; /* kennt ODT nicht */
    case GWF_CREATED:
        tag = "text:creation-date";
        isDate = 1;
        break;
    case GWF_MODIFIED:
        tag = "text:modification-date";
        isDate = 1;
        break;
    case GWF_NOW:
        tag = "text:date";
        isDate = 1;
        break;
    }
    if (isDate && state->graphic.format >= 15)
        tag = state->graphic.field == GWF_NOW       ? "text:time"
              : state->graphic.field == GWF_CREATED ? "text:creation-time"
                                                    : "text:modification-time";
    PutChar('<');
    PutText(tag);
    if (isDate) {
        PutText(" style:data-style-name=\"D");
        PutNumber(state->graphic.format <= 20 ? state->graphic.format : 4);
        PutChar('"');
    } else {
        if (state->graphic.field == GWF_PAGE) PutText(" text:select-page=\"current\"");
        PutText(" style:num-format=\"");
        PutChar("1AaIi"[state->graphic.format <= 4 ? state->graphic.format : 0]);
        PutChar('"');
    }
    PutChar('>');
    if (!isDate) PutChar('1');
    PutText("</");
    PutText(tag);
    PutChar('>');
}

/* Bild im Text, verankert wie ein Zeichen */
GWFN void BeImage(unsigned imageNo)
{
    char name[32];
    PutPendingSpaces();
    state->afterSpace = 0;
    PutText("<draw:frame draw:name=\"Bild");
    PutNumber(imageNo);
    PutText("\" text:anchor-type=\"as-char\"");
    PutAttrPoints("svg:width", state->graphic.width * 8L);
    PutAttrPoints("svg:height", state->graphic.height * 8L);
    PutText("><draw:image xlink:type=\"simple\" xlink:show=\"embed\""
            " xlink:actuate=\"onLoad\" xlink:href=\"");
    BeImageName(name, imageNo);
    PutText(name);
    PutText("\"/></draw:frame>");
}

/* Seitenformat. Ohne Kopfzeile ist der obere Rand der von GeoWrite.
 * Mit Kopfzeile teilt er sich: hoechstens 36 Punkt Papierrand, der
 * Rest ist Platz der Kopfzeile. Unten ebenso. */
GWFN void PutPageLayout(void)
{
    const GwPage *page = &state->page;
    long topMargin = page->topMargin, bottomMargin = page->bottomMargin, headerHeight = 0,
         footerHeight = 0, footerGap = 0;
    if (page->hasHeader) {
        headerHeight = topMargin;
        topMargin = page->headerPos       ? page->headerPos
                    : topMargin / 2 > 288 ? 288
                                          : topMargin / 2;
        if (topMargin > headerHeight) topMargin = headerHeight;
        headerHeight -= topMargin;
    }
    if (page->hasFooter) {
        footerHeight = bottomMargin;
        bottomMargin = bottomMargin / 2 > 288 ? 288 : bottomMargin / 2;
        if (page->footerPos && page->footerPos < bottomMargin)
            bottomMargin = page->footerPos;
        footerHeight -= bottomMargin;
        /* Platz bis zur Fusszeile; 14 Punkt bleiben fuer ihren Text */
        if (page->footerPos)
            footerGap = footerHeight + bottomMargin - page->footerPos - 112;
        if (footerGap < 0) footerGap = 0;
        if (footerGap > footerHeight) footerGap = footerHeight;
        footerHeight -= footerGap;
    }
    PutText("<style:page-layout style:name=\"Seite\"><style:page-layout-properties");
    PutAttrPoints("fo:page-width", page->width * 8L);
    PutAttrPoints("fo:page-height", page->height * 8L);
    PutText(page->landscape ? " style:print-orientation=\"landscape\""
                            : " style:print-orientation=\"portrait\"");
    PutAttrPoints("fo:margin-top", topMargin);
    PutAttrPoints("fo:margin-bottom", bottomMargin);
    PutAttrPoints("fo:margin-left", page->leftMargin);
    PutAttrPoints("fo:margin-right", page->rightMargin);
    PutChar('>');
    if (page->columns > 1) {
        PutText("<style:columns");
        PutAttrNumber("fo:column-count", page->columns);
        PutAttrPoints("fo:column-gap", page->columnSpace);
        PutChar('>');
        if (page->columnRule)
            PutText("<style:column-sep style:width=\"0.5pt\" style:color=\"#000000\""
                    " style:height=\"100%\"/>");
        PutText("</style:columns>");
    }
    PutText("</style:page-layout-properties>");
    if (page->hasHeader) {
        PutText("<style:header-style><style:header-footer-properties");
        PutAttrPoints("fo:min-height", headerHeight);
        PutText(" fo:margin-bottom=\"0pt\"/></style:header-style>");
    }
    if (page->hasFooter) {
        PutText("<style:footer-style><style:header-footer-properties");
        PutAttrPoints("fo:min-height", footerHeight);
        PutAttrPoints("fo:margin-top", footerGap);
        PutText("/></style:footer-style>");
    }
    PutText("</style:page-layout>");
}

/* einen Teil in META-INF/manifest.xml eintragen */
GWFN void PutManifestEntry(const char *path, const char *type)
{
    PutText("<manifest:file-entry manifest:full-path=\"");
    PutText(path);
    PutText("\" manifest:media-type=\"");
    PutText(type);
    PutText("\"/>");
}

/* Alle Teile ausser den Bildern schreiben */
GWFN void BeDocument(void)
{
    unsigned imageNo;
    GWCONST mimeType[] = "application/vnd.oasis.opendocument.text";
    if (!OpenEntry("mimetype", 1)) return;
    PutText(mimeType);
    CloseEntry();
    if (!OpenEntry("styles.xml", 0)) return;
    PutText(xmlHead);
    PutText("<office:document-styles");
    PutText(odtNs);
    PutText("<office:styles><style:default-style style:family=\"paragraph\">"
            "<style:paragraph-properties fo:widows=\"0\" fo:orphans=\"0\"");
    PutAttrPoints("style:tab-stop-distance",
                  state->page.defaultTab ? state->page.defaultTab : 288);
    PutText("/></style:default-style>"
            "<style:style style:name=\"Standard\" style:family=\"paragraph\"/>");
    PutText("</office:styles><office:automatic-styles>");
    PutPageLayout();
    if (state->page.hasHeader || state->page.hasFooter) PutAutoStyles();
    PutText(
        "</office:automatic-styles><office:master-styles>"
        "<style:master-page style:name=\"Standard\" style:page-layout-name=\"Seite\">");
    if (state->page.hasHeader) {
        PutText("<style:header>");
        ConvertDir(GW_HEADER);
        PutText("</style:header>");
    }
    if (state->page.hasFooter) {
        PutText("<style:footer>");
        ConvertDir(GW_FOOTER);
        PutText("</style:footer>");
    }
    PutText("</style:master-page>");
    /* erste Seite ohne Kopf- und Fusszeile, danach die normale */
    if (state->page.titlePage)
        PutText("<style:master-page style:name=\"Erste\" style:page-layout-name=\"Seite\""
                " style:next-style-name=\"Standard\"/>");
    PutText("</office:master-styles></office:document-styles>");
    CloseEntry();
    if (!OpenEntry("content.xml", 0)) return;
    PutText(xmlHead);
    PutText("<office:document-content");
    PutText(odtNs);
    PutText("<office:automatic-styles>");
    PutAutoStyles();
    PutText("</office:automatic-styles><office:body><office:text>");
    ConvertDir(GW_BODY);
    PutText("</office:text></office:body></office:document-content>");
    CloseEntry();
    if (!OpenEntry("META-INF/manifest.xml", 0)) return;
    PutText(xmlHead);
    PutText("<manifest:manifest xmlns:manifest="
            "\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\""
            " manifest:version=\"1.2\">");
    PutManifestEntry("/", mimeType);
    PutManifestEntry("styles.xml", "text/xml");
    PutManifestEntry("content.xml", "text/xml");
    for (imageNo = 0; imageNo < state->imageCount; imageNo++) {
        char imageName[32];
        BeImageName(imageName, imageNo + 1);
        PutManifestEntry(imageName, "image/png");
    }
    PutText("</manifest:manifest>");
    CloseEntry();
}
