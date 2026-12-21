/********************************************************************
 A simple and pretty incomplete PNG import libray for PC/GEOS.
 Started in 08/2024 by MeyerK for the FreeGEOS project.

 The code itself was written from scratch - relying heavily
 on ChatGPT for the PNG-specific parts.
 *******************************************************************/

/* Include our API */
#include <pnglib.h>
#include <ec.h>
#include "common.h"

/* some forward declarations for internal functions */
static int _pascal nextIDATChunk(pngIDATState* state);
static void _pascal unfilterRow(byte filter, unsigned char *data, unsigned char *previousRow, word bytesPerPixel, word rowBytes);
static void _pascal alphaToMask(unsigned char *data, unsigned char *mask, word n, word channels, byte alphaThreshold);

/* Reading and processing a complete PNG file */
VMBlockHandle _pascal _export pngImportConvertFile(FileHandle fileHan, VMFileHandle vmFile, pngAlphaTransformData* pngAlphaTransform)
{
    pngIHDRData ihdrData;               /* set by pngImportProcessChunks */
    VMBlockHandle vmBlock = NullHandle;
    MemHandle idatChunksHan = NullHandle; /* this is freed via pngImportCleanupIDATProcessingState! */
    int idatNumChunks = 0;
    pngPLTEChunkEntry plteChunk;        /* set by pngImportProcessChunks */
    pngIDATState state;                 /* set by pngImportInitIDATProcessingState */
    BMFormat fmt;
    int ret;

    if (pngImportCheckHeader(fileHan))
    {
        /* Read PNG Chunks, get overview */
        if (pngImportProcessChunks(fileHan, &ihdrData, &idatChunksHan, &idatNumChunks, &plteChunk))
        {
            fmt = pngImportWhatOutputFormat(ihdrData.colorType, ihdrData.bitDepth, pngAlphaTransform);
            if (fmt != 0)
            {
                /* Initialize output bitmap */
                vmBlock = pngImportInitiateOutputBitmap(vmFile, ihdrData, fmt);
            }

            if (vmBlock == NullHandle)
            {
                /* No IDAT state owns the chunk table yet, thus free it here */
                MemFree(idatChunksHan);
                return NullHandle;
            }

            /* transfers only if a palette exists, also creates palettes for grayscale images */
            pngImportHandlePalette(fileHan, plteChunk, vmFile, vmBlock, ihdrData.colorType, ihdrData.bitDepth);

            /* Initialize the IDAT state */
            pngImportInitIDATProcessingState(&state, fileHan, idatChunksHan, idatNumChunks, ihdrData);

            /* Process each scanline */
            while ((ret = pngImportGetNextIDATScanline(&state)) == 1)
            {
                pngImportIDATProcessingUnlockHandles(&state);

                pngImportApplyGEOSFormatTransformations(&state, pngAlphaTransform);

                /* Write the processed scanline (without the filter byte) to the VMFile */
                pngImportWriteScanlineToBitmap(vmFile, vmBlock, state.lineNo - 1, state.currentRow);

                pngImportIDATProcessingLockHandles(&state);
            }

            /* Clean up resources */
            pngImportCleanupIDATProcessingState(&state);

            /* A decode error gives no bitmap, not a partial one */
            if (ret < 0)
            {
                HugeArrayDestroy(vmFile, vmBlock);
                vmBlock = NullHandle;
            }

            return vmBlock;
        }
    }

    return NullHandle;
}

/* check PNG Header */
int _pascal _export pngImportCheckHeader(FileHandle file)
{
    dword header[2];

EC( ECCheckFileHandle(file);)

    /* Read first 8 bytes */
    if (FileRead(file, header, PNG_SIGNATURE_SIZE, FALSE) != PNG_SIGNATURE_SIZE)
    {
        return 0; /* file not long enough, no PNG */
    }

    /* Compare first 8 bytes with PNG-signature (constants, no data in dgroup) */
    if ((header[0] != PNG_SIGNATURE_DWORD0) || (header[1] != PNG_SIGNATURE_DWORD1))
    {
        return 0; /* no PNG signature */
    }

    /* a PNG-signature it is */
    return 1;
}

