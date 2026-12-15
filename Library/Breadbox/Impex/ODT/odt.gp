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

# Leseanleitung: Die .gp-Datei ist die Geode-Definition, aus der
# die Werkzeuge den Library-Kopf erzeugen: Name, Token,
# Bibliotheks-Abhaengigkeiten, Ressourcen und die exportierten
# Einsprungpunkte. Der eigentliche Code steht in manager.asm
# (Einspruenge, InfoResource), imptproc.goc (Import),
# exptproc.goc (Export-Stub) und odtscan.c (XML-Scanner).
# Wird odt.lib als SYSTEM/IMPEX/ODT.GEO installiert, findet
# Impex sie ueber Token und InfoResource.
name odt.lib

# Anzeigename der Library im System (nicht der Formatname im
# Import-Dialog; der steht in der InfoResource in manager.asm).
longname "ODT Translator"
# Token: vier Zeichen plus Zahl identifizieren die Geode
# eindeutig im System. TLTX ist die Token-Familie der
# Text-Translatoren (wie RTF/DOCX).
tokenchars "TLTX"
# Token-ID 16482 (DOCX-Translator: 16481): In allen .gp-Dateien
# des Baums geprueft, keine Kollision. Da die Token-ID die
# Hersteller-ID ist, wird der Maintainer um Bestaetigung
# dieser Werte gebeten (siehe PR-Beschreibung).
tokenid 16482

# Es ist eine Library (keine Anwendung), "single" heisst: eine
# einzige Instanz fuer alle Aufrufer. Zustand in globalen
# Variablen (zipGlobal, sinkGlobal, Stiltabellen) ist deshalb
# nur fuer einen Import zur Zeit sicher; Impex ruft Translatoren
# nacheinander auf, das ist hier die tragende Annahme.
type library, single

# Einsprung beim Laden der Library (in manager.asm). Er meldet
# nur Erfolg; die eigentliche Formatbeschreibung haengt als
# InfoResource im INIT-Segment daneben.
entry LibraryEntry

# Abhaengigkeiten: Jede hier genannte Library muss in SYSTEM
# vorhanden sein, sonst laedt der Translator gar nicht.
# geos/ui/impex/text sind Kern und Textsystem (Textobjekt,
# Transfer), ansic die C-Laufzeit, minizip der ZIP-Leser,
# extgraph/color Grafik-Hilfen, pnglib und ijgjpeg die
# Bild-Dekodierer fuer eingebettete PNG-/JPEG-Bilder.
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

# Die eine Assembler-Ressource, die fest im Speicher bleiben
# muss ("fixed"): Sie enthaelt set_error_handler fuer ijgjpeg.
# Die JPEG-Library springt bei Fehlern per longjmp in den dort
# gespeicherten Kontext; waere der Code beweglich oder
# auslagerbar, koennte der Sprung ins Leere gehen. "shared"
# erlaubt mehreren Aufrufern denselben Code.
resource ASM_FIXED code read-only shared fixed

# Die von Impex erwarteten Einsprungpunkte. Alle zeigen auf
# Routinen in manager.asm: TransImport/TransExport/
# TransGetFormat leiten an die GOC-Prozeduren weiter, die
# UI-/Options-Funktionen sind Stubs, weil dieser Translator
# keine eigenen Dialoge oder Optionen anbietet.
export TransGetImportUI
export TransGetExportUI
export TransInitImportUI
export TransInitExportUI
export TransGetImportOptions
export TransGetExportOptions
export TransImport
export TransExport
export TransGetFormat
