pdfBitmap.obj \
pdfBitmap.eobj: pdfBitmap.h pdfImage.h pdfWriter.h geos.h
pdfGeos.obj \
pdfGeos.eobj: geos.h ec.h heap.h lmem.h system.h geode.h graphics.h \
                fontID.h font.h color.h gstring.h char.h pdfWriter.h \
                pdfBitmap.h pdfImage.h
pdfImage.obj \
pdfImage.eobj: pdfImage.h pdfWriter.h geos.h
pdfShape.obj \
pdfShape.eobj: pdfWriter.h geos.h graphics.h fontID.h font.h color.h
pdfWriter.obj \
pdfWriter.eobj: pdfWriter.h geos.h resource.h
pdfRaster.obj \
pdfRaster.eobj: geos.h heap.h graphics.h fontID.h font.h color.h gstring.h \
                file.h vm.h lmem.h hugearr.h win.h Ansi/string.h \
                pdfBitmap.h pdfImage.h pdfWriter.h
pdfStream.obj \
pdfStream.eobj: geos.def resource.def heap.def graphics.def fontID.def \
                font.def color.def Internal/gstate.def lmem.def \
                Internal/tmatrix.def Internal/fontDr.def driver.def \
                file.def char.def ec.def Internal/streamDr.def

pdfEC.geo pdf.geo : geos.ldf ansic.ldf 