/* main function for processing PNG-Chunks */
int _pascal _export pngImportProcessChunks(FileHandle file, pngIHDRData* ihdrData, MemHandle* idatChunksHan, int *idatNumChunks, pngPLTEChunkEntry* plteChunk)
{
    pngChunkHeader chdr;
    int idatChunkIdx = 0;
    pngIDATChunkEntry* idatChunks;
    unsigned int bytesRead;
    unsigned int headerSize = sizeof(pngIHDRData);
    unsigned long lineSize;
    MemHandle tableH = NullHandle;  /* IDAT chunk table, given to the caller at IEND */

EC( ECCheckBounds(ihdrData);)
EC( ECCheckBounds(idatChunksHan);)
EC( ECCheckBounds(idatNumChunks);)
EC( ECCheckBounds(plteChunk);)
EC( ECCheckFileHandle(file);)

    /* The caller gets a table only on success. tableH == NullHandle means "no IHDR seen yet". */
    *idatChunksHan = NullHandle;

    /* A file without IDAT chunk gives 0, not a count that is not set */
    *idatNumChunks = 0;

    /* Length 0 means "no PLTE chunk" for pngImportHandlePalette */
    plteChunk->length = 0;
    plteChunk->chunkPos = 0;

	 /* make sure we start at the beginning, but after the PNG header */
	FilePos(file, PNG_SIGNATURE_SIZE, FILE_POS_START);

    /* A part of a chunk header (end of file) is not a chunk */
    while (FileRead(file, &chdr, sizeof(pngChunkHeader), FALSE) == sizeof(pngChunkHeader))
    {
        /* Swap endianness for chunk length and type */
        chdr.length = swapEndian(chdr.length);
        chdr.type = swapEndian(chdr.type);

        /* The chunk data and the CRC are skipped with one signed 32-bit */
        /* FilePos offset (length + 4). A larger value is a negative offset */
        /* and can move back to the same chunk (endless loop). */
        if (chdr.length > 0x7FFFFFFBUL)
            goto fail;

        switch (chdr.type)
        {
            case PNG_CHUNK_IHDR:
            {
                /* Only one IHDR is permitted, and its data has a fixed size */
                if ((tableH != NullHandle) || (chdr.length != headerSize))
                    goto fail;

                /* read file */
                bytesRead = FileRead(file, ihdrData, headerSize, FALSE);
                if (bytesRead != headerSize)
                    goto fail;

                /* Compression and filter method 0 are the only ones that PNG defines. */
                /* We don't support interlacing (yet?). */
                if ((ihdrData->compressionMethod | ihdrData->filterMethod | ihdrData->interlaceMethod) != 0)
                    goto fail;

                ihdrData->width = swapEndian(ihdrData->width);
                ihdrData->height = swapEndian(ihdrData->height);

                /* A GEOS bitmap has 16-bit dimensions (1..0xFFFF). The unsigned "- 1" */
                /* also rejects 0. This limit prevents a 32-bit overflow of */
                /* width * bitsPerPixel in pngCalcBytesPerRow. */
                if (((ihdrData->width - 1) >= 0xFFFFUL) || ((ihdrData->height - 1) >= 0xFFFFUL))
                    goto fail;

                /* Compare the full 32-bit value, not a 16-bit truncation of it */
                lineSize = pngCalcBytesPerRow(ihdrData->width, ihdrData->colorType, ihdrData->bitDepth);
                if (lineSize > PNG_MAX_SCANLINE_SIZE)
                    goto fail;

                /* now that we seem to have a valid IHDR, create the memory for an array of IDATChunks */
                /* The table holds only the first IDAT chunk: the import reads */
                /* the next IDAT chunks from the file (see nextIDATChunk). */
                tableH = MemAlloc(sizeof(pngIDATChunkEntry), HF_SWAPABLE | HF_SHARABLE, HAF_ZERO_INIT);
                if (tableH == NullHandle)
                    return 0;

                /* The data is read: skip only the CRC below */
                chdr.length = 0;
                break;
            }

            case PNG_CHUNK_PLTE:
            {
                /* Read PLTE chunk */
                plteChunk->length = chdr.length;
                plteChunk->chunkPos = FilePos(file, 0, FILE_POS_RELATIVE); /* Store current position */
                break;
            }

            case PNG_CHUNK_IDAT:
            {
                /* IDAT before IHDR: there is no chunk table yet */
                if (tableH == NullHandle)
                    goto fail;

                /* The chunk count is an int */
                if (idatChunkIdx == 0x7FFF)
                    goto fail;

                if (idatChunkIdx == 0)
                {
                    idatChunks = MemLock(tableH);
                    idatChunks->length = chdr.length;
                    idatChunks->chunkPos = FilePos(file, 0, FILE_POS_RELATIVE); /* Store current position */
                    MemUnlock(tableH);
                }

                ++idatChunkIdx;
                *idatNumChunks = idatChunkIdx;
                break;
            }

            case PNG_CHUNK_IEND:
            {
                /* Stop processing at IEND. Without IHDR there is nothing to decode. */
                *idatChunksHan = tableH;
                return (tableH != NullHandle);
            }

            default:
            {
                /* Unknown chunks are skipped below */
                break;
            }
        }

        /* Skip the chunk data that is not read and the CRC (4 bytes) */
        FilePos(file, chdr.length + 4, FILE_POS_RELATIVE);
    }

fail:
    if (tableH != NullHandle)
        MemFree(tableH);
    return 0;
}

/* init the IDAT processing structure */
void _pascal _export pngImportInitIDATProcessingState(pngIDATState* state, FileHandle file, MemHandle idatChunksHan, int idatNumChunks, pngIHDRData ihdr)
{
    /* how many bytes to allocate for a scanline */
    unsigned long allocSize;
    pngIDATChunkEntry* idatChunks;

EC( ECCheckBounds(state);)
EC( ECCheckFileHandle(file);)
    /* NullHandle is a permitted failure case (see below), thus check only other values */
EC( if (idatChunksHan != NullHandle) ECCheckMemHandle(idatChunksHan);)

    /* Clear the whole state: the zlib stream gets Z_NULL for zalloc, zfree and */
    /* next_in, and all handles start empty. Thus the cleanup can free a partial */
    /* state, and pngImportGetNextIDATScanline sees previousRow == NULL as "init failed". */
    memset(state, 0, sizeof(pngIDATState));

    /* avail_out != 0 means: the last inflate call did not fill its output */
    /* space, thus zlib has no pending output */
    state->strm.avail_out = 1;

    state->file = file;
    state->ihdr = ihdr;
    state->idatNumChunks = idatNumChunks;
    state->idatChunksHan = idatChunksHan;

    /* how many bytes in a pixel, how many bytes in a row? */
    state->bytesPerPixel = pngCalcBytesPerPixel(ihdr.colorType, ihdr.bitDepth);
    state->rowBytes = pngCalcBytesPerRow(ihdr.width, ihdr.colorType, ihdr.bitDepth);

    /* unfilterRow uses 16-bit sizes. The unsigned "- 1" also rejects 0 */
    /* (an unsupported color type). ProcessChunks checks this too, but a */
    /* caller can give its own IHDR data. */
    if ((idatChunksHan == NullHandle) || ((state->rowBytes - 1) >= PNG_MAX_SCANLINE_SIZE) ||
        (inflateInit2(&state->strm, 15) != Z_OK))
        return;

    /* One block for the previous row and the input data from file to zlib: */
    /* [previous row: rowBytes][input: PNG_CHUNK_SIZE_IN]. Both are locked and */
    /* unlocked at the same time, thus one handle is enough. previousRowHandle */
    /* stays NullHandle. The previous row is needed for the PNG unfilter */
    /* mechanism and holds only the unfiltered row bytes: no filter byte, no */
    /* 4-bit padding. It must start as 0 (HAF_ZERO_INIT). rowBytes is at most */
    /* PNG_MAX_SCANLINE_SIZE (checked above), thus the sum fits in 16 bits. */
    state->inHan = MemAlloc((word)state->rowBytes + PNG_CHUNK_SIZE_IN, HF_SHARABLE | HF_SWAPABLE, HAF_ZERO_INIT);
    if (state->inHan == NullHandle)
        return;

    /* zlib decodes directly into the row buffer: no output buffer. */
    /* outHan stays NullHandle. */

    /* determine how much memory to allocate per line, this is NOT always the same */
    /* as "rowBytes" */
    allocSize = pngCalcLineAllocSize(ihdr.width, ihdr.colorType, ihdr.bitDepth);

    /* Rows with alpha get space for a mask after the row: alphaToMask */
    /* builds the mask there (pngImportApplyGEOSFormatTransformations). */
    if ((ihdr.colorType == PNG_COLOR_TYPE_RGBA) || (ihdr.colorType == PNG_COLOR_TYPE_GREY_ALPHA))
    {
        allocSize += (ihdr.width + 7) >> 3;
    }

    /* Allocate memory for the zlib-decoded and unfiltered current row, raw pixel data. */
    /* pngCalcLineAllocSize adds 1 byte for the filter type byte. It is the first */
    /* byte of the block: currentRow starts after it (see below). */
    state->currentRowHan = MemAlloc(allocSize, HF_SHARABLE | HF_SWAPABLE, HAF_ZERO_INIT);
    if (state->currentRowHan == NullHandle)
        return;

    /* All allocations are done: lock the buffers. previousRow is set last. */
    /* currentRow[-1] holds the filter type byte: zlib decodes the full */
    /* row with one inflate call, and the pixel data starts at currentRow[0]. */
    state->currentRow = (unsigned char *)MemLock(state->currentRowHan) + 1;
    pngImportIDATProcessingLockHandles(state);

    idatChunks = MemLock(state->idatChunksHan);
    state->length = idatChunks[state->idatChunkIdx].length;
    FilePos(state->file, idatChunks[state->idatChunkIdx].chunkPos, FILE_POS_START);
    MemUnlock(idatChunksHan);
}

