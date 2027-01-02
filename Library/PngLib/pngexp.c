/*******************************************************************
* PNG export.
* Started in 03/2025 by MeyerK for the FreeGEOS project.
*
* The code itself was written from scratch - relying heavily
* on ChatGPT for the PNG-specific parts, again.
*******************************************************************/

/* Includes */
#include <extgraph.h>
#include <pnglib.h>
#include <ec.h>
#include "common.h"

/********************************************************************
* forward declarations for internal functions
********************************************************************/

/* CRC-32 of the chunk type names, as zlib crc32() returns them. The CRC */
/* of a chunk covers the type and the data, thus the CRC of the data */
/* continues from these values: no crc32() call for the type is needed. */
#define PNG_CRC_IHDR 0xA8A1AE0AUL
#define PNG_CRC_PLTE 0x4BA88955UL
#define PNG_CRC_IDAT 0x35AF061EUL

#define FILE_WRITE_CHECKED(file, buffer, size) (FileWrite((file), (buffer), (size), FALSE) == (size))

/* Chunk Writing Functions */
static PngError _pascal writePngHeader(FileHandle file);
static PngError _pascal writeIHDRChunk(FileHandle file, pngIHDRData* ihdrData);
static PngError _pascal writePLTEChunk(FileHandle file, VMFileHandle srcfile, VMBlockHandle bmpblock, BMType bmptype, BMFormat bitform, pngIHDRData* ihdrData);
static PngError _pascal writeIDATChunk(FileHandle file, VMFileHandle srcfile, VMBlockHandle bmpblock, pngIHDRData* ihdrData, BMType bmptype, BMFormat bitform);
static PngError _pascal writeIENDChunk(FileHandle file);

/* Processing Functions */
static Boolean _pascal unpackPackBits(byte *src, word srcSize, byte *dest, word destSize);
static void _pascal applyFilter(byte filter, byte *in, byte *prev, byte *out, word scanlineSize, word pixelWidth);
static dword _pascal filterCost(byte *data, word size, dword limit);
static void _pascal filterScanline(byte* scanlinePtr, byte* filteredScanlinePtr, byte *prevScanlinePtr, word scanlineSize, word pixelWidth);
static PngError _pascal deflateScanline(void *filteredScanlinePtr, word scanlineSize, z_stream *zstrm, FileHandle file, dword *idatChunkSize, dword *crc, int flush, byte *outBuffer);

/* Utility Functions */
static word _pascal mapGEOSToPNGColorType(BMType bmptype);

/*********************************************************************
* Export a GEOS bitmap block to PNG and stream the required chunks.
*********************************************************************/
PngError _pascal _export pngExportBitmapFHandle(VMFileHandle srcfile, VMBlockHandle bmpblock, FileHandle destfile)
{
    dword width;
    dword height;
    BMType bmptype;
    BMFormat bitform;
    SizeAsDWord size_xy;
    PngError stat;
    EGError egStat = EGE_NO_ERROR;
    pngIHDRData ihdrData;
    Boolean hasMask;

EC( ECVMCheckVMFile(srcfile);)
EC( ECVMCheckVMBlockHandle(srcfile, bmpblock);)
EC( ECCheckFileHandle(destfile);)

    /* Determine bitmap size */
    size_xy = BmpGetBitmapSize(srcfile, bmpblock, &egStat);
    if (egStat != EGE_NO_ERROR) {
        return PE_INVALID_BITMAP;
    }
    width = DWORD_WIDTH(size_xy);
    height = DWORD_HEIGHT(size_xy);

    /* Determine type */
    bmptype = BmpGetBitmapType(srcfile, bmpblock, &egStat);
    if (egStat != EGE_NO_ERROR) {
        return PE_INVALID_BITMAP;
    }
    bitform = bmptype & BMT_FORMAT;

    /* Set up ihdrData - we will need it a lot */
    /* Determine color type from GEOS format */
    ihdrData.colorType = mapGEOSToPNGColorType(bmptype);

    /* Determine bit depth based on BMFormat */
    hasMask = (bmptype & BMT_MASK) ? TRUE : FALSE;

    switch (bitform)
    {
        case BMF_MONO:  ihdrData.bitDepth = hasMask ? 8 : 1; break;
        case BMF_4BIT:  ihdrData.bitDepth = hasMask ? 8 : 4; break;
        case BMF_8BIT:  ihdrData.bitDepth = 8; break;
        case BMF_24BIT: ihdrData.bitDepth = 8; break; /* 8 bits per channel in truecolor */
        default:        return PE_INVALID_BITMAP; /* Unsupported format */
    }

    /* Set PNG standard fields */
    ihdrData.width = swapEndian(width);
    ihdrData.height = swapEndian(height);
    ihdrData.compressionMethod = 0; /* Default PNG compression method */
    ihdrData.filterMethod = 0; /* PNG allows adaptive filtering, default is 0 */
    ihdrData.interlaceMethod = 0; /* No interlacing */

    /* start writing chunks */
    if ((stat = writePngHeader(destfile)) != PE_NO_ERROR) {
        return stat;
    }

    /* Write IHDR chunk */
    if ((stat = writeIHDRChunk(destfile, &ihdrData)) != PE_NO_ERROR) {
        return stat;
    }

    /* Write PLTE chunk (if applicable) */
    if ((stat = writePLTEChunk(destfile, srcfile, bmpblock, bmptype, bitform, &ihdrData)) != PE_NO_ERROR) {
        return stat;
    }

    /* Write IDAT chunk (handles scanline processing, filtering and compression) */
    if ((stat = writeIDATChunk(destfile, srcfile, bmpblock, &ihdrData, bmptype, bitform)) != PE_NO_ERROR) {
        return stat;
    }

    /* Write IEND chunk */
    return writeIENDChunk(destfile);
}


/*********************************************************************
* Chunk writing functions
**********************************************************************/

/*********************************************************************
* Write the canonical PNG file signature at the current file offset.
*********************************************************************/
static PngError _pascal writePngHeader(FileHandle file)
{
    dword sig[2];

    /* make sure we are at the beginning of the file */
    FilePos(file, 0, FILE_POS_START);

    /* Write the PNG signature to the file (constants, no data in dgroup) */
    sig[0] = PNG_SIGNATURE_DWORD0;
    sig[1] = PNG_SIGNATURE_DWORD1;
    if (!FILE_WRITE_CHECKED(file, sig, PNG_SIGNATURE_SIZE)) {
        return PE_WRITE_PROBLEM; /* Failed to write signature */
    }

    return PE_NO_ERROR; /* Successfully wrote PNG header */
}

/*********************************************************************
* Emit the IHDR chunk header and payload using the prepared metadata.
*********************************************************************/
static PngError _pascal writeIHDRChunk(FileHandle file, pngIHDRData* ihdrData)
{
    pngChunkHeader ihdrHeader;
    dword crc;

    /* Prepare IHDR chunk header */
    ihdrHeader.length = SWAP_ENDIAN_CONST(sizeof(pngIHDRData));
    ihdrHeader.type = SWAP_ENDIAN_CONST(PNG_CHUNK_IHDR);

    /* Write IHDR chunk header */
    if (!FILE_WRITE_CHECKED(file, &ihdrHeader, sizeof(ihdrHeader))) {
        return PE_WRITE_PROBLEM; /* Failed to write IHDR header */
    }

    /* Initialize CRC calculation */
    crc = crc32(PNG_CRC_IHDR, (byte *)ihdrData, sizeof(*ihdrData));

    /* Write IHDR data */
    if (!FILE_WRITE_CHECKED(file, ihdrData, sizeof(pngIHDRData))) {
        return PE_WRITE_PROBLEM; /* Failed to write IHDR data */
    }

    /* Write CRC at the end of the IHDR chunk */
    crc = swapEndian(crc);
    if (!FILE_WRITE_CHECKED(file, &crc, sizeof(crc))) {
        return PE_WRITE_PROBLEM; /* Failed to write IHDR CRC */
    }

    return PE_NO_ERROR;
}

/*********************************************************************
* Emit a PLTE chunk for paletted images, loading palette data as needed.
*********************************************************************/
static PngError _pascal writePLTEChunk(FileHandle file, VMFileHandle srcfile, VMBlockHandle bmpblock, BMType bmptype, BMFormat bitform, pngIHDRData* ihdrData)
{
    pngChunkHeader header;
    dword crc;
    word numEntries;
    RGBValue *palPtr;
    MemHandle palMem = NullHandle;
    EGError bmpErr = EGE_NO_ERROR;
    PngError stat = PE_NO_ERROR;

    if ((bmptype & BMT_PALETTE) && (ihdrData->colorType == PNG_COLOR_TYPE_PALETTE))
    {
        numEntries = (bitform == BMF_4BIT) ? 16 : 256;
        palMem = MemAlloc((sizeof(RGBValue) * numEntries), HF_SWAPABLE, HAF_ZERO_INIT);

        if (!palMem) {
            stat = PE_OUT_OF_MEMORY;
            goto exit;
        }

        palPtr = (RGBValue*) MemLock(palMem);

        /* Get palette of this bitmap */
        BmpGetBitmapPalette(srcfile, bmpblock, palPtr, numEntries, &bmpErr);
        if (bmpErr != EGE_NO_ERROR) {
            stat = PE_PALETTE_RETRIEVAL_FAILURE;
            goto exit;
        }

        /* Write chunk header */
        header.length = swapEndian((dword)(numEntries * 3));  /* Each entry is 3 bytes (RGB) */
        header.type = SWAP_ENDIAN_CONST(PNG_CHUNK_PLTE);

        if (!FILE_WRITE_CHECKED(file, &header, sizeof(header))) {
            stat = PE_WRITE_PROBLEM;
            goto exit;
        }

        /* Write the palette data in one call. RGBValue is red, green, blue */
        /* (3 bytes, no padding), which is the PLTE entry format. */
        if (!FILE_WRITE_CHECKED(file, palPtr, numEntries * 3)) {
            stat = PE_WRITE_PROBLEM;
            goto exit;
        }

        crc = crc32(PNG_CRC_PLTE, (byte *)palPtr, numEntries * 3);

        /* Finalize CRC */
        crc = swapEndian(crc);
        if (!FILE_WRITE_CHECKED(file, &crc, sizeof(crc))) {
            stat = PE_WRITE_PROBLEM;
            goto exit;
        }
    }

exit:
    if (palMem) MemFree(palMem);
    return stat;
}

