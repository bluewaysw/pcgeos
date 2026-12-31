COMMENT @----------------------------------------------------------------------

	Copyright (c) Berkeley Softworks 1992 -- All Rights Reserved

PROJECT:	PC GEOS
MODULE:		GeoWrite
FILE:		documentImpex.asm

REVISION HISTORY:
	Name	Date		Description
	----	----		-----------
	Tony	3/92		Initial version

DESCRIPTION:
	This file contains the track scrolling code

	$Id: documentImpex.asm,v 1.1 97/04/04 15:56:38 newdeal Exp $

------------------------------------------------------------------------------@

DocMiscFeatures segment resource

COMMENT @----------------------------------------------------------------------

MESSAGE:	WriteDocumentImport -- MSG_GEN_DOCUMENT_IMPORT
						for WriteDocumentClass

DESCRIPTION:	Handle a document being imported

PASS:
	*ds:si - instance data
	es - segment of WriteDocumentClass

	ax - The message

	ss:bp - ImpexTranslationParams

RETURN:
	carry - set if error

DESTROYED:
	bx, si, di, ds, es (message handler)

REGISTER/STACK USAGE:

PSEUDO CODE/STRATEGY:

KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:

REVISION HISTORY:
	Name	Date		Description
	----	----		-----------
	Tony	6/12/92		Initial version

------------------------------------------------------------------------------@
WriteDocumentImport	method dynamic	WriteDocumentClass,
						MSG_GEN_DOCUMENT_IMPORT

	call	IgnoreUndoAndFlush
	call	LockMapBlockES
	call	SuspendDocument
	call	VMUnlockES

	; First we must set the page setup for the section

	push	bp
	mov	bx, ss:[bp].ITP_transferVMFile
	mov	ax, ss:[bp].ITP_transferVMChain.high
	call	VMLock				;lock transfer header
	mov	es, ax
	mov	ax, es:TTBH_pageSetup.high	;get page setup block
	call	VMUnlock

	call	VMLock				;lock page setup info
	mov	es, ax
	clr	di				;es:di = page setup info
	call	UpdateFromPSI
	call	VMUnlock
	pop	bp

	; Next we paste in the text

	push	bp
	push	si
	call	GetFirstArticle			;bxsi = article

	mov	cx, ss:[bp].ITP_transferVMFile
	mov	ax, ss:[bp].ITP_transferVMChain.high
	mov	dx, size CommonTransferParams
	sub	sp, dx
	mov	bp, sp
	movdw	ss:[bp].CTP_range.VTR_start, 0
	movdw	ss:[bp].CTP_range.VTR_end, TEXT_ADDRESS_PAST_END
	clr	ss:[bp].CTP_pasteFrame
	mov	ss:[bp].CTP_vmFile, cx
	mov	ss:[bp].CTP_vmBlock, ax

	; Send a msg to the text object to import

	mov	ax, MSG_VIS_TEXT_REPLACE_WITH_TEXT_TRANSFER_FORMAT
	clr	di
	call	ObjMessage

	add	sp, size CommonTransferParams
	
	pop	si
	pop	bp

	; we need to queue our response to avoid latent things on the
	; queue that would force the document dirty after the save

	mov	ax, MSG_WRITE_DOCUMENT_FINISH_IMPORT
	mov	bx, ds:[LMBH_handle]
	mov	dx, size ImpexTranslationParams
	mov	di, mask MF_STACK or mask MF_RECORD
	call	ObjMessage

	mov	cx, di
	clr	dx				;np message flags
	mov	ax, MSG_META_DISPATCH_EVENT
	mov	di, mask MF_FORCE_QUEUE
	call	ObjMessage

	call	LockMapBlockES
	call	UnsuspendDocument
	call	VMUnlockES

	; Set the selection to be the start of the text

	push	si
	call	GetFirstArticle
	mov	ax, MSG_VIS_TEXT_SELECT_START
	clr	di
	call	ObjMessage

	; force the object dirty so that the selection is saved

	push	ds
	call	ObjLockObjBlock
	mov	ds, ax
	call	ObjMarkDirty
	call	MemUnlock
	pop	ds

	pop	si

	call	AcceptUndo

	clc
	ret

