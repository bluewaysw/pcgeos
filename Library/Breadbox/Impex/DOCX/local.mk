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

# DOCX Translator - in den FreeGEOS-Baum unter
# Library/Breadbox/Impex/DOCX einhaengen (wie RTF daneben).
# Leseanleitung: Diese Datei haengt das Projekt in den
# FreeGEOS-Baum ein, wenn es unter Library/Breadbox/Impex/DOCX
# liegt (neben RTF). Sie zieht die System-Make-Regeln
# (SYSMAKEFILE) ein, die aus den Quellen (manager.asm,
# imptproc.goc, exptproc.goc, olddoc.goc, docxscan.c, docold.c,
# gwexp.c, gwdocx.c, gwutil.c) und der Projekt-
# datei docx.gp die Library docx.lib bauen.
# Der Scanner docxscan.c wird von imptproc.goc per #include
# direkt eingebunden und darf kein eigenes Objekt werden
# (sonst doppelte Symbole beim Linken). mkmf traegt ihn aber
# in die OBJS-Zeile des generierten Makefiles ein, weil es
# jede .c-Datei als eigenes Modul ansieht. Darum wird
# docxscan.obj hier wieder herausgefiltert (Muster wie in
# Library/WebpLib/local.mk). EOBJS und GOBJS sind die von
# geos.mk schon vorher abgeleiteten EC- bzw. GCM-Varianten
# und muessen genauso gefiltert werden. So bleibt das
# Makefile reine mkmf-Ausgabe und muss nicht von Hand
# korrigiert werden.
# Fuer docold.c (altes DOC-Format) gilt dasselbe; es wird von
# olddoc.goc eingebunden.
# Ebenso der Export-Kern gwexp.c, gwdocx.c und gwutil.c; ihn bindet
# exptproc.goc ein.
OBJS := $(OBJS:Ndocxscan.obj:Ndocold.obj:Ngwexp.obj:Ngwdocx.obj:Ngwutil.obj)
EOBJS := $(EOBJS:Ndocxscan.eobj:Ndocold.eobj:Ngwexp.eobj:Ngwdocx.eobj:Ngwutil.eobj)
GOBJS := $(GOBJS:Ndocxscan.gobj:Ndocold.gobj:Ngwexp.gobj:Ngwdocx.gobj:Ngwutil.gobj)
#include <$(SYSMAKEFILE)>
# GOC-Compiler-Flags fuer dieses Projekt: -L docx bindet die
# Library-Beschreibung docx.gp ein (Name, Token, benoetigte
# Libraries, Exporte). Mehr ist hier nicht einzustellen;
# alles Weitere steht in docx.gp.
XGOCFLAGS = -L docx
