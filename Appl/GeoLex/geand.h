/*
 * geand.h - GeoLex decoder for CompLex .AND dictionary files.
 *
 * GEOS port of the native/and.c reader.  See GeoLex/native/PORTING.md
 * for the complete .AND format specification.
 *
 * Differences to the native version:
 *   - No malloc: uses GEOS MemAlloc/MemFree memory blocks (handles).
 *   - No stdio:  uses FileOpen/FileRead/FilePos on the open .AND file.
 *   - No full-file load: the headword list is decoded on demand,
 *     record by record (records are independent).
 *   - Output text uses the GEOS character set (umlauts at 0x80-0xa7),
 *     converted from CP850, not UTF-8.
 *
 * AUTHOR: Codex/MeyerK
 */

#ifndef GEAND_H
#define GEAND_H

#include <geos.h>

/* Maximum number of wordlist record blocks (matches native MAXBLOCKS). */
#define GL_MAXBLOCKS    512

/* Maximum number of model decode nodes (books use ~21, keep headroom). */
#define GL_MAX_NODES    40

/* Longest headword we decode (stored words are short compounds). */
#define GL_MAXWORD      96

/*
 * GLBook: state of one open .AND file.
 *
 * All file offsets are absolute byte offsets into the file.  All
 * multi-byte tables that are needed on every lookup live in their own
 * small memory blocks (token table, index, phrase tables).  Article
 * pages and wordlist records are read on demand into shared buffers.
 */
typedef struct {
    FileHandle  fh;             /* open file, 0 = closed */
    dword       wc;             /* headword/article count */

    /* Wordlist layer */
    word        nrec;           /* number of record blocks */
    word        recsize;        /* record size (always 1024) */
    word        c1len;          /* C1 phrase table byte count */
    word        c2len;          /* C2 seed word byte count */
    dword       recbase;        /* file offset of first record block */
    MemHandle   c1H;            /* C1 phrase table (c1len bytes) */
    MemHandle   c2H;            /* C2 seed words (c2len bytes) */
    MemHandle   metaH;          /* GLMeta: limits, cum, b7, offsets */

    /* Article layer */
    dword       artData;        /* file offset of first data page */
    dword       artIdx;         /* file offset of index section */
    dword       artIC;          /* number of data pages */
    word        artTokn;        /* token table entry count */
    dword       artDiv;         /* articles per index master page */
    MemHandle   tokH;           /* token offsets (2*tokn) + token data */
    MemHandle   idxH;           /* index master pages */
    MemHandle   pageH;          /* 2048-byte data page buffer */
    MemHandle   recH;           /* record buffer (recsize bytes) */

    /* Model decode nodes (built at open; small and always needed) */
    word        modelcnt;
    dword       nstart[GL_MAX_NODES];
    dword       nend[GL_MAX_NODES];
    dword       nval[GL_MAX_NODES];
} GLBook;

/*
 * Maximum number of books GeoLex can handle at once.
 */
#define GL_MAX_BOOKS    8

/*
 * One discovered book file: its filename (base name, no path) and
 * the short title read from the book-info block.
 */
typedef struct {
    char    name[13];               /* base name, e.g. "MEYERS" */
    char    title[40];              /* short title from book-info */
} GLBookInfo;

/*
 * Scan userdata\LEX for *.AND files and fill the info array with
 * their base names and short titles (read from each file's book-info
 * block).  Returns the number of books found (0..GL_MAX_BOOKS).
 */
word _pascal GLScanBooks(GLBookInfo *infos);

/*
 * Open one of the five known books by base name (e.g. "MEYERS").
 * The books live in the userdata area in the subfolder LEX
 * (userdata\LEX\<name>.AND).
 * Returns TRUE on success, FALSE if the file is missing or malformed.
 * On failure *book is left zeroed and safe to pass to GLBookClose.
 */
Boolean _pascal GLBookOpen(GLBook *book, const char *name);

/* Close the book and free all blocks.  Safe on a zeroed struct. */
void _pascal GLBookClose(GLBook *book);

/*
 * Decode headword idx (0-based) into buf in display form (first letter
 * capitalized, GEOS charset).  Returns the string length, 0 on error.
 */
word _pascal GLWordAt(const GLBook *book, dword idx, char *buf, word cap);

/*
 * Binary search: first headword (lowercase display form) >= prefix.
 * Returns the 0-based index, or wc if no word is >= prefix.
 */
dword _pascal GLFindPrefix(const GLBook *book, const char *prefix);

/*
 * Decode article idx (0-based) into buf as GEOS text with inline
 * format markers retained for styled rendering (see geand.c).
 * Returns text length in bytes, 0 on error.
 */
word _pascal GLGetArticle(const GLBook *book, dword idx, char *buf, word cap);

#endif /* GEAND_H */