/* temporarily unlock the memory not needed for just putting out the pixels we just decoded */
/* NOTE: currentRow stays locked for further processing */
void _pascal _export pngImportIDATProcessingUnlockHandles(pngIDATState* state)
{
EC( ECCheckBounds(state);)
EC( ECCheckMemHandle(state->inHan);)

    /* state->in is the locked address, no MemDeref needed */
    state->inOff = state->strm.next_in - state->in;

    /* One block holds the previous row and the input data (see init) */
    MemUnlock(state->inHan);

    /* There is no output buffer: zlib decodes into currentRow, which */
    /* stays locked. pngImportGetNextIDATScanline sets next_out. */
}

/* relock the memory needed for further IDAT chunk processing */
void _pascal _export pngImportIDATProcessingLockHandles(pngIDATState* state)
{
    unsigned char *block;

EC( ECCheckBounds(state);)
EC( ECCheckMemHandle(state->inHan);)

    /* One block: [previous row: rowBytes][input data] (see init) */
    block = MemLock(state->inHan);

    state->in = block + (word)state->rowBytes;
    state->strm.next_in = state->in + state->inOff;
    state->previousRow = block;
}

/* Processing of IDAT-Chunks */
int _pascal _export pngImportGetNextIDATScanline(pngIDATState* state)
{
    word rowSize;        /* bytes of one row, with the filter type byte */
    word offset;         /* bytes of the current row that are already decoded */
    word want;           /* bytes that the inflate call can give */
    int ret;             /* return value of inflate */

EC( ECCheckBounds(state);)

    /* The init failed (no memory or no zlib stream) */
    if (state->previousRow == NULL)
        return -1;

    /* All rows are done. Do not read data after the last row: it can be */
    /* extra data, and the bitmap has no line for it. */
    if (state->lineNo >= state->ihdr.height)
        return 0;

    /* Init makes sure that rowBytes is at most PNG_MAX_SCANLINE_SIZE. Thus */
    /* all sizes and offsets here fit in 16 bits. */
    rowSize = (word)state->rowBytes + 1;

    /* The decoded part of the row is smaller than the row */
    EC_ERROR_IF(state->rowBufferOffset >= rowSize, -1);

    for (;;)
    {
        if (state->strm.avail_in == 0)
        {
            if (state->length > 0)
            {
                /* Read the next part of the compressed data from the file. */
                /* pngImportCleanupIDATProcessingState calls inflateEnd. */
                word bytesToRead = (state->length < PNG_CHUNK_SIZE_IN) ? (word)state->length : PNG_CHUNK_SIZE_IN;

                if (FileRead(state->file, state->in, bytesToRead, FALSE) != bytesToRead)
                    return -1;

                state->strm.avail_in = bytesToRead;
                state->strm.next_in = state->in;
                state->length -= bytesToRead;
            }
            else if (state->strm.avail_out != 0)
            {
                /* No input, and the last inflate call did not fill its */
                /* output space, thus zlib has no pending output: continue */
                /* with the next IDAT chunk. */
                if (!nextIDATChunk(state))
                    break;
                continue;
            }
            /* Else zlib can have more output in its window without input */
        }

        /* zlib decodes directly into the row buffer: no output buffer and */
        /* no copy. The row starts with the filter type byte at currentRow[-1], */
        /* thus one inflate call can give the full row. */
        offset = (word)state->rowBufferOffset;
        state->strm.next_out = state->currentRow - 1 + offset;
        want = rowSize - offset;
        state->strm.avail_out = want;

        ret = inflate(&state->strm, Z_NO_FLUSH);

        /* Z_BUF_ERROR is no error: zlib could not continue without more input. */
        /* avail_out is not 0 then, thus the loop gets more input or stops. */
        if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR)
            return -1;

        /* At the end of the zlib stream, ignore all remaining input. inflate */
        /* does not use data after the end, thus without this the loop does not stop. */
        if (ret == Z_STREAM_END)
        {
            state->length = 0;
            state->strm.avail_in = 0;
            state->idatChunkIdx = state->idatNumChunks;
        }

        offset += want - (word)state->strm.avail_out;

        /* A full row: unfilter it and keep a copy for the next row */
        if (offset == rowSize)
        {
            state->rowBufferOffset = 0;

            /* PNG defines the filter types 0..4 only: other values are a decode error */
            if (state->currentRow[-1] > PNG_FILTER_PAETH)
                return -1;

            unfilterRow(state->currentRow[-1], state->currentRow, state->previousRow, (word)state->bytesPerPixel, rowSize - 1);
            memcpy(state->previousRow, state->currentRow, rowSize - 1);
            ++state->lineNo;  /* NOT zero-based */
            return 1;
        }

        state->rowBufferOffset = offset;
    }

    /* Return 0 when all scanlines are processed, -1 if the data ended too early */
    return (state->lineNo < state->ihdr.height) ? -1 : 0;
}

static int _pascal nextIDATChunk(pngIDATState* state)
{
    pngChunkHeader chdr;

    if (state->idatChunkIdx + 1 >= state->idatNumChunks) /* zero based! */
        return 0;

    /* All data of the current IDAT chunk is read: the file position is at */
    /* its CRC. pngImportProcessChunks checked all chunk headers up to IEND, */
    /* thus the walk to the next IDAT chunk is safe. Valid files have no */
    /* chunks between IDAT chunks, but skip them if they are there. */
    FilePos(state->file, 4, FILE_POS_RELATIVE);
    for (;;)
    {
        if (FileRead(state->file, &chdr, sizeof(chdr), FALSE) != sizeof(chdr))
            return 0;

        chdr.length = swapEndian(chdr.length);
        if (chdr.type == SWAP_ENDIAN_CONST(PNG_CHUNK_IDAT))
            break;
        if (chdr.type == SWAP_ENDIAN_CONST(PNG_CHUNK_IEND))
            return 0;

        /* Skip the data and the CRC of the other chunk */
        FilePos(state->file, chdr.length + 4, FILE_POS_RELATIVE);
    }

    ++state->idatChunkIdx;
    state->length = chdr.length;
    return 1;
}

