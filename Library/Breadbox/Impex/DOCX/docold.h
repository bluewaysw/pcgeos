/*
 * Copyright 2026 JMGeithain
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/* DOC import (Word 97 to 2003) for GeoWrite (FreeGEOS) - reader for the old Word
 * format. Portable C, no GEOS dependencies.
 *
 * Overview:
 * - docold.c reads genuine .doc files and reports what it finds through the same
 *   callbacks as the DOCX scanner (docxscan.h: DocxHostParaBegin,
 *   DocxHostTextRun, DocxHostParaEnd, DocxHostImage), so the host hardly sees a
 *   difference.
 * - Unlike DOCX, a .doc file is not read from front to back; the reader jumps
 *   around in it. That is why it needs DocHostRead() instead of
 *   DocxHostReadByte().
 * - Sequence in the host:
 *     1. DocOldOpen(0)           check the file, read the tables
 *     2. DocOldScan(1)           pre-scan: report images only
 *     3. DocOldImageRead(...)    get image data (ids "#0", "#1" ...)
 *     4. DocOldScan(0)           main pass: text and images
 *     5. DocOldClose()           free the memory (also after an error) */
#ifndef DOCOLD_H
#define DOCOLD_H

/* Result of DocOldOpen */
#define DOCOLD_OK        0
#define DOCOLD_NOTWORD   1    /* not a Word document, or damaged */
#define DOCOLD_TOOOLD    2    /* Word 6, Word 95 or older */
#define DOCOLD_CRYPT     3    /* password protected */
#define DOCOLD_NOMEM     4
#define DOCOLD_TOOBIG    5    /* too large or too fragmented */

/* Type of an image (DocOldImageKind) */
#define DOCOLD_PIC_NONE  0
#define DOCOLD_PIC_PNG   1
#define DOCOLD_PIC_JPEG  2

/* --- provided by the host --- */
/* Read n bytes from file position pos; returns the number of bytes read, which is
 * less than n at the end of the file. */
int DocHostRead(unsigned long pos, void *buf, int n);
/* Allocate or free a memory block (there is at most one, about 21 KBytes). 0 =
 * out of memory. */
void *DocHostAlloc(unsigned size);
void DocHostFree(void);

/* --- provided by docold.c --- */
/* probeOnly = 1: only find out whether it is a readable Word document (for format
 * detection), without styles and lists. */
int DocOldOpen(int probeOnly);
void DocOldScan(int imagesOnly);
int DocOldImageKind(int index);
/* n bytes from position offset of image file index; 0 = end */
int DocOldImageRead(int index, unsigned long offset, void *buf, int n);
void DocOldClose(void);

#endif
