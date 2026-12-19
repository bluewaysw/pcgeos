; Copyright 2026 JMGeithain
;
; Licensed under the Apache License, Version 2.0 (the "License");
; you may not use this file except in compliance with the License.
; You may obtain a copy of the License at
;
;     http://www.apache.org/licenses/LICENSE-2.0
;
; Unless required by applicable law or agreed to in writing, software
; distributed under the License is distributed on an "AS IS" BASIS,
; WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
; See the License for the specific language governing permissions and
; limitations under the License.

; Leseanleitung: Diese Datei ist die Assembler-Huelle des
; Translators. Sie enthaelt drei Dinge: erstens die
; InfoResource, an der Impex erkennt, dass diese Library
; "OpenDocument Text (ODT)" mit Maske *.odt importieren kann;
; zweitens die exportierten Trans*-Einspruenge aus odt.gp, die
; an die GOC-Prozeduren in imptproc.goc/exptproc.goc
; weiterleiten (Register- und Stack-Konventionen anpassen);
; drittens set_error_handler in einer Fixed Resource, den
; ijgjpeg fuer seine Fehlerbehandlung braucht.
; Ablauf: Impex laedt die Library, liest die InfoResource im
; INIT-Segment, ruft zum Erkennen TransGetFormat und zum
; Importieren TransImport. Der eigentliche Import (ZIP lesen,
; XML scannen, Textobjekt fuellen) steht komplett in
; imptproc.goc und odtscan.c; hier wird nur vermittelt.
; ODT Translator - Manager, nach Vorlage Library/Breadbox/Impex/RTF
; System-Definitionen: stdapp fuer die Geode-Grundlagen, vm
; fuer VM-Dateien (Transfer), impex fuer die Translator-
; Schnittstelle (u. a. IDC_TEXT), gCtrlC und heapInt fuer
; Objekt-/Heap-Interna, die die Vorlage mitbringt. Welche
; Konstanten aus welcher Datei kommen, ist hier nicht
; dokumentiert; massgeblich sind die .def-Dateien im
; FreeGEOS-Baum.
include stdapp.def
include vm.def
include impex.def
include Objects/gCtrlC.def
include Internal/heapInt.def

; Fehlerkontext fuer ijgjpeg (nach JPEG-Translator mainManager.asm):
; Die Library springt bei JPEG-Fehlern per longjmp in diesen Kontext.
; Gespeicherter Prozessorzustand fuer den JPEG-Fehlerausstieg:
; ijgjpeg meldet schwere Fehler nicht per Rueckgabewert,
; sondern springt per longjmp an eine vorher gesetzte Stelle
; zurueck. Dafuer muessen Segmentregister, Indexregister,
; Stack- und Basiszeiger sowie Ruecksprungadresse festgehalten
; werden, sonst laeuft der Sprung auf einen zerstoerten Stack.
; EHC_stackBot merkt sich die untere Stackgrenze des Threads,
; damit die Library sie wiederherstellen kann. Die Feld-
; Reihenfolge ist durch die ijgjpeg-Erwartung vorgegeben
; (JPEG-Translator als Vorlage), nicht frei waehlbar.
ErrorHandlerContext	struct
	EHC_ss	word
	EHC_ds	word
	EHC_es	word
	EHC_di	word
	EHC_si	word
	EHC_cs	word
	EHC_ip	word
	EHC_sp	word
	EHC_bp	word
	EHC_stackBot	word
ErrorHandlerContext	ends

; set_error_handler wird aus imptproc.goc (DecodeJpeg) als
; C-Funktion aufgerufen, deshalb der fuehrende Unterstrich und
; "far" (anderes Segment). Die Deklaration steht hier oben,
; die Routine selbst weiter unten im ASM_FIXED-Segment.
global  _set_error_handler:far

; Fremdreferenzen auf die GOC-Prozeduren: IMPORTPROCEDURE und
; GETFORMAT kommen aus imptproc.goc, EXPORTPROCEDURE aus
; exptproc.goc. Die Segmentnamen muessen zu den von GOC
; erzeugten Objekten passen, sonst findet der Linker die
; Symbole nicht. Grossschreibung, weil GOC die Namen so
; exportiert.
imptproc_TEXT   segment public 'CODE'
  extrn  IMPORTPROCEDURE: far
  extrn  GETFORMAT: far