void _pascal _export pngImportCleanupIDATProcessingState(pngIDATState* state)
{
EC( ECCheckBounds(state);)

    /* After a failed init some handles are NullHandle. inflateEnd is safe */
    /* also when inflateInit2 failed. */
    inflateEnd(&state->strm);
    if (state->inHan != NullHandle) MemFree(state->inHan);
    if (state->currentRowHan != NullHandle) MemFree(state->currentRowHan);
    if (state->idatChunksHan != NullHandle) MemFree(state->idatChunksHan);
}

void _pascal _export pngImportHandlePalette(FileHandle file, pngPLTEChunkEntry plteChunk, VMFileHandle vmFile, VMBlockHandle vmBlock, unsigned char colorType, unsigned char bitDepth)
{
    MemHandle bmmem;
    EditableBitmap* bmblock;
    word paletteSize;   /* bytes to put into the bitmap palette */
    word maxSize;       /* bytes of the bitmap palette */
    byte gray = 0;
    byte step = 0;      /* 0: palette from the PLTE chunk */
    byte* palPtr;

EC( ECCheckFileHandle(file);)
EC( ECVMCheckVMFile(vmFile);)
EC( ECVMCheckVMBlockHandle(vmFile, vmBlock);)

    /* Check if the color type is grayscale (except for 1-bit mono) */
    if (
         ((colorType == PNG_COLOR_TYPE_GREY) || (colorType == PNG_COLOR_TYPE_GREY_ALPHA)) &&
         (bitDepth > 1)
       )
    {
        /* The grey step is 255 / (numColors - 1), which has no remainder. */
        /* 16-bit grayscale has 256 colors too (after reduction later on). */
        if (bitDepth == 2) {
            step = 85;      /* 4 colors */
        } else if (bitDepth == 4) {
            step = 17;      /* 16 colors */
        } else if ((bitDepth == 8) || (bitDepth == 16)) {
            step = 1;       /* 256 colors */
        } else {
            return;  /* Unsupported bit depth */
        }

        /* (255 / step + 1) entries of 3 bytes each */
        paletteSize = (255 / step + 1) * sizeof(RGBValue);
    }
    else if ((plteChunk.chunkPos != 0) && (plteChunk.length != 0))
    {
        /* Make sure the length is divisible by 3 (each color is 3 bytes) */
        /* Same test as length % 3 != 0 || length / 3 > 256, without 32-bit */
        /* division: a valid length is at most 768, thus fits in 16 bits. */
        if ((plteChunk.length > PNG_MAX_PALETTE_ENTRIES * 3) || (((word)plteChunk.length % 3) != 0))
        {
            return;  /* Invalid palette length */
        }

        paletteSize = (word)plteChunk.length;
    }
    else
    {
        return;  /* No palette to transfer */
    }

    /* Put the palette directly into the bitmap: no temporary block. */
    /* CB_palette is 0 if the bitmap has no palette (RGB and RGBA: there a */
    /* PLTE chunk is only a suggested palette). Else it is the offset of the */
    /* entry count, and the entries follow the count. */
    bmblock = (EditableBitmap*) VMLock(vmFile, vmBlock, &bmmem);
    if (bmblock->EB_bm.CB_palette != 0)
    {
        palPtr = (byte*) bmblock + sizeof(bmblock->EB_header) + bmblock->EB_bm.CB_palette;

        /* Put only the entries that the bitmap has. GrCreateBitmap makes */
        /* 2 entries for BMF_MONO and 16 for BMF_4BIT, but a PLTE chunk can */
        /* have up to 256 entries. Pixels cannot use the other entries. */
        maxSize = *(word*)palPtr * sizeof(RGBValue);
        if (paletteSize > maxSize)
            paletteSize = maxSize;
        palPtr += sizeof(word);

        if (step != 0)
        {
            /* Grayscale palette: entry i gets i * step. paletteSize is a */
            /* multiple of 3, thus the loop stops after a full entry. */
            for (; paletteSize != 0; paletteSize -= sizeof(RGBValue))
            {
                *palPtr++ = gray;
                *palPtr++ = gray;
                *palPtr++ = gray;
                gray += step;
            }
        }
        else
        {
            /* Read the PLTE entries. A PLTE entry is red, green, blue: */
            /* the same layout as RGBValue. */
            FilePos(file, plteChunk.chunkPos, FILE_POS_START);
            FileRead(file, palPtr, paletteSize, FALSE);
        }

        VMDirty(bmmem);
    }
    VMUnlock(bmmem);
}

/* determine which GEOS bitmap format to create */
BMFormat _pascal _export pngImportWhatOutputFormat(unsigned char colorType, unsigned char bitDepth, pngAlphaTransformData* pngAlphaTransform)
{
    BMFormat output = 0;

    Boolean threshold;

    /* pngAlphaTransform is optional: NULL means the defaults */
EC( if (pngAlphaTransform != (void*) 0) ECCheckBounds(pngAlphaTransform);)

    /* Only the threshold method adds a mask. Without transform data the */
    /* default is PNG_AT_BLEND (see pngImportApplyGEOSFormatTransformations). */
    threshold = (pngAlphaTransform != (void*) 0) && (pngAlphaTransform->method == PNG_AT_TRESHOLD);

    switch (colorType)
    {
        case PNG_COLOR_TYPE_GREY:
            switch (bitDepth)
            {
                case 1: /* Processing 1-bit Greyscale */
                    output = BMF_MONO | BMT_COMPLEX | BMT_PALETTE;
                    break;
                case 2: /* Processing 2-bit Greyscale */
                case 4: /* Processing 4-bit Greyscale */
                    output = BMF_4BIT | BMT_COMPLEX | BMT_PALETTE;
                    break;
                case 8: /* Processing 8-bit Greyscale */
                case 16: /* Processing 16-bit Greyscale */
                    output = BMF_8BIT | BMT_COMPLEX | BMT_PALETTE;
                    break;
                default: /* Invalid BitDepth for Greyscale */
                    break;
            }
            break;

        case PNG_COLOR_TYPE_RGB:
            switch (bitDepth)
            {
                case 8: /* Processing 8-bit Truecolor */
                case 16: /* Processing 16-bit Truecolor */
                    output = BMF_24BIT | BMT_COMPLEX;
                    break;
                default: /* Invalid BitDepth for Truecolor */
                    break;
            }
            break;

        case PNG_COLOR_TYPE_GREY_ALPHA:
            switch (bitDepth)
            {
                case 8:
                case 16:
                    /* Paletted GREY plus a 1-bit mask */
                    if (threshold) {
                        output = BMF_8BIT | BMT_COMPLEX | BMT_PALETTE | BMT_MASK;
                    } else {
                        output = BMF_8BIT | BMT_COMPLEX | BMT_PALETTE;
                    }
                    break;
                default:
                    break;
            }
            break;

        case PNG_COLOR_TYPE_RGBA:
            switch (bitDepth)
            {
                case 8: /* Processing 8-bit Truecolor + Alpha */
                case 16: /* Processing 16-bit Truecolor + Alpha */
                    if (threshold) {
                        output = BMF_24BIT | BMT_COMPLEX | BMT_MASK;
                    } else {
                        output = BMF_24BIT | BMT_COMPLEX;
                    }
                    break;
                default: /* Invalid BitDepth for Truecolor with Alpha */
                    break;
            }
            break;

        case PNG_COLOR_TYPE_PALETTE:
            switch (bitDepth)
            {
                case 1: /* Processing 1-bit Palette (2 colors) */
                case 2: /* Processing 2-bit Palette (4 colors) */
                case 4: /* Processing 4-bit Palette (16 colors) */
                    output = BMF_4BIT | BMT_COMPLEX | BMT_PALETTE;
                    break;
                case 8: /* Processing 8-bit Palette (256 colors) */
                    output = BMF_8BIT | BMT_COMPLEX | BMT_PALETTE;
                    break;
                default: /* Invalid BitDepth for Palette */
                    break;
            }
            break;

        default:
            /* Invalid ColorType */
            break;
    }

    return output;
}

