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

; ODT translator - manager, based on Library/Breadbox/Impex/RTF
;
; Overview: this file is the assembler shell of the translator. It contains
; the InfoResource, which tells Impex that this library handles
; "OpenDocument Text (ODT)" with the mask *.odt; the exported Trans* entry
; points from odt.gp, which adapt the calling conventions and pass the calls
; on to the GOC procedures in imptproc.goc/exptproc.goc; and
; set_error_handler in a fixed resource, needed by ijgjpeg for its error
; handling. Impex loads the library, reads the InfoResource in the INIT
; segment, calls TransGetFormat for detection, TransImport for importing and
; TransExport for exporting.
include stdapp.def
include vm.def
include impex.def
include Objects/gCtrlC.def
include Internal/heapInt.def

; Error context for ijgjpeg, as in the JPEG translator (mainManager.asm):
; saved processor state for the error return. ijgjpeg does not report severe
; errors by a return value but jumps back to a point set before (like
; longjmp). For this, segment and index registers, stack and base pointer
; and the return address are needed; EHC_stackBot is the stack bottom of the
; thread. The order of the fields must not be changed, ijgjpeg knows it.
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

; set_error_handler is called as a C function from imptproc.goc
; (DecodeJpeg), hence the leading underscore and "far". The routine itself
; is further below in the ASM_FIXED segment.
global  _set_error_handler:far

; External GOC procedures: IMPORTPROCEDURE and GETFORMAT are in
; imptproc.goc, EXPORTPROCEDURE in exptproc.goc. The segment names have to
; match the objects created by GOC, otherwise the linker does not find the
; symbols.
imptproc_TEXT   segment public 'CODE'
  extrn  IMPORTPROCEDURE: far
  extrn  GETFORMAT: far
imptproc_TEXT   ends

exptproc_TEXT   segment public 'CODE'
  extrn  EXPORTPROCEDURE: far
exptproc_TEXT   ends

; All entry points exported by odt.gp are declared global here, so that the
; linker can enter them into the export table of the geode.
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

; Library header in the INIT segment, directly before LibraryEntry. The two
; "OK" marks enclose the data that Impex reads: pointer to the InfoResource,
; number of formats (1) and type of the translator, IDC_TEXT.
INIT    segment resource
        assume cs:INIT
        db      "OK"
        dw      InfoResource
        dw      1                       ; one format
        dw      mask IDC_TEXT           ; text translator
        db      "OK"

; Called when the library is loaded. clc = success; there is nothing to
; initialise, because the import sets up its state with each call.
LibraryEntry proc far
        clc
        ret
LibraryEntry endp
INIT    ends

; ASM segment with the Trans* entry points: put the arguments into the form
; expected by GOC, set DS to our own data (idata), call the GOC procedure,
; move the result to the registers expected by Impex.
ASM     segment resource
        assume cs:ASM

; Export: DS:SI points to the ExportFrame. The two pushes pass it as a
; Pascal argument, then DS is set to idata (where GOC code expects its
; global variables) and EXPORTPROCEDURE (exptproc.goc) is called, which
; writes the ODT. The result, a TransError, stays in AX.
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

; Import: DS:SI points to the ImportFrame. ImportProcedure also needs a
; pointer to a VMChain for the transfer item; this is the local variable
; _vmc, whose address (SS:AX) is passed as the second argument. The error
; code is returned in DX:AX and moved so that BX contains the error code and
; DX:CX the VMChain, as expected by Impex.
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

; File detection: SI is the handle of the file. GETFORMAT in imptproc.goc
; returns 0 for "is ODT" or NO_IDEA_FORMAT. Impex expects the result in CX
; and 0 in AX. Return by retf (far call by Impex).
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

; The following six stubs report: no import/export UI (CX = 0), no options
; (DX = 0) and nothing to initialise. They have to exist, because odt.gp
; exports them and Impex calls them.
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

; Fixed resource (declared as ASM_FIXED in odt.gp): its code must never be
; moved or discarded, because ijgjpeg jumps back into the saved context
; after an error and assumes a fixed address. WARNING: THIS ROUTINE MUST BE
; LOCATED IN A FIXED RESOURCE!
ASM_FIXED       segment resource
        assume cs:ASM_FIXED

        SetDefaultConvention
; Sets the error context for ijgjpeg (taken from the JPEG translator):
; allocate and lock memory for the context, store the current registers in
; it, unlock it and return the handle through the pointer passed. Returns 0
; = error handling set, 1 = out of memory, no context; DecodeJpeg in
; imptproc.goc checks for this and skips the JPEG instead of going on with a
; null handle. SetDefaultConvention/SetGeosConvention switch the calling
; convention for this routine, because it is called from C.
_set_error_handler	proc far	errorContextP:fptr.word
		uses	es, di
		.enter
; Allocate the context block. BX = 0 means out of memory: skip filling it in
; and report the failure.
		mov	ax, size ErrorHandlerContext
		mov	cx, ALLOC_DYNAMIC_LOCK
		call	MemAlloc
		tst	bx
		jz	returnErr
; Save the registers: first the old ES in CX, then ES points to the new
; block and all fields are filled in. BP, return offset and segment come
; from the stack frame of the caller (ss:[bp] is the saved BP, followed by
; the return address), SP is set to its value at the return (BP + 2).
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
; Return the handle to the caller: errorContextP is a far pointer to the
; variable in DecodeJpeg. AX = 0 is success.
		mov	es, errorContextP.segment
		mov	di, errorContextP.offset
		mov	es:[di], bx
		mov	ax, 0		; error handler set
		.leave
		ret
; Out of memory: return a null handle (BX is 0 here) and AX = 1. Otherwise
; DecodeJpeg would go on with an empty context and a later JPEG error would
; jump into nowhere.
returnErr:
		mov	es, errorContextP.segment
		mov	di, errorContextP.offset
		mov	es:[di], bx
		mov	ax, 1		; no memory, no context
		.leave
		ret
_set_error_handler	endp
        SetGeosConvention

ASM_FIXED       ends

; InfoResource: the description of the format that Impex displays in its
; dialogs. It is an LMem block in the resource (LMF_IN_RESOURCE), so that
; Impex can read it without loading the code. infoTable has one entry:
; pointers to name and mask chunk, no UI object (D_OPTR 0), two zero words
; (reserved) and the capabilities: 0C000h means import and export (08000h
; would be import only). The last zero word ends the list. "OpenDocument
; Text (ODT)" is displayed in the dialog, "*.odt" filters the file selector;
; whether a file really is an ODT is decided by GetFormat according to its
; content.
InfoResource    segment lmem LMEM_TYPE_GENERAL,mask LMF_IN_RESOURCE

infoTable       dw      fmt_1_name,fmt_1_mask
                D_OPTR  0
                dw      0,0
                dw      0C000h          ; import and export
                dw      0               ; no more formats

fmt_1_name      chunk   char
        char    "OpenDocument Text (ODT)",0
fmt_1_name      endc

fmt_1_mask      chunk   char
        char    "*.odt",0
fmt_1_mask      endc

InfoResource    ends