imptproc_TEXT   ends

exptproc_TEXT   segment public 'CODE'
  extrn  EXPORTPROCEDURE: far
exptproc_TEXT   ends

; Alle von odt.gp exportierten Einspruenge werden hier als
; global deklariert, damit der Linker sie in die Exporttabelle
; der Geode aufnimmt. Fehlt einer, laedt Impex die Library
; nicht oder findet die Funktion nicht.
global  LibraryEntry: far
global  TransExport: far
global  TransImport: far
global  TransGetFormat: far
global  TransGetImportUI: far
global  TransGetExportUI: far
global  TransInitImportUI: far
global  TransInitExportUI: far
global  TransGetImportOptions: far
global  TransGetExportOptions: far

; INIT-Segment: wird beim Laden gelesen und enthaelt direkt
; vor LibraryEntry die Erkennungsdaten fuer Impex. Die beiden
; "OK"-Markierungen rahmen die Angaben ein (Signatur der
; Vorlage): Zeiger auf die InfoResource, Anzahl der
; Sub-Formate (1: nur ODT), Art des Translators (IDC_TEXT =
; Text) und nochmals "OK". Reihenfolge und Werte sind
; Schnittstellen-Vorgabe, keine freie Wahl.
INIT    segment resource
        assume cs:INIT
        db      "OK"
        dw      InfoResource
        dw      1                       ; ein Sub-Format
        dw      mask IDC_TEXT           ; Text-Translator
        db      "OK"

; Wird beim Laden der Library gerufen. clc loescht das
; Carry-Flag = Erfolg melden; es gibt nichts zu initialisieren,
; weil der Import seinen Zustand bei jedem Aufruf neu aufsetzt
; (globale Variablen in imptproc.goc/odtscan.c).
LibraryEntry proc far
        clc
        ret
LibraryEntry endp
INIT    ends

; ASM-Segment mit den Trans*-Vermittlern. Sie sind bewusst
; duenn: Argumente in die von GOC erwartete Form bringen,
; DS auf die eigenen Daten (idata) setzen, GOC-Prozedur
; rufen, Ergebnis in die von Impex erwarteten Register
; legen. "uses" sichert die genannten Register, .enter/.leave
; bauen den Stackrahmen fuer lokale Variablen.
ASM     segment resource
        assume cs:ASM

; Export-Einsprung: Impex uebergibt DS:SI als Zeiger auf den
; ExportFrame. Die beiden Pushes legen ihn als Pascal-Argument
; auf den Stack, dann wird DS auf idata gesetzt (GOC-Code
; erwartet seine globalen Variablen dort) und
; EXPORTPROCEDURE gerufen, die immer TE_EXPORT_ERROR liefert
; (siehe exptproc.goc). Das Ergebnis bleibt in DX:AX.
TransExport proc far
        uses    es,ds,si,di
        .enter
          push    ds
          push    si
          mov     ax,idata
          mov     ds,ax
          call    EXPORTPROCEDURE
        .leave
        ret
TransExport endp

; Import-Einsprung: DS:SI zeigt auf den ImportFrame. Zusaetzlich
; braucht ImportProcedure einen Zeiger auf eine VMChain, in die
; sie das fertige Transfer-Item schreibt; dafuer liegt die
; lokale Variable _vmc auf dem Stack, deren Adresse (SS:AX)
; als zweites Argument mitgegeben wird. Nach dem Aufruf steht
; der Fehlercode in DX:AX; er wird so umsortiert, dass am Ende
; BX den Fehlercode und DX:CX die VMChain enthaelt, wie Impex
; es erwartet (movdw laedt das Doppelwort aus _vmc).
TransImport proc far
        uses    es,ds,si,di
_vmc    local   dword
        .enter
          push    ds
          push    si
          push    ss
          lea     ax,_vmc
          push    ax
          mov     ax,idata
          mov     ds,ax
          call    IMPORTPROCEDURE
          mov     bx,dx
          movdw   dxcx,_vmc
        .leave
        ret