/* create the GEOS Bitmap */
VMBlockHandle _pascal _export pngImportInitiateOutputBitmap(VMFileHandle vmFile, pngIHDRData ihdrData, BMFormat fmt)
{
    GStateHandle bmstate;
    VMBlockHandle vmBlock;

EC( ECVMCheckVMFile(vmFile);)

    vmBlock = GrCreateBitmap(
        fmt,
        ihdrData.width, ihdrData.height,
        vmFile,
        0,
        &bmstate
    );

    GrDestroyBitmap(bmstate, BMD_LEAVE_DATA);

    return vmBlock;
}

/* transform the original bitmap data for the target GEOS format */
void _pascal _export pngImportApplyGEOSFormatTransformations(pngIDATState* state, pngAlphaTransformData* pngAlphaTransform)
{
    unsigned char colorType;
    unsigned char bitDepth;
    RGBValue blendColor;

    /* Check the pointers before the first access. pngAlphaTransform is */
    /* optional: NULL means the defaults. */
EC( ECCheckBounds(state);)
EC( if (pngAlphaTransform != (void*) 0) ECCheckBounds(pngAlphaTransform);)

    colorType = state->ihdr.colorType;
    bitDepth = state->ihdr.bitDepth;

    /* Convert any 16-bit channel data to 8-bit, we don't support more than 8-bit per Channel */
    if (bitDepth == 16)
    {
        pngConvert16BitLineTo8Bit(state->currentRow, state->ihdr.width, colorType, bitDepth);
    }

    /* Only GREY_ALPHA (4) and RGBA (6) have an alpha channel */
    if ((colorType == PNG_COLOR_TYPE_GREY_ALPHA) || (colorType == PNG_COLOR_TYPE_RGBA))
    {
        if ((pngAlphaTransform != (void*) 0) && (pngAlphaTransform->method == PNG_AT_TRESHOLD))
        {
            /* Remove the alpha channel by converting it to a mask. The row */
            /* buffer has space for the mask after the row (see init), thus */
            /* no memory block per row is necessary. */
            alphaToMask(state->currentRow, state->currentRow + (word)state->rowBytes, (word)state->ihdr.width,
                        (colorType == PNG_COLOR_TYPE_RGBA) ? 4 : 2, pngAlphaTransform->alphaThreshold);
        }
        else
        {
            /* Blend alpha channel with color. Without transform data: white. */
            if (pngAlphaTransform != (void*) 0)
            {
                blendColor = pngAlphaTransform->blendColor;
            }
            else
            {
                blendColor.RGB_red = 255;
                blendColor.RGB_green = 255;
                blendColor.RGB_blue = 255;
            }
            pngAlphaChannelBlend(state->currentRow, state->ihdr.width, colorType, blendColor);
        }
    }

    /* add "padding" to 1- and 2-bitted paletted data bytes or to 2-bitted grayscale values */
    /* (the functions check the color type) */
    else if (bitDepth == 1)
    {
        pngPad1BitTo4Bit(state->currentRow, (word)state->ihdr.width, colorType, bitDepth);
    }
    else if (bitDepth == 2)
    {
        pngPad2BitTo4Bit(state->currentRow, (word)state->ihdr.width, colorType, bitDepth);
    }
}

/* write a scanline to the VMFile */
void _pascal _export pngImportWriteScanlineToBitmap(VMFileHandle vmFile, VMBlockHandle vmBlock, unsigned long lineNo, unsigned char* rowData)
{
    void *scanlinePtr;
    word size;

EC( ECVMCheckVMFile(vmFile);)
EC( ECVMCheckVMBlockHandle(vmFile, vmBlock);)
EC( ECCheckBounds(rowData);)

    /* The bitmap must have the line: HAL_COUNT is 0 if lineNo is too */
    /* large. Only EC checks it, thus NC does not change. */
#if ERROR_CHECK
    if (HAL_COUNT(HugeArrayLock(vmFile, vmBlock, (dword) lineNo, &scanlinePtr, &size)) == 0)
        FatalError(-1);
#else
    HugeArrayLock(vmFile, vmBlock, (dword) lineNo, &scanlinePtr, &size);
#endif

    memcpy(scanlinePtr, rowData, size);

    HugeArrayDirty(scanlinePtr);
    HugeArrayUnlock(scanlinePtr);
}


/**
 * Helpers and processing of image data itself
 ********************************************************************
 */

/* Bytes of one row (without the filter type byte), rounded up to full bytes. */
/* Returns 0 for an unsupported color type. */
unsigned long _pascal _export pngCalcBytesPerRow(unsigned long width, unsigned char colorType, unsigned char bitDepth)
{
    unsigned long bitsPerPixel;
    unsigned long rowBytes;

    switch (colorType)
    {
        case PNG_COLOR_TYPE_GREY: /* Grayscale */
        case PNG_COLOR_TYPE_PALETTE: /* Indexed color */
            bitsPerPixel = bitDepth;
            break;
        case PNG_COLOR_TYPE_RGB: /* Truecolor (RGB) */
            bitsPerPixel = 3 * bitDepth;
            break;
        case PNG_COLOR_TYPE_GREY_ALPHA: /* Grayscale with Alpha */
            bitsPerPixel = 2 * bitDepth;
            break;
        case PNG_COLOR_TYPE_RGBA: /* Truecolor with Alpha (RGBA) */
            bitsPerPixel = 4 * bitDepth;
            break;
        default:
            /* Unsupported color type */
            return 0;
    }

    rowBytes = (width * bitsPerPixel + 7) / 8; /* Round up to the next whole byte */

    return rowBytes;
}

