#
# THIS FILE HAS BEEN GENERATED AUTOMATICALLY.
#
# If you edit it, you will lose your changes, should it be regenerated.
#
GEODE           = spell
IH              = ihCalls.asm ihManager.asm ihConstants.def ihVariables.def
UI              = uiSuggestList.asm thesCtrl.asm uiSpell.asm\
                  uiEditUserDict.asm uiManager.asm uiConstant.def\
                  uiManager.ui uiSpell.ui thesCtrl.ui uiEditUserDict.ui
ICS             = icsManager.asm geos_localmem.asm spellStrings.asm\
                  spell.asm icsThread.asm geos_asmcalls.asm spellC.asm\
                  icsVariable.def icsConstant.def
OPEN            = spellopen.c geosbridge.h openlex.h olz2.h
ET              = thesC.asm etManager.asm thes.asm etVariable.def\
                  etConstant.def
UI_TO_RDFS      = uiManager.ui
OBJS            = spellopen.obj
COMMON          = spellFea.h spellConstant.def spellFeatures.h
MODULES         = IH UI ICS ET
CMODULES        = Open
SRCS            = $(IH) $(UI) $(ICS) $(OPEN) $(ET) $(COMMON)
LOBJS           =
LIBOBJ          = $(DEVEL_DIR)/Include/$(GEODE).ldf
LIBNAME         = spell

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
