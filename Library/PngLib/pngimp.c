/********************************************************************
 A simple and pretty incomplete PNG import libray for PC/GEOS.
 Started in 08/2024 by MeyerK for the FreeGEOS project.

 The code itself was written from scratch - relying heavily
 on ChatGPT for the PNG-specific parts.
 *******************************************************************/

/* Include our API */
#include <pnglib.h>
#include "common.h"

/* some forward declarations for internal functions */
int nextIDATChunk(pngIDATState* state);
static void _pascal unfilterRow(unsigned char *data, unsigned char *previousRow, word bytesPerPixel, word rowBytes);

/* Reading and processing a complete PNG file */
VMBlockHandle _pascal _export pngImportConvertFile(FileHandle fileHan, VMFileHandle vmFile, pngAlphaTransformData* pngAlphaTransform)
{
    pngIHDRData ihdrData = {0};
    VMBlockHandle vmBlock = NullHandle;
    MemHandle idatChunksHan = NullHandle; /* this is freed via pngImportCleanupIDATProcessingState! */
    int idatNumChunks = 0;
    pngPLTEChunkEntry plteChunk = {0};
    pngIDATState state = {0};
    BMFormat fmt = 0;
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
    unsigned char header[sizeof(PNG_SIGNATURE)] = {0};

    /* Read first 8 bytes */
    if (FileRead(file, header, sizeof(PNG_SIGNATURE), FALSE) != sizeof(PNG_SIGNATURE))
    {
        return 0; /* file not long enough, no PNG */
    }

    /* Compare first 8 bytes with PNG-signature */
    if (memcmp(header, PNG_SIGNATURE, sizeof(PNG_SIGNATURE)) != 0)
    {
        return 0; /* no PNG signature */
    }

    /* a PNG-signature it is */
    return 1;
}