/* Bytes per Pixel. */
unsigned long _pascal _export pngCalcBytesPerPixel(unsigned char colorType, unsigned char bitDepth)
{
    return pngCalcBytesPerRow(1, colorType, bitDepth);
}

/* determine how much memory to allocate - we need to allocate a little more */
/* for 1 and 2 bit pixel data as it gets "padded to 4" */
unsigned long _pascal _export pngCalcLineAllocSize(unsigned long width, unsigned char colorType, unsigned char bitDepth)
{
    /* These formats are expanded to 4 bits per pixel in the row buffer */
    if (((colorType == PNG_COLOR_TYPE_GREY) && (bitDepth == 2)) ||
        ((colorType == PNG_COLOR_TYPE_PALETTE) && ((bitDepth == 1) || (bitDepth == 2))))
    {
        bitDepth = 4;
    }

    return pngCalcBytesPerRow(width, colorType, bitDepth) + 1;
}

/* reduce 16 bit values to 8 bit, GEOS doesn't know about 16 bit ;-) */
void _pascal _export pngConvert16BitLineTo8Bit(unsigned char *line, unsigned long width, unsigned char colorType, unsigned char bitDepth)
{
    word samples;
    Boolean scale257;

EC( ECCheckBounds(line);)

    /* Check if the bitDepth is 16 bits. If not, return as this function only handles 16-bit channels. */
    if (bitDepth != 16)
    {
        return;
    }

    /* Number of channels per pixel. Grey and alpha values are scaled */
    /* (value / 257), RGB values use the high byte (value >> 8). */
    switch (colorType)
    {
        case PNG_COLOR_TYPE_GREY:
            samples = 1;
            scale257 = TRUE;
            break;
        case PNG_COLOR_TYPE_GREY_ALPHA:
            samples = 2;
            scale257 = TRUE;
            break;
        case PNG_COLOR_TYPE_RGB:
            samples = 3;
            scale257 = FALSE;
            break;
        case PNG_COLOR_TYPE_RGBA:
            samples = 4;
            scale257 = FALSE;
            break;
        default:
            /* Unsupported or invalid colorType */
            return;
    }

    /* The line holds 2 * samples bytes in one segment, thus samples fits in 16 bits */
    samples *= (word)width;

    /* Convert in place: each 8-bit value goes to a lower address than */
    /* the 16-bit value it comes from, thus no source byte is lost. */
    /* A caller can give width 0: then samples is 0 (jcxz). */
    if (scale257)
    {
        /* For v = hi * 256 + lo: v / 257 = hi - (lo < hi). 8086 asm for: */
        /*   src = dst = line;                                           */
        /*   while (samples--) { hi = *src++; *dst++ = hi - (*src++ < hi); } */
        _asm {
            push    ds
            lds     si, line            /* DS:SI = src */
            les     di, line            /* ES:DI = dst */
            mov     cx, samples
            cld                         /* lodsw and stosb go to ascending addresses */
            jcxz    short c16_scaleEnd
        c16_scale:
            lodsw                       /* AL = hi, AH = lo */
            cmp     ah, al              /* CF = (lo < hi) */
            sbb     al, 0               /* AL = hi - CF */
            stosb
            loop    c16_scale
        c16_scaleEnd:
            pop     ds
        }
    }
    else
    {
        /* The high byte is the 8-bit value. 8086 asm for:  */
        /*   src = dst = line;                              */
        /*   while (samples--) { *dst++ = *src; src += 2; } */
        _asm {
            push    ds
            lds     si, line            /* DS:SI = src */
            les     di, line            /* ES:DI = dst */
            mov     cx, samples
            cld                         /* lodsw and stosb go to ascending addresses */
            jcxz    short c16_highEnd
        c16_high:
            lodsw                       /* AL = high byte */
            stosb
            loop    c16_high
        c16_highEnd:
            pop     ds
        }
    }
}

/* remove the alpha channel, for now. blend it with a blendColor */
/* result = (c * a + blend * (255 - a)) / 255. The sum v is at most 65025, */
/* thus unsigned 16-bit arithmetic is enough. v / 255 is calculated as */
/* t = v + 1; (t + (t >> 8)) >> 8, which is exact for 0 <= v <= 65025. */
void _pascal _export pngAlphaChannelBlend(unsigned char *data, unsigned long width, int colorType, RGBValue blendColor)
{
    unsigned char *src = data; /* Start at the first pixel */
    unsigned char *dst = data;
    word n = (word)width;      /* the row is in one segment, thus width fits in 16 bits */
    word a, na, t;

EC( ECCheckBounds(data);)

    /* RGBA (Truecolor with alpha). dst moves 3 bytes, src 4 bytes per pixel: */
    /* each byte is read before it is written. */
    if (colorType == PNG_COLOR_TYPE_RGBA)
    {
        while (n--)
        {
            a = src[3];
            if (a == 255)
            {
                /* Opaque: keep the color */
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
            }
            else if (a == 0)
            {
                /* Transparent: background color */
                dst[0] = blendColor.RGB_red;
                dst[1] = blendColor.RGB_green;
                dst[2] = blendColor.RGB_blue;
            }
            else
            {
                na = 255 - a;
                t = (word)src[0] * a + (word)blendColor.RGB_red * na + 1;
                dst[0] = (t + (t >> 8)) >> 8;
                t = (word)src[1] * a + (word)blendColor.RGB_green * na + 1;
                dst[1] = (t + (t >> 8)) >> 8;
                t = (word)src[2] * a + (word)blendColor.RGB_blue * na + 1;
                dst[2] = (t + (t >> 8)) >> 8;
            }

            src += 4;
            dst += 3;
        }
    }
    /* Grayscale with Alpha (colorType 4). blendColor.RGB_red is the background grey. */
    else if (colorType == PNG_COLOR_TYPE_GREY_ALPHA)
    {
        while (n--)
        {
            a = src[1];
            if (a == 255)
            {
                *dst = src[0];
            }
            else if (a == 0)
            {
                *dst = blendColor.RGB_red;
            }
            else
            {
                t = (word)src[0] * a + (word)blendColor.RGB_red * (word)(255 - a) + 1;
                *dst = (t + (t >> 8)) >> 8;
            }

            src += 2;
            dst += 1;
        }
    }
    /* If any other colorType with alpha is introduced in the future, handle it here */
}