WriteDocumentImport	endm

;---

	; pass: *ds:si - doc, return bxsi = article

GetFirstArticle	proc	far
	push	si, ds
	call	LockMapBlockDS
	clr	ax
	mov	si, offset ArticleArray
	call	ChunkArrayElementToPtr
	mov	ax, ds:[di].AAE_articleBlock
	call	VMUnlockDS
	pop	si, ds

	call	WriteVMBlockToMemBlock
	mov_tr	bx, ax
	mov	si, offset ArticleText		;bxsi = article
	ret
GetFirstArticle	endp

COMMENT @----------------------------------------------------------------------

FUNCTION:	UpdateFromPSI

DESCRIPTION:	Update the page setup information for the first section
		from a PageSetupInfo structure

CALLED BY:	INTERNAL

PASS:
	*ds:si - document
	es:di - PageSetupInfo

RETURN:
	none

DESTROYED:
	none

REGISTER/STACK USAGE:

PSEUDO CODE/STRATEGY:

KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:

REVISION HISTORY:
	Name	Date		Description
	----	----		-----------
	Tony	10/18/92		Initial version

------------------------------------------------------------------------------@
UpdateFromPSI	proc	near	uses ax, bx, cx, dx, si, di, bp, es
	.enter

	; change the page size

	sub	sp, size PageSizeReport
	mov	bp, sp
	clr	ax
	mov	ss:[bp].PSR_width.high, ax
	mov	ss:[bp].PSR_height.high, ax

	mov	ax, es:[di].PSI_pageSize.XYS_width
	call	forcePageDimensionLegal
	mov	ss:[bp].PSR_width.low, ax
	mov	ax, es:[di].PSI_pageSize.XYS_height
	call	forcePageDimensionLegal
	mov	ss:[bp].PSR_height.low, ax

	mov	ax, es:[di].PSI_layout
	mov	ss:[bp].PSR_layout, ax
	mov	ax, MSG_PRINT_REPORT_PAGE_SIZE
	call	ObjCallInstanceNoLock
	add	sp, size PageSizeReport

	mov	bp, di				;es:bp = PageSetupInfo
	push	ds
	push	es
	call	LockMapBlockES
	clr	ax
	call	SectionArrayEToP_ES		;es:di = section array
	pop	ds				;ds = page setup block

	mov	ax, ds:[bp].PSI_numColumns
	tst	ax
	jnz	10$
	inc	ax
10$:
	cmp	ax, MAXIMUM_NUMBER_OF_COLUMNS
	jbe	20$
	mov	ax, MAXIMUM_NUMBER_OF_COLUMNS
20$:
	mov	es:[di].SAE_numColumns, ax

	mov	ax, ds:[bp].PSI_columnSpacing
	cmp	ax, MINIMUM_COLUMN_SPACING
	jae	30$
	mov	ax, MINIMUM_COLUMN_SPACING
30$:
	cmp	ax, MAXIMUM_COLUMN_SPACING
	jbe	40$
	mov	ax, MAXIMUM_COLUMN_SPACING
40$:
	mov	es:[di].SAE_columnSpacing, ax

	mov	ax, ds:[bp].PSI_leftMargin
if _DWP
	mov	bx, MINIMUM_LEFT_MARGIN_SIZE
endif
	call	forceMarginLegal
	mov	es:[di].SAE_leftMargin, ax

	mov	ax, ds:[bp].PSI_topMargin
if _DWP
	mov	bx, MINIMUM_TOP_MARGIN_SIZE
endif
	call	forceMarginLegal
	mov	es:[di].SAE_topMargin, ax

	mov	ax, ds:[bp].PSI_rightMargin
if _DWP
	mov	bx, MINIMUM_RIGHT_MARGIN_SIZE
endif
	call	forceMarginLegal
	mov	es:[di].SAE_rightMargin, ax

	mov	ax, ds:[bp].PSI_bottomMargin
if _DWP
	mov	bx, MINIMUM_BOTTOM_MARGIN_SIZE
