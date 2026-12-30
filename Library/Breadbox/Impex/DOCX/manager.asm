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

; DOCX Translator - Manager, nach Vorlage Library/Breadbox/Impex/RTF
; Leseanleitung zu dieser Datei:
; - manager.asm ist die GEOS-Huelle des Translators: Sie
;   meldet die Library bei Impex an (InfoResource mit den
;   beiden Formaten), stellt die von Impex aufgerufenen
;   Einsprungpunkte bereit (TransImport, TransGetFormat,
;   TransExport und die UI-/Options-Stubs) und leitet sie an
;   die GOC-Funktionen in imptproc.goc/exptproc.goc weiter.
; - Der eigentliche Import steht in imptproc.goc, der
;   Scanner-Kern in docxscan.c; hier steht nur Assembler-
;   Klebstoff nach Vorlage des RTF-Translators
;   (Library/Breadbox/Impex/RTF).
; - Ausserdem liegt hier _set_error_handler im festen
;   Segment ASM_FIXED, der Fehler-Ruecksprung fuer den
;   JPEG-Dekodierer (ijgjpeg); Begruendung bei der Routine.
; - Segmente: INIT (Library-Kopf), ASM (Einsprungpunkte),
;   InfoResource (Formatliste), ASM_FIXED (Fehler-Handler).
include stdapp.def
include vm.def
include impex.def
include Objects/gCtrlC.def
include library.def
include resource.def    ; idata/udata, ProcCallFixedOrMovable etc.

; Die Mathe-Library wird fuer FloatInit/FloatExit in
; TransImport gebraucht: ijgjpeg rechnet mit Gleitkomma und
; braucht einen eingerichteten Float-Stack, bevor es laeuft.
UseLib math.def         ; FloatInit/FloatExit fuer ijgjpeg

include Internal/heapInt.def

; Fehler-Kontext fuer ijgjpeg (wie im JPEG-Translator,
; Library/Breadbox/Impex/JPEG/Main/mainManager.asm)
; Gespeicherter Prozessorzustand fuer den ijgjpeg-Fehler-
; Ruecksprung: Segmentregister, Indexregister, Ruecksprung-
; adresse (CS:IP), Stackzeiger und Stack-Untergrenze. Wird
; von _set_error_handler gefuellt und von jmp_to_error_handler
; in ijgjpeg benutzt, um an die Aufrufstelle zurueckzu-
; springen. Aufbau wie im JPEG-Translator; die Reihenfolge
; der Felder darf nicht geaendert werden, ijgjpeg kennt sie.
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

; _set_error_handler wird aus imptproc.goc (DecodeJpeg)
; aufgerufen, darum global. Darunter die externen GOC-
; Funktionen: IMPORTPROCEDURE/GETFORMAT aus imptproc.goc und
; EXPORTPROCEDURE aus exptproc.goc, je in ihrem eigenen
; Code-Segment, damit der Linker sie findet.
global  _set_error_handler:far

imptproc_TEXT   segment public 'CODE'
  extrn  IMPORTPROCEDURE: far
  extrn  GETFORMAT: far
imptproc_TEXT   ends

exptproc_TEXT   segment public 'CODE'
  extrn  EXPORTPROCEDURE: far
exptproc_TEXT   ends

; Die Einsprungpunkte, die Impex an der Library aufruft
; (exportiert in docx.gp): LibraryEntry beim Laden,
; TransImport/TransExport fuer die Arbeit, TransGetFormat
; fuer die Dateierkennung und die UI-/Options-Funktionen,
; die hier nur "keine Oberflaeche, keine Optionen" melden.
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