TransImport endp

; Format-Erkennung: SI ist das Handle der zu pruefenden Datei.
; GETFORMAT in imptproc.goc liefert 0 fuer "ist ODT" oder
; NO_IDEA_FORMAT. Impex erwartet das Ergebnis in CX und 0 in
; AX, deshalb das Umsortieren. retf statt ret, weil dieser
; Einsprung von Impex als Far-Aufruf ohne den sonst ueblichen
; Rahmen kommt (so in der Vorlage).
TransGetFormat proc far
        uses    es,ds,si,di,bx,dx
        .enter
          push    si
          mov     ax,idata
          mov     ds,ax
          call    GETFORMAT
          mov     cx,ax
          xor     ax,ax
        .leave
        retf
TransGetFormat endp

; Die folgenden sechs Stubs beantworten Impex-Fragen nach
; eigenen Dialogen und Optionen: Es gibt keine. GetImportUI/
; GetExportUI liefern 0 in CX (kein UI-Objekt),
; GetImportOptions/GetExportOptions 0 in DX (keine Optionen),
; InitImportUI/InitExportUI tun gar nichts. Sie muessen
; existieren, weil odt.gp sie exportiert und Impex sie ruft.
TransGetImportUI proc far
        xor     cx,cx
        ret
TransGetImportUI endp

TransGetExportUI proc far
        xor     cx,cx
        ret
TransGetExportUI endp

TransGetImportOptions proc far
        xor     dx,dx
        ret
TransGetImportOptions endp

TransGetExportOptions proc far
        xor     dx,dx
        ret
TransGetExportOptions endp

TransInitImportUI proc far
        ret
TransInitImportUI endp

TransInitExportUI proc far
        ret
TransInitExportUI endp

ASM     ends

; Ab hier die Fixed Resource (in odt.gp als ASM_FIXED
; deklariert): Ihr Code darf nie verschoben oder ausgelagert
; werden, weil ijgjpeg bei einem JPEG-Fehler per longjmp
; hierher bzw. in den gespeicherten Kontext springt und dabei
; eine feste Adresse annimmt.
; WARNING: THIS ROUTINE MUST BE LOCATED IN A FIXED RESOURCE!
; (Kommentar aus dem JPEG-Translator uebernommen.)
ASM_FIXED       segment resource
        assume cs:ASM_FIXED

        SetDefaultConvention
; Setzt den Fehlerkontext fuer ijgjpeg (aus dem JPEG-Translator
; uebernommen). Ablauf: Speicher fuer den Kontext anfordern
; (ALLOC_DYNAMIC_LOCK = gleich gesperrt, damit die Adresse
; stabil ist), aktuellen Registerzustand hineinschreiben,
; Speicher wieder entsperren und das Handle ueber den
; uebergebenen Zeiger zurueckgeben. Rueckgabe 0 heisst
; "Fehlerbehandlung gesetzt", Rueckgabe 1 heisst
; "Speichermangel, kein Kontext"; DecodeJpeg in
; imptproc.goc prueft genau darauf und ueberspringt das
; JPEG-Bild dann, statt mit einem Null-Handle weiterzu-
; laufen. SetDefaultConvention/SetGeosConvention schalten
; die Aufrufkonvention fuer diese eine Routine um, weil sie
; aus C (ijgjpeg-Erwartung) und nicht in GEOS-Konvention
; gerufen wird.
_set_error_handler	proc far	errorContextP:fptr.word
		uses	es, di
		.enter
; Kontextblock anfordern. tst bx / jz returnErr: Bei BX = 0
; (kein Speicher) wird das Fuellen uebersprungen und der
; Fehlschlag ehrlich gemeldet (Rueckgabe 1, Null-Handle),
; damit DecodeJpeg das Bild ueberspringen kann.
		mov	ax, size ErrorHandlerContext
		mov	cx, ALLOC_DYNAMIC_LOCK
		call	MemAlloc
		tst	bx
		jz	returnErr
