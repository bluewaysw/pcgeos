/* Host-only GEOS file/heap adapter. Author: Codex/MeyerK. */
#ifndef PDF_FONT_MOCK_H
#define PDF_FONT_MOCK_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdint.h>
typedef uint16_t word;
typedef uint16_t MemHandle;
typedef unsigned char byte;
typedef byte ByteEnum;
#include <fontID.h>
#define HF_DYNAMIC 16
#define HAF_ZERO_INIT 128
#define HAF_LOCK 64
#define FILE_POS_START 0
#define FILE_ACCESS_R 0
#define FILE_DENY_W 32
#define SP_FONT 1
#define TS_BOLD 0x20
#define TS_ITALIC 0x10
MemHandle MemAlloc(word size, word heap, word flags);
void *MemDeref(MemHandle h);
void *MemLock(MemHandle h);
void MemUnlock(MemHandle h);
void MemFree(MemHandle h);
void FilePushDir(void);
word FileSetCurrentPath(word disk, const char *pathP);
void FilePopDir(void);
word FileOpen(const char *nameP, word flags);
word FileRead(word h, void *dataP, word count, word flags);
uint32_t FilePos(word h, uint32_t pos, word mode);
uint32_t FileSize(word h);
void FileClose(word h, word flags);
#endif