/*********************************************************************
* Compress bitmap rows and write the IDAT chunk containing image data.
*********************************************************************/
static PngError _pascal writeIDATChunk(FileHandle file, VMFileHandle srcfile, VMBlockHandle bmpblock, pngIHDRData* ihdrData, BMType bmptype, BMFormat bitform)
{
    void *scanlinePtr;
    word scanlineSize;
    dword pngRowBytes;
    dword scanlineSizeWithFilterByte;
    dword idatChunkSize = 0;
    dword idatChunkPos;
    dword crc = PNG_CRC_IDAT; /* The IDAT data CRC continues from here */
    z_stream zstrm;
    Boolean zstrmInited = FALSE;
    word y;
    pngChunkHeader idatHeader;
    PngError stat = PE_NO_ERROR; /* the first step that fails sets its error code */

    MemHandle filteredScanlineHan = NullHandle;
    MemHandle prevScanlineHan = NullHandle;
    MemHandle pngScanlineHan = NullHandle;
    MemHandle unpackedScanlineHan = NullHandle;
    MemHandle outBufferHan = NullHandle;
    byte *outBuffer;
    byte *filteredScanlinePtr;
    byte *prevScanlinePtr;
    byte *pngScanlinePtr = (byte *)0;  /* only with mask */
    byte *unpackedScanlinePtr;
    word channels;
    word pixelWidth;
    Boolean hasMask = (bmptype & BMT_MASK) ? TRUE : FALSE;
    dword width = swapEndian(ihdrData->width);
    dword height = swapEndian(ihdrData->height);
    word maskBytesPerRow = hasMask ? (word)((width + 7) >> 3) : 0;
    BMCompact compact;
    Boolean isPackBits;
    dword geosPixelRowBytes;
    dword unpackedRowBytes;
    RGBValue *palettePtr;
    MemHandle paletteHan = NullHandle;
    word paletteEntries;

    {
        EGError compactErr = EGE_NO_ERROR;
        compact = BmpGetBitmapCompact(srcfile, bmpblock, &compactErr);
        if (compactErr != EGE_NO_ERROR)
        {
            stat = PE_INVALID_BITMAP;
            goto exit;
        }
        isPackBits = (compact == BMC_PACKBITS);
    }

    switch (bitform)
    {
        case BMF_MONO:
            geosPixelRowBytes = (width + 7) >> 3;
            break;
        case BMF_4BIT:
            geosPixelRowBytes = (width + 1) >> 1;
            break;
        case BMF_8BIT:
            geosPixelRowBytes = width;
            break;
        case BMF_24BIT:
            geosPixelRowBytes = width * 3;
            break;
        default:
            stat = PE_OTHER_ERROR;
            goto exit;
    }

    unpackedRowBytes = maskBytesPerRow + geosPixelRowBytes;

    if (isPackBits)
    {
        if (unpackedRowBytes == 0 || unpackedRowBytes > 0xFFFF)
        {
            stat = PE_OTHER_ERROR;
            goto exit;
        }

        unpackedScanlineHan = MemAlloc((word)unpackedRowBytes, HF_SWAPABLE, HAF_ZERO_INIT);
        if (!unpackedScanlineHan)
        {
            stat = PE_OUT_OF_MEMORY;
            goto exit;
        }

        unpackedScanlinePtr = MemLock(unpackedScanlineHan);
    }

    /* Load palette if needed for conversion (masked paletted bitmaps expand to RGBA) */
    if (hasMask && (bitform == BMF_4BIT || bitform == BMF_8BIT))
    {
        EGError palErr;
        paletteEntries = (bitform == BMF_4BIT) ? 16 : 256;
        paletteHan = MemAlloc((word)(sizeof(RGBValue) * paletteEntries), HF_SWAPABLE, HAF_ZERO_INIT);
        if (!paletteHan)
        {
            stat = PE_OUT_OF_MEMORY;
            goto exit;
        }

        palettePtr = (RGBValue*)MemLock(paletteHan);

        palErr = EGE_NO_ERROR;
        BmpGetBitmapPalette(srcfile, bmpblock, palettePtr, paletteEntries, &palErr);
        if (palErr != EGE_NO_ERROR)
        {
            stat = PE_PALETTE_RETRIEVAL_FAILURE;
            goto exit;
        }
    }

    /* Get the number of channels of the PNG color type */
    switch (ihdrData->colorType)
    {
        case PNG_COLOR_TYPE_GREY:
        case PNG_COLOR_TYPE_PALETTE:
            channels = 1;
            break;
        case PNG_COLOR_TYPE_GREY_ALPHA:
            channels = 2;
            break;
        case PNG_COLOR_TYPE_RGB:
            channels = 3;
            break;
        case PNG_COLOR_TYPE_RGBA:
            channels = 4;
            break;
        default:
            stat = PE_OTHER_ERROR;
            goto exit;
    }

    /* Calculate PNG row bytes, rounded up to full bytes. The filters use */
    /* the distance to the left neighbor: 1 byte for packed pixels, else */
    /* the bytes of one pixel (the export writes 8-bit channels only). */
    pngRowBytes = ((width * (word)(channels * ihdrData->bitDepth)) + 7) >> 3; /* one 32-bit multiply */
    pixelWidth = (ihdrData->bitDepth < 8) ? 1 : channels;

    if (pngRowBytes == 0)
    {
        stat = PE_OTHER_ERROR;
        goto exit;
    }

    scanlineSizeWithFilterByte = pngRowBytes + 1; /* +1 for PNG filter byte */
    if (scanlineSizeWithFilterByte > 0xFFFF) {
        stat = PE_OTHER_ERROR; /* The row buffers use 16-bit sizes */
        goto exit;
    }

    /* Allocate memory for the output scanline buffer and previous scanline buffer */
    filteredScanlineHan = MemAlloc((word)scanlineSizeWithFilterByte, HF_SWAPABLE, HAF_ZERO_INIT);
    if (!filteredScanlineHan) {
        stat = PE_OUT_OF_MEMORY; /* Memory allocation failed */
        goto exit;
    }

    prevScanlineHan = MemAlloc((word)pngRowBytes, HF_SWAPABLE, HAF_ZERO_INIT);
    if (!prevScanlineHan) {
        stat = PE_OUT_OF_MEMORY; /* Memory allocation failed */
        goto exit;
    }

    /* Only a bitmap with mask needs a PNG row buffer: the conversion to */
    /* GREY_ALPHA or RGBA writes the PNG pixels there. Without mask the */
    /* GEOS pixels are the PNG pixels, and the filters read the GEOS row. */
    if (hasMask)
    {
        pngScanlineHan = MemAlloc((word)pngRowBytes, HF_SWAPABLE, HAF_ZERO_INIT);
        if (!pngScanlineHan) {
            stat = PE_OUT_OF_MEMORY;
            goto exit;
        }
        pngScanlinePtr = MemLock(pngScanlineHan);
    }

    /* Output buffer of deflate: one for the whole image, not one per row */
    outBufferHan = MemAlloc(PNG_CHUNK_SIZE_OUT, HF_SWAPABLE, HAF_ZERO_INIT);
    if (!outBufferHan) {
        stat = PE_OUT_OF_MEMORY;
        goto exit;
    }

    /* Lock the memory. The blocks are new and not discardable, thus */
    /* MemLock cannot fail. */
    filteredScanlinePtr = MemLock(filteredScanlineHan);
    prevScanlinePtr = MemLock(prevScanlineHan);
    outBuffer = MemLock(outBufferHan);

    /* Initiate IDAT chunk */
    idatHeader.length = 0; /* Placeholder for size */
    idatHeader.type = SWAP_ENDIAN_CONST(PNG_CHUNK_IDAT);

    /* Store position of IDAT chunk size field */
    idatChunkPos = FilePos(file, 0, FILE_POS_RELATIVE);

    /* Write IDAT chunk header (size will be updated later) */
    if (!FILE_WRITE_CHECKED(file, &idatHeader, sizeof(idatHeader))) {
        stat = PE_WRITE_PROBLEM; /* Failed to write chunk header */
        goto exit;
    }

    /* Initialize Zlib */
    zstrm.zalloc = Z_NULL;
    zstrm.zfree = Z_NULL;
    zstrm.opaque = Z_NULL;
    if (deflateInit(&zstrm, Z_DEFAULT_COMPRESSION) != Z_OK) {
        stat = PE_OTHER_ERROR; /* Compression initialization failed */
        goto exit;
    } else {
        zstrmInited = TRUE;
    }

    /* Loop through all scanlines */
    for (y = 0; y < height; ++y)
    {
        if (HAL_COUNT(HugeArrayLock(srcfile, bmpblock, y, &scanlinePtr, &scanlineSize)))
        {
            byte *rowPtr = (byte *)scanlinePtr;
            byte *maskPtr;
            byte *src;
            byte *dst = pngScanlinePtr;
            byte *pngRow = pngScanlinePtr; /* PNG pixels of this row, for the filters */
            word n = (word)width;   /* pngRowBytes <= 0xFFFF, thus width fits in 16 bits */
            byte bit = 0x80;        /* bit of the current pixel in mask and MONO bytes */
            RGBValue *color;

            if (isPackBits)
            {
                if (!unpackPackBits(rowPtr, scanlineSize, unpackedScanlinePtr, (word)unpackedRowBytes))
                {
                    HugeArrayUnlock(scanlinePtr);
                    stat = PE_OTHER_ERROR;
                    break;
                }

                rowPtr = unpackedScanlinePtr;
            }
            else if (scanlineSize < unpackedRowBytes)
            {
                /* Without PackBits the filters read the row in the HugeArray */
                /* element: it must hold the full GEOS row. Else they read */
                /* after the element (in PM possibly after the segment limit). */
                HugeArrayUnlock(scanlinePtr);
                stat = PE_INVALID_BITMAP;
                break;
            }

            /* A GEOS row with mask is [mask][pixels]. Mask and MONO pixels */
            /* use one bit per pixel, MSB first. */
            maskPtr = rowPtr;
            src = rowPtr + maskBytesPerRow;

            /* Each format has its own loop: no format test per pixel */
            if (!hasMask)
            {
                /* GREY, PALETTE and RGB: the GEOS pixels are the PNG pixels. */
                /* The filters read them in the GEOS row: no copy. */
                pngRow = src;
            }
            else if (bitform == BMF_MONO)
            {
                /* GREY_ALPHA: pixel bit 1 is white, mask bit 1 is opaque */
                while (n--)
                {
                    *dst++ = (*src & bit) ? 0xFF : 0x00;
                    *dst++ = (*maskPtr & bit) ? 0xFF : 0x00;

                    bit >>= 1;
                    if (bit == 0)
                    {
                        bit = 0x80;
                        ++src;
                        ++maskPtr;
                    }
                }
            }
            else if (bitform == BMF_24BIT)
            {
                /* RGBA from RGB */
                while (n--)
                {
                    *dst++ = *src++;
                    *dst++ = *src++;
                    *dst++ = *src++;
                    *dst++ = (*maskPtr & bit) ? 0xFF : 0x00;

                    bit >>= 1;
                    if (bit == 0)
                    {
                        bit = 0x80;
                        ++maskPtr;
                    }
                }
            }
            else
            {
                /* RGBA from palette indexes: 8 bits, or 4 bits (high nibble first) */
                while (n--)
                {
                    if (bitform == BMF_8BIT)
                    {
                        color = &palettePtr[*src++];
                    }
                    else if (bit & 0xAA)
                    {
                        color = &palettePtr[*src >> 4];         /* even pixel */
                    }
                    else
                    {
                        color = &palettePtr[*src++ & 0x0F];     /* odd pixel */
                    }

                    *dst++ = color->RGB_red;
                    *dst++ = color->RGB_green;
                    *dst++ = color->RGB_blue;
                    *dst++ = (*maskPtr & bit) ? 0xFF : 0x00;

                    bit >>= 1;
                    if (bit == 0)
                    {
                        bit = 0x80;
                        ++maskPtr;
                    }
                }
            }

            /* Apply best PNG filter using prepared PNG scanline data */
            filterScanline(pngRow, filteredScanlinePtr, prevScanlinePtr, (word)pngRowBytes, pixelWidth);

            /* This row is the previous row of the next iteration */
            if (!hasMask)
            {
                /* Copy the GEOS pixels before the unlock of the GEOS row */
                memcpy(prevScanlinePtr, pngRow, (word)pngRowBytes);
            }
            else
            {
                /* Swap the buffers instead of a copy. Both have pngRowBytes, */
                /* and the next row overwrites the whole PNG row buffer. */
                byte *swapPtr = prevScanlinePtr;
                prevScanlinePtr = pngScanlinePtr;
                pngScanlinePtr = swapPtr;
            }

            /* The filtered row has all data: unlock the source row now, */
            /* not after deflate. */
            HugeArrayUnlock(scanlinePtr);

            /* Deflate and append to IDAT chunk */
            stat = deflateScanline(filteredScanlinePtr, (word)scanlineSizeWithFilterByte, &zstrm, file, &idatChunkSize, &crc, Z_NO_FLUSH, outBuffer);
            if (stat != PE_NO_ERROR)
            {
                break;
            }
        }
        else
        {
            /* The bitmap has fewer rows than its height: the PNG would be incomplete */
            stat = PE_INVALID_BITMAP;
            break;
        }
    }

    /* Finish the zlib stream: write the last block and the Adler-32 checksum */
    if (stat == PE_NO_ERROR)
    {
        stat = deflateScanline((void *)0, 0, &zstrm, file, &idatChunkSize, &crc, Z_FINISH, outBuffer);
    }

    /* Update IDAT chunk length */
    idatHeader.length = swapEndian(idatChunkSize);
    FilePos(file, idatChunkPos, FILE_POS_START);
    if (!FILE_WRITE_CHECKED(file, &idatHeader.length, sizeof(idatHeader.length))) {
        stat = PE_WRITE_PROBLEM; /* Failed to update chunk length */
        goto exit;
    }
    FilePos(file, 0, FILE_POS_END);

    /* Write CRC at the end of the IDAT chunk */
    crc = swapEndian(crc);
    if (!FILE_WRITE_CHECKED(file, &crc, sizeof(crc))) {
        stat = PE_WRITE_PROBLEM; /* Failed to write CRC */
        goto exit;
    }

exit:
    /* Finalize deflation */
    if (zstrmInited == TRUE) deflateEnd(&zstrm);
    if (filteredScanlineHan) MemFree(filteredScanlineHan);
    if (prevScanlineHan) MemFree(prevScanlineHan);
    if (pngScanlineHan) MemFree(pngScanlineHan);
    if (unpackedScanlineHan) MemFree(unpackedScanlineHan);
    if (outBufferHan) MemFree(outBufferHan);
    if (paletteHan) MemFree(paletteHan);  /* MemFree also frees a locked block */

    return stat;
}