endif
	call	forceMarginLegal
	mov	es:[di].SAE_bottomMargin, ax
	pop	ds

	call	RecalculateSection
	call	VMDirtyES
	call	VMUnlockES			;unlock map block

	.leave
	ret

;---

forceMarginLegal:
if _DWP
	cmp	ax, bx
else
	cmp	ax, MINIMUM_MARGIN_SIZE
endif
	jae	1000$

if _DWP
	mov	ax, bx
else
	mov	ax, MINIMUM_MARGIN_SIZE
endif
1000$:
	cmp	ax, MAXIMUM_MARGIN_SIZE
	jbe	2000$
	mov	ax, MAXIMUM_MARGIN_SIZE
2000$:
	retn

;---

forcePageDimensionLegal:
	cmp	ax, MINIMUM_PAGE_WIDTH_VALUE
	jae	3000$
	mov	ax, MINIMUM_PAGE_WIDTH_VALUE
3000$:
	cmp	ax, MAXIMUM_PAGE_WIDTH_VALUE
	jbe	4000$
	mov	ax, MAXIMUM_PAGE_WIDTH_VALUE
4000$:
	retn

UpdateFromPSI	endp

COMMENT @----------------------------------------------------------------------

MESSAGE:	WriteDocumentFinishImport -- MSG_WRITE_DOCUMENT_FINISH_IMPORT
							for WriteDocumentClass

DESCRIPTION:	Finish importing

PASS:
	*ds:si - instance data
	es - segment of WriteDocumentClass

	ax - The message

	bp - ImpexTranslationParams

RETURN:

DESTROYED:
	bx, si, di, ds, es (message handler)

REGISTER/STACK USAGE:

PSEUDO CODE/STRATEGY:

KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:

REVISION HISTORY:
	Name	Date		Description
	----	----		-----------
	Tony	6/25/92		Initial version

------------------------------------------------------------------------------@
WriteDocumentFinishImport	method dynamic	WriteDocumentClass,
					MSG_WRITE_DOCUMENT_FINISH_IMPORT

	mov	di, offset WriteDocumentClass
	mov	ax, MSG_GEN_DOCUMENT_IMPORT
	GOTO	ObjCallSuperNoLock

WriteDocumentFinishImport	endm

COMMENT @----------------------------------------------------------------------

MESSAGE:	WriteDocumentExport -- MSG_GEN_DOCUMENT_EXPORT
						for WriteDocumentClass

DESCRIPTION:	Export text

PASS:
	*ds:si - instance data
	es - segment of WriteDocumentClass

	ax - The message

	ss:bp - ImpexTranslationParams

RETURN:

DESTROYED:
	bx, si, di, ds, es (message handler)

REGISTER/STACK USAGE:

PSEUDO CODE/STRATEGY:

KNOWN BUGS/SIDE EFFECTS/CAVEATS/IDEAS:

REVISION HISTORY:
	Name	Date		Description
	----	----		-----------
	Tony	6/12/92		Initial version

------------------------------------------------------------------------------@
WriteDocumentExport	method dynamic	WriteDocumentClass,
						MSG_GEN_DOCUMENT_EXPORT

	push	ax, ds:[LMBH_handle], si, es
