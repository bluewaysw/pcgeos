##############################################################################
#
# PROJECT:      Tools and Debugging Routines
# PROJECT:      Tools und Debugging Routinen
#               Local Makefile
# FILE:         LOCAL.MK
#               Copyright (c) by RABE-Soft 02/2011
#
# AUTHOR:       Rainer Bettsteller
#
##############################################################################


# XGOCFLAGS are passed to the GOC preprocessor
# XGOCFLAGS werden an dan GOC-Pre-Prozessor übergeben
# Libraries require the -L flag
# Libraries erfordern unbedingt das -L Flag
XGOCFLAGS = -L rstdl



# Do not create an EC version - Do not Create any EC version
# Keine EC-Version anlegen - Do not Create any EC version
# NO_EC = 1


# XCCOMFLAGS are passed to the C compiler
# XCCOMFLAGS werden an den C-Compiler übergeben

# LINKFLAGS are passed to the GLUE linker
# LINKFLAGS werden an den GLUE-Linker übergeben

# Create a Copyrigth-notice
LINKFLAGS += -N "(c) by RABE-Soft 2011/2011"

#include <$(SYSMAKEFILE)>