; Registerzustand sichern: erst das alte ES in CX retten,
; dann ES auf den neuen Block zeigen lassen und alle Felder
; fuellen. BP, Ruecksprung-Offset und -Segment kommen aus dem
; Stackrahmen des Aufrufers (ss:[bp] ist das gesicherte BP,
; darueber liegt die Ruecksprungadresse), SP wird auf den
; Stand beim Ruecksprung gesetzt (BP + 2). clr ax setzt AX
; auf 0; der Wert wird gleich danach ueberschrieben, die
; Herkunft dieser Zeile ist nicht dokumentiert (Vorlage).
		mov	cx, es		; original ES
		mov	es, ax
		clr	ax
		mov	es:[EHC_ss], ss
		mov	es:[EHC_ds], ds
		mov	es:[EHC_es], cx
		mov	es:[EHC_di], di
		mov	es:[EHC_si], si
		mov	ax, ss:[bp]	; caller's BP
		mov	es:[EHC_bp], ax
		mov	ax, ss:[bp]+2	; return off
		mov	es:[EHC_ip], ax
		mov	ax, ss:[bp]+4	; return seg
		mov	es:[EHC_cs], ax
		mov	ax, bp
		add	ax, 2		; SP to return to caller
		mov	es:[EHC_sp], ax
		mov	ax, ss:[TPD_stackBot]
		mov	es:[EHC_stackBot], ax
		call	MemUnlock
; Handle an den Aufrufer zurueckschreiben: errorContextP ist
; ein Far-Zeiger auf die Variable in DecodeJpeg, in die das
; Kontext-Handle gehoert. AX = 0 ist der Erfolgscode.
		mov	es, errorContextP.segment
		mov	di, errorContextP.offset
		mov	es:[di], bx
		mov	ax, 0		; error handler set
		.leave
		ret
; Fehlerausgang bei Speichermangel: Null-Handle zurueck-
; schreiben (BX ist hier 0) und mit AX = 1 den Fehlschlag
; melden. Ohne diese Meldung wuerde DecodeJpeg mit einem
; leeren Kontext weiterlaufen und ein JPEG-Fehler spaeter
; ins Leere springen.
returnErr:
		mov	es, errorContextP.segment
		mov	di, errorContextP.offset
		mov	es:[di], bx
		mov	ax, 1		; kein Speicher, kein Kontext
		.leave
		ret
_set_error_handler	endp
        SetGeosConvention

ASM_FIXED       ends

; InfoResource: die Formatbeschreibung, die Impex im
; Import-Dialog anzeigt und zur Dateiauswahl nutzt. Sie ist
; ein LMem-Block in der Ressource (LMF_IN_RESOURCE), damit
; Impex sie ohne Laden des Codes lesen kann. infoTable ist
; eine Tabelle mit einem Eintrag: Zeiger auf Namens- und
; Masken-Chunk, ein leerer Objektzeiger (D_OPTR 0, kein
; eigenes UI), zwei Nullworte (reserviert, Bedeutung aus der
; Vorlage uebernommen) und die Faehigkeits-Flags. 08000h
; heisst nur Import; der RTF-Translator hat 0C000h fuer
; Import und Export. Das letzte Nullwort beendet die Liste
; (keine weiteren Formate). Namens- und Masken-Chunk sind
; nullterminierte Zeichenketten: "OpenDocument Text (ODT)"
; erscheint im Dialog, "*.odt" filtert die Dateiauswahl.
; Die Maske ist nur eine Vorauswahl; ob eine Datei wirklich
; ODT ist, entscheidet GetFormat am Inhalt.
InfoResource    segment lmem LMEM_TYPE_GENERAL,mask LMF_IN_RESOURCE

infoTable       dw      fmt_1_name,fmt_1_mask
                D_OPTR  0
                dw      0,0
                dw      08000h          ; nur Import (RTF: 0C000h = beides)
                dw      0               ; keine weiteren Formate

fmt_1_name      chunk   char
        char    "OpenDocument Text (ODT)",0
fmt_1_name      endc

fmt_1_mask      chunk   char
        char    "*.odt",0
fmt_1_mask      endc

InfoResource    ends
