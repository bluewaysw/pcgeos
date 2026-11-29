/*
 * SPDX-License-Identifier: Apache-2.0
 * geosbridge.inc - OpenSpellGEOS file services for the OpenLex reader.
 *
 * This module has no mutable global state. Each caller owns its reader and
 * file handle. All reads are positional, bounded, checked for short reads,
 * and restricted to the opened file. Paths come only from USERDATA/DICTS.
 *
 * There are two offset spaces. The OLX reader addresses the logical
 * dictionary stream. For OLZ2 the decoder maps that stream to byte ranges
 * in the physical file. Plain OLX files use the same offset for both.
 * Stored callbacks live in fixed code because GEOS can move a code resource
 * between calls. Movable data is addressed through handles between locks.
 */
#include "geosbridge.h"
#include "olz2.h"
#include <initfile.h>
#include <geode.h>

#pragma code_seg("CODE")

/* Return capacity rather than reading past an unterminated input buffer. */
/*
 * capacity counts readable bytes from textP. Callers needing a terminated
 * string must test length < capacity before copying or advancing a cursor.
 */
word _pascal OpenGeoLength(const unsigned char *textP, word capacity)
{
    word length;
    for (length = 0; length < capacity && textP[length]; ++length) {
    }
    return length;
}

/* Keep dictionary generation and all three linguistic consumers in sync. */
/*
 * Fold exactly length bytes in place. The operation preserves byte offsets
 * and any trailing NUL outside the supplied span.
 */
void _pascal OpenGeoFold(unsigned char *textP, word length)
{
    word index;
    for (index = 0; index < length; ++index) {
        textP[index] = olLower(textP[index]);
    }
}

#ifdef __GEOS__
/*
 * The caller owns a discardable memory handle and knows its allocation
 * size. First try to lock its current contents. Only a discarded block can
 * be recreated as zero-filled scratch. A non-null result transfers one lock
 * to the caller. On failure the handle stays with its existing owner.
 */
void * OL_CALL OpenGeoRecallScratch(MemHandle scratchH, word size)
{
    void *scratchP = MemLock(scratchH);
    if (!scratchP && (MemGetInfo(scratchH, MGIT_FLAGS_AND_LOCK_COUNT) & HF_DISCARDED) &&
        MemReAlloc(scratchH, size, HAF_ZERO_INIT)) {
        scratchP = MemLock(scratchH);
    }
    return scratchP;
}
#endif

/* Reject separators, drive prefixes, wildcards, and non-8.3 names. */
/*
 * Accept one to eight ASCII letters, digits or underscores, one dot, and
 * three extension characters from the same set. The terminating NUL must
 * fit within the 13-byte field. This lets DICTS remain the sole directory
 * component when the name is passed to FileOpen.
 */
int _pascal OpenGeoValidName(const char *nameP)
{
    word index;
    word dot;
    unsigned char letter;
    dot = 0;
    for (index = 0; index < 13 && nameP[index]; ++index) {
        letter = (unsigned char)nameP[index];
        if (letter == '.') {
            if (!index || index > 8 || dot) {
                return 0;
            }
            dot = index;
        } else if (!((letter >= 'A' && letter <= 'Z') ||
                     (letter >= 'a' && letter <= 'z') ||
                     (letter >= '0' && letter <= '9') || letter == '_')) {
            return 0;
        }
    }
    return index < 13 && dot && index == dot + 4;
}

/* Read the existing Preferences key, preserving selection for all services. */
/*
 * nameP is a 13-byte output and extensionP supplies three literal bytes.
 * If reading [text]dictionary fails, use EN_US.DCT. Validate the selected
 * basename before replacing its extension. Return 1 on success or -1 on
 * invalid input from Preferences.
 */
