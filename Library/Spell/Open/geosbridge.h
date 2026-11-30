/*
 * SPDX-License-Identifier: Apache-2.0
 * geosbridge.h - OpenSpellGEOS file adapter for the OpenLex formats.
 *
 * OpenGeoFile must remain locked while a core call is running: the callback
 * stores its address. Rebind lex.userP after every MemLock of a movable block.
 * The stored read callback lives in the fixed OpenReadCode resource.
 * File names are DOS 8.3 basenames below SP_USER_DATA/DICTS, never paths.
 *
 * A successful open binds one physical handle to one logical reader.
 * packedH is zero for plain OLX. For OLZ2 it owns a separate movable
 * decoder with its own physical-read callback. Handles may outlive the
 * thread that opened the file. Close the adapter after its last reader
 * call and before freeing the surrounding context.
 *
 * OpenGeoOpen accepts an unused adapter and leaves its handles clear on
 * failure. Callers that lock the adapter again must set lex.userP to its
 * current address before starting a lookup.
 */
#ifndef OPEN_GEOSBRIDGE_H
#define OPEN_GEOSBRIDGE_H
#include <geos.h>
#include <file.h>
#include <heap.h>
#include <geode.h>
#include "openlex.h"

typedef struct {
    FileHandle fileH;
    MemHandle packedH;
    OLContext lex;
} OpenGeoFile;

/* Keep standalone hyphenation/file contexts within the same block budget. */
typedef char OpenGeoFileSizeCheck[(sizeof(OpenGeoFile) <= 8192) ? 1 : -1];

/* Open a selected DCT/THS/HYP, validating the header before returning 1. */
int _pascal OpenGeoOpen(OpenGeoFile *fileP, unsigned char kind,
                       const char *filenameP);
/* Close an initialized adapter, including after an unsuccessful open. */
void _pascal OpenGeoClose(OpenGeoFile *fileP);
/* Copy the selected dictionary basename and substitute a three-byte suffix. */
int _pascal OpenGeoName(char *nameP, const char *extensionP);
/* Return bounded string length; capacity means there was no terminator. */
word _pascal OpenGeoLength(const unsigned char *textP, word capacity);
/* Fold GEOS SBCS bytes using exactly the same table as the host builder. */
void _pascal OpenGeoFold(unsigned char *textP, word length);
#ifdef __GEOS__
/* Lock optional scratch or recreate a discarded block with empty contents. */
void * OL_CALL OpenGeoRecallScratch(MemHandle scratchH, word size);
#endif
#endif
