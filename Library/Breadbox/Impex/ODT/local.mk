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

# ODT Translator - in den FreeGEOS-Baum unter
# Library/Breadbox/Impex/ODT einhaengen (wie DOCX/RTF daneben).
# Leseanleitung: Diese Datei wird nur im FreeGEOS-Baum gebraucht,
# wenn der Ordner als Library/Breadbox/Impex/ODT eingehaengt ist
# (siehe BUILD.md). Sie enthaelt keine eigenen Regeln, sondern
# zieht die System-Makefile-Vorlage ein, die aus odt.gp,
# manager.asm und den .goc-Dateien die Library baut.
# Der Scanner odtscan.c wird von imptproc.goc per #include
# direkt eingebunden und darf kein eigenes Objekt werden
# (sonst doppelte Symbole beim Linken). mkmf traegt ihn aber
# in die OBJS-Zeile des generierten Makefiles ein, weil es
# jede .c-Datei als eigenes Modul ansieht. Darum wird
# odtscan.obj hier wieder herausgefiltert (Muster wie in
# Library/WebpLib/local.mk). EOBJS und GOBJS sind die von
# geos.mk schon vorher abgeleiteten EC- bzw. GCM-Varianten
# und muessen genauso gefiltert werden. So bleibt das
# Makefile reine mkmf-Ausgabe und muss nicht von Hand
# korrigiert werden.
# Ebenso der Export-Kern gwexp.c, gwodt.c und gwutil.c; ihn bindet
# exptproc.goc ein.
OBJS := $(OBJS:Nodtscan.obj:Ngwexp.obj:Ngwodt.obj:Ngwutil.obj)
EOBJS := $(EOBJS:Nodtscan.eobj:Ngwexp.eobj:Ngwodt.eobj:Ngwutil.eobj)
GOBJS := $(GOBJS:Nodtscan.gobj:Ngwexp.gobj:Ngwodt.gobj:Ngwutil.gobj)
#include <$(SYSMAKEFILE)>
# Zusaetzliche Flags fuer den GOC-Compiler: -L odt sagt ihm,
# zu welcher Library die erzeugten Objekte gehoeren (Name aus
# odt.gp).
XGOCFLAGS = -L odt
