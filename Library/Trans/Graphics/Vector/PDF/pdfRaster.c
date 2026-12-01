/*%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
PROJECT:    PC/GEOS
MODULE:     Native PDF Translation Library
FILE:       pdfRaster.c
AUTHOR:     Codex/MeyerK, Nov 2026

FUNCTIONS:
    PdfRasterPaint - Render drawing masks and system hatches in native tiles

DESCRIPTION:
    Use the native memory video driver for device drawing rules. A separate
    coverage pass preserves transparent pixels, including white foregrounds.
    Keep separate 256 by 8 RGB and mono tiles, 6400 pixel bytes together,
    in one temporary VM file. No page bitmap or destination background is required.
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%*/
#include <geos.h>
#include <ec.h>
#include <heap.h>
#include <graphics.h>
#include <gstring.h>
#include <font.h>
#include <file.h>
#include <vm.h>
#include <hugearr.h>
#include <win.h>
#include <string.h>
#include "pdfBitmap.h"
#pragma Code ("PdfRaster")

extern word _pascal PDFATTACHWINDOW(GStateHandle gs, WindowHandle window);

static void _pascal StoreWord(byte *dataP, word value)
{
    dataP[0] = (byte)value;
    dataP[1] = (byte)(value >> 8);
}

/* The bounds API copies only font, size, matrix and line width. Record the
 * other text attributes, so its bounds use the selected character metrics. */
static void _pascal RasterHeader(GStateHandle gs, byte *dataP)
{
    PointWWFixed pen;
    dword pad;

    GrGetCurPosWWFixed(gs, &pen);
    dataP[0] = GR_MOVE_TO_WWFIXED;
    memcpy(dataP+1, &pen, sizeof(pen));
    dataP[9] = GR_SET_TEXT_STYLE;
    dataP[10] = GrGetTextStyle(gs);
    dataP[11] = 0xff;
    dataP[12] = GR_SET_TEXT_MODE;
    dataP[13] = GrGetTextMode(gs);
    dataP[14] = 0xff;
    dataP[15] = GR_SET_FONT_WEIGHT;
    dataP[16] = GrGetFontWeight(gs);
    dataP[17] = GR_SET_FONT_WIDTH;
    dataP[18] = GrGetFontWidth(gs);
    dataP[19] = GR_SET_TRACK_KERN;
    StoreWord(dataP+20, GrGetTrackKern(gs));
    dataP[22] = GR_SET_TEXT_SPACE_PAD;
    pad = GrGetTextSpacePad(gs);
    dataP[23] = (byte)(pad >> 8);
    StoreWord(dataP+24, (word)(pad >> 16));
}

static sdword _pascal PixelBound(const DWFixed *valueP, sdword maximum, Boolean upper)
{
    sdword pixel;

    if (valueP->DWF_int < 0) return 0;
    if (valueP->DWF_int > 32767L) return maximum;
    pixel = valueP->DWF_int * PDF_DEVICE_DPI / 72;
    /* Include fractional coordinates, native rounding and the edge pixel. */
    if (upper) pixel += 6;
    else if (pixel > 2) pixel -= 2;
    else pixel = 0;
    return pixel > maximum ? maximum : pixel;
}

/* Retained paths are not copied by the bounds API. Use the page for them.
 * Other records have a conservative document box, including stroke joins. */
