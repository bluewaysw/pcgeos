/* Host-only registry adapter. Author: Codex/MeyerK. */
#ifndef PDF_LOCAL_MOCK_H
#define PDF_LOCAL_MOCK_H
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#define _pascal
typedef uint16_t word;
typedef uint32_t dword;
typedef unsigned char byte;
typedef word MemHandle;
typedef word Boolean;
#include <fontID.h>
#define FALSE 0
#define TRUE 1
#define TS_BOLD 0x20
#define TS_ITALIC 0x10
#define FEF_STRING 8
#define FEF_OUTLINES 1
#define FEF_DOWNCASE 4
#define HF_DYNAMIC 16
#define HAF_ZERO_INIT 128
#define HAF_LOCK 64
#define FID_NAME_LEN 20
#define fontSymbolic 4
#define fontType1 1
#define fontTrueType 2
#define MakeWWFixed(n) ((int32_t)(n) << 16)
typedef struct { FontID FES_ID; char FES_name[20]; } FontEnumStruct;
typedef struct { char *s; long length; } GooString;
typedef struct {
    GooString name;
    long flags;
    word type;
    byte charMap[256], symChars[32];
    FontID localFontID;
    word localFontStyle;
    int32_t fontWidthFactor;
} GfxFont;
FontID GrCheckFontAvailName(word flags, word family, const char *nameP);
word GrEnumFonts(FontEnumStruct *bufferP, word count, word flags, word family);
MemHandle MemAlloc(word size, word heap, word flags);
void *MemDeref(MemHandle h);
void MemFree(MemHandle h);
char *GStrGetCString(GooString *s);
long GStrGetLength(GooString *s);
#endif