/* main function for processing PNG-Chunks */
int _pascal _export pngImportProcessChunks(FileHandle file, pngIHDRData* ihdrData, MemHandle* idatChunksHan, int *idatNumChunks, pngPLTEChunkEntry* plteChunk)
{
    pngChunkHeader chdr = {0};
    int idatChunkIdx = 0;
    pngIDATChunkEntry* idatChunks;
    unsigned int bytesRead = 0;
    unsigned int headerSize = sizeof(pngIHDRData);
    unsigned long lineSize = 0;
    MemHandle tableH = NullHandle;  /* IDAT chunk table, given to the caller at IEND */

    EC_ERROR_IF((ihdrData == NULL) || (idatChunksHan == NULL) || (idatNumChunks == NULL) || (plteChunk == NULL), -1);

    /* The caller gets a table only on success. tableH == NullHandle means "no IHDR seen yet". */
    *idatChunksHan = NullHandle;

	 /* make sure we start at the beginning, but after the PNG header */
	FilePos(file, sizeof(PNG_SIGNATURE), FILE_POS_START);

    while (FileRead(file, &chdr, sizeof(pngChunkHeader), FALSE))
    {
        /* Swap endianness for chunk length and type */
        chdr.length = swapEndian(chdr.length);
        chdr.type = swapEndian(chdr.type);

        /* PNG limits the chunk length to 2^31-1. A larger value is a negative */
        /* offset for FilePos and can move back to the same chunk (endless loop). */
        if (chdr.length > 0x7FFFFFFFUL)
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
                tableH = MemAlloc(PNG_MAX_IDAT_CHUNKS * sizeof(pngIDATChunkEntry), HF_SWAPABLE | HF_SHARABLE, HAF_ZERO_INIT);
                if (tableH == NullHandle)
                    return 0;

                break;
            }

            case PNG_CHUNK_PLTE:
            {
                /* Read PLTE chunk */
                plteChunk->length = chdr.length;
                plteChunk->chunkPos = FilePos(file, 0, FILE_POS_RELATIVE); /* Store current position */

                /* Skip the PLTE chunk's data only, but not the CRC (CRC will be skipped outside the switch) */
                FilePos(file, chdr.length, FILE_POS_RELATIVE);

                break;
            }

            case PNG_CHUNK_IDAT:
            {
                /* IDAT before IHDR: there is no chunk table yet */
                if (tableH == NullHandle)
                    goto fail;

                if (idatChunkIdx < PNG_MAX_IDAT_CHUNKS) /* Prevent buffer overflow */
                {
                    idatChunks = MemLock(tableH);
                    idatChunks[idatChunkIdx].length = chdr.length;
                    idatChunks[idatChunkIdx].chunkPos = FilePos(file, 0, FILE_POS_RELATIVE); /* Store current position */
                    MemUnlock(tableH);

                    idatChunkIdx++;
                    *idatNumChunks = idatChunkIdx;
                }
                else
                {
                    /* Handle error: too many IDAT chunks */
                    goto fail;
                }

                /* Skip the IDAT chunk's data only, but not the CRC (CRC will be skipped outside the switch) */
                FilePos(file, chdr.length, FILE_POS_RELATIVE);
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
                /* Skip unknown chunks */
                FilePos(file, chdr.length, FILE_POS_RELATIVE);
                break;
            }
        }

        /* Skip the CRC (4 bytes) for all chunks */
        FilePos(file, 4, FILE_POS_RELATIVE);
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
    unsigned long allocSize = 0;
    pngIDATChunkEntry* idatChunks;

    EC_ERROR_IF(state == NULL, -1);

    /* Clear the whole state: the zlib stream gets Z_NULL for zalloc, zfree and */
    /* next_in, and all handles start empty. Thus the cleanup can free a partial */
    /* state, and pngImportGetNextIDATScanline sees previousRow == NULL as "init failed". */
    memset(state, 0, sizeof(pngIDATState));

    /* avail_out != 0 means: the output buffer is not full, thus zlib has no pending output */
    state->strm.avail_out = PNG_CHUNK_SIZE_OUT;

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
    /* inflateInit2(&state.strm, 15 + 32); */

    /* memory for the input data from file to zlib */
    state->inHan = MemAlloc(PNG_CHUNK_SIZE_IN, HF_SHARABLE | HF_SWAPABLE, HAF_ZERO_INIT);
    if (state->inHan == NullHandle)
        return;

    /* memory for what zlib decodes */
    state->outHan = MemAlloc(PNG_CHUNK_SIZE_OUT, HF_SHARABLE | HF_SWAPABLE, HAF_ZERO_INIT);
    if (state->outHan == NullHandle)
        return;

    /* determine how much memory to allocate per line, this is NOT always the same */
    /* as "rowBytes" */
    allocSize = pngCalcLineAllocSize(ihdr.width, ihdr.colorType, ihdr.bitDepth);

    /* Allocate memory for the zlib-decoded and unfiltered current row, raw pixel data */
    state->currentRowHan = MemAlloc(allocSize, HF_SHARABLE | HF_SWAPABLE, HAF_ZERO_INIT); /* +1 for filter byte */
    if (state->currentRowHan == NullHandle)
        return;

    /* Allocate memory for the previous row - needed for the PNG unfilter mechanism */
    /* It holds only the unfiltered row bytes: no filter byte, no 4-bit padding. */
    /* rowBytes is at most PNG_MAX_SCANLINE_SIZE (checked above). */
    state->previousRowHandle = MemAlloc((word)state->rowBytes, HF_SHARABLE | HF_SWAPABLE, HAF_ZERO_INIT);
    if (state->previousRowHandle == NullHandle)
        return;

    /* All allocations are done: lock the buffers. previousRow is set last. */
    state->in = MemLock(state->inHan);
    state->out = MemLock(state->outHan);
    state->currentRow = MemLock(state->currentRowHan);
    state->previousRow = MemLock(state->previousRowHandle);

    idatChunks = MemLock(state->idatChunksHan);
    state->length = idatChunks[state->idatChunkIdx].length;
    FilePos(state->file, idatChunks[state->idatChunkIdx].chunkPos, FILE_POS_START);
    MemUnlock(idatChunksHan);
}

/* temporarily unlock the memory not needed for just putting out the pixels we just decoded */
/* NOTE: currentRow stays locked for further processing */
void _pascal _export pngImportIDATProcessingUnlockHandles(pngIDATState* state)
{
    /* state->in and state->out are the locked addresses, no MemDeref needed */
    state->inOff = state->strm.next_in - state->in;
    MemUnlock(state->inHan);

    state->outOff = state->strm.next_out - state->out;
    MemUnlock(state->outHan);

    MemUnlock(state->previousRowHandle);
}

