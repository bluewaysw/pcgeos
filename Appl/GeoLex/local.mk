##############################################################################
#
# PROJECT:      GeoLex
# FILE:         local.mk
#
# AUTHOR:       Codex/MeyerK
#
# DESCRIPTION:
#       Component-specific build configuration for the GeoLex geode.
#
##############################################################################

GEODE           = geolex

# Build the localization VM file (.vm) as part of every build so the
# resource editor can translate strings.  sun.geode.mk only builds .vm
# on the "full" target; this adds it to the default target.
.MAIN		:: $(GEODE).vm

#include <$(SYSMAKEFILE)>
