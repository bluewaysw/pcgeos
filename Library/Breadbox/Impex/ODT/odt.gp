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

# The .gp file is the definition of the geode: name, token, required
# libraries, resources and exported entry points. The code is in manager.asm
# (entry points, InfoResource), imptproc.goc (import), exptproc.goc (export)
# and odtscan.c (XML scanner). The library is installed as
# SYSTEM/IMPEX/ODT.GEO, which is where Impex looks for it.
name odt.lib

# Long name of the library in the system (not the name of the format in the
# import dialog, which is in the InfoResource in manager.asm).
longname "ODT Translator"
# Token: four characters plus a number identify the geode in the system.
# TLTX is used by the text translators (like RTF/DOCX).
tokenchars "TLTX"
# Token ID 16482 (DOCX translator: 16481): checked against all .gp files in
# the tree, no collision. As the token ID is the manufacturer ID, the
# maintainers are asked to confirm these values (see the PR description).
tokenid 16482

# A library with a single instance for all callers. So its state in global
# variables (zipGlobal, sinkGlobal, style tables) is only safe for one
# import at a time; Impex calls translators one after the other.
type library, single

# Entry point for loading the library (in manager.asm); just reports
# success.
entry LibraryEntry

# Required libraries; if one is missing, the translator does not load.
# geos/ui/impex/text are kernel and text system (text object, transfer
# items), ansic the C runtime, minizip the ZIP reader and writer,
# extgraph/color graphics helpers, pnglib and ijgjpeg the decoders for
# embedded PNG/JPEG images.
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

# The one assembler resource that has to stay fixed in memory: it contains
# set_error_handler for ijgjpeg. The JPEG library jumps back to the context
# saved there after an error; if the code were movable or discardable, the
# jump could lead into nowhere.
resource ASM_FIXED code read-only shared fixed

# The entry points expected by Impex, all in manager.asm: TransImport/
# TransExport/TransGetFormat pass the call on to the GOC procedures, the
# UI/option functions are stubs, because this translator has no dialogs or
# options of its own.
export TransGetImportUI
export TransGetExportUI
export TransInitImportUI
export TransInitExportUI
export TransGetImportOptions
export TransGetExportOptions
export TransImport
export TransExport
export TransGetFormat
