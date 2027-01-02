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

; DOCX translator - manager, based on Library/Breadbox/Impex/RTF
;
; Overview:
; - manager.asm is the GEOS shell of the translator. It describes the
;   library to Impex (InfoResource with both formats), provides the entry
;   points called by Impex (TransImport, TransGetFormat, TransExport and the
;   UI/option stubs) and passes them on to the GOC functions in
;   imptproc.goc/exptproc.goc.
; - It also contains _set_error_handler in the fixed segment ASM_FIXED, the
;   error return for the JPEG decoder (ijgjpeg); see the routine.
; - Segments: INIT (library header), ASM (entry points), InfoResource (list
;   of formats), ASM_FIXED (error handler).
include stdapp.def
include vm.def
include impex.def
include Objects/gCtrlC.def
include library.def
include resource.def    ; idata/udata, ProcCallFixedOrMovable etc.

; The math library is needed for FloatInit/FloatExit in TransImport: ijgjpeg
; uses floating point and needs a float stack.
UseLib math.def         ; FloatInit/FloatExit for ijgjpeg

include Internal/heapInt.def

; Error context for ijgjpeg, as in the JPEG translator
; (Library/Breadbox/Impex/JPEG/Main/mainManager.asm): saved processor state
; for the error return, that is segment and index registers, return address
; (CS:IP), stack pointer and stack bottom. Filled by _set_error_handler and
; used by jmp_to_error_handler in ijgjpeg. The order of the fields must not
; be changed, ijgjpeg knows it.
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

; _set_error_handler is called from imptproc.goc (DecodeJpeg), so it is
; global. Below are the external GOC functions IMPORTPROCEDURE/GETFORMAT
; from imptproc.goc and EXPORTPROCEDURE from exptproc.goc, each in its own
; code segment so that the linker finds them.
global  _set_error_handler:far

imptproc_TEXT   segment public 'CODE'
  extrn  IMPORTPROCEDURE: far
  extrn  GETFORMAT: far
imptproc_TEXT   ends

exptproc_TEXT   segment public 'CODE'
  extrn  EXPORTPROCEDURE: far
exptproc_TEXT   ends

; The entry points called by Impex (exported in docx.gp).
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

; Library header in the INIT segment. The two "OK" marks enclose the data
; that Impex reads: pointer to the InfoResource, number of formats (2) and
; type of the translator, IDC_TEXT. LibraryEntry below is called when the
; library is loaded or unloaded; there is nothing to set up, so just clear
; the carry (success).
INIT    segment resource
        assume cs:INIT
        db      "OK"
        dw      InfoResource
        dw      2                       ; two formats (DOCX and DOC)
        dw      mask IDC_TEXT           ; text translator
        db      "OK"

LibraryEntry proc far
        clc
        ret
LibraryEntry endp
INIT    ends

; The entry points in the ASM segment. Common pattern: save the registers
; (uses), push the arguments, set DS to our own data (idata), call the GOC
; function. The GOC functions expect the Pascal calling convention and DS =
; idata.
ASM     segment resource
        assume cs:ASM

; Export: DS:SI points to the ExportFrame and is passed to EXPORTPROCEDURE
; (exptproc.goc), which writes the DOCX. AX = TransError, as expected by
; Impex.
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

; Import: DS:SI (ImportFrame) and the address of the local VMChain variable
; _vmc are passed as arguments; IMPORTPROCEDURE writes the transfer chain to
; _vmc. FloatInit provides a float stack of 25 entries (FLOAT_STACK_GROW, as
; in the JPEG translator) for ijgjpeg, followed by FloatExit. The return
; value (DX:AX) is saved across FloatExit and moved to where Impex expects
; it: BX = error code, DX:CX = VMChain of the transfer item.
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
          mov     ax,25                 ; float stack for ijgjpeg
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

; File detection. SI (FileHandle) is passed to GETFORMAT (imptproc.goc),
; whose return value (number of the format or NO_IDEA_FORMAT) is moved to
; CX; AX becomes 0, as expected by Impex. Return by retf (far call by
; Impex).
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
; (DX = 0) and nothing to initialise. They have to exist and be exported,
; because Impex calls them for every translator library.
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

; The list of formats that Impex displays in the file selector. For each
; format: name chunk, mask chunk (file pattern), no UI object (D_OPTR 0),
; two zero words (reserved) and the capabilities: 08000h means import only,
; 0C000h import and export. The list ends with a zero word. Two formats:
; DOCX and the old DOC (Word 97 to 2003). Their order matters, GetFormat
; (imptproc.goc) returns the number: 0 = DOCX, 1 = DOC.
InfoResource    segment lmem LMEM_TYPE_GENERAL,mask LMF_IN_RESOURCE

; Format 1: "Microsoft Word (DOCX)", mask *.doc, import and export. Format
; 2: "Microsoft Word (DOC)", mask *.doc, import only. See the comments at
; the masks below.
infoTable       dw      fmt_1_name,fmt_1_mask
                D_OPTR  0
                dw      0,0
                dw      0C000h          ; import and export
                dw      fmt_2_name,fmt_2_mask
                D_OPTR  0
                dw      0,0
                dw      08000h          ; import only
                dw      0               ; no more formats

fmt_1_name      chunk   char
        char    "Microsoft Word (DOCX)",0
fmt_1_name      endc

; On export the mask also supplies the extension of the new file. Impex only
; allows DOS names (8.3) there and rejects ".DOCX", hence "*.doc". Word
; recognises the format anyway; on a PC the file can be renamed.
fmt_1_mask      chunk   char
        char    "*.doc",0
fmt_1_mask      endc

; In DOS (8.3) a DOCX file also has the extension .DOC. This does no harm:
; files are read according to their content, whichever of the two formats
; has been chosen.
fmt_2_name      chunk   char
        char    "Microsoft Word (DOC)",0
fmt_2_name      endc

fmt_2_mask      chunk   char
        char    "*.doc",0
fmt_2_mask      endc

InfoResource    ends

; Fixed segment for the error handler. SetDefaultConvention switches to the
; C calling convention for this routine, SetGeosConvention switches back at
; the end. For why it has to be fixed see the warning at the routine.
ASM_FIXED               segment

        SetDefaultConvention

; _set_error_handler: saves the processor state of the caller, so that
; ijgjpeg can jump back there after a decoding error (like setjmp). It
; allocates and locks memory for the ErrorHandlerContext, fills in registers
; and return address from the stack frame (BP, IP, CS of the caller), the
; stack pointer at the return and the stack bottom (TPD_stackBot), unlocks
; the memory and returns the handle through the pointer passed.
;
; Returns 0 = handler set, the import goes on; -1 = ijgjpeg has jumped back
; here after an error (jmp_to_error_handler), the caller cleans up; 1 = out
; of memory, no context set (null handle), so that DecodeJpeg can skip the
; image instead of going on with an empty context.
;
; WARNING: THIS ROUTINE MUST BE LOCATED IN A FIXED RESOURCE! Otherwise RCI
; would destroy the return mechanism (original: JPEG translator,
; mainManager.asm).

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

ASM_FIXED               ends
