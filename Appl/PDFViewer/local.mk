#
#	Local makefile for: PDFViewer
#

GEODE = pdfvu
.PATH.ui	: UI Document $(INSTALL_DIR)/UI $(INSTALL_DIR)/Document
.PATH.uih	: UI Document $(INSTALL_DIR)/UI $(INSTALL_DIR)/Document
UICFLAGS	+= -IUI -I$(INSTALL_DIR)/UI 

ASMFLAGS	+= -Wall

# The view code depends on this to orient the view properly.
#
CCOMFLAGS   += -DUSE_FULL_PAGE_ATTRS

# Enable the ability to copy a page to the clipboard.
#
GOCFLAGS    += -DCOPY_PAGE
CCOMFLAGS   += -DCOPY_PAGE


# Keep the existing object order when mkmf sorts source names.
OBJS = JpegErr.obj catalog.obj xref.obj pdfEngine.obj gfxState.obj page.obj \
       parser.obj lexer.obj obj.obj dctStream.obj dict.obj array.obj \
       cidFont.obj gfx.obj stream.obj gfxFont.obj crypt.obj pdfvu.obj \
       gstr.obj gmem.obj
EOBJS := $(OBJS:S,.obj$,.eobj,g)
GOBJS := $(OBJS:S,.obj$,.gobj,g)

#include <$(SYSMAKEFILE)>