int _pascal OpenGeoName(char *nameP, const char *extensionP)
{
    word size;
    word index;
    static const char defaultName[] = "EN_US.DCT";
    if (InitFileReadStringBuffer("text", "dictionary", nameP, 13, &size)) {
        for (index = 0; index < sizeof(defaultName); ++index) {
            nameP[index] = defaultName[index];
        }
    }
    nameP[12] = 0;
    if (!OpenGeoValidName(nameP)) {
        return -1;
    }
    for (index = 0; nameP[index] != '.'; ++index) {
    }
    nameP[++index] = extensionP[0];
    nameP[++index] = extensionP[1];
    nameP[++index] = extensionP[2];
    return 1;
}

#pragma code_seg("OpenPackedCode")

/*
 * Read a logical byte range through the packed-file decoder. The caller
 * keeps fileP at its current address. Obtain a fresh decoder pointer, bind
 * its physical-file cookie for this lock, then balance the lock on return.
 * Zero reports a lock, decode or read failure.
 */
int OL_CALL OpenGeoReadPacked(OpenGeoFile *fileP, unsigned long offset,
                              unsigned short count, unsigned char *bufferP)
{
    OLZContext *packedP;
    int result;

    packedP = (OLZContext *)MemLock(fileP->packedH);
    if (!packedP) {
        return 0;
    }
    /* The surrounding OpenGeoFile may have moved since the previous call. */
    packedP->userP = fileP;
    result = olzRead(packedP, offset, count, bufferP);
    MemUnlock(fileP->packedH);
    return result;
}

/* Saved callback addresses require fixed code. The decoder and
 * cache locking code are called directly and can be swapped out. */
#pragma code_seg("OpenReadCode")

/* A correction holds the decoder handle while the caller owns its context.
 * This fixed callback can then reuse it for all of the word's page reads. */
/*
 * userP is the OLZContext already locked by ICGEOSpl for the current
 * correction. Forward logical offsets to the decoder and propagate its
 * success flag. This callback neither acquires nor releases the lock.
 */
int OL_CALL OpenGeoReadLocked(void *userP, unsigned long offset,
                              unsigned short count, unsigned char *bufferP)
{
    return olzRead((OLZContext *)userP, offset, count, bufferP);
}

/* Supply an exact bounded read; the portable decoder validates offsets. */
/*
 * offset is relative to byte zero of the opened physical file. A failed
 * seek or short read returns zero. Callers may use bufferP only on success,
 * since a short FileRead can already have copied part of the request.
 */
int OL_CALL OpenGeoReadPhysical(void *userP, unsigned long offset,
                                unsigned short count, unsigned char *bufferP)
{
    OpenGeoFile *fileP;
    fileP = (OpenGeoFile *)userP;
    if (FilePos(fileP->fileH, offset, FILE_POS_START) != offset) {
        return 0;
    }
    return FileRead(fileP->fileH, bufferP, count, FALSE) == count;
}

/*
 * The portable reader supplies a logical offset. On a plain file it is the
 * physical byte offset. On an OLZ2 file the decoder translates the range
 * into page reads. userP is the locked OpenGeoFile for this call.
 */
int OL_CALL OpenGeoRead(void *userP, unsigned long offset,
                        unsigned short count, unsigned char *bufferP)
{
    OpenGeoFile *fileP;
    fileP = (OpenGeoFile *)userP;
    return fileP->packedH ? OpenGeoReadPacked(fileP, offset, count, bufferP) :
                            OpenGeoReadPhysical(fileP, offset, count, bufferP);
}

#pragma code_seg("CODE")

/* A packed file adds one small swappable cache. Plain files use the
 * original path and keep their physical length as the logical length. */
/*
 * Starting from an open physical file, examine its four magic bytes.
 * On success lengthP receives the physical length for plain input or the
 * validated virtual length for OLZ2. A failed decoder initialization may
 * leave an allocated handle in packedH for OpenGeoClose to release.
 */