static void _pascal RasterBounds(PdfDocument *p, GStateHandle gs,
                                GStateHandle string, const byte *recordP, RectDWord *boxP)
{
    RectDWord bounds;
    PointDWFixed point;
    GStateHandle pageGS;
    TransMatrix page;
    dword width, miter, margin, metric;
    const TextAttr *attrP;
    word i, left, at, count;
    byte op = recordP[0];
    sdword x, y, pageWidth, pageHeight;

    pageWidth = ((sdword)p->width * PDF_DEVICE_DPI + 71) / 72;
    pageHeight = ((sdword)p->height * PDF_DEVICE_DPI + 71) / 72;
    boxP->RD_left = boxP->RD_top = 0;
    boxP->RD_right = pageWidth;
    boxP->RD_bottom = pageHeight;
    if (op == GR_DRAW_PATH || op == GR_FILL_PATH || op == GR_BRUSH_POLYLINE) return;
    /* Native text-field bounds enter their run loop even for zero characters. */
    if (op == GR_DRAW_TEXT_FIELD && !*(const word *)(recordP+1)) return;

    GrGetGStringBoundsDWord(string, gs, 0, &bounds);
    GrSetGStringPos(string, GSSPT_BEGINNING, 0);
    width = GrGetLineWidth(gs);
    miter = GrGetMiterLimit(gs);
    /* A large stroke uses page bounds instead of overflowing the margin. */
    if ((width >> 16) > 1024 || (miter >> 16) > 1024) return;
    margin = ((width >> 16) + 1) * ((miter >> 16) + 1) + 1;
    if (op >= GR_FILL_RECT || op == GR_DRAW_POINT || op == GR_DRAW_POINT_CP)
        margin = 1;
    if (op == GR_DRAW_TEXT_FIELD) {
        /* Saved-field bounds omit automatic hyphens. Their run placement also
         * uses the text mode rather than the field's forced baseline. Allow
         * both full font heights and the final hyphen without cropping ink. */
        left = *(const word *)(recordP+1);
        at = 15;
        GrSaveState(gs);
        while (left) {
            count = *(const word *)(recordP+at);
            attrP = (const TextAttr *)(recordP+at+2);
            GrSetTextAttr(gs, attrP);
            metric = GrFontMetrics(gs, GFMI_MAX_ADJUSTED_HEIGHT);
            metric = ((metric >> 16) + 1) * 2 + (GrCharWidth(gs, '-') >> 16) + 2;
            if (metric > margin) margin = metric;
            left -= count;
            at += 26 + count;
        }
        GrRestoreState(gs);
    }
    if (margin > 32767UL || bounds.RD_left < -32768L + (sdword)margin ||
        bounds.RD_top < -32768L + (sdword)margin ||
        bounds.RD_right > 32767L - (sdword)margin ||
        bounds.RD_bottom > 32767L - (sdword)margin) return;
    bounds.RD_left -= margin;
    bounds.RD_top -= margin;
    bounds.RD_right += margin;
    bounds.RD_bottom += margin;
    pageGS = GrCreateState(0);
    if (!pageGS) {
        p->error = PDF_LIMIT_ERROR;
        return;
    }
    memcpy(&page, p->pageMatrix, 16);
    page.TM_e31.DWF_int = p->pageMatrix[4] >> 16;
    page.TM_e31.DWF_frac = (word)p->pageMatrix[4];
    page.TM_e32.DWF_int = p->pageMatrix[5] >> 16;
    page.TM_e32.DWF_frac = (word)p->pageMatrix[5];
    GrSetTransform(pageGS, &page);
    boxP->RD_left = pageWidth;
    boxP->RD_top = pageHeight;
    boxP->RD_right = boxP->RD_bottom = 0;
    for (i = 0; i < 4; ++i) {
        point.PDF_x.DWF_int = i & 1 ? bounds.RD_right : bounds.RD_left;
        point.PDF_y.DWF_int = i & 2 ? bounds.RD_bottom : bounds.RD_top;
        point.PDF_x.DWF_frac = point.PDF_y.DWF_frac = 0;
        GrTransformDWFixed(gs, &point);
        GrTransformDWFixed(pageGS, &point);
        x = PixelBound(&point.PDF_x, pageWidth, FALSE);
        y = PixelBound(&point.PDF_y, pageHeight, FALSE);
        if (x < boxP->RD_left) boxP->RD_left = x;
        if (y < boxP->RD_top) boxP->RD_top = y;
        x = PixelBound(&point.PDF_x, pageWidth, TRUE);
        y = PixelBound(&point.PDF_y, pageHeight, TRUE);
        if (x > boxP->RD_right) boxP->RD_right = x;
        if (y > boxP->RD_bottom) boxP->RD_bottom = y;
    }
    GrDestroyState(pageGS);
}