DWP <	call	DisableTextTransferLimit				>
DWP <	push	ax							>

	push	bp
	mov	bx, ss:[bp].ITP_transferVMFile
	push	bx
	push	si
	mov	dx, size CommonTransferParams
	sub	sp, dx
	mov	bp, sp
	movdw	ss:[bp].CTP_range.VTR_start, 0
	movdw	ss:[bp].CTP_range.VTR_end, TEXT_ADDRESS_PAST_END
	clr	ss:[bp].CTP_pasteFrame
	mov	ss:[bp].CTP_vmFile, bx
	clr	ss:[bp].CTP_vmBlock

	; Send a msg to the text object to export

	call	GetFirstArticle		;bxsi = article
	mov	ax, MSG_VIS_TEXT_CREATE_TRANSFER_FORMAT
	mov	di, mask MF_CALL or mask MF_STACK or mask MF_FIXUP_DS
	call	ObjMessage			;ax = vm block
	add	sp, size CommonTransferParams
	pop	si
	pop	bx				;bx = file

	; Add the document dates, and the header and footer

	call	StoreDocumentDates
	call	AddHeaderFooterInfo

	; Lock down the TextTransferBlockHeader, and add a block that contains
	; the page setup information.

	push	ax
	call	VMLock
	mov	es, ax

	; Allocate a block to hold the PageSetupInfo structure

	clr	ax
	mov	cx, size PageSetupInfo
	call	VMAlloc
	mov	es:[TTBH_pageSetup].high, ax
	clr	es:[TTBH_pageSetup].low
	call	VMDirty
	call	VMUnlock

	; Initialize the PageSetupInfo structure to reflect the first section

	call	VMLock
	push	bp
	mov	es, ax				;es = PageSetupInfo to set
	clr	es:PSI_meta.VMCL_next

	call	LockMapBlockDS
	mov	si, offset SectionArray
	clr	ax
	call	ChunkArrayElementToPtr		;ds:di = section data

	movdw	dxax, ds:MBH_pageSize
	movdw	es:PSI_pageSize, dxax

	mov	ax, ds:MBH_pageInfo
	mov	es:PSI_layout, ax

	mov	ax, ds:[di].SAE_numColumns
	mov	es:PSI_numColumns, ax

	mov	ax, ds:[di].SAE_columnSpacing
	mov	es:PSI_columnSpacing, ax

	mov	ax, ds:[di].SAE_ruleWidth
	call	RuleWidthToPoints
	mov	es:PSI_ruleWidth, ax

	mov	ax, ds:[di].SAE_leftMargin
	mov	es:PSI_leftMargin, ax

	mov	ax, ds:[di].SAE_topMargin
	mov	es:PSI_topMargin, ax

	mov	ax, ds:[di].SAE_rightMargin
	mov	es:PSI_rightMargin, ax

	mov	ax, ds:[di].SAE_bottomMargin
	mov	es:PSI_bottomMargin, ax

	call	VMUnlockDS

	pop	bp
	call	VMDirty
	call	VMUnlock

	; Send message back to export control, notifying it that we're done

	pop	ax	;ax <- VMChain of newly created text transfer format
	pop	bp			; SS:BP <- ImpexTranslationParams
	mov	ss:[bp].ITP_transferVMChain.high, ax
	clr	ss:[bp].ITP_transferVMChain.low

	mov	ss:[bp].ITP_clipboardFormat, CIF_TEXT
	mov	ss:[bp].ITP_manufacturerID, MANUFACTURER_ID_GEOWORKS

	call	ImpexImportExportCompleted

DWP <	pop	ax							>
DWP <	call	ReEnableTextTransferLimit				>
	pop	ax, bx, si, es
	call	MemDerefDS
	mov	di, offset WriteDocumentClass
	GOTO	ObjCallSuperNoLock

WriteDocumentExport	endm

COMMENT @----------------------------------------------------------------------

FUNCTION:	RuleWidthToPoints

DESCRIPTION:	Convert a column rule width to the units used by PageSetupInfo

CALLED BY:	WriteDocumentExport, AddHeaderFooterInfo

PASS:
	ax - rule width (points * 8, 0 for no rules)

RETURN:
	ax - rule width (points), rounded up so that a thin rule does not vanish

DESTROYED:
	none

------------------------------------------------------------------------------@
RuleWidthToPoints	proc	near
	add	ax, 7
	shr	ax
	shr	ax
	shr	ax
	ret
RuleWidthToPoints	endp

COMMENT @----------------------------------------------------------------------

FUNCTION:	AddHeaderFooterInfo

DESCRIPTION:	Add the header and footer to the transfer format that is
		being exported, so that translation libraries can write them

CALLED BY:	WriteDocumentExport

PASS:
	*ds:si - document object
	bx - transfer file
	ax - vm block of the TextTransferBlockHeader of the main text

RETURN:
	TTBH_headerFooter - set (left at 0 if there is no header and footer)
	ds - fixed up

DESTROYED:
	none

PSEUDO CODE/STRATEGY:
	A document can have several sections, each with its own header and
	footer.  We pass on those of the section with most of the text; the
	first section is often just a title page without any.

	The header and footer are GrObj text objects on the master page of
	the section.  They create their transfer format just like the main
	text does.

