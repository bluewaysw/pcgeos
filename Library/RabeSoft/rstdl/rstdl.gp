##############################################################################
#
# PROJECT:      Tools and Debugging Routines
# PROJECT:      Tools und Debugging Routinen
# FILE:         RSTDL.GP
#               Copyright (c) by RABE-Soft 02/2011
#
# AUTHOR:       Rainer Bettsteller
#
##############################################################################


# *************** Information for Glue *************** #
# *************** Informationen für Glue *************** #

name        rstdl.lib
type        library, single, c-api
platform    geos201

longname    "RabeSoft Tool & Debug Library"
tokenchars  "BULB"
tokenid     5
usernotes   "Tool und Debugging Library\rInternational Version 1.1.3"

entry	TDLENTRYROUTINE

# *************** Libraries *************** #
# Own libraries must be excluded from the search in the platform files
# using "exempt mylib".
# Eigene Libraries müssen mit "exempt mylib" von der Suche
# in den Platformdateien ausgenommen werden

library	geos
library	ansic
library	ui


# *************** Resources *************** #
# *************** Resourcen *************** #
# Example: resource DATARESOURCE lmem read-only shared data
# Bsp: resource DATARESOURCE lmem read-only shared data


# *************** Exported classes and routines *************** #
# *************** Exportierte Klassen und Routinen *************** #
# Example: export SOMEROUTINE
# Bsp: export SOMEROUTINE

# *************** malloc with zeroing and debugging *************
# *************** malloc mit zeros setzen und debugging *************
export  DEBUGMALLOC
export  DEBUGFREE
export  DEBUGFREEALL


# *************** Debugging routines for HugeArray routines  ***************
# *************** Debugging-Routinen der HugeArray-Routinen  ***************
export  DEBUG_HALOCK
export  DEBUG_HADIRTY
export  DEBUG_HAUNLOCK
export  DEBUG_HARESIZE
export  DEBUG_HAFREEARRAYLIST


# *************** MemBlock debugging routines  ******************************
# *************** MemBlock Debugging Routinen  ******************************

export  DEBUG_MEMALLOC
export  DEBUG_MEMLOCK
export  DEBUG_MEMDEREF
export  DEBUG_MEMUNLOCK
export  DEBUG_MEMFREE
export  DEBUG_MEMFREEREGISTERLIST

export  DEBUG_LMEMDEREF
export  DEBUG_LMEMDEREFHANDLES

# *************** VM block debugging routines  ******************************
# *************** VM-Block Debugging Routinen  ******************************

export  DEBUG_VMLOCK
export  DEBUG_VMUNLOCK


# *************** Error-tracking log file routines  ******************************
# *************** Fehlertracking Logfile Routinen  ******************************

incminor
export	DEBUG_CLEARLOG
export	DEBUG_WRITETOLOG
export	DEBUG_WRITETOLOG2

incminor
export	DEBUG_WRITETOLOG1
export	DEBUG_WRITETOLOG1DW
export	DEBUG_WRITETOLOG2DW

# *************** MemReAlloc implemented  ******************************
# *************** MemReAlloc implementiert  ******************************

incminor
export  DEBUG_MEMREALLOC


incminor
export TDLSETDEBUGTEXT


# *********** end of file RSTDL.GP *******************


