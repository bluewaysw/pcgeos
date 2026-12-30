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

# docx.gp is the parameter file for the linker (Glue). It describes how the
# library is built from its compiled parts: name, long name, token, type,
# entry point, required libraries, special segments and exported entry
# points. local.mk refers to it (XGOCFLAGS = -L docx). The library is
# installed as SYSTEM/IMPEX/DOCX.GEO, which is where Impex looks for it.
name docx.lib

# Long name as displayed by GEOS, followed by the token characters "TLTX"
# (translator, text) and the token ID that identify this library in the
# system.
longname "DOCX Translator"
tokenchars "TLTX"
# Token ID 16481 (ODT translator: 16482): checked against all .gp files in
# the tree, no collision. As the token ID is the manufacturer ID, the
# maintainers are asked to confirm these values (see the PR description).
tokenid 16481

# A library with a single instance: the translator keeps its state in static
# variables (imptproc.goc) and must not run more than once at a time.
type library, single

# Entry point for loading/unloading the library (LibraryEntry in
# manager.asm, just reports success).
entry LibraryEntry

# Required libraries:
# - geos/ui/impex/text: kernel, user interface, translator framework and
#   text objects (transfer items).
# - ansic: C runtime (string.h, stdio for fdopen in the JPEG part).
# - minizip: read ZIP as a stream (DOCX is a ZIP).
# - extgraph/color: graphics and colours for the images.
# - pnglib: decode PNG, ijgjpeg: decode JPEG.
# The library does not load if one of them is missing; all of them are part
# of a standard FreeGEOS.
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

# ASM_FIXED (manager.asm) is a fixed, read-only, shared segment for
# set_error_handler, as in the JPEG translator: the return path of an
# ijgjpeg error must not lead into a segment that has moved, and RCI would
# destroy it. See the comment at the routine itself.
resource ASM_FIXED code read-only shared fixed

# The entry points that Impex calls (all in manager.asm): UI/option stubs,
# TransImport, TransExport and TransGetFormat (detection of the file by its
# content).
export TransGetImportUI
export TransGetExportUI
export TransInitImportUI
export TransInitExportUI
export TransGetImportOptions
export TransGetExportOptions
export TransImport
export TransExport
export TransGetFormat
