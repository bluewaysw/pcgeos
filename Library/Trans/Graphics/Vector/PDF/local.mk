##############################################################################
#
# PROJECT:    PC/GEOS
# MODULE:     Native PDF Translation Library
# FILE:       local.mk
#
# AUTHOR:     Codex/MeyerK, Nov 2026
#
# REVISION HISTORY:
#     Name            Date        Description
#     ----            ----        -----------
#     Codex/MeyerK    11/07/26    Add GeoWorks-style module header.
#
# DESCRIPTION:
#     Use standard PC/GEOS makefile rules for the PDF library.
#
##############################################################################

# Keep the original C resource order when mkmf finds sources in another order.
# Append the native raster module after the existing objects.
OBJS = pdfWriter.obj pdfShape.obj pdfImage.obj pdfBitmap.obj pdfGeos.obj pdfStream.obj pdfRaster.obj pdfFont.obj

#include <$(SYSMAKEFILE)>