------------------------------------------------------------------------------@
AddHeaderFooterInfo	proc	near
transferBlock	local	word	push	ax
transferFile	local	word	push	bx
masterPage	local	word
headerObj	local	optr
footerObj	local	optr
info		local	HeaderFooterInfo
	uses	ax, bx, cx, dx, si, di, es
	.enter

	; start out with an empty HeaderFooterInfo on the stack

	segmov	es, ss
	lea	di, info
	mov	cx, size HeaderFooterInfo
	clr	al
	rep	stosb
	mov	info.HFI_meta.VMCT_meta.VMCL_next, VM_CHAIN_TREE
	mov	info.HFI_meta.VMCT_offset, offset HFI_header
	mov	info.HFI_meta.VMCT_count, 2

	; get the page setup of the main section

	call	FindMainSection			;ax = section
	mov	info.HFI_section, ax
	call	LockMapBlockES
	movdw	info.HFI_pageSetup.PSI_pageSize, es:MBH_pageSize, cx
	mov	cx, es:MBH_pageInfo
	mov	info.HFI_pageSetup.PSI_layout, cx
	call	SectionArrayEToP_ES		;es:di = SectionArrayElement
	mov	ax, es:[di].SAE_numColumns
	mov	info.HFI_pageSetup.PSI_numColumns, ax
	mov	ax, es:[di].SAE_columnSpacing
	mov	info.HFI_pageSetup.PSI_columnSpacing, ax
	mov	ax, es:[di].SAE_ruleWidth
	call	RuleWidthToPoints
	mov	info.HFI_pageSetup.PSI_ruleWidth, ax
	mov	ax, es:[di].SAE_leftMargin
	mov	info.HFI_pageSetup.PSI_leftMargin, ax
	mov	ax, es:[di].SAE_topMargin
	mov	info.HFI_pageSetup.PSI_topMargin, ax
	mov	ax, es:[di].SAE_rightMargin
	mov	info.HFI_pageSetup.PSI_rightMargin, ax
	mov	ax, es:[di].SAE_bottomMargin
	mov	info.HFI_pageSetup.PSI_bottomMargin, ax
	mov	ax, es:[di].SAE_masterPages[0]
	mov	masterPage, ax
	call	VMUnlockES

	; find the header and footer objects on the master page

	mov	ax, masterPage
	call	WriteVMBlockToMemBlock
	mov_tr	bx, ax				;bx = master page block
	call	ObjLockObjBlock
	mov	es, ax
	movdw	headerObj, es:[MPBH_header], ax
	movdw	footerObj, es:[MPBH_footer], ax
	call	MemUnlock

	; convert the vm block handles to memory handles

	mov	ax, headerObj.handle
	tst	ax
	jz	haveHeader
	call	WriteVMBlockToMemBlock
	mov	headerObj.handle, ax
haveHeader:
	mov	ax, footerObj.handle
	tst	ax
	jz	haveFooter
	call	WriteVMBlockToMemBlock
	mov	footerObj.handle, ax
haveFooter:

	; let them create their transfer format

	push	si
	movdw	axsi, headerObj
	mov	cx, transferFile
	lea	di, info.HFI_headerBounds
	call	CreateHdrFtrTransferFormat	;ax = vm block or 0
	mov	info.HFI_header.high, ax
	movdw	axsi, footerObj
	mov	cx, transferFile
	lea	di, info.HFI_footerBounds
	call	CreateHdrFtrTransferFormat	;ax = vm block or 0
	mov	info.HFI_footer.high, ax
	pop	si

	or	ax, info.HFI_header.high
	LONG jz	done				;neither has any text

	mov	bx, transferFile
	mov	ax, info.HFI_header.high
	tst	ax
	jz	noHeaderText
	call	StoreDocumentDates
noHeaderText:
	mov	ax, info.HFI_footer.high
	tst	ax
	jz	noFooterText
	call	StoreDocumentDates
