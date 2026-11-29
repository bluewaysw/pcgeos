##############################################################################
#
#       GeoLex - native PC/GEOS reader for CompLex .AND dictionaries
#
# PROJECT:      GeoLex
# MODULE:       geolex
# FILE:         geolex.gp
#
# AUTHOR:       Codex/MeyerK
#
# DESCRIPTION:
#       Geode definitions for the GeoLex dictionary reader.
#
##############################################################################
#
# Permanent name
#
name    geolex.app
#
# Long name
#
longname "Bookshelf for GEOS"
#
# DB Token
#
tokenchars "gbks"
tokenid 10
usernotes ""
#
# Heapspace: rough non-discardable memory usage of the application.
# The decoder keeps about 16KB in blocks per open book plus statics.
#
heapspace 12000
#
# Specify geode type
#
type    appl, process, single
#
# Specify class name for process
#
class   GeoLexProcessClass
#
# Specify application object
#
appobj  GeoLexApp
#
# Platform: target Breadbox Ensemble (geos201) for compatibility with
# older GEOS libraries, not just the latest NewDeal/GPC libraries.
#
platform geos201
#
# Import library routine definitions
#
library geos
library ui
library ansic
#
# Define resources other than standard discardable code
#
resource AppResource ui-object
resource Interface   ui-object
resource AppIconResource read-only data shared
resource StringsResource lmem read-only shared