/* relock the memory needed for further IDAT chunk processing */
void _pascal _export pngImportIDATProcessingLockHandles(pngIDATState* state)
{
    state->in = MemLock(state->inHan);
    state->strm.next_in = state->in + state->inOff;

    state->out = MemLock(state->outHan);
    state->strm.next_out = state->out + state->outOff;

    state->previousRow = MemLock(state->previousRowHandle);
}

/* Processing of IDAT-Chunks */
int _pascal _export pngImportGetNextIDATScanline(pngIDATState* state)
{
    unsigned long have;  /* Amount of data decompressed into the output buffer */
    unsigned char *src;  /* Pointer to the current position in the output buffer */
    int ret;  /* Return value of the zlib inflate function */

    unsigned long rowBytes = state->rowBytes;  /* Total number of bytes per scanline (excluding the filter byte) */

    EC_ERROR_IF(state == NULL, -1);

    /* The init failed (no memory or no zlib stream) */
    if (state->previousRow == NULL)
        return -1;

    /* All rows are done. Do not read data after the last row: it can be */
    /* extra data, and the bitmap has no line for it. */
    if (state->lineNo >= state->ihdr.height)
        return 0;

    do
    {
        /* If there is previously decompressed data remaining in the output buffer, process it first */
        if (state->have > 0)
        {
            src = state->out + state->outBufferPos;  /* Start processing from where we left off in the output buffer */
            have = state->have;  /* Set the remaining decompressed data to be processed */

            /* Loop to process the remaining data in the output buffer */
            while (have > 0)
            {
                /* Calculate how many bytes to copy into the row buffer (excluding the filter byte) */
                unsigned long toCopy = (rowBytes + 1 - state->rowBufferOffset) < have ? (rowBytes + 1 - state->rowBufferOffset) : have;
                memcpy(state->currentRow + state->rowBufferOffset, src, toCopy);  /* Copy data from output buffer to row buffer */
                state->rowBufferOffset += toCopy;  /* Update the row buffer offset */
                src += toCopy;  /* Move source pointer forward */
                have -= toCopy;  /* Decrease the remaining data to be processed */

                /* If we have a full scanline (including the filter byte), process the scanline */
                if (state->rowBufferOffset == rowBytes + 1)
                {
                    /* Unfilter the scanline using the previous row's data */
                    unfilterRow(state->currentRow, state->previousRow, (word)state->bytesPerPixel, (word)rowBytes);

                    /* Move the pixel data in the row buffer to skip the filter byte */
                    memmove(state->currentRow, state->currentRow + 1, rowBytes);

                    /* Save the current scanline (after unfiltering) to use in the next unfilter operation */
                    memcpy(state->previousRow, state->currentRow, rowBytes);

                    /* Reset the row buffer offset for the next scanline */
                    state->rowBufferOffset = 0;

                    /* Store the remaining data in the output buffer for the next call */
                    state->have = have;
                    state->outBufferPos = src - state->out;  /* Update the position in the output buffer */

                    state->lineNo++;  /* Increment the line number (note: NOT zero-based) */

                    return 1;  /* Successfully processed one scanline */
                }
            }

            /* If all remaining decompressed data has been processed, reset the state */
            state->have = 0;
            state->outBufferPos = 0;
        }

        /* If there is still data to read from the file or data left in the zlib stream, continue processing. */
        /* avail_out == 0: the last call filled the output buffer, thus zlib can have more output */
        /* in its window, also when all input is used. */
        while (state->length > 0 || state->strm.avail_in > 0 || state->strm.avail_out == 0)
        {
            /* If there is no more input data in the zlib stream, read more from the file */
            if (state->strm.avail_in == 0 && state->length > 0)
            {
                unsigned long bytesToRead = (state->length < PNG_CHUNK_SIZE_IN) ? state->length : PNG_CHUNK_SIZE_IN;

                /* Read the next chunk of compressed data from the file. */
                /* pngImportCleanupIDATProcessingState calls inflateEnd. */
                if (FileRead(state->file, state->in, bytesToRead, FALSE) != bytesToRead)
                {
                    return -1;  /* Return error code */
                }

                /* Set the input data for the zlib stream */
                state->strm.avail_in = bytesToRead;
                state->strm.next_in = state->in;
                state->length -= bytesToRead;  /* Decrease the remaining length of the compressed data */
            }

            /* Set up the output buffer for decompression */
            state->strm.avail_out = PNG_CHUNK_SIZE_OUT;
            state->strm.next_out = state->out;

            /* Decompress the data from the input buffer into the output buffer */
            ret = inflate(&state->strm, Z_NO_FLUSH);

            /* Z_BUF_ERROR is no error: zlib could not continue without more input. */
            /* avail_out is not 0 then, thus the loop gets more input or stops. */
            if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR)
            {
                return -1;  /* Return error code */
            }

            /* At the end of the zlib stream, ignore all remaining input. inflate */
            /* does not use data after the end, thus without this the loop does not stop. */
            if (ret == Z_STREAM_END)
            {
                state->length = 0;
                state->strm.avail_in = 0;
                state->idatChunkIdx = state->idatNumChunks;
            }

            /* Calculate how much data was decompressed */
            have = PNG_CHUNK_SIZE_OUT - state->strm.avail_out;
            src = state->out;  /* Point to the start of the decompressed data */

            /* Process the decompressed data in the output buffer */
            while (have > 0)
            {
                /* Calculate how many bytes to copy into the row buffer */
                unsigned long toCopy = (rowBytes + 1 - state->rowBufferOffset) < have ? (rowBytes + 1 - state->rowBufferOffset) : have;
                memcpy(state->currentRow + state->rowBufferOffset, src, toCopy);  /* Copy the decompressed data to the row buffer */
                state->rowBufferOffset += toCopy;  /* Update the row buffer offset */
                src += toCopy;  /* Move the source pointer forward */
                have -= toCopy;  /* Decrease the remaining decompressed data to process */

                /* If a full scanline (including the filter byte) has been accumulated, process it */
                if (state->rowBufferOffset == rowBytes + 1)
                {
                    /* Unfilter the scanline */
                    unfilterRow(state->currentRow, state->previousRow, (word)state->bytesPerPixel, (word)rowBytes);

                    /* Move the pixel data to skip the filter byte */
                    memmove(state->currentRow, state->currentRow + 1, rowBytes);

                    /* Save the current scanline for future unfiltering */
                    memcpy(state->previousRow, state->currentRow, rowBytes);

                    /* Reset the row buffer offset for the next scanline */
                    state->rowBufferOffset = 0;

                    /* Store the remaining decompressed data for the next call */
                    state->have = have;
                    state->outBufferPos = src - state->out;  /* Update the position in the output buffer */

                    state->lineNo++;  /* Increment the line number (not zero-based) */

                    return 1;  /* Successfully processed one scanline */
                }
            }
        }
    }
    while(nextIDATChunk(state));

    /* Return 0 when all scanlines are processed, -1 if the data ended too early */
    return (state->lineNo < state->ihdr.height) ? -1 : 0;
}