noFooterText:

	; copy the HeaderFooterInfo to the transfer file

	clr	ax				;no user id
	mov	cx, size HeaderFooterInfo
	call	VMAlloc				;ax = vm block
	push	ax
	push	bp, ds, si
	segmov	ds, ss
	lea	si, info
	call	VMLock
	mov	es, ax				;es = new block
	clr	di
	mov	cx, size HeaderFooterInfo
	rep	movsb
	call	VMDirty
	call	VMUnlock
	pop	bp, ds, si
	pop	cx				;cx = HeaderFooterInfo block

	; and link it to the header of the main text

	mov	ax, transferBlock
	push	bp
	call	VMLock
	mov	es, ax
	mov	es:[TTBH_headerFooter].high, cx
	clr	es:[TTBH_headerFooter].low
	call	VMDirty
	call	VMUnlock
	pop	bp
done:
	.leave
	ret
AddHeaderFooterInfo	endp

COMMENT @----------------------------------------------------------------------

FUNCTION:	CreateHdrFtrTransferFormat

DESCRIPTION:	Create a text transfer format for a header or footer

CALLED BY:	AddHeaderFooterInfo

PASS:
	ds - document object block (fixed up only)
	^lax:si - header or footer object, ax = 0 if none
	cx - transfer file
	ss:di - Rectangle to fill in

RETURN:
	ax - vm block of TextTransferBlockHeader, or 0 if there is no text
	Rectangle - bounds of the object on the page
	ds - fixed up

DESTROYED:
	bx, cx, dx, si, di

------------------------------------------------------------------------------@
CreateHdrFtrTransferFormat	proc	near	uses	bp
	.enter

	tst	ax
	LONG jz	done
	mov_tr	bx, ax				;^lbx:si = header or footer

	; get the position of the frame on the page

	push	cx				;save transfer file
	push	di				;save Rectangle
	sub	sp, size PointDWFixed
	mov	bp, sp
	mov	dx, size PointDWFixed
	mov	ax, MSG_GO_GET_POSITION
	mov	di, mask MF_CALL or mask MF_STACK or mask MF_FIXUP_DS
	call	ObjMessage
	mov	bp, sp
	mov	ax, ss:[bp].PDF_x.DWF_int.low
	mov	dx, ss:[bp].PDF_y.DWF_int.low
	add	sp, size PointDWFixed
	pop	di
	push	di
	mov	ss:[di].R_left, ax
	mov	ss:[di].R_top, dx

	mov	ax, MSG_GO_GET_SIZE
	mov	di, mask MF_CALL or mask MF_FIXUP_DS
	call	ObjMessage			;dxcx = width, bpax = height
	pop	di
	add	dx, ss:[di].R_left
	mov	ss:[di].R_right, dx
	add	bp, ss:[di].R_top
	mov	ss:[di].R_bottom, bp

	; the text itself is in the ward

	mov	ax, MSG_GOVG_GET_VIS_WARD_OD
	mov	di, mask MF_CALL or mask MF_FIXUP_DS
	call	ObjMessage			;^lcx:dx = text object
	movdw	bxsi, cxdx
	mov	ax, MSG_VIS_TEXT_GET_TEXT_SIZE
	mov	di, mask MF_CALL or mask MF_FIXUP_DS
	call	ObjMessage			;dxax = size
	pop	cx				;cx = transfer file
	or	ax, dx
	jz	done				;no text -> return 0

	mov	dx, size CommonTransferParams
	sub	sp, dx
	mov	bp, sp
	clrdw	ss:[bp].CTP_range.VTR_start
	movdw	ss:[bp].CTP_range.VTR_end, TEXT_ADDRESS_PAST_END
	clr	ss:[bp].CTP_pasteFrame
	mov	ss:[bp].CTP_vmFile, cx
	clr	ss:[bp].CTP_vmBlock
	mov	ax, MSG_VIS_TEXT_CREATE_TRANSFER_FORMAT
	mov	di, mask MF_CALL or mask MF_STACK or mask MF_FIXUP_DS
	call	ObjMessage			;ax = vm block
	add	sp, size CommonTransferParams
done:
	.leave
	ret
CreateHdrFtrTransferFormat	endp

COMMENT @----------------------------------------------------------------------

