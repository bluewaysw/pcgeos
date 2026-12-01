/*
 * SPDX-License-Identifier: Apache-2.0
 * OLZ2 disk storage for ordinary OLX1 lexical files and OLX2 dictionaries.
 *
 * The caller owns the context and serializes access. In PC/GEOS, place
 * olzRead and the raw read callback in fixed code because both are called
 * through ordinary far function pointers. After locking movable data,
 * bind the outer reader's user pointer to this context and update userP
 * here if the raw callback's data also moved.
 */
/*
 * The disk image begins with a 16-byte wrapper, a copy of the 64-byte
 * logical header, and a directory of little-endian 32-bit physical offsets.
 * The last directory entry marks the end of the packed section. An OLX2
 * spelling file may append a quick index beyond it. Each of the three
 * logical regions (index, leaves and blob) starts its own sequence of 1 KB
 * pages. A short final page therefore belongs to just one region.
 *
 * Clients pass physical offsets to OLZRead and logical offsets to olzRead.
 * The OpenLex reader can use the latter for spelling, thesaurus and
 * hyphenation without knowing which pages the writer stored verbatim. The
 * GEOS bridge in this build registers fixed callback entry points; they can
 * call the movable packed decoder through ordinary linked calls.
 */
#ifndef OLZ2_H
#define OLZ2_H

#ifndef OLZ_CALL
#ifdef __WATCOMC__
#define OLZ_CALL _pascal
#else
#define OLZ_CALL
#endif
#endif

#define OLZ_VERSION_LEGACY 1
#define OLZ_VERSION_COMPACT 2
#define OLZ_FLAG_QUICK 1
#define OLZ_PAGE_SHIFT 10
#define OLZ_PAGE_BYTES 1024
#define OLZ_HEADER_BYTES 64
#define OLZ_INDEX_PAGES 16
#define OLZ_DATA_PAGES 32
#define OLZ_DIRECTORY_BYTES(pages) (4 * ((pages) + 1))

/* Both callbacks return one only after reading the entire requested range. */
typedef int (OLZ_CALL *OLZRead)(void *userP, unsigned long offset,
                             unsigned short count, unsigned char *bufferP);

/*
 * One context serves one open file. The two offset windows hold 17 and 33
 * directory entries respectively, including the boundary after the last
 * cached page. input holds compressed bytes while page holds one decoded
 * page. Both arrays are reused across lookups. The compile-time size limit
 * applies to the whole context.
 */
typedef struct {
    OLZRead read;
    void *userP;
    unsigned long fileSize;  /* Physical end of the packed section. */
    unsigned long virtualSize;
    unsigned long dataOffset;
    unsigned long blobOffset;
    unsigned long dataPage;
    unsigned long blobPage;
    unsigned long pageCount;
    unsigned long cachedPage;
    unsigned long directoryBase[2];
    unsigned char version;    /* Zero until the wrapper validates. */
    unsigned char header[OLZ_HEADER_BYTES];
    unsigned char indexDirectory[OLZ_DIRECTORY_BYTES(OLZ_INDEX_PAGES)];
    unsigned char dataDirectory[OLZ_DIRECTORY_BYTES(OLZ_DATA_PAGES)];
    unsigned char input[OLZ_PAGE_BYTES];
    unsigned char page[OLZ_PAGE_BYTES];
} OLZContext;

typedef char OLZContextSizeCheck[(sizeof(OLZContext) <= 2432) ? 1 : -1];

/* Read and validate the wrapper and its directory endpoints. size is the
 * actual physical file size. Every page extent is checked before use. */
int OLZ_CALL olzOpen(OLZContext *contextP, OLZRead read, void *userP,
                     unsigned long size);

/* Expose the original dictionary byte stream. userP points to OLZContext.
 * bufferP must not alias the context. A failed read may have copied part
 * of the requested range, which the caller must discard. */
int OLZ_CALL olzRead(void *userP, unsigned long offset,
                     unsigned short count, unsigned char *bufferP);

#endif