/*********************************************************************
* Write the IEND chunk, which ends the PNG file.
*********************************************************************/
static PngError _pascal writeIENDChunk(FileHandle file)
{
    /* The IEND chunk is constant: length 0, type, CRC of "IEND". The fields */
    /* get constant values here: no data in dgroup and no CRC calculation. */
    struct {
        pngChunkHeader header;
        dword crc;
    } iend;

    iend.header.length = 0; /* IEND has no data */
    iend.header.type = SWAP_ENDIAN_CONST(PNG_CHUNK_IEND);
    iend.crc = SWAP_ENDIAN_CONST(0xAE426082UL); /* crc32("IEND") */

    /* Write the whole IEND chunk */
    if (!FILE_WRITE_CHECKED(file, &iend, sizeof(iend))) {
        return PE_WRITE_PROBLEM; /* Failed to write IEND chunk */
    }

    return PE_NO_ERROR;
}

/*********************************************************************
* The "worker" functions
*********************************************************************/

/*********************************************************************
* Apply one PNG filter to a scanline. out[0] gets the filter type,
* out[1..scanlineSize] the filtered bytes.
* The first pixelWidth bytes have no left neighbor (left = 0).
*********************************************************************/
static void _pascal applyFilter(byte filter, byte *in, byte *prev, byte *out, word scanlineSize, word pixelWidth)
{
    byte *left = in;        /* byte one pixel to the left of in */
    byte *upLeft = prev;    /* byte above left */
    byte *dst;              /* out for the asm blocks (in and out are mnemonics) */
    word n;
    byte v;
    byte a, b, c;           /* Paeth: left, up, upLeft */
    sword pa, pb, pc;       /* Paeth: distances */

    *out++ = filter;

    /* First pixel: left and upLeft are 0 */
    for (n = pixelWidth; n != 0; --n)
    {
        switch (filter)
        {
            case PNG_FILTER_UP:
            case PNG_FILTER_PAETH:      /* Paeth(0, up, 0) is up */
                v = *in - *prev;
                break;
            case PNG_FILTER_AVERAGE:
                v = *in - (*prev >> 1);
                break;
            default:                    /* None, Sub */
                v = *in;
                break;
        }
        *out++ = v;
        ++in;
        ++prev;
    }

    /* Remaining bytes have a left neighbor */
    n = scanlineSize - pixelWidth;
    switch (filter)
    {
        case PNG_FILTER_NONE:
            /* The bytes stay as they are: one block copy */
            memcpy(out, in, n);
            break;

        case PNG_FILTER_SUB:
            /* 8086 asm for:                                     */
            /*   while (n--) *out++ = *in++ - *left++;           */
            /* in = left + pixelWidth, in the same block.        */
            dst = out;
            _asm {
                push    ds
                lds     si, left            /* DS:SI = left */
                les     di, dst             /* ES:DI = out */
                mov     bx, pixelWidth
                add     si, bx              /* DS:SI = in */
                not     bx                  /* DS:[BX+SI] = left after lodsb (-pixelWidth - 1) */
                mov     cx, n               /* CX = n, can be 0 */
                cld                         /* lodsb and stosb go to ascending addresses */
                jcxz    short af_subEnd
            af_sub:
                lodsb                       /* AL = *in++ */
                sub     al, [bx+si]         /* AL -= *left */
                stosb                       /* *out++ = AL */
                loop    af_sub
            af_subEnd:
                pop     ds
            }
            break;

        case PNG_FILTER_UP:
            /* Block copy, then 8086 asm, for:                   */
            /*   while (n--) *out++ = *in++ - *prev++;           */
            /* in and prev are in different blocks, and the 8086 */
            /* has only DS and ES: thus out gets a copy of in.   */
            memcpy(out, in, n);
            dst = out;
            _asm {
                push    ds
                lds     si, prev            /* DS:SI = prev */
                les     di, dst             /* ES:DI = out, holds the in bytes */
                mov     cx, n               /* CX = n, can be 0 */
                cld                         /* lodsb reads ascending addresses */
                jcxz    short af_upEnd
            af_up:
                lodsb                       /* AL = *prev++ */
                sub     es:[di], al         /* *out -= AL */
                inc     di
                loop    af_up
            af_upEnd:
                pop     ds
            }
            break;

        case PNG_FILTER_AVERAGE:
            /* The sum is not negative: an unsigned shift divides by 2 */
            while (n--)
            {
                v = *in++ - (byte)(((word)*left++ + *prev++) >> 1);
                *out++ = v;
            }
            break;

        default:                        /* PNG_FILTER_PAETH */
            /* The export rates all filters, thus this loop runs for each */
            /* byte of each row: the Paeth predictor is inline here, no call */
            /* per byte. With p = a + b - c: |p - a| = |b - c|, */
            /* |p - b| = |a - c|, |p - c| = |(b - c) + (a - c)|. The order */
            /* of selection is the same as in the PNG specification. */
            while (n--)
            {
                a = *left++;
                b = *prev++;
                c = *upLeft++;
                pa = (sword)b - c;
                pb = (sword)a - c;
                pc = pa + pb;
                pa = PNG_ABS(pa);
                pb = PNG_ABS(pb);
                pc = PNG_ABS(pc);

                if ((pa <= pb) && (pa <= pc))
                {
                    v = a;
                }
                else if (pb <= pc)
                {
                    v = b;
                }
                else
                {
                    v = c;
                }
                *out++ = *in++ - v;
            }
            break;
    }
}