; Library-Kopf im INIT-Segment: Die beiden "OK"-Marken
; rahmen die Angaben ein, die GEOS beim Laden prueft.
; Dazwischen: Zeiger auf die InfoResource (Formatliste),
; Anzahl der Sub-Formate (2: .docx und .doc unter DOS) und
; die Translator-Art IDC_TEXT (Text-Translator, GeoWrite).
; LibraryEntry darunter wird beim Laden/Entladen aufgerufen;
; hier gibt es nichts einzurichten, also nur Carry loeschen
; (Erfolg) und zurueck.
INIT    segment resource
        assume cs:INIT
        db      "OK"
        dw      InfoResource
        dw      2                       ; zwei Sub-Formate (.docx und .doc)
        dw      mask IDC_TEXT           ; Text-Translator
        db      "OK"

LibraryEntry proc far
        clc
        ret
LibraryEntry endp
INIT    ends

; Die Einsprungpunkte im ASM-Segment. Gemeinsames Muster:
; Register sichern (uses), Argumente auf den Stack legen,
; DS auf die eigenen Daten (idata) setzen, die GOC-Funktion
; rufen. Die GOC-Funktionen erwarten Pascal-Aufrufkonvention
; und DS = idata; Impex ruft mit seinen eigenen Registern.
ASM     segment resource
        assume cs:ASM

; Export: DS:SI zeigt auf den ExportFrame und wird als
; Argument an EXPORTPROCEDURE (exptproc.goc) uebergeben, die
; das DOCX schreibt. AX = TransError, wie Impex es erwartet.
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

; Import: der Hauptweg. DS:SI (ImportFrame) und die Adresse
; der lokalen VMChain-Variable _vmc werden als Argumente
; uebergeben; IMPORTPROCEDURE schreibt die fertige Transfer-
; Kette in _vmc. Vorher FloatInit mit 25 Eintraegen Float-
; Stack (FLOAT_STACK_GROW) fuer ijgjpeg, danach FloatExit.
; Der Rueckgabewert der GOC-Funktion (DX:AX) wird ueber
; FloatExit hinweg gerettet und am Ende in BX bzw. DX:CX
; gebracht, wie Impex es erwartet: BX = Fehlercode-Anteil,
; DX:CX = VMChain des Transfers.
; Die 25 ist aus dem JPEG-Translator uebernommen; eine
; eigene Begruendung steht hier nicht.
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
          mov     ax,25                 ; Float-Stack fuer ijgjpeg
          mov     bl,FLOAT_STACK_GROW
          call    FloatInit
          call    IMPORTPROCEDURE
          push    ax
          push    dx
          call    FloatExit
          pop     dx
          pop     ax
          mov     bx,dx
          movdw   dxcx,_vmc
        .leave
        ret
TransImport endp

; Dateierkennung: Impex fragt, ob diese Datei ein DOCX ist.
; SI (FileHandle) geht an GETFORMAT (imptproc.goc), dessen
; Rueckgabewert (0 = DOCX, NO_IDEA_FORMAT = nein) in CX
; gebracht wird; AX wird 0, wie Impex es fuer diese Funktion
; erwartet. Ruecksprung mit retf (far-Aufruf durch Impex).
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

; Die folgenden sechs Stubs melden: keine eigene Import-/
; Export-Oberflaeche (CX = 0, kein UI-Objekt), keine Optionen
; (DX = 0) und nichts zu initialisieren. Der Import laeuft
; also ohne Rueckfragen mit festen Einstellungen. Sie muessen
; trotzdem existieren und exportiert sein, weil Impex sie an
; jeder Translator-Library aufruft.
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

; Die Formatliste, die Impex in der Dateiauswahl zeigt und
; an der es Translatoren zuordnet. Je Format: Name-Chunk,
; Masken-Chunk (Dateimuster), kein UI-Objekt (D_OPTR 0),
; zwei Nullworte (reserviert) und die Faehigkeiten: 08000h
; heisst nur Import, 0C000h Import und Export. Die Liste endet mit einem
; Nullwort.
; Zwei Formate: DOCX und das alte DOC (Word 97 bis 2003).
; Die Reihenfolge ist wichtig, GetFormat (imptproc.goc) liefert
; die Nummer: 0 = DOCX, 1 = DOC. Namen und Masken stehen als Chunks
; darunter, nullterminiert.
InfoResource    segment lmem LMEM_TYPE_GENERAL,mask LMF_IN_RESOURCE

