# Copyright 2026 JMGeithain
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

# Leseanleitung: docx.gp ist die Projektdatei des Linkers
# (Glue). Sie beschreibt, wie aus den uebersetzten Teilen
# (manager.asm, imptproc.goc, exptproc.goc, docxscan.c) die
# Library docx.lib wird: Name, Langname fuer die Anzeige,
# Token, Art, Einsprungpunkt, benoetigte Libraries,
# Sonder-Segmente und die exportierten Einsprungpunkte.
# Eingebunden wird sie ueber local.mk (XGOCFLAGS = -L docx).
# Installiert wird die Library als SYSTEM/IMPEX/DOCX.GEO;
# erst dort findet Impex sie.
name docx.lib

# Langname, wie ihn GEOS anzeigt. Darunter die Token-Zeichen
# "TLTX" (Translator, Text) und die Token-ID, die diese
# Library im System eindeutig kennzeichnet.
longname "DOCX Translator"
tokenchars "TLTX"
# Token-ID 16481 (ODT-Translator: 16482): In allen .gp-Dateien
# des Baums geprueft, keine Kollision. Da die Token-ID die
# Hersteller-ID ist, wird der Maintainer um Bestaetigung
# dieser Werte gebeten (siehe PR-Beschreibung).
tokenid 16481

# Art: eine Library, von der es nur eine Instanz gibt
# (single) - der Translator haelt seinen Zustand in
# statischen Variablen (imptproc.goc) und darf nicht
# mehrfach gleichzeitig laufen.
type library, single

# Einsprungpunkt beim Laden/Entladen der Library
# (LibraryEntry in manager.asm, meldet nur Erfolg).
entry LibraryEntry

# Benoetigte Libraries:
# - geos/ui/impex/text: Kern, Oberflaeche, Translator-
#   Rahmen und Textobjekte (Clipboard-Transfer).
# - ansic: C-Laufzeit (string.h, stdio fuer fdopen im
#   JPEG-Teil).
# - minizip: ZIP stromweise lesen (DOCX ist ein ZIP).
# - extgraph/color: Grafik und Farben fuer die Bilder.
# - pnglib: PNG dekodieren, ijgjpeg: JPEG dekodieren.
# Fehlt eine davon auf dem Zielsystem, laedt die Library
# nicht; sie gehoeren alle zum FreeGEOS-Standardumfang.
library	geos
library ui
library impex
library text
library ansic
library minizip
library extgraph
library color
library pnglib
library ijgjpeg

# Das Segment ASM_FIXED (manager.asm) wird als fest
# (fixed), nur lesbar und gemeinsam genutzt deklariert,
# damit der ijgjpeg-Fehler-Ruecksprung nicht durch ein
# verschobenes Segment ins Leere springt. Begruendung im
# Kommentar direkt darunter und bei der Routine selbst.
# festes Segment fuer set_error_handler (JPEG-Fehler-Ruecksprung,
# wie im JPEG-Translator); RCI wuerde den Ruecksprung zerstoeren
resource ASM_FIXED code read-only shared fixed

# Die exportierten Einsprungpunkte, die Impex an der
# Library aufruft (alle in manager.asm): UI-/Options-Stubs,
# TransImport (die Arbeit), TransExport (lehnt ab) und
# TransGetFormat (Dateierkennung am Inhalt). Was hier nicht
# steht, ist von aussen nicht aufrufbar.
export TransGetImportUI
export TransGetExportUI
export TransInitImportUI
export TransInitExportUI
export TransGetImportOptions
export TransGetExportOptions
export TransImport
export TransExport
export TransGetFormat
