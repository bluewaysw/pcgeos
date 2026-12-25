##############################################################################
#
# PROJECT:    PC/GEOS
# MODULE:     Native PDF Translation Library
# FILE:       pdf.gp
#
# AUTHOR:     Codex/MeyerK, Nov 2026
#
# REVISION HISTORY:
#     Name            Date        Description
#     ----            ----        -----------
#     Codex/MeyerK    11/07/26    Add GeoWorks-style module header.
#
# DESCRIPTION:
#     Geode parameters for the streaming PDF 1.5 translation library.
#     Exported symbol order forms the stable C/assembly library ABI.
#
##############################################################################

# Printer backend, not yet a classic ImpEx filter. No Trans* entry points.
# Install in SYSTEM for the printer driver's normal library import.
name pdf.lib
longname "Native PDF Translation"
tokenchars "TLPD"
tokenid 0
type library, single, c-api
library geos
library ansic
library zlib
resource PdfCode code read-only shared
# Append new exports; keep ordinal order stable.
export PDFCREATE
export PDFSTARTPAGE
export PDFSETTRANSFORM
export PDFGSTRING
export PDFENDPAGE
export PDFDESTROY

resource pdfRaster_TEXT code read-only shared
resource pdfFont_TEXT code read-only shared
resource pdfFontInfo_TEXT code read-only shared
resource pdfFontWrite_TEXT code read-only shared
