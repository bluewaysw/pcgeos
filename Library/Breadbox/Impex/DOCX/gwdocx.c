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

/* gwdocx.c - Ausgabe als Word-Dokument (DOCX, ISO/IEC 29500).
 * Wird von gwexp.c eingebunden.
 *
 * Leseanleitung:
 * Ein DOCX ist ein ZIP mit mehreren XML-Teilen:
 *   [Content_Types].xml           Art jedes Teils
 *   _rels/.rels                   wo das Hauptdokument liegt
 *   word/header1.xml, footer1.xml Kopf- und Fusszeile
 *   word/document.xml             der Text
 *   word/styles.xml, settings.xml Vorgaben
 *   word/_rels/...rels             Verweise (rIdN) auf Bilder usw.
 *   word/media/imageN.png         die Bilder
 * Formate stehen direkt am Text (w:rPr, w:pPr). Die Reihenfolge der
 * Elemente darin ist vorgeschrieben; Word lehnt Dateien mit falscher
 * Reihenfolge unter Umstaenden ab.
 * Masse: w:... in Twips (1/20 Punkt), also 1/8 Punkt mal 5/2.
 * Bilder in EMU, 12700 je Punkt.
 */

#define TW(v) ((long)(v) * 5 / 2) /* 1/8 Punkt -> Twips */

GWCONST xmlHead[] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n";
GWCONST docNs[] =
    " xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\""
    " xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""
    " xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\""
    ">";
GWCONST relType[] =
    "http://schemas.openxmlformats.org/officeDocument/2006/relationships/";
GWCONST relsHead[] =
    "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">";
GWCONST ctHead[] =
    "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
    "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
    "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
    "<Default Extension=\"png\" ContentType=\"image/png\"/>";
GWCONST ctWord[] =
    ".xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.";
/* Vorgaben: Abstaende 0, keine Absatzkontrolle - wie in GeoWrite */
GWCONST stylesXml[] =
    "<w:styles xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
    "<w:docDefaults><w:rPrDefault><w:rPr>"
    "<w:rFonts w:ascii=\"Times New Roman\" w:eastAsia=\"Times New Roman\""
    " w:hAnsi=\"Times New Roman\" w:cs=\"Times New Roman\"/>"
    "<w:sz w:val=\"24\"/><w:szCs w:val=\"24\"/></w:rPr></w:rPrDefault>"
    "<w:pPrDefault><w:pPr><w:widowControl w:val=\"0\"/>"
    "<w:spacing w:before=\"0\" w:after=\"0\" w:line=\"240\" w:lineRule=\"auto\"/>"
    "</w:pPr></w:pPrDefault></w:docDefaults>"
    "<w:style w:type=\"paragraph\" w:default=\"1\" w:styleId=\"Normal\">"
    "<w:name w:val=\"Normal\"/><w:qFormat/></w:style></w:styles>";

