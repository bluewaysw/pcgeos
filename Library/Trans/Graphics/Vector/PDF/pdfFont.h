/* Private PDF TrueType support. Author: Codex/MeyerK. */
#ifndef PDF_FONT_H
#define PDF_FONT_H
#include "pdfWriter.h"

/* SBCS wire layout copied by PDFGETTTFFACE. Keep this structure packed.
 * The first 42 bytes are TrueTypeOutlineEntry in ttadapter.h. */
#pragma pack(1)
typedef struct {
    char fileName[36];
    PdfDWord fileSize;
    PdfWord magic;
    char family[20];
    unsigned char style, synthetic;
} PdfFontFace;
#pragma pack()
typedef char PdfFontFaceSizeCheck[sizeof(PdfFontFace) == 64 ? 1 : -1];

PdfWord _pascal PdfFontRegister(PdfDocument *pdf, PdfWord gs,
                                PdfWord fontID, PdfWord style);
PdfWord _pascal PdfFontCharacter(PdfDocument *pdf, PdfWord font,
                                 unsigned char source);
void PdfFontResources(PdfDocument *pdf);
void PdfFontWritePending(PdfDocument *pdf);
void PdfFontDestroy(PdfDocument *pdf);
#endif