int nextIDATChunk(pngIDATState* state)
{
    pngIDATChunkEntry* idatChunks;

    if (state->idatChunkIdx + 1 < state->idatNumChunks) /* zero based! */
    {
        state->idatChunkIdx++;
        idatChunks = MemLock(state->idatChunksHan);
        state->length = idatChunks[state->idatChunkIdx].length;
        FilePos(state->file, idatChunks[state->idatChunkIdx].chunkPos, FILE_POS_START);
        MemUnlock(state->idatChunksHan);
        return 1;
    }

    return 0;
}

void _pascal _export pngImportCleanupIDATProcessingState(pngIDATState* state)
{
    EC_ERROR_IF(state == NULL, -1);

    /* After a failed init some handles are NullHandle. inflateEnd is safe */
    /* also when inflateInit2 failed. */
    inflateEnd(&state->strm);
    if (state->inHan != NullHandle) MemFree(state->inHan);
    if (state->outHan != NullHandle) MemFree(state->outHan);
    if (state->currentRowHan != NullHandle) MemFree(state->currentRowHan);
    if (state->idatChunksHan != NullHandle) MemFree(state->idatChunksHan);
    if (state->previousRowHandle != NullHandle) MemFree(state->previousRowHandle);
}

void _pascal _export pngImportHandlePalette(FileHandle file, pngPLTEChunkEntry plteChunk, VMFileHandle vmFile, VMBlockHandle vmBlock, unsigned char colorType, unsigned char bitDepth)
{
    RGBValue* palette = NULL;
    char* rawPalette = NULL;
    MemHandle paletteHan = NullHandle;
    MemHandle bmmem = NullHandle;
    EditableBitmap* bmblock = NULL;
    unsigned int numColors = 0;
    unsigned int paletteSize = 0;
    int i;
    byte gray = 0;
    byte step;
    byte* palPtr;

    /* Check if the color type is grayscale (except for 1-bit mono) */
    if (
         ((colorType == PNG_COLOR_TYPE_GREY) || (colorType == PNG_COLOR_TYPE_GREY_ALPHA)) &&
         (bitDepth > 1)
       )
    {
        /* Calculate the number of "colors" based on bitDepth. The grey step */
        /* is 255 / (numColors - 1), which has no remainder. */
        if (bitDepth == 2) {
            numColors = 4;  /* 2-bit grayscale has 4 colors */
            step = 85;
        } else if (bitDepth == 4) {
            numColors = 16;  /* 4-bit grayscale has 16 colors */
            step = 17;
        } else if ((bitDepth == 8) || (bitDepth == 16)) {
            numColors = 256;  /* 8-bit grayscale has 256 colors, 16-bit too (after reduction later on) */
            step = 1;
        } else {
            return;  /* Unsupported bit depth */
        }

        /* Palette size */
        paletteSize = numColors * sizeof(RGBValue);

        /* Allocate enough space for the palette based on the bitDepth */
        paletteHan = MemAlloc(paletteSize, HF_SWAPABLE, HAF_ZERO_INIT);
        if (paletteHan == NullHandle)
            return;  /* No memory: the bitmap keeps its default palette */
        palette = (RGBValue*) MemLock(paletteHan);

        /* Create the grayscale palette: entry i gets i * 255 / (numColors - 1) */
        for (i = 0; i < numColors; i++)
        {
            palette[i].RGB_red = gray;
            palette[i].RGB_green = gray;
            palette[i].RGB_blue = gray;
            gray += step;
        }

        rawPalette = (char*) palette;
    }
    else if ((plteChunk.chunkPos != 0) && (plteChunk.length != 0))
    {
        /* Make sure the length is divisible by 3 (each color is 3 bytes) */
        if (plteChunk.length % 3 != 0 || (plteChunk.length / 3) > PNG_MAX_PALETTE_ENTRIES)
        {
            return;  /* Invalid palette length */
        }

        /* Create our temp. palette storage */
        paletteHan = MemAlloc(plteChunk.length, HF_SHARABLE | HF_SWAPABLE, HAF_ZERO_INIT);
        if (paletteHan == NullHandle)
            return;  /* No memory: the bitmap keeps its default palette */
        rawPalette = (char*) MemLock(paletteHan);

        /* Read the palette data */
        FilePos(file, plteChunk.chunkPos, FILE_POS_START);
        FileRead(file, rawPalette, plteChunk.length, FALSE);

        paletteSize = plteChunk.length;
    }

    if (paletteHan != NullHandle)
    {
        /* Copy palette data to Bitmap VM File - hacked version */
        /* We leave this version in here as there are other places */
        /* in the source where this is done that way, so a grep */
        /* will reveal the "clean" version below... */
        /* */
        /* bmblock = VMLock(vmFile, vmBlock, &bmmem); */
        /* offset = bmblock[0x28]+256*(bmblock[0x29]);  WHUT?! */
        /* offset += 0x1c; */
        /* memcpy(&(bmblock[offset]), rawPalette, paletteSize); */

        /* Copy palette data to Bitmap VM File - clean version */
        bmblock = (EditableBitmap*) VMLock(vmFile, vmBlock, &bmmem);
        palPtr  =   (byte*) bmblock +
                            sizeof(bmblock->EB_header) +
                            bmblock->EB_bm.CB_palette +
                            sizeof(word); /* Number of entries entry */;

        /* Now copy over the new palette */
        memcpy(palPtr, rawPalette, paletteSize);

        VMDirty(bmmem);
        VMUnlock(bmmem);

        /* Free Palette mem, no unlock needed */
        MemFree(paletteHan);
    }
}