/* Name des Bildes imageNo im ZIP, z. B. word/media/image1.png */
GWFN void BeImageName(char *out, unsigned imageNo)
{
    GWCONST base[] = "word/media/image";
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

/* <w:name w:val="zahl"/> */
GWFN void PutValueTag(const char *tagName, long value)
{
    PutText("<w:");
    PutText(tagName);
    PutAttrNumber("w:val", value);
    PutText("/>");
}

/* Zeichenformat state->charFormat als w:rPr */
GWFN void PutRunProps(void)
{
    const GwChar *format = &state->charFormat;
    PutText("<w:rPr><w:rFonts w:ascii=\"");
    PutEscaped(format->font);
    PutText("\" w:hAnsi=\"");
    PutEscaped(format->font);
    PutText("\" w:cs=\"");
    PutEscaped(format->font);
    PutText("\"/>");
    if (format->flags & GWC_BOLD) PutText("<w:b/>");
    if (format->flags & GWC_ITALIC) PutText("<w:i/>");
    if (format->flags & GWC_ALLCAP) PutText("<w:caps/>");
    if (format->flags & GWC_SMALLCAP) PutText("<w:smallCaps/>");
    if (format->flags & GWC_STRIKE) PutText("<w:strike/>");
    if (format->flags & GWC_OUTLINE) PutText("<w:outline/>");
    if (format->flags & GWC_HIDDEN) PutText("<w:vanish/>");
    PutText("<w:color w:val=\"");
    PutColor(&format->color);
    PutText("\"/>");
    if (format->spacing) PutValueTag("spacing", format->spacing);
    if (format->widthPercent && format->widthPercent != 100)
        PutValueTag("w", format->widthPercent);
    PutValueTag("sz", format->halfPoints);
    PutValueTag("szCs", format->halfPoints);
    if (format->flags & GWC_UNDERLINE) PutText("<w:u w:val=\"single\"/>");
    if (format->flags & GWC_BOXED)
        PutText("<w:bdr w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"auto\"/>");
    if (format->flags & GWC_BG) {
        PutText("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"");
        PutColor(&format->background);
        PutText("\"/>");
    }
    if (format->flags & GWC_SUPER)
        PutText("<w:vertAlign w:val=\"superscript\"/>");
    else if (format->flags & GWC_SUB)
        PutText("<w:vertAlign w:val=\"subscript\"/>");
    PutText("</w:rPr>");
}

/* eine Kante des Absatzrahmens; w:sz zaehlt in 1/8 Punkt */
GWFN void PutBorder(const char *side)
{
    const GwPara *para = &state->paraFormat;
    int width = para->borderWidth;
    PutText("<w:");
    PutText(side);
    PutText(para->border & GWB_DOUBLE ? " w:val=\"double\"" : " w:val=\"single\"");
    if (width < 2) width = 2;
    PutAttrNumber("w:sz", width);
    PutAttrNumber("w:space", para->borderSpace / 8);
    PutText(" w:color=\"");
    PutColor(&para->borderColor);
    PutText("\"/>");
}

/* Absatz beginnen: Umbruch, Absatzformat, Format der Absatzmarke. Die
 * Reihenfolge der Elemente in w:pPr schreibt der Standard vor. */
GWFN void BeParaStart(unsigned styleIndex, gwWord paraToken, gwWord charToken,
                      int breakBefore)
{
    GwPara *para = &state->paraFormat;
    int tabNo;
    (void)styleIndex;
    GwHostPara(paraToken, para);
    PutText("<w:p><w:pPr>");
    if (para->flags & GWP_KEEPNEXT) PutText("<w:keepNext/>");
    if (para->flags & GWP_KEEPTOG) PutText("<w:keepLines/>");
    if (breakBefore) para->spaceAbove = 0;
    if (breakBefore >= BRK_FIRST) breakBefore = BRK_NONE;
    /* Umbruch: bei nur einer Spalte ist jeder Umbruch ein Seitenwechsel */
    if (!breakBefore && (para->flags & GWP_COLBREAK)) breakBefore = BRK_COL;
    if (breakBefore == BRK_COL && state->page.columns < 2) breakBefore = BRK_PAGE;
    if (state->part != GW_BODY) breakBefore = BRK_NONE;
    if (breakBefore == BRK_PAGE) PutText("<w:pageBreakBefore/>");
    if (para->border & 0x0f) {
        PutText("<w:pBdr>");
        if (para->border & GWB_TOP) PutBorder("top");
        if (para->border & GWB_LEFT) PutBorder("left");
        if (para->border & GWB_BOTTOM) PutBorder("bottom");
        if (para->border & GWB_RIGHT) PutBorder("right");
        if (para->border & GWB_INNER) PutBorder("between");
        PutText("</w:pBdr>");
    }
    if (para->flags & GWP_BG) {
        PutText("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"");
        PutColor(&para->background);
        PutText("\"/>");
    }
    if (para->tabCount) {
        PutText("<w:tabs>");
        for (tabNo = 0; tabNo < para->tabCount; tabNo++) {
            const GwTab *tab = &para->tabs[tabNo];
            PutText("<w:tab w:val=\"");
            PutText(tab->type == 1   ? "center"
                    : tab->type == 2 ? "right"
                    : tab->type == 3 ? "decimal"
                                     : "left");
            PutChar('"');
            if (tab->leader)
                PutText(tab->leader == 2 ? " w:leader=\"underscore\""
                                         : " w:leader=\"dot\"");
            PutAttrNumber("w:pos", TW(tab->position));
            PutText("/>");
        }
        PutText("</w:tabs>");
    }
    PutText("<w:spacing");
    PutAttrNumber("w:before", TW(para->spaceAbove));
    PutAttrNumber("w:after", TW(para->spaceBelow));
    if (para->lineHeight) {
        PutAttrNumber("w:line", TW(para->lineHeight));
        PutText(" w:lineRule=\"exact\"");
    } else {
        PutAttrNumber("w:line", (long)para->lineSpacing * 240 / 256);
        PutText(" w:lineRule=\"auto\"");
    }
    PutText("/><w:ind");
    PutAttrNumber("w:left", TW(para->leftMargin));
    PutAttrNumber("w:right", TW(para->rightMargin));
    if (para->firstLine >= para->leftMargin)
        PutAttrNumber("w:firstLine", TW(para->firstLine) - TW(para->leftMargin));
    else
        PutAttrNumber("w:hanging", TW(para->leftMargin) - TW(para->firstLine));
    PutText("/><w:jc w:val=\"");
    PutText(para->justify == 1   ? "right"
            : para->justify == 2 ? "center"
            : para->justify == 3 ? "both"
                                 : "left");
    PutText("\"/>");
    /* Format der Absatzmarke: gibt leeren Absaetzen ihre Hoehe */
    LoadCharFormat(charToken);
    PutRunProps();
    PutText("</w:pPr>");
    if (breakBefore == BRK_COL) PutText("<w:r><w:br w:type=\"column\"/></w:r>");
}

/* Absatz beenden */
GWFN void BeParaEnd(void) { PutText("</w:p>"); }

/* Ein Textlauf: w:r mit Format und w:t. Tab, Umbruch und Bild stehen
 * in w:r neben w:t; dafuer wird w:t kurz geschlossen. */
GWFN void BeRunStart(unsigned styleIndex)
{
    (void)styleIndex;
    PutText("<w:r>");
    PutRunProps();
    PutText("<w:t xml:space=\"preserve\">");
}

/* Textlauf beenden */
GWFN void BeRunEnd(void) { PutText("</w:t></w:r>"); }

/* xml neben den Text setzen: w:t schliessen und danach neu oeffnen */
GWFN void PutBetweenText(const char *xml)
{
    PutText("</w:t>");
    PutText(xml);
    PutText("<w:t xml:space=\"preserve\">");
}

/* Tabulator */
GWFN void BeTab(void) { PutBetweenText("<w:tab/>"); }

/* Zeilenwechsel im Absatz */
GWFN void BeLineBreak(void) { PutBetweenText("<w:br/>"); }
GWFN void BeChar(gwByte c) { PutGeosChar(c, state->charFormat.family == 4); }

/* Datums- und Zeitformat fuer Word; Reihenfolge wie DateTimeFormat.
 * Gross-M ist der Monat, klein-m die Minute. */
GWFN const char *DateFormat(gwWord format)
{
    switch (format) {
    case 0:
    case 1: return "dddd, d. MMMM yyyy";
    case 2:
    case 3: return "d. MMMM yyyy";
    case 6: return "dddd, d. MMMM";
    case 7: return "d. MMMM";
    case 8: return "dd.MM.";
    case 9: return "MMMM yyyy";
    case 10: return "MM.yyyy";
    case 11: return "yyyy";
    case 12: return "MMMM";
    case 13: return "d";
    case 14: return "dddd";
    case 15:
    case 19: return "HH:mm:ss";
    case 16:
    case 20: return "HH:mm";
    case 17: return "HH";
    case 18: return "mm:ss";
    }
    return "dd.MM.yyyy";
}
/* Feld: w:fldSimple steht neben w:r, also den Lauf unterbrechen */
GWFN void BeField(gwWord charToken)
{
    int isDate = 0;
    (void)charToken;
    BeRunEnd();
    PutText("<w:fldSimple w:instr=\" ");
    switch (state->graphic.field) {
    case GWF_PAGES: PutText("NUMPAGES"); break;
    case GWF_SECTION: PutText("SECTION"); break;
    case GWF_CREATED:
        PutText("CREATEDATE");
        isDate = 1;
        break;
    case GWF_MODIFIED:
        PutText("SAVEDATE");
        isDate = 1;
        break;
    case GWF_NOW:
        PutText("DATE");
        isDate = 1;
        break;
    default: PutText("PAGE"); break;
    }
    if (isDate) {
        PutText(" \\@ &quot;");
        PutText(DateFormat(state->graphic.format));
        PutText("&quot;");
    } else
        switch (state->graphic.format) {
        case 1: PutText(" \\* ALPHABETIC"); break;
        case 2: PutText(" \\* alphabetic"); break;
        case 3: PutText(" \\* ROMAN"); break;
        case 4: PutText(" \\* roman"); break;
        }
    PutText(" \"><w:r>");
    PutRunProps();
    PutText(isDate ? "<w:t xml:space=\"preserve\"> </w:t></w:r></w:fldSimple>"
                   : "<w:t>1</w:t></w:r></w:fldSimple>");
    BeRunStart(0);
}

GWCONST picNs[] =
    "<a:graphic xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">"
    "<a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
    "<pic:pic xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\">"
    "<pic:nvPicPr>";
/* Bild n an der Textstelle; Verweis ueber rId(100+n) */
GWFN void BeImage(unsigned imageNo)
{
    long widthEmu = (long)state->graphic.width * 12700,
         heightEmu = (long)state->graphic.height * 12700;
    PutText("</w:t><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\">"
            "<wp:extent");
    PutAttrNumber("cx", widthEmu);
    PutAttrNumber("cy", heightEmu);
    PutText("/><wp:docPr");
    PutAttrNumber("id", imageNo);
    PutText(" name=\"Bild ");
    PutNumber(imageNo);
    PutText("\"/>");
    PutText(picNs);
    PutText("<pic:cNvPr");
    PutAttrNumber("id", imageNo);
    PutText(" name=\"image");
    PutNumber(imageNo);
    PutText(".png\"/><pic:cNvPicPr/></pic:nvPicPr>"
            "<pic:blipFill><a:blip r:embed=\"rId");
    PutNumber(100L + imageNo);
    PutText("\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
            "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext");
    PutAttrNumber("cx", widthEmu);
    PutAttrNumber("cy", heightEmu);
    PutText("/></a:xfrm><a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr>"
            "</pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing>"
            "<w:t xml:space=\"preserve\">");
}

/* einen Verweis rId<id> auf target schreiben, type = letzter Teil der Art */
GWFN void PutRelation(long id, const char *type, const char *target)
{
    PutText("<Relationship Id=\"rId");
    PutNumber(id);
    PutText("\" Type=\"");
    PutText(relType);
    PutText(type);
    PutText("\" Target=\"");
    PutText(target);
    PutText("\"/>");
}
/* Verweise eines Teils: seine Bilder, beim Haupttext auch der Rest */
GWFN void PutPartRelations(const char *name)
{
    unsigned imageNo;
    if (!OpenEntry(name, 0)) return;
    PutText(xmlHead);
    PutText(relsHead);
    for (imageNo = state->firstPartImage; imageNo < state->imageCount; imageNo++) {
        char imageName[32];
        BeImageName(imageName, imageNo + 1);
        PutRelation(101L + imageNo, "image", imageName + 5); /* ohne "word/" */
    }
    if (state->part == GW_BODY) {
        PutRelation(1, "styles", "styles.xml");
        PutRelation(2, "settings", "settings.xml");
        if (state->page.hasHeader) PutRelation(3, "header", "header1.xml");
        if (state->page.hasFooter) PutRelation(4, "footer", "footer1.xml");
    }
    PutText("</Relationships>");
    CloseEntry();
}

/* Seitenformat am Ende des Textes. Kopf- und Fusszeile stehen in
 * GeoWrite im Seitenrand; hier auf halber Hoehe, hoechstens 36 Punkt
 * vom Papierrand. */
GWFN void PutSection(void)
{
    const GwPage *page = &state->page;
    long topTwips = TW(page->topMargin), bottomTwips = TW(page->bottomMargin);
    PutText("<w:sectPr>");
    if (page->hasHeader) PutText("<w:headerReference w:type=\"default\" r:id=\"rId3\"/>");
    if (page->hasFooter) PutText("<w:footerReference w:type=\"default\" r:id=\"rId4\"/>");
    PutText("<w:pgSz");
    PutAttrNumber("w:w", page->width * 20L);
    PutAttrNumber("w:h", page->height * 20L);
    if (page->landscape) PutText(" w:orient=\"landscape\"");
    PutText("/><w:pgMar");
    PutAttrNumber("w:top", topTwips);
    PutAttrNumber("w:right", TW(page->rightMargin));
    PutAttrNumber("w:bottom", bottomTwips);
    PutAttrNumber("w:left", TW(page->leftMargin));
    PutAttrNumber("w:header", page->headerPos      ? TW(page->headerPos)
                              : topTwips / 2 > 720 ? 720
                                                   : topTwips / 2);
    PutAttrNumber("w:footer", page->footerPos         ? TW(page->footerPos)
                              : bottomTwips / 2 > 720 ? 720
                                                      : bottomTwips / 2);
    PutText(" w:gutter=\"0\"/><w:cols");
    if (page->columns > 1) {
        PutAttrNumber("w:num", page->columns);
        if (page->columnRule) PutText(" w:sep=\"1\"");
    }
    PutAttrNumber("w:space", TW(page->columnSpace));
    PutText(page->titlePage ? "/><w:titlePg/></w:sectPr>" : "/></w:sectPr>");
}

/* Kopf- oder Fusszeile als eigenen Teil samt Verweisen schreiben;
 * tag ist sein aeusserstes Element */
GWFN void PutHeaderFooter(int part, const char *tag, const char *name,
                          const char *relsName)
{
    if (!OpenEntry(name, 0)) return;
    state->firstPartImage = state->imageCount;
    PutText(xmlHead);
    PutChar('<');
    PutText(tag);
    PutText(docNs);
    ConvertDir(part);
    PutText("</");
    PutText(tag);
    PutChar('>');
    CloseEntry();
    if (state->imageCount > state->firstPartImage) PutPartRelations(relsName);
}

/* Art eines Teils in [Content_Types].xml eintragen */
GWFN void PutPartType(const char *partName, const char *contentType)
{
    PutText("<Override PartName=\"/word/");
    PutText(partName);
    PutText(ctWord);
    PutText(contentType);
    PutText("+xml\"/>");
}

/* Alle Teile ausser den Bildern schreiben */
GWFN void BeDocument(void)
{
    if (!OpenEntry("[Content_Types].xml", 0)) return;
    PutText(xmlHead);
    PutText(ctHead);
    PutPartType("document", "document.main");
    PutPartType("styles", "styles");
    PutPartType("settings", "settings");
    if (state->page.hasHeader) PutPartType("header1", "header");
    if (state->page.hasFooter) PutPartType("footer1", "footer");
    PutText("</Types>");
    CloseEntry();
    if (!OpenEntry("_rels/.rels", 0)) return;
    PutText(xmlHead);
    PutText(relsHead);
    PutRelation(1, "officeDocument", "word/document.xml");
    PutText("</Relationships>");
    CloseEntry();
    if (state->page.hasHeader)
        PutHeaderFooter(GW_HEADER, "w:hdr", "word/header1.xml",
                        "word/_rels/header1.xml.rels");
    if (state->page.hasFooter)
        PutHeaderFooter(GW_FOOTER, "w:ftr", "word/footer1.xml",
                        "word/_rels/footer1.xml.rels");
    if (!OpenEntry("word/document.xml", 0)) return;
    state->firstPartImage = state->imageCount;
    PutText(xmlHead);
    PutText("<w:document");
    PutText(docNs);
    PutText("<w:body>");
    ConvertDir(GW_BODY);
    PutSection();
    PutText("</w:body></w:document>");
    CloseEntry();
    PutPartRelations("word/_rels/document.xml.rels");
    if (!OpenEntry("word/styles.xml", 0)) return;
    PutText(xmlHead);
    PutText(stylesXml);
    CloseEntry();
    if (!OpenEntry("word/settings.xml", 0)) return;
    PutText(xmlHead);
    PutText("<w:settings xmlns:w=\"http://schemas.openxmlformats.org/"
            "wordprocessingml/2006/main\">");
    PutValueTag("defaultTabStop",
                state->page.defaultTab ? TW(state->page.defaultTab) : 720);
    /* Abstaende vor und nach Absaetzen zusammenzaehlen wie GeoWrite,
     * nicht nur den groesseren nehmen. Ohne compatibilityMode meldet
     * Word 2010 und neuer den "Kompatibilitaetsmodus". */
    PutText(
        "<w:compat><w:doNotUseHTMLParagraphAutoSpacing/><w:compatSetting w:name=\"compatibilityMode\""
        " w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/>"
        "</w:compat></w:settings>");
    CloseEntry();
}
