########################################################################
#
#                       Copyright FreeGEOS-Project
#               Portions Copyright (c) GlobalPC 1999
# 
#       Licensed under the Apache License, Version 2.0 (the "License");
#       you may not use this file except in compliance with the License.
#       You may obtain a copy of the License at
# 
#           http://www.apache.org/licenses/LICENSE-2.0
# 
#  PROJECT:       FreeGEOS
#  MODULE:        PDF Viewer
#  FILE:          pdfvu.gp
# 
#  AUTHOR:        Jirka Kunze: 18.08.2026
# 
#  REVISION HISTORY:
#       Date      Name      Description
#       ----      ----      -----------
#       3/31/99   mevissen  Initial version (GlobalPC).
#       18.08.26  JK        Relicensed under Apache 2.0, cleanup.
# 
#  DESCRIPTION:
#       PDF code ported from xpdf (source from //www.foolabs.com/xpdf)
########################################################################

name pdfvu.app

longname "PDF Viewer"

type	appl, process, single

class	PDFProcessClass

appobj	PDFApp

tokenchars "PDFV"
tokenid 0


heapspace 70k
stack 5000

library	geos
library ui
library ansic
library spool
library zlib
library ijgjpeg


# Keep all existing resource IDs. Append new resources after this list.
nosort
# JPEG error recovery requires this fixed code resource.
resource ASM_FIXED code read-only shared fixed
resource catalog_TEXT code read-only shared
resource xref_TEXT code read-only shared
resource XRefStrm code read-only shared
resource XRefOpen code read-only shared
resource pdfEngine_TEXT code read-only shared
resource PdfLink code read-only shared
resource gfxState_TEXT code read-only shared
resource GfxColor code read-only shared
resource page_TEXT code read-only shared
resource parser_TEXT code read-only shared
resource lexer_TEXT code read-only shared
resource obj_TEXT code read-only shared
resource dctStream_TEXT code read-only shared
resource dict_TEXT code read-only shared
resource array_TEXT code read-only shared
resource CIDFont code read-only shared
resource GFXPath code read-only shared
resource GFXImage code read-only shared
resource GFXText code read-only shared
resource GFXShade code read-only shared
resource GFXCore code read-only shared
resource stream_TEXT code read-only shared
resource FlateStream code read-only shared
resource stream code read-only shared
resource CCITTFaxStream code read-only shared
resource RunLengthStream code read-only shared
resource LZWStream code read-only shared
resource ASCIIHexStream code read-only shared
resource StreamSetup code read-only shared
resource gfxFont_TEXT code read-only shared
resource PdfText code read-only shared
resource crypt_TEXT code read-only shared
resource pdfvu_TEXT code read-only shared
resource gstr_TEXT code read-only shared
resource gmem_TEXT code read-only shared
resource OPTABLE lmem read-only shared
resource FAXCODES lmem read-only shared
resource ENCODINGS lmem read-only shared
resource ENCODINGNAMES lmem read-only shared
resource WIDTHS lmem
resource CRYPTDATA lmem read-only shared
resource AppSCIconResource lmem read-only shared
resource AppTCIconResource lmem read-only shared
resource AppResource ui-object
resource Interface ui-object
resource DocumentUI object
resource DisplayUI object shared read-only
resource StringResource lmem

resource GFXSupport code read-only shared


export PDFDocumentClass
export PDFDocumentControlClass
export PDFImageInteractionClass
export PDFPageControlClass
export PDFPasswordTextClass