FUNCTION:	FindMainSection

DESCRIPTION:	Find the section with most of the text

CALLED BY:	AddHeaderFooterInfo

PASS:
	*ds:si - document object

RETURN:
	ax - section number

DESTROYED:
	none

PSEUDO CODE/STRATEGY:
	Add up the characters of the regions of each section.  The regions
	are in the order of the sections.

	If the first section has more text than fits on a title page, it is
	considered the main one: its page setup is what the export has always
	used.

------------------------------------------------------------------------------@
MAX_TITLE_PAGE_CHARS	equ	200

FindMainSection	proc	near
mostChars	local	dword
mainSection	local	word
	uses	bx, cx, dx, si, di, ds
	.enter

	call	GetFirstArticle			;^lbx:si = article
	call	ObjLockObjBlock
	mov	ds, ax

	clr	ax
	clrdw	mostChars, ax
	mov	mainSection, ax

	mov	si, ds:[ArticleRegionArray]	;ds:si = ChunkArrayHeader
	mov	cx, ds:[si].CAH_count
	jcxz	done
	add	si, ds:[si].CAH_offset		;ds:si = first region

sectionLoop:
	mov	di, ds:[si].VLTRAE_section	;di = section
	clr	ax, dx				;dxax = characters in section
regionLoop:
	adddw	dxax, ds:[si].VLTRAE_charCount
	add	si, size ArticleRegionArrayElement
	dec	cx
	jz	sectionEnd
	cmp	di, ds:[si].VLTRAE_section
	je	regionLoop
sectionEnd:
	cmpdw	dxax, mostChars
	jbe	next
	movdw	mostChars, dxax
	mov	mainSection, di
next:
	tst	di				;first section?
	jnz	notFirst
	tst	dx
	jnz	done				;first section is big enough
	cmp	ax, MAX_TITLE_PAGE_CHARS
	ja	done
notFirst:
	tst	cx
	jnz	sectionLoop
done:
	call	MemUnlock
	mov	ax, mainSection

	.leave
	ret
FindMainSection	endp

COMMENT @----------------------------------------------------------------------

FUNCTION:	StoreDocumentDates

DESCRIPTION:	Store the creation and modification date of the document in
		the date variables of a text transfer format

CALLED BY:	WriteDocumentExport, AddHeaderFooterInfo

PASS:
	*ds:si - document object
	bx - transfer file
	ax - vm block of the TextTransferBlockHeader

RETURN:
	none

DESTROYED:
	none

PSEUDO CODE/STRATEGY:
	A variable of type VTVT_STORED_DATE_TIME has its FileDate and
	FileTime in VTGV_privateData, behind the format.  For the creation
	and modification date these two words are not used, because we get
	the date from the document when drawing it.  A translation library
	cannot do that, so fill them in for it.

------------------------------------------------------------------------------@
StoreDocumentDates	proc	near
	class	WriteDocumentClass
creationDate	local	FileDateAndTime
modificationDate local	FileDateAndTime
	uses	ax, bx, cx, dx, si, di, ds, es
	.enter

	push	ax, bx

	; get the dates, see GetCreationTime and GetModificationTime

	mov	di, ds:[si]
	add	di, ds:[di].GenDocument_offset
	mov	bx, ds:[di].GDI_fileHandle
	segmov	es, ss
	lea	di, creationDate
	mov	cx, size creationDate
	mov	ax, FEA_CREATION
	call	FileGetHandleExtAttributes
	jnc	gotCreation
	clr	creationDate.FDAT_date		;unknown
	clr	creationDate.FDAT_time
gotCreation:
	call	LockMapBlockDS
	mov	ax, ds:[MBH_revisionStamp].FDAT_date
	mov	modificationDate.FDAT_date, ax
	mov	ax, ds:[MBH_revisionStamp].FDAT_time
	mov	modificationDate.FDAT_time, ax
	call	VMUnlockDS

	pop	ax, bx

	; find the graphic elements, which include the variables

	push	bp
	call	VMLock
	mov	ds, ax
	mov	ax, ds:[TTBH_graphicElements].high
	call	VMUnlock
	pop	bp
	tst	ax
	jz	done

	push	bp
	call	VMLock
	mov	dx, bp				;dx = memory handle
	pop	bp
	mov	ds, ax
	mov	si, ds:[VM_ELEMENT_ARRAY_CHUNK]	;ds:si = ChunkArrayHeader
	mov	cx, ds:[si].CAH_count
	jcxz	unlock
	mov	bx, ds:[si].CAH_elementSize
	add	si, ds:[si].CAH_offset		;ds:si = first element