/*********************************************************************
* Rate a filtered scanline: lower is better. Each byte costs its
* absolute value as a signed byte (0..128), the "minimum sum of
* absolute differences" of the PNG specification. Thus small
* differences of both signs (1 and 255 = -1) cost little, and deflate
* gets more equal bytes. The rating stops at limit (the best sum until
* now): the return value is then limit or more, but not the full sum.
*********************************************************************/
static dword _pascal filterCost(byte *data, word size, dword limit)
{
    dword sum = 0;
    word part = 0;          /* set in the asm block */
    word block;

    while (size != 0)
    {
        /* Blocks of at most 256 bytes: 256 * 128 fits in a 16-bit sum */
        block = (size < 256) ? size : 256;
        size -= block;

        /* 8086 asm for:                                          */
        /*   part = 0;                                            */
        /*   while (block--) {                                    */
        /*       v = *data++;                                     */
        /*       part += (v & 0x80) ? (byte)(0 - v) : v;          */
        /*   }                                                    */
        /* block > 0. 0x80 (-128) costs 128.                      */
        _asm {
            push    ds
            lds     si, data            /* DS:SI = data */
            mov     cx, block           /* CX = block > 0 */
            xor     dx, dx              /* DX = part */
            cld                         /* lodsb reads ascending addresses */
        fc_next:
            lodsb                       /* AL = v */
            cbw                         /* AH = 0xFF for a negative v, else 0 */
            xor     al, ah              /* AL = |v| (~v + 1 for a negative v) */
            sub     al, ah
            xor     ah, ah
            add     dx, ax              /* part += |v| */
            loop    fc_next
            pop     ds
            mov     part, dx
        }
        data += block;

        /* At limit or more, this filter cannot be better: stop */
        sum += part;
        if (sum >= limit)
        {
            break;
        }
    }

    return sum;
}