/* Build [mask][RGB or GRAY] from RGBA or GREY+ALPHA using a 1-bit mask.
 * Input  'data':
 *   RGBA: 4*width bytes  (R,G,B,A)
 *   GA:   2*width bytes  (Gray,Alpha)
 * Output back into 'data':
 *   RGBA -> [ (W+7)/8 mask ][ 3*W RGB ]
 *   GA   -> [ (W+7)/8 mask ][   W GRAY ]
 * Opaque if (alpha >= alphaThreshold), otherwise transparent.
 * (Mask bit order: MSB-first in each byte)
 */
void _pascal _export pngAlphaChannelToMask(
    unsigned char *data,
    unsigned long  width,
    int            colorType,
    byte           alphaThreshold)
{
    MemHandle       maskHan;
    unsigned char  *mask;

EC( ECCheckBounds(data);)

    /* Only RGBA and GREY+ALPHA have alpha to convert. */
    if (!((colorType == PNG_COLOR_TYPE_RGBA) ||
          (colorType == PNG_COLOR_TYPE_GREY_ALPHA)))
    {
        return;
    }

    /* The caller's buffer has no free space for the mask: get it here. */
    /* The import itself has the space in the row buffer (see */
    /* pngImportApplyGEOSFormatTransformations). */
    maskHan = MemAlloc((word)(((word)width + 7) >> 3), HF_SWAPABLE, HAF_ZERO_INIT);
    if (maskHan == NullHandle) { return; }

    /* The block is new and not discardable, thus MemLock cannot fail */
    mask = (unsigned char*) MemLock(maskHan);
    alphaToMask(data, mask, (word)width, (colorType == PNG_COLOR_TYPE_RGBA) ? 4 : 2, alphaThreshold);

    MemFree(maskHan);
}

/* Build [mask][RGB or GRAY] in place in data. channels is 4 (RGBA) or 2
 * (GREY+ALPHA), n the number of pixels (the row is in one segment, thus
 * 16 bits are enough). mask is a buffer of (n + 7) / 8 bytes outside data.
 * Pixel i comes from data[c * i] and goes to data[maskBytes + p * i]
 * (c = channels, p = c - 1). For i >= maskBytes the target is at or
 * before the source: copy forward. For i < maskBytes the target is
 * after the source: copy backward, and copy these pixels last, because
 * their sources are before all targets of the forward part.
 */
static void _pascal alphaToMask(unsigned char *data, unsigned char *mask, word n, word channels, byte alphaThreshold)
{
    word            maskBytes = (n >> 3) + ((n & 7) != 0);
    word            p = channels - 1;
    word            i;
    word            j;
    unsigned char  *src = data + p;     /* alpha of the first pixel */
    unsigned char  *dst;
    unsigned char  *m = mask;
    unsigned char   bits = 0;
    unsigned char   bit = 0x80;

    /* 1. Mask bits (opaque = 1, MSB first) to the mask buffer. The unused */
    /* bits of the last mask byte stay 0. */
    for (i = n; i != 0; --i)
    {
        if (*src >= alphaThreshold) { bits |= bit; }
        src += channels;

        bit >>= 1;
        if (bit == 0) { *m++ = bits; bits = 0; bit = 0x80; }
    }
    if (bit != 0x80) { *m = bits; }

    /* 2. Pixels maskBytes..n-1, forward (maskBytes <= n for n >= 1). */
    /* The target of pixel maskBytes is maskBytes + p * maskBytes, the */
    /* same as its source. 8086 asm for:                               */
    /*   src = dst = data + maskBytes * channels;                      */
    /*   for (i = n - maskBytes; i != 0; --i) {                        */
    /*       for (j = p; j != 0; --j) *dst++ = *src++;                 */
    /*       ++src;                                                    */
    /*   }                                                             */
    src = data + maskBytes * channels;
    i = n - maskBytes;
    _asm {
        push    ds
        lds     si, src                 /* DS:SI = src */
        les     di, src                 /* ES:DI = dst */
        mov     dx, i                   /* DX = pixels, can be 0 */
        mov     bx, p                   /* BX = bytes per pixel without alpha */
        cld                             /* movsb goes to ascending addresses */
        or      dx, dx
        jz      short atm_end
    atm_pixel:
        mov     cx, bx
        rep     movsb                   /* copy the color bytes */
        inc     si                      /* skip alpha */
        dec     dx
        jnz     atm_pixel
    atm_end:
        pop     ds
    }

    /* 3. Pixels maskBytes-1..0, backward, last byte of each pixel first */
    src = data + maskBytes * channels - 1;  /* alpha of pixel maskBytes-1 */
    dst = data + maskBytes + maskBytes * p; /* after pixel maskBytes-1 */
    for (i = maskBytes; i != 0; --i)
    {
        --src;                          /* skip alpha */
        for (j = p; j != 0; --j)
        {
            *--dst = *src--;
        }
    }

    /* 4. The mask goes in front of the pixels */
    memcpy(data, mask, maskBytes);
}

/* Function to convert 1-bit packed values to 4-bit padded values */
void _pascal _export pngPad1BitTo4Bit(unsigned char *input, unsigned int width, unsigned char colorType, unsigned char bitDepth)
{
    /* Output bytes: 2 pixels per byte. This form does not overflow for width 0xFFFF. */
    word j = (width >> 1) + (width & 1);
    unsigned char in;

EC( ECCheckBounds(input);)

    /* Apply only to paletted colorTypes and only if bitDepth is 1. */
    /* we don't need to convert PNG_COLOR_TYPE_GREY at 1-bit, as this is MONO */
    /* and GEOS has its own format for this */
    if ((colorType != PNG_COLOR_TYPE_PALETTE) || (bitDepth != 1))
    {
        return;
    }

    /* Expand in place from the end. Output byte j holds pixels 2j and 2j+1. */
    /* They come from input byte j/4, which is at or before byte j, and */
    /* input bytes before j are not written yet. */
    while (j--)
    {
        /* The 2 pixel bits are at bits 7-6, 5-4, 3-2 or 1-0 of the input byte */
        in = input[j >> 2] >> (6 - ((j & 3) << 1));

        /* High pixel to bit 4, low pixel to bit 0 */
        input[j] = ((in & 0x02) << 3) | (in & 0x01);
    }

    /* For an odd width the low nibble of the last byte is no pixel: clear it */
    if (width & 1)
    {
        input[width >> 1] &= 0xF0;
    }
}