elementLoop:
	cmp	ds:[si].REH_refCount.WAAH_high, EA_FREE_ELEMENT
	je	next
	cmp	ds:[si].VTG_type, VTGT_VARIABLE
	jne	next
	cmp	ds:[si].VTG_data.VTGD_variable.VTGV_manufacturerID,
						MANUFACTURER_ID_GEOWORKS
	jne	next
	lea	di, creationDate
	cmp	ds:[si].VTG_data.VTGD_variable.VTGV_type,
						VTVT_CREATION_DATE_TIME
	je	store
	lea	di, modificationDate
	cmp	ds:[si].VTG_data.VTGD_variable.VTGV_type,
						VTVT_MODIFICATION_DATE_TIME
	jne	next
store:
	mov	ax, ss:[di].FDAT_date
	mov	{word} ds:[si].VTG_data.VTGD_variable.VTGV_privateData[2], ax
	mov	ax, ss:[di].FDAT_time
	mov	{word} ds:[si].VTG_data.VTGD_variable.VTGV_privateData[4], ax
next:
	add	si, bx
	loop	elementLoop

unlock:
	push	bp
	mov	bp, dx
	call	VMDirty
	call	VMUnlock
	pop	bp
done:
	.leave
	ret
StoreDocumentDates	endp


if	_DWP

COMMENT @%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
		DisableTextTransferLimit
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

SYNOPSIS:	Disable (well, sort of) the text transfer limit

CALLED BY:	WriteDocumentExport

PASS:		Nothing

RETURN:		AX	= Returns the original limit (AX=ffff means no limit)

DESTROYED:	Nothing

PSEUDO CODE/STRATEGY:
		Set the limit high enough so as to not be a factor

KNOWN BUGS/SIDE EFFECTS/IDEAS:

REVISION HISTORY:
		Name	Date		Description
		----	----		-----------
		Don	6/ 2/95		Initial version

%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%@

limitCategory	char	"text", 0
limitKey	char	"transferLimit", 0

DisableTextTransferLimit	proc	near
		uses	cx, dx, bp, si, ds
		.enter
	;
	; Get the original limit, and set a new one
	;
		mov	ax, 0xffff
		segmov	ds, cs, cx
		mov	si, offset limitCategory
		mov	dx, offset limitKey
		call	InitFileReadInteger
		mov	bp, 50			; new limit just for export
		call	InitFileWriteInteger
	
		.leave
		ret
DisableTextTransferLimit	endp


COMMENT @%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
		ReEnableTextTransferLimit
%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%

SYNOPSIS:	Restore the text transfer limit

CALLED BY:	WriteDocumentExport

PASS:		AX	= Original limit (AX=ffff means no limit)

RETURN:		Nothing

DESTROYED:	AX

PSEUDO CODE/STRATEGY:
		Set the limit high enough so as to not be a factor

KNOWN BUGS/SIDE EFFECTS/IDEAS:

REVISION HISTORY:
		Name	Date		Description
		----	----		-----------
		Don	6/ 2/95		Initial version

%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%@

ReEnableTextTransferLimit	proc	near
		uses	cx, dx, bp, si, ds
		.enter
	;
	; Restore the original limit, or nuke the key if there was no limit
	;
		segmov	ds, cs, cx
		mov	si, offset limitCategory
		mov	dx, offset limitKey
		cmp	ax, 0xffff
		je	deleteEntry
		mov_tr	bp, ax
		call	InitFileWriteInteger
done:	
		.leave
		ret
deleteEntry:
		call	InitFileDeleteEntry
		jmp	done
ReEnableTextTransferLimit	endp
endif

DocMiscFeatures ends