/*********************************************************************
* Select the best PNG filter for the scanline and write the filtered
* scanline (filter type byte first) to filteredScanlinePtr. Each filter
* is written to the output buffer and rated; the best one is written
* again at the end, if it is not the last one (Paeth).
*********************************************************************/
static void _pascal filterScanline(byte* scanlinePtr, byte* filteredScanlinePtr, byte *prevScanlinePtr, word scanlineSize, word pixelWidth)
{
    byte filter;
    byte bestFilter = PNG_FILTER_NONE;
    dword bestSum = 0xFFFFFFFFUL;
    dword sum;

EC( ECCheckBounds(scanlinePtr);)
EC( ECCheckBounds(filteredScanlinePtr);)
EC( ECCheckBounds(prevScanlinePtr);)
    EC_ERROR_IF((pixelWidth == 0) || (pixelWidth > scanlineSize), -1);

    /* The first filter with the lowest sum wins */
    for (filter = PNG_FILTER_NONE; filter <= PNG_FILTER_PAETH; ++filter)
    {
        applyFilter(filter, scanlinePtr, prevScanlinePtr, filteredScanlinePtr, scanlineSize, pixelWidth);
        sum = filterCost(filteredScanlinePtr + 1, scanlineSize, bestSum);
        if (sum < bestSum)
        {
            bestSum = sum;
            bestFilter = filter;

            /* No later filter can be lower than 0: the buffer holds the best result */
            if (sum == 0)
            {
                return;
            }
        }
    }

    /* The buffer holds the Paeth result now */
    if (bestFilter != PNG_FILTER_PAETH)
    {
        applyFilter(bestFilter, scanlinePtr, prevScanlinePtr, filteredScanlinePtr, scanlineSize, pixelWidth);
    }
}