int _pascal OpenGeoStorage(OpenGeoFile *fileP, unsigned long *lengthP)
{
    unsigned char magic[4];
    OLZContext *packedP;
    int result;

    *lengthP = FileSize(fileP->fileH);
    if (!OpenGeoReadPhysical(fileP, 0, sizeof(magic), magic)) {
        return 0;
    }
    if (magic[0] != 'O' || magic[1] != 'L' || magic[2] != 'Z' || magic[3] != '2') {
        return 1;
    }
    fileP->packedH = MemAllocSetOwner(GeodeGetCodeProcessHandle(),
                                      sizeof(OLZContext), HF_SWAPABLE | HF_SHARABLE,
                                      HAF_ZERO_INIT);
    if (!fileP->packedH) {
        return 0;
    }
    packedP = (OLZContext *)MemLock(fileP->packedH);
    if (!packedP) {
        return 0;
    }
    result = olzOpen(packedP, OpenGeoReadPhysical, fileP, *lengthP);
    if (result == 1) {
        *lengthP = packedP->virtualSize;
    }
    MemUnlock(fileP->packedH);
    return result;
}

/* Open in the caller-selected dictionary directory. */
/*
 * Supply an unused OpenGeoFile. Kinds 1, 2 and 3 request spelling, thesaurus
 * and hyphenation. A null filename selects the matching Preferences name.
 * Open read-only, transfer the file handle to the library geode, and verify
 * that the inner header's kind and size match the request and available
 * logical bytes. Return 1 with the handles owned by fileP, or -1 after
 * unwinding any partial open.
 */
int _pascal OpenGeoOpenHere(OpenGeoFile *fileP, unsigned char kind,
                       const char *filenameP)
{
    char name[13];
    const char *extensionP;
    word index;
    unsigned long logicalSize;
    fileP->fileH = 0;
    fileP->packedH = 0;
    extensionP = kind == 1 ? "DCT" : (kind == 2 ? "THS" : "HYP");
    if (kind < 1 || kind > 3) {
        return -1;
    }
    if (filenameP == (void *)0) {
        if (OpenGeoName(name, extensionP) != 1) {
            return -1;
        }
    } else {
        if (!OpenGeoValidName(filenameP)) {
            return -1;
        }
        for (index = 0; index < 13; ++index) {
            name[index] = filenameP[index];
            if (!name[index]) {
                break;
            }
        }
    }
    fileP->fileH = FileOpen(name, FILE_ACCESS_R | FILE_DENY_W);
    if (!fileP->fileH) {
        return -1;
    }
    /* Library ownership outlives a client process and its temporary thread. */
    HandleModifyOwner(fileP->fileH, GeodeGetCodeProcessHandle());
    if (!OpenGeoStorage(fileP, &logicalSize) ||
        olOpen(&fileP->lex, OpenGeoRead, fileP, kind) != 1 ||
        fileP->lex.fileSize != logicalSize) {
        OpenGeoClose(fileP);
        return -1;
    }
    return 1;
}

/* Standalone thesaurus and hyphenation callers select their own directory. */
/*
 * Push the thread's current directory, select SP_USER_DATA/DICTS, and
 * restore the original directory on every path. fileP must be unused on
 * entry. A successful caller releases its handles with OpenGeoClose.
 */
int _pascal OpenGeoOpen(OpenGeoFile *fileP, unsigned char kind,
                       const char *filenameP)
{
    int result = -1;
    fileP->fileH = 0;
    fileP->packedH = 0;
    FilePushDir();
    if (FileSetCurrentPath(SP_USER_DATA, "DICTS")) {
        result = OpenGeoOpenHere(fileP, kind, filenameP);
    }
    FilePopDir();
    return result;
}

/* Closing zero is deliberately harmless on failed initialization paths. */
/*
 * Release the packed decoder and physical file of an idle adapter. Clear
 * both handles so cleanup after a partial open and repeated teardown are
 * safe. The enclosing OpenGeoFile allocation remains the caller's.
 */
void _pascal OpenGeoClose(OpenGeoFile *fileP)
{
    if (fileP->packedH) {
        MemFree(fileP->packedH);
        fileP->packedH = 0;
    }
    if (fileP->fileH) {
        FileClose(fileP->fileH, FALSE);
        fileP->fileH = 0;
    }
}
