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

/* DOC-Import (Word 97 bis 2003) fuer GeoWrite (FreeGEOS) - Leser
 * fuer das alte Word-Format. Portables C, keine GEOS-Abhaengigkeiten.
 *
 * Leseanleitung:
 * - docold.c liest echte .doc-Dateien und meldet, was es findet,
 *   ueber dieselben Rueckrufe wie der DOCX-Scanner (docxscan.h:
 *   DocxHostParaBegin, DocxHostTextRun, DocxHostParaEnd,
 *   DocxHostImage). Der Host merkt deshalb kaum einen Unterschied.
 * - Anders als DOCX wird eine .doc-Datei nicht von vorn nach hinten
 *   gelesen; der Leser springt darin herum. Dafuer braucht er
 *   DocHostRead() statt DocxHostReadByte().
 * - Ablauf im Host:
 *     1. DocOldOpen(0)           Datei pruefen, Tabellen einlesen
 *     2. DocOldScan(1)           Vorscan: nur Bilder melden
 *     3. DocOldImageRead(...)    Bilddaten holen (Kennung "#0", "#1" ...)
 *     4. DocOldScan(0)           Hauptlauf: Text und Bilder
 *     5. DocOldClose()           Speicher freigeben (auch nach Fehler)
 */
#ifndef DOCOLD_H
#define DOCOLD_H

/* Ergebnis von DocOldOpen */
#define DOCOLD_OK        0
#define DOCOLD_NOTWORD   1    /* kein Word-Dokument oder beschaedigt */
#define DOCOLD_TOOOLD    2    /* Word 6, Word 95 oder aelter */
#define DOCOLD_CRYPT     3    /* mit Kennwort geschuetzt */
#define DOCOLD_NOMEM     4
#define DOCOLD_TOOBIG    5    /* zu gross oder zu stark zerstueckelt */

/* Art eines Bildes (DocOldImageKind) */
#define DOCOLD_PIC_NONE  0
#define DOCOLD_PIC_PNG   1
#define DOCOLD_PIC_JPEG  2

/* --- stellt der Host bereit --- */
/* n Byte ab Dateistelle pos lesen; liefert die Zahl der gelesenen
 * Byte, am Dateiende also weniger als n. */
int DocHostRead(unsigned long pos, void *buf, int n);
/* Einen Speicherblock holen bzw. freigeben (es gibt hoechstens
 * einen, rund 21 KByte). 0 = kein Speicher. */
void *DocHostAlloc(unsigned size);
void DocHostFree(void);

/* --- stellt docold.c bereit --- */
/* probeOnly = 1: nur feststellen, ob es ein lesbares Word-Dokument
 * ist (fuer die Formaterkennung), ohne Vorlagen und Listen. */
int DocOldOpen(int probeOnly);
void DocOldScan(int imagesOnly);
int DocOldImageKind(int index);
/* n Byte ab Stelle offset der Bilddatei index; 0 = Ende */
int DocOldImageRead(int index, unsigned long offset, void *buf, int n);
void DocOldClose(void);

#endif