/* determine which GEOS bitmap format to create */
BMFormat _pascal _export pngImportWhatOutputFormat(unsigned char colorType, unsigned char bitDepth, pngAlphaTransformData* pngAlphaTransform)
{
    BMFormat output = 0;
    pngAlphaTransformData defaults = {0};

    if (pngAlphaTransform == (void*) 0)
    {
        defaults.method = PNG_AT_BLEND;
        defaults.blendColor.RGB_red = 255;
        defaults.blendColor.RGB_green = 255;
        defaults.blendColor.RGB_blue = 255;
        pngAlphaTransform = &defaults;
    }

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
                    if (pngAlphaTransform->method == PNG_AT_TRESHOLD) {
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
                    if (pngAlphaTransform->method == PNG_AT_TRESHOLD) {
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
    VMBlockHandle vmBlock = NullHandle;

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
    unsigned char colorType = state->ihdr.colorType;
    unsigned char bitDepth = state->ihdr.bitDepth;
    RGBValue blendColor;

    EC_ERROR_IF(state == NULL, -1);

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
            /* remove alpha channel by converting to mask */
            pngAlphaChannelToMask(state->currentRow, state->ihdr.width, colorType, pngAlphaTransform->alphaThreshold);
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

    HugeArrayLock(
        vmFile,
        vmBlock,
        (dword) lineNo,
        &scanlinePtr,
        &size
    );

    memcpy(scanlinePtr, rowData, size);

    HugeArrayDirty(scanlinePtr);
    HugeArrayUnlock(scanlinePtr);
}


/**
 * Helpers and processing of image data itself
 ********************************************************************
 */

/* Calculate the number of bits per pixel based on bitDepth and colorType */
unsigned long _pascal _export pngCalcBytesPerRow(unsigned long width, unsigned char colorType, unsigned char bitDepth)
{
    unsigned long bitsPerPixel;
    unsigned long rowBytes;

    switch (colorType)
    {
        case PNG_COLOR_TYPE_GREY: /* Grayscale */
            bitsPerPixel = bitDepth;
            break;
        case PNG_COLOR_TYPE_RGB: /* Truecolor (RGB) */
            bitsPerPixel = 3 * bitDepth;
            break;
        case PNG_COLOR_TYPE_PALETTE: /* Indexed color */
            bitsPerPixel = bitDepth;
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
    unsigned long allocSize = 0;

    if ((colorType == PNG_COLOR_TYPE_GREY) && (bitDepth == 2))
    {
        allocSize = pngCalcBytesPerRow(width, colorType, 4) + 1;
    }
    else if (
        ((colorType == PNG_COLOR_TYPE_PALETTE) && (bitDepth == 1)) ||
        ((colorType == PNG_COLOR_TYPE_PALETTE) && (bitDepth == 2))
    )
    {
        allocSize = pngCalcBytesPerRow(width, colorType, 4) + 1;
    }
    else
    {
        allocSize = pngCalcBytesPerRow(width, colorType, bitDepth) + 1;
    }

    return allocSize;
}

/* reduce 16 bit values to 8 bit, GEOS doesn't know about 16 bit ;-) */
void _pascal _export pngConvert16BitLineTo8Bit(unsigned char *line, unsigned long width, unsigned char colorType, unsigned char bitDepth)
{
    unsigned char *src = line;
    unsigned char *dst = line;
    word samples;
    Boolean scale257;
    unsigned char hi;

    EC_ERROR_IF(line == NULL, -1);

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
    if (scale257)
    {
        /* For v = hi * 256 + lo: v / 257 = hi - (lo < hi) */
        while (samples--)
        {
            hi = *src++;
            *dst++ = hi - (*src++ < hi);
        }
    }
    else
    {
        while (samples--)
        {
            *dst++ = *src;
            src += 2;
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

    EC_ERROR_IF(data == NULL, -1);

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
    MemHandle       tmpHan;
    unsigned char  *tmp;
    word            n = (word)width;  /* the row is in one segment, thus width fits in 16 bits */
    word            maskBytes;
    word            outBytes;
    unsigned char  *mask;
    unsigned char  *dstPix;
    unsigned char  *src = data;
    unsigned char   bit = 0x80;

    EC_ERROR_IF(data == NULL, -1);

    /* Only RGBA and GREY+ALPHA have alpha to convert. */
    if (!((colorType == PNG_COLOR_TYPE_RGBA) ||
          (colorType == PNG_COLOR_TYPE_GREY_ALPHA)))
    {
        return;
    }

    maskBytes = (n >> 3) + ((n & 7) != 0);
    outBytes  = (colorType == PNG_COLOR_TYPE_RGBA)
                ? (maskBytes + 3 * n)     /* RGB */
                : (maskBytes + n);        /* GRAY */

    /* Temp row for [mask][payload]. HAF_ZERO_INIT clears the mask, also */
    /* the unused bits at the end of the last mask byte. */
    tmpHan = MemAlloc(outBytes, HF_SWAPABLE, HAF_ZERO_INIT);
    if (tmpHan == NullHandle) { return; }

    tmp = (unsigned char*) MemLock(tmpHan);
    if (tmp == NULL)
    {
        MemFree(tmpHan);
        return;
    }

    mask   = tmp;
    dstPix = tmp + maskBytes;

    if (colorType == PNG_COLOR_TYPE_RGBA)
    {
        /* R G B A -> mask bit (opaque=1) and R G B */
        while (n--)
        {
            if (src[3] >= alphaThreshold) { *mask |= bit; }

            dstPix[0] = src[0];
            dstPix[1] = src[1];
            dstPix[2] = src[2];

            src    += 4;
            dstPix += 3;

            bit >>= 1;
            if (bit == 0) { bit = 0x80; mask++; }
        }
    }
    else /* PNG_COLOR_TYPE_GREY_ALPHA */
    {
        /* Gray, Alpha -> mask bit (opaque=1) and Gray; palette already handled */
        while (n--)
        {
            if (src[1] >= alphaThreshold) { *mask |= bit; }

            *dstPix++ = src[0];
            src += 2;

            bit >>= 1;
            if (bit == 0) { bit = 0x80; mask++; }
        }
    }

    /* Copy result back to caller's buffer */
    memcpy(data, tmp, outBytes);

    MemFree(tmpHan);
}

/* Function to convert 1-bit packed values to 4-bit padded values */
void _pascal _export pngPad1BitTo4Bit(unsigned char *input, unsigned int width, unsigned char colorType, unsigned char bitDepth)
{
    /* Output bytes: 2 pixels per byte. This form does not overflow for width 0xFFFF. */
    word j = (width >> 1) + (width & 1);
    unsigned char in;

    EC_ERROR_IF(input == NULL, -1);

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

    EC_ERROR_IF(input == NULL, -1);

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
/* data[0] is the filter type, the row bytes follow. rowBytes is at most */
/* PNG_MAX_SCANLINE_SIZE (checked at init), thus 16-bit counters are enough. */
/* rowBytes >= bytesPerPixel, because the width is at least 1. */
static void _pascal unfilterRow(unsigned char *data, unsigned char *previousRow, word bytesPerPixel, word rowBytes)
{
    unsigned char *cur = data + 1;      /* byte to unfilter */
    unsigned char *left = data + 1;     /* byte one pixel to the left of cur */
    unsigned char *up = previousRow;    /* byte above cur */
    unsigned char *upLeft = previousRow; /* byte above left */
    word n = rowBytes - bytesPerPixel;  /* bytes that have a left neighbor */

    /* Apply the filter */
    switch (data[0])
    {
        case PNG_FILTER_SUB:
            /* The first pixel has no left neighbor: it stays */
            cur += bytesPerPixel;
            while (n--)
            {
                *cur++ += *left++;
            }
            break;

        case PNG_FILTER_UP:
            n = rowBytes;
            while (n--)
            {
                *cur++ += *up++;
            }
            break;

        case PNG_FILTER_AVERAGE:
            /* First pixel: left is 0, thus the average is up / 2 */
            for (n = bytesPerPixel; n != 0; n--)
            {
                *cur++ += *up++ >> 1;
            }

            /* The sum is not negative: an unsigned shift divides by 2 */
            n = rowBytes - bytesPerPixel;
            while (n--)
            {
                *cur++ += (byte)(((word)*left++ + *up++) >> 1);
            }
            break;

        case PNG_FILTER_PAETH:
            /* First pixel: left and upLeft are 0, thus Paeth gives up */
            for (n = bytesPerPixel; n != 0; n--)
            {
                *cur++ += *up++;
            }

            n = rowBytes - bytesPerPixel;
            while (n--)
            {
                *cur++ += paethPredictor(*left++, *up++, *upLeft++);
            }
            break;

        default:
            /* PNG_FILTER_NONE: data is already in place. Invalid filter type: */
            /* the data stays as it is, as before. */
            break;
    }
}
