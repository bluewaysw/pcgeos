##############################################################################
#
# PROJECT:
# FILE:         IDETOOLS.GP
#               Copyright (c) by RABE-Soft 05/2019
#
# AUTHOR:       Rainer Bettsteller
#
##############################################################################


# *************** Information for Glue *************** #
# *************** Informationen für Glue *************** #

name        idetools.lib
type        library, single
platform    geos201

longname    "R-BASIC IDE Tools"
tokenchars  "FL52"
tokenid     0
usernotes   "IDE Tool Library for R-BASIC\rEnglish Version 1.0.3"



# *************** Libraries *************** #
# Custom libraries must be excluded from platform files using
# "exempt mylib".
#
# Eigene Libraries müssen mit "exempt mylib" von der Suche
# in den Platformdateien ausgenommen werden

library	geos
library	ansic
library	ui


# *************** Resources *************** #
# *************** Resourcen *************** #
# Bsp: resource DATARESOURCE 	lmem read-only shared data
resource ErrorMessageResource 	lmem read-only shared
resource ErrorMessageResource2 	lmem read-only shared

resource QuickCodeResource1	 	lmem read-only shared
resource QuickCodeResource2	 	lmem read-only shared
resource QuickCodeResource3	 	lmem read-only shared
resource QuickCodeResource4	 	lmem read-only shared

resource QuickProgUIResource 	lmem read-only shared
resource QuickDocumentCodeResource1	 	lmem read-only shared
resource QuickDocumentCodeResource2	 	lmem read-only shared
resource QuickDocumentCodeResource3	 	lmem read-only shared
resource QuickDocumentCodeResource4	 	lmem read-only shared
resource QuickDocumentCodeResource5	 	lmem read-only shared
resource QuickDocumentCodeResource6	 	lmem read-only shared
resource QuickDocumentCodeResource7	 	lmem read-only shared
resource QuickDocumentCodeResource8	 	lmem read-only shared


# *************** Exported classes and routines *************** #
# *************** Exportierte Klassen und Routinen *************** #
# Bsp: export SOMEROUTINE




# Quick-Coding: Basic text-construction routines
# Quick-Coding: Basis Routinen Textkonstruktion
export IDETOOLCONSTRUCTCODETEXT
export IDETOOLEXPANDCODETEXT
export IDETOOLREPLACECODEINTEXT
export IDETOOLCOPYCODETEXT

# Quick-Coding: New object
# Quick-Coding: Neues Objekt
export IDETOOLFINDNEWOBJECTTEXT
export IDETOOLFINDEXTENDEDOBJECTTEXT

# Quick-Coding: Code fragments
# Quick-Coding: Codefragmente
export IDETOOLFINDNEWCODETEXT
export IDETOOLFINDNEWUITEXT
export IDETOOLFINDNEWUITOPOBJ
export IDETOOLFINDNEWHANDLERTEXT

# Quick-Coding: Complex program UI
# Quick-Coding: Komplexe Programm UI
export IDETOOLFINDPRIMARYCHILDRENMAIN
export IDETOOLFINDOBJECTCHILDRENLIST
export IDETOOLFINDFILEMENUCHILDREN
export IDETOOLFINDCUICHUNK

# Manuals: list and table of contents
# Handbücher: Liste und Inhaltsverzeichnis
export IDETOOLMANUALGETMANUALOPTR
export IDETOOLGETMANUALCONTENT
export IDETOOLGETMANUALPATH

# Document-Interface: Code
export IDETOOLFINDDOCCODETEXTCHUNK
export IDETOOLFINDDOCINTERFACEBUTTONHANDLERTEXT
export IDETOOLFINDDOCINTERFACEDECLTEXT
export IDETOOLFINDDOCUPDATEBUTTONSCODETEXT
export IDETOOLFINDSTARTUPHANDLERTEXT
export IDETOOLFINDEXITHANDLERTEXT
export IDETOOLFINDCOMMONNONVIEWERTEXT
export IDETOOLFINDEXTFILEOPERATIONSTEXT
export IDETOOLFINDDOCCOMMANCODETEXT
export IDETOOLFINDDOCNEWCODETEXT
export IDETOOLFINDDOCOPENCODETEXT

# Document-Interface: UI
export IDETOOLFINDDOCINTERFACEMENUBUTTONSUITEXT
export IDETOOLFINDDOCINTERFACETOOLBUTTONSUITEXT
export IDETOOLFINDDOCGUARDIANUITEXT

# Error-code texts
# FehlerCodes Texte
export TOOLGETCOMPILERERRORTEXT
export TOOLGETPATCHERROROPTR
export TOOLGETFLOWSTACKERROROPTR

# *********** end of file IDETOOLS.GP *******************