/*********************************************************************
* Deflate a filtered scanline and append the output to the IDAT chunk
* (data, CRC and size). flush = Z_FINISH with no data ends the zlib
* stream. Returns PE_OTHER_ERROR if deflate fails, PE_WRITE_PROBLEM if
* the file write fails (for example, disk full).
*********************************************************************/
static PngError _pascal deflateScanline(void *filteredScanlinePtr, word scanlineSize, z_stream *zstrm, FileHandle file, dword *idatChunkSize, dword *crc, int flush, byte *outBuffer)
{
    int ret = 0;
    word compressedSize = 0;

EC( ECCheckBounds(zstrm);)
EC( ECCheckBounds(outBuffer);)

    /* Set input for deflation */
    zstrm->next_in = (byte *)filteredScanlinePtr;
    zstrm->avail_in = scanlineSize;

    /* Deflate and append to IDAT chunk */
    do
    {
        zstrm->next_out = outBuffer;
        zstrm->avail_out = PNG_CHUNK_SIZE_OUT;

        /* Z_BUF_ERROR is no error: there was nothing to do in this call */
        ret = deflate(zstrm, flush);
        if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR)
        {
            return PE_OTHER_ERROR; /* Compression failed */
        }

        /* Calculate the number of compressed bytes */
        compressedSize = PNG_CHUNK_SIZE_OUT - zstrm->avail_out;

        /* deflate collects data: most rows give no output, thus no file write */
        if (compressedSize != 0)
        {
            /* Write compressed data to the file */
            if (!FILE_WRITE_CHECKED(file, outBuffer, compressedSize))
            {
                return PE_WRITE_PROBLEM; /* Writing failed */
            }

            /* Update CRC and chunk size */
            *crc = crc32(*crc, outBuffer, compressedSize);
            *idatChunkSize += compressedSize;
        }

        /* A full output buffer can mean that deflate has more output, also */
        /* when all input is used. Repeat until deflate leaves space free. */
    } while (zstrm->avail_out == 0);

    return PE_NO_ERROR;
}

