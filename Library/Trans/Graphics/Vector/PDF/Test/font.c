/* Exercise the actual SFNT reader and PDF writer. Author: Codex/MeyerK. */
#include "fontmock.h"
#include "../pdfFont.c"

static void *blocks[64];
static FILE *files[64], *outputP;
static word allocations, failAlloc, failRead, failWrite, faceSynthetic;
static PdfFontFace face;
static PdfDocument pdf;

MemHandle MemAlloc(word size, word heap, word flags)
{
    word h;
    (void)heap;
    (void)flags;
    assert(size <= 8192);
    if (++allocations == failAlloc) return 0;
    for (h = 1; h < 64; ++h) {
        if (!blocks[h]) {
            blocks[h] = calloc(1, size);
            assert(blocks[h]);
            return h;
        }
    }
    assert(0);
    return 0;
}
void *MemDeref(MemHandle h) { assert(h < 64 && blocks[h]); return blocks[h]; }
void *MemLock(MemHandle h) { return MemDeref(h); }
void MemUnlock(MemHandle h) { (void)MemDeref(h); }
void MemFree(MemHandle h) { free(MemDeref(h)); blocks[h] = (void*)0; }
void FilePushDir(void) {}
word FileSetCurrentPath(word disk, const char *pathP)
{ (void)disk; (void)pathP; return 1; }
void FilePopDir(void) {}
word FileOpen(const char *nameP, word flags)
{
    word h;
    (void)flags;
    for (h = 1; h < 64; ++h) {
        if (!files[h]) {
            files[h] = fopen(nameP, "rb");
            return files[h] ? h : 0;
        }
    }
    return 0;
}
word FileRead(word h, void *dataP, word count, word flags)
{
    (void)flags;
    return failRead ? 0xffff : (word)fread(dataP, 1, count, files[h]);
}
uint32_t FilePos(word h, uint32_t pos, word mode)
{ (void)mode; return fseek(files[h], pos, SEEK_SET) ? 0xffffffffUL : pos; }
uint32_t FileSize(word h)
{
    long old, size;
    old = ftell(files[h]);
    fseek(files[h], 0, SEEK_END);
    size = ftell(files[h]);
    fseek(files[h], old, SEEK_SET);
    return size;
}
void FileClose(word h, word flags)
{ (void)flags; assert(files[h]); fclose(files[h]); files[h] = (void*)0; }
word _pascal PDFGETTTFFACE(word gs, PdfFontFace *faceP)
{ (void)gs; *faceP = face; faceP->synthetic = faceSynthetic; return 1; }
PdfWord PdfSink(PdfDocument *p, const void *dataP, PdfWord size)
{
    (void)p;
    if (failWrite) return 1;
    return outputP && fwrite(dataP, 1, size, outputP) != size;
}

static void Clean(void)
{
    word i;
    PdfFontDestroy(&pdf);
    for (i = 1; i < 64; ++i) assert(!blocks[i] && !files[i]);
    memset(&pdf, 0, sizeof(pdf));
    pdf.width = 612;
    pdf.height = 792;
    allocations = failAlloc = failRead = failWrite = faceSynthetic = 0;
}

int main(int argc, char **argv)
{
    uint32_t bits;
    word version, expected, font, i, j, h;
    unsigned char ch;

    assert(argc == 4);
    for (version = 0; version <= 5; ++version) {
        for (bits = 0; bits <= 65535UL; ++bits) {
            expected = version < 2 ? (bits % 16 == 0 || bits % 16 == 8) :
                (bits == 0 || bits == 8 || bits == 256 || bits == 264);
            assert(EmbeddingPermitted(version, (word)bits) == expected);
        }
    }
    assert(!EmbeddingPermitted(6, 0));
    strcpy(face.fileName, "font.ttf");
    assert(strlen(argv[2]) < sizeof(face.family));
    strcpy(face.family, argv[2]);
    h = FileOpen(face.fileName, 0);
    assert(h);
    face.fileSize = FileSize(h);
    FileClose(h, 0);
    Clean();
    PdfBegin(&pdf);
    PdfBeginPage(&pdf);
    font = PdfFontRegister(&pdf, 0, 0x5221, 0);
    assert((font != 0xffff) == atoi(argv[3]));
    if (font == 0xffff) {
        assert(!pdf.error);
        Clean();
        puts("Unsupported/restricted metadata: fallback and cleanup passed");
        return 0;
    }
    Clean();
    outputP = fopen(argv[1], "wb");
    assert(outputP);
    PdfBegin(&pdf);
    for (j = 0; j < 2; ++j) {
        PdfBeginPage(&pdf);
        font = PdfFontRegister(&pdf, 0, 0x5221, 0);
        assert(font == PDF_FONT_COUNT && pdf.fontCount == 1);
        assert(PdfFontRegister(&pdf, 0, 0x5221, 0) == font);
        PdfRaw(&pdf, "BT\n");
        PdfTextFont(&pdf, 14L * 65536L, font);
        for (i = 32; i < 256; ++i) {
            ch = (byte)i;
            if (PdfFontCharacter(&pdf, font, ch))
                PdfText(&pdf, (30L + ((i - 32) % 16) * 32L) * 65536L,
                    (40L + ((i - 32) / 16) * 25L) * 65536L, &ch, 1);
        }
        PdfRaw(&pdf, "ET\n");
        PdfEndPage(&pdf);
        assert(!pdf.error);
        for (i = 1; i < 64; ++i) assert(!files[i]);
    }
    PdfFinish(&pdf);
    assert(!pdf.error && pdf.finished);
    fclose(outputP);
    outputP = (void*)0;
    Clean();

    /* Each acquired block must be released when allocation fails. */
    for (i = 1; i <= 3; ++i) {
        failAlloc = i;
        PdfBegin(&pdf);
        PdfBeginPage(&pdf);
        PdfFontRegister(&pdf, 0, 0x5221, 0);
        PdfEndPage(&pdf);
        assert(pdf.error == PDF_LIMIT_ERROR);
        Clean();
    }
    /* Fail after the page has committed a font reference. */
    for (i = 0; i < 2; ++i) {
        PdfBegin(&pdf);
        PdfBeginPage(&pdf);
        PdfFontRegister(&pdf, 0, 0x5221, 0);
        if (i) failWrite = 1;
        else failRead = 1;
        PdfEndPage(&pdf);
        PdfFinish(&pdf);
        assert(pdf.error == PDF_IO_ERROR && !pdf.finished);
        Clean();
    }
    faceSynthetic = TS_BOLD;
    assert(PdfFontRegister(&pdf, 0, 0x5221, 0) == 0xffff);
    Clean();
    /* A changed identity consumes another slot; the 33rd uses outlines. */
    for (i = 0; i <= PDF_MAX_EMBEDDED_FONTS; ++i) {
        face.magic = i;
        font = PdfFontRegister(&pdf, 0, 0x5221 + i, 0);
        assert(font == (i == PDF_MAX_EMBEDDED_FONTS ? 0xffff : PDF_FONT_COUNT + i));
    }
    Clean();
    puts("Permissions, embedding, reuse, limits and failure cleanup passed");
    return 0;
}