/* function to convert 2-bit packed values to 4-bit padded values */
void _pascal _export pngPad2BitTo4Bit(unsigned char *input, unsigned int width, unsigned char colorType, unsigned char bitDepth)
{
    /* Output bytes: 2 pixels per byte. This form does not overflow for width 0xFFFF. */
    word j = (width >> 1) + (width & 1);
    unsigned char in;

EC( ECCheckBounds(input);)

    /* Apply only to paletted or grayscale colorTypes and only if bitDepth is 2 */
    if (((colorType != PNG_COLOR_TYPE_PALETTE) && (colorType != PNG_COLOR_TYPE_GREY)) || (bitDepth != 2))
    {
        return;
    }

    /* Expand in place from the end. Output byte j holds pixels 2j and 2j+1. */
    /* They are one nibble of input byte j/2 (high nibble for even j), which */
    /* is at or before byte j, and input bytes before j are not written yet. */
    while (j--)
    {
        in = input[j >> 1];
        if ((j & 1) == 0)
        {
            in >>= 4;
        }

        /* Pixel in bits 3-2 to bits 5-4, pixel in bits 1-0 stays */
        input[j] = ((in & 0x0C) << 2) | (in & 0x03);
    }

    /* For an odd width the low nibble of the last byte is no pixel: clear it */
    if (width & 1)
    {
        input[width >> 1] &= 0xF0;
    }
}

/* Unfilter-Function for processing PNG image data, basically the heart of PNG */
/* filter is the filter type byte, data holds the row bytes. rowBytes is at most */
/* PNG_MAX_SCANLINE_SIZE (checked at init), thus 16-bit counters are enough. */
/* rowBytes >= bytesPerPixel, because the width is at least 1. */
static void _pascal unfilterRow(byte filter, unsigned char *data, unsigned char *previousRow, word bytesPerPixel, word rowBytes)
{
    unsigned char *cur = data;          /* byte to unfilter */
    unsigned char *left = data;         /* byte one pixel to the left of cur */
    unsigned char *up = previousRow;    /* byte above cur */
    unsigned char *upLeft = previousRow; /* byte above left */
    word n = rowBytes - bytesPerPixel;  /* bytes that have a left neighbor */
    byte a, b, c;                       /* Paeth: left, up, upLeft */
    sword pa, pb, pc;                   /* Paeth: distances */

    /* n = rowBytes - bytesPerPixel must not be negative: else the asm */
    /* loops of SUB and AVERAGE run almost 64K times */
    EC_ERROR_IF((bytesPerPixel == 0) || (bytesPerPixel > rowBytes), -1);

    /* Apply the filter */
    switch (filter)
    {
        case PNG_FILTER_SUB:
            /* The first pixel has no left neighbor: it stays. 8086 asm for: */
            /*   cur = data + bytesPerPixel; left = data;                   */
            /*   while (n--) *cur++ += *left++;                             */
            _asm {
                les     di, data            /* ES:DI = data */
                mov     bx, bytesPerPixel
                add     di, bx              /* ES:DI = cur */
                neg     bx                  /* ES:[BX+DI] = left */
                mov     cx, n               /* CX = rowBytes - bytesPerPixel, can be 0 */
                jcxz    short unf_subEnd
            unf_sub:
                mov     al, es:[bx+di]      /* AL = *left */
                add     es:[di], al         /* *cur += AL */
                inc     di
                loop    unf_sub
            unf_subEnd:
            }
            break;

        case PNG_FILTER_UP:
            /* 8086 asm for:                                     */
            /*   n = rowBytes; while (n--) *cur++ += *up++;      */
            /* rowBytes > 0, because the width is at least 1.    */
            _asm {
                push    ds
                lds     si, previousRow     /* DS:SI = up */
                les     di, data            /* ES:DI = cur */
                mov     cx, rowBytes        /* CX = rowBytes > 0 */
                cld                         /* lodsb reads ascending addresses */
            unf_up:
                lodsb                       /* AL = *up++ */
                add     es:[di], al         /* *cur += AL */
                inc     di
                loop    unf_up
                pop     ds
            }
            break;

        case PNG_FILTER_AVERAGE:
            /* First pixel: left is 0, thus the average is up / 2 */
            for (n = bytesPerPixel; n != 0; --n)
            {
                *cur++ += *up++ >> 1;
            }

            n = rowBytes - bytesPerPixel;

            /* 8086 asm for:                                           */
            /*   while (n--) *cur++ += (byte)((*left++ + *up++) >> 1); */
            /* left = cur - bytesPerPixel, in the same block. The 9-bit */
            /* sum is in CF:AL, thus rcr divides it by 2.              */
            _asm {
                push    ds
                lds     si, up              /* DS:SI = up */
                les     di, cur             /* ES:DI = cur */
                mov     bx, bytesPerPixel
                neg     bx                  /* ES:[BX+DI] = left */
                mov     cx, n               /* CX = rowBytes - bytesPerPixel, can be 0 */
                cld                         /* lodsb reads ascending addresses */
                jcxz    short unf_avgEnd
            unf_avg:
                lodsb                       /* AL = *up++ */
                add     al, es:[bx+di]      /* CF:AL = up + left */
                rcr     al, 1               /* AL = (up + left) / 2 */
                add     es:[di], al         /* *cur += AL */
                inc     di
                loop    unf_avg
            unf_avgEnd:
                pop     ds
            }
            break;

        case PNG_FILTER_PAETH:
            /* First pixel: left and upLeft are 0, thus Paeth gives up */
            for (n = bytesPerPixel; n != 0; --n)
            {
                *cur++ += *up++;
            }

            /* The Paeth predictor is inline here, no call per byte. With */
            /* p = a + b - c: |p - a| = |b - c|, |p - b| = |a - c|, */
            /* |p - c| = |(b - c) + (a - c)|. The order of selection is the */
            /* same as in the PNG specification (and in applyFilter of the export). */
            n = rowBytes - bytesPerPixel;
            while (n--)
            {
                a = *left++;
                b = *up++;
                c = *upLeft++;
                pa = (sword)b - c;
                pb = (sword)a - c;
                pc = pa + pb;
                pa = PNG_ABS(pa);
                pb = PNG_ABS(pb);
                pc = PNG_ABS(pc);

                if ((pa <= pb) && (pa <= pc))
                {
                    *cur++ += a;
                }
                else if (pb <= pc)
                {
                    *cur++ += b;
                }
                else
                {
                    *cur++ += c;
                }
            }
            break;

        default:
            /* PNG_FILTER_NONE: data is already in place. The caller rejects */
            /* invalid filter types (pngImportGetNextIDATScanline). */
            break;
    }
}
