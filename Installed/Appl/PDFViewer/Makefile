#
# THIS FILE HAS BEEN GENERATED AUTOMATICALLY.
#
# If you edit it, you will lose your changes, should it be regenerated.
#
GEODE           = pdfviewer
MAIN            = array.c catalog.c cidFont.c dctStream.c dict.c gfxState.c\
                  lexer.c obj.c page.c parser.c pdfEngine.c xref.c\
                  crypt.goc gfx.goc gfxFont.goc stream.goc
UI              = pdfvu.goc
JPEGERR         = jpegerrManager.asm
UTIL            = gmem.c gstr.c
UI_TO_RDFS      =
OBJS            = array.obj catalog.obj cidFont.obj dctStream.obj dict.obj\
                  gfxState.obj lexer.obj obj.obj page.obj parser.obj\
                  pdfEngine.obj xref.obj crypt.obj gfx.obj gfxFont.obj\
                  stream.obj pdfvu.obj gmem.obj gstr.obj
COMMON          = array.h catalog.h ccitt.goh cidFont.h crypt.h dict.h\
                  gfx.h gfxFont.h gfxFont2.goh gfxState.h gmem.h gstr.h\
                  gtypes.h lexer.h obj.h page.h parser.h pdfEngine.h\
                  pdfGeode.h stream.h xref.h
MODULES         = JpegErr
CMODULES        = main ui util
SRCS            = $(MAIN) $(UI) $(JPEGERR) $(UTIL) $(COMMON)
LOBJS           =

SYSMAKEFILE     = geode.mk

#include <geos.mk>
#include <gpath.mk>

#if exists(local.mk)
#include "local.mk"
#else
#include <$(SYSMAKEFILE)>
#endif

#if exists($(DEPFILE))
#include "$(DEPFILE)"
#endif