/*********************************************************************
* Unpack a PackBits-compressed row from src (srcSize bytes) to dest.
* Returns TRUE if dest gets exactly destSize bytes. Data in src after
* that is ignored.
*********************************************************************/
static Boolean _pascal unpackPackBits(byte *src, word srcSize, byte *dest, word destSize)
{
    signed char control;
    word count;

    /* srcSize and destSize are the remaining sizes: no overflow of a position */
    while ((srcSize != 0) && (destSize != 0))
    {
        control = (signed char)*src++;
        --srcSize;

        if (control >= 0)
        {
            /* Literal run: copy control + 1 bytes */
            count = (word)control + 1;
            if ((count > srcSize) || (count > destSize))
            {
                return FALSE;
            }

            memcpy(dest, src, count);
            src += count;
            srcSize -= count;
        }
        else if (control != -128)
        {
            /* Repeat run: 1 - control copies of the next byte */
            count = (word)(1 - control);
            if ((srcSize == 0) || (count > destSize))
            {
                return FALSE;
            }

            memset(dest, *src++, count);
            --srcSize;
        }
        else
        {
            /* control == -128 -> no-op per PackBits specification */
            continue;
        }

        dest += count;
        destSize -= count;
    }

    return (destSize == 0);
}

/*********************************************************************
* Map GEOS bitmap format flags to the corresponding PNG color type.
* Returns 0xFFFF for an unknown format.
*********************************************************************/
static word _pascal mapGEOSToPNGColorType(BMType bmptype)
{
    switch (bmptype & BMT_FORMAT)
    {
        case BMF_MONO:
            return (bmptype & BMT_MASK) ? PNG_COLOR_TYPE_GREY_ALPHA : PNG_COLOR_TYPE_GREY; /* grayscale or grayscale+alpha */

        case BMF_4BIT:
        case BMF_8BIT:
            return (bmptype & BMT_MASK) ? PNG_COLOR_TYPE_RGBA : PNG_COLOR_TYPE_PALETTE; /* Indexed palette or expanded RGBA */

        case BMF_24BIT:
            return (bmptype & BMT_MASK) ? PNG_COLOR_TYPE_RGBA : PNG_COLOR_TYPE_RGB; /* RGB or RGBA */

        default:
            return 0xFFFF; /* Invalid format */
    }
}