; Format 1: "Microsoft Word (DOCX)", Maske *.doc,
; Import und Export.
; Format 2 darunter: "Microsoft Word (DOC)",
; Maske *.doc, Begruendung im Kommentar dort.
infoTable       dw      fmt_1_name,fmt_1_mask
                D_OPTR  0
                dw      0,0
                dw      0C000h          ; Import und Export
                dw      fmt_2_name,fmt_2_mask
                D_OPTR  0
                dw      0,0
                dw      08000h          ; nur Import
                dw      0               ; keine weiteren Formate

fmt_1_name      chunk   char
        char    "Microsoft Word (DOCX)",0
fmt_1_name      endc

; Die Maske liefert beim Export auch die Endung der neuen Datei.
; Impex laesst dort nur DOS-Namen zu (8.3) und lehnt ".DOCX" ab,
; darum "*.doc". Am PC in .docx umbenennen, Word erkennt das Format
; aber auch so.
fmt_1_mask      chunk   char
        char    "*.doc",0
fmt_1_mask      endc

; Unter DOS (8.3) hat auch eine DOCX-Datei nur die Endung .DOC.
; Das macht nichts: Eingelesen wird immer nach dem Inhalt, gleich
; welches der beiden Formate gewaehlt ist.
fmt_2_name      chunk   char
        char    "Microsoft Word (DOC)",0
fmt_2_name      endc

fmt_2_mask      chunk   char
        char    "*.doc",0
fmt_2_mask      endc

InfoResource    ends

; Festes Segment fuer den Fehler-Handler. SetDefaultConvention
; schaltet fuer diese Routine auf die C-Konvention um, in der
; ijgjpeg sie aufruft; am Ende stellt SetGeosConvention die
; GEOS-Konvention wieder her. Warum fest (nicht verschiebbar),
; steht in der Warnung bei der Routine.
ASM_FIXED               segment

        SetDefaultConvention

; _set_error_handler: merkt sich den Prozessorzustand des
; Aufrufers, damit ijgjpeg bei einem Dekodierfehler dorthin
; zurueckspringen kann (wie setjmp). Ablauf: Speicher fuer
; den ErrorHandlerContext anfordern und sperren
; (ALLOC_DYNAMIC_LOCK), Register und Ruecksprungadresse aus
; dem Stack-Rahmen eintragen (BP, IP, CS des Aufrufers),
; Stackzeiger auf die Ruecksprungstelle und Stack-Unter-
; grenze (TPD_stackBot) merken, Speicher entsperren und das
; Handle ueber den uebergebenen Zeiger zurueckgeben.
; Rueckgabe 0 = Handler gesetzt, Import laeuft weiter.
; Kommt der Ruecksprung, sieht der Aufrufer -1 und raeumt
; auf (DecodeJpeg in imptproc.goc). Schlaegt die Speicher-
; anforderung fehl (BX = 0), wird der Fehlschlag ehrlich
; mit Rueckgabe 1 und Null-Handle gemeldet, damit
; DecodeJpeg das JPEG-Bild ueberspringen kann, statt mit
; einem leeren Fehlerkontext weiterzulaufen (ein spaeterer
; ijgjpeg-Fehler wuerde sonst ins Leere springen).
; WARNUNG: Diese Routine muss in einem festen Segment liegen!
; RCI wuerde sonst den Ruecksprung-Algorithmus zerstoeren
; (Original: JPEG-Translator, mainManager.asm).
; Rueckgabe 0 = Handler gesetzt, Import laeuft weiter;
; bei einem ijgjpeg-Fehler springt jmp_to_error_handler hierher
; zurueck und der Aufrufer sieht Rueckgabewert -1;
; Rueckgabe 1 = Speichermangel, kein Kontext gesetzt.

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

ASM_FIXED               ends