/* Divide before multiplying: tile positions can exceed 32767 pixels. */
static PdfFixed _pascal PixelPoint(sdword value)
{
    return value / 25 * 393216L + value % 25 * 393216L / 25;
}

/***********************************************************************
 * FUNCTION:    PdfRasterPaint
 * DESCRIPTION: Paint a validated output record through native bitmap tiles.
 * STRATEGY:    Attach the source state to the tile window in a saved scope.
 *              Put page, DPI and tile transforms on the window, so retained
 *              paths and ordinary shapes receive the same mapping.
 * CAVEATS:     ATTENTION: patterned output uses the printer's 300 dpi grid.
 *              Exact vector patterns need another PDF format or output route.
 ***********************************************************************/
void _pascal PdfRasterPaint(PdfDocument *p, word gs, const byte *recordP, word size)
{
    MemHandle recordH = 0, maskH = 0;
    GStateHandle string = 0, bitmapGS[2] = {0, 0};
    VMFileHandle fileH = 0;
    VMBlockHandle bitmapH[2] = {0, 0};
    WindowHandle window;
    byte *dataP, *maskP;
    const byte *rowP;
    word pass, row, rowSize, last, i;
    sdword x, y;
    RectDWord box;
    TransMatrix page;
    PdfImage image;
    PdfImageSpec spec;
    char name[14] = "";
    Boolean empty;
#if ERROR_CHECK && !defined(PDF_HOST_TEST)
    word tiles = 0;
#endif

    if (p->error) return;
    if (size > 65508) {
        p->error = PDF_LIMIT_ERROR;
        return;
    }
    recordH = MemAlloc(size + 27, HF_DYNAMIC, HAF_ZERO_INIT | HAF_LOCK);
    if (!recordH) {
        p->error = PDF_LIMIT_ERROR;
        return;
    }
    dataP = MemDeref(recordH);
    RasterHeader(gs, dataP);
    memcpy(dataP+26, recordP, size);
    string = GrLoadGString(PtrToSegment(dataP), GST_PTR, PtrToOffset(dataP));
    if (!string) {
        p->error = PDF_LIMIT_ERROR;
        goto cleanup;
    }
    RasterBounds(p, gs, string, recordP, &box);
    if (p->error || box.RD_right <= box.RD_left || box.RD_bottom <= box.RD_top)
        goto cleanup;

    FilePushDir();
    FileSetStandardPath(SP_PRIVATE_DATA);
    fileH = VMOpen(name, VMAF_FORCE_READ_WRITE, VMO_TEMP_FILE, 0);
    if (!fileH) {
        p->error = PDF_IO_ERROR;
        goto directory;
    }
    maskH = MemAlloc(32, HF_DYNAMIC, HAF_ZERO_INIT | HAF_LOCK);
    if (!maskH) {
        p->error = PDF_LIMIT_ERROR;
        goto directory;
    }
    maskP = MemDeref(maskH);
    /* Keep color and coverage in separate native formats. This avoids mask
     * mode changes and gives coverage its own 32-byte scanline storage. */
    for (pass = 0; pass < 2; ++pass) {
        bitmapH[pass] = GrCreateBitmap(pass ? BMF_MONO : BMF_24BIT,
                                      256, 8, fileH, 0, &bitmapGS[pass]);
        if (!bitmapH[pass] || !bitmapGS[pass]) {
            p->error = PDF_LIMIT_ERROR;
            goto directory;
        }
    }
    memcpy(&page, p->pageMatrix, 16);
    page.TM_e31.DWF_int = p->pageMatrix[4] >> 16;
    page.TM_e31.DWF_frac = (word)p->pageMatrix[4];
    page.TM_e32.DWF_int = p->pageMatrix[5] >> 16;
    page.TM_e32.DWF_frac = (word)p->pageMatrix[5];
    memset(&spec, 0, sizeof(spec));
    spec.width = 256;
    spec.height = 8;
    spec.format = PDF_IMAGE_RGB24;
    spec.masked = TRUE;
    /* Multiples of eight preserve the phase of native drawing masks. */
    for (y = box.RD_top / 8 * 8; y < box.RD_bottom && !p->error; y += 8) {
        for (x = box.RD_left / 256 * 256; x < box.RD_right && !p->error; x += 256) {
#if ERROR_CHECK && !defined(PDF_HOST_TEST)
            /* Report bounded progress without changing the release build. */
            if (!(tiles++ & 63)) EC_WARNING(0x504a);
#endif
            /* Test coverage before doing the more expensive RGB replay. */
            empty = TRUE;
            for (pass = 0; pass < 2 && !p->error; ++pass) {
                window = GrGetWinHandle(bitmapGS[1-pass]);
                WinSetNullTransform(window, WIF_DONT_INVALIDATE);
                WinApplyTranslationDWord(window, -x, -y, WIF_DONT_INVALIDATE);
                WinApplyScale(window, 273067L, 273067L, WIF_DONT_INVALIDATE);
                WinApplyTransform(window, &page, WIF_DONT_INVALIDATE);
                GrClearBitmap(bitmapGS[1-pass]);
                GrSaveState(gs);
                p->error = PDFATTACHWINDOW(gs, window);
                if (!p->error) {
                    GrSetMixMode(gs, pass ? MM_COPY : MM_SET);
                    if (!pass) {
                        /* MM_SET follows CMM_ON_BLACK on mono devices. Clear
                         * that flag so every painted pixel sets coverage. */
                        GrSetLineColorMap(gs, CMT_DITHER);
                        GrSetAreaColorMap(gs, CMT_DITHER);
                        GrSetTextColorMap(gs, CMT_DITHER);
                    }
                    GrSetGStringPos(string, GSSPT_BEGINNING, 0);
                    if (GrDrawGString(gs, string, 0, 0, 0, &last) != GSRT_COMPLETE)
                        p->error = PDF_STATE_ERROR;
                }
                GrRestoreState(gs);
                if (!pass && !p->error) {
                    for (row = 0; row < 8 && empty; ++row) {
                        if (!HAL_COUNT(HugeArrayLock(fileH, bitmapH[1], row, (void **)&rowP, &rowSize))) {
                            p->error = PDF_STATE_ERROR;
                            break;
                        }
                        if (rowSize != 32) p->error = PDF_STATE_ERROR;
                        else for (i = 0; i < 32; ++i) if (rowP[i]) empty = FALSE;
                        HugeArrayUnlock((void *)rowP);
                    }
                    if (empty || p->error) break;
                }
            }
            if (empty || p->error) continue;
            PdfRaw(p, "q\n1 0 0 1 ");
            PdfNumber(p, PixelPoint(x));
            PdfNumber(p, PixelPoint(y));
            PdfRaw(p, "cm\n");
            PdfImageBeginMasked(p, &image, &spec, 0, 0, PixelPoint(256), PixelPoint(8), maskP);
            for (row = 0; row < 8 && !p->error; ++row) {
                /* The canonical row starts with mono coverage, then RGB data.
                 * Release each array lock before acquiring the other one. */
                for (pass = 0; pass < 2 && !p->error; ++pass) {
                    if (!HAL_COUNT(HugeArrayLock(fileH, bitmapH[1-pass], row,
                                                (void **)&rowP, &rowSize))) {
                        p->error = PDF_STATE_ERROR;
                        break;
                    }
                    if (rowSize != (pass ? 768 : 32)) p->error = PDF_STATE_ERROR;
                    else PdfImageRowPart(p, &image, rowP, rowSize);
                    HugeArrayUnlock((void *)rowP);
                }
            }
            PdfImageEnd(p, &image);
            PdfRaw(p, "Q\n");
        }
    }

directory:
    for (pass = 0; pass < 2; ++pass)
        if (bitmapGS[pass]) GrDestroyBitmap(bitmapGS[pass], BMD_KILL_DATA);
    if (maskH) MemFree(maskH);
    if (fileH) {
        if (VMClose(fileH, FALSE)) {
            if (!p->error) p->error = PDF_IO_ERROR;
            VMClose(fileH, TRUE);
        }
        if (FileDelete(name) && !p->error) p->error = PDF_IO_ERROR;
    }
    FilePopDir();
cleanup:
    if (string) GrDestroyGString(string, 0, GSKT_LEAVE_DATA);
    MemFree(recordH);
}

/* A saved bitmap slice must be complete for native playback. Keep its codec,
 * DPI and packed rows; give it a local header and the retained source palette.
 * Row decoding and palette indices have already passed the shared validator. */
void _pascal PdfRasterBitmap(PdfDocument *p, word gs, const PdfBitmapSlice *sliceP,
                             const byte *dataP, word bytes, const byte *paletteP,
                             word entries, int x, int y, int fill)
{
    MemHandle recordH;
    byte *recordP;
    CBitmap *bitmapP;
    word paletteBytes = 0, payload, recordSize, colors = 0;
    PdfFixed offset;

    if (!sliceP->rows || p->error) return;
    if (entries) {
        colors = sliceP->image.format == PDF_IMAGE_INDEX4 ? 16 : 256;
        paletteBytes = 2 + colors * 3;
    }
    payload = bytes - sliceP->dataOffset;
    recordSize = 7 + sizeof(CBitmap) + paletteBytes + payload;
    recordH = MemAlloc(recordSize, HF_DYNAMIC, HAF_ZERO_INIT | HAF_LOCK);
    if (!recordH) {
        p->error = PDF_LIMIT_ERROR;
        return;
    }
    recordP = MemDeref(recordH);
    recordP[0] = fill ? GR_FILL_BITMAP : GR_DRAW_BITMAP;
    StoreWord(recordP+1, x);
    StoreWord(recordP+3, y);
    StoreWord(recordP+5, recordSize-7);
    bitmapP = (CBitmap *)(recordP+7);
    bitmapP->CB_simple.B_width = sliceP->image.width;
    bitmapP->CB_simple.B_height = sliceP->rows;
    bitmapP->CB_simple.B_compact = sliceP->compact;
    bitmapP->CB_simple.B_type = (dataP[5] & (BMT_FORMAT | BMT_MASK)) | BMT_COMPLEX;
    bitmapP->CB_numScans = sliceP->rows;
    bitmapP->CB_data = sizeof(CBitmap) + paletteBytes;
    bitmapP->CB_xres = sliceP->xDpi;
    bitmapP->CB_yres = sliceP->yDpi;
    if (entries) {
        bitmapP->CB_simple.B_type |= BMT_PALETTE;
        bitmapP->CB_palette = sizeof(CBitmap);
        StoreWord(recordP+7+sizeof(CBitmap), colors);
        memcpy(recordP+9+sizeof(CBitmap), paletteP, entries*3);
    }
    memcpy(recordP+7+bitmapP->CB_data, dataP+sliceP->dataOffset, payload);
    offset = 0;
    if (sliceP->firstRow)
        p->error = PdfBitmapExtent(sliceP->firstRow, sliceP->yDpi, &offset);
    if (!p->error) {
        GrSaveState(gs);
        GrApplyTranslation(gs, 0, offset);
        PdfRasterPaint(p, gs, recordP, recordSize);
        GrRestoreState(gs);
    }
    MemFree(recordH);
}
