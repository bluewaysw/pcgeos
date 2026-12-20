zlibtest.obj \
zlibtest.eobj: stdapp.goh object.goh ui.goh Objects/metaC.goh \
                Objects/inputC.goh Objects/clipbrd.goh \
                Objects/uiInputC.goh iacp.goh Objects/winC.goh \
                Objects/gProcC.goh alb.goh Objects/processC.goh \
                Objects/visC.goh Objects/vCompC.goh Objects/vCntC.goh \
                Objects/gAppC.goh Objects/genC.goh Objects/gInterC.goh \
                Objects/gPrimC.goh Objects/gDispC.goh Objects/gTrigC.goh \
                Objects/gViewC.goh Objects/gTextC.goh Objects/vTextC.goh \
                Objects/gCtrlC.goh gcnlist.goh spool.goh \
                Objects/gFSelC.goh Objects/gGlyphC.goh \
                Objects/gDocCtrl.goh Objects/gDocGrpC.goh \
                Objects/gDocC.goh Objects/gContC.goh Objects/gDCtrlC.goh \
                Objects/gEditCC.goh Objects/gBoolGC.goh \
                Objects/gItemGC.goh Objects/gDListC.goh \
                Objects/gItemC.goh Objects/gBoolC.goh \
                Objects/gGadgetC.goh Objects/gToolCC.goh \
                Objects/gValueC.goh Objects/gToolGC.goh \
                Objects/helpCC.goh
zlibtest.obj \
zlibtest.eobj: geos.h heap.h geode.h resource.h ec.h object.h lmem.h \
                graphics.h fontID.h font.h color.h gstring.h timer.h vm.h \
                dbase.h localize.h Ansi/ctype.h timedate.h file.h \
                sllang.h system.h geoworks.h chunkarr.h Objects/helpCC.h \
                disk.h drive.h input.h char.h hwr.h win.h uDialog.h \
                Objects/gInterC.h Objects/Text/tCommon.h stylesh.h \
                driver.h thread.h print.h Internal/spoolInt.h serialDr.h \
                parallDr.h hugearr.h fileEnum.h ztinternal.h Ansi/stdio.h \
                Ansi/string.h zlib.h zconf.h sysstats.h
ztextend.obj \
ztextend.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztbasic.obj \
ztbasic.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztbench.obj \
ztbench.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztref.obj \
ztref.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztprofiles.obj \
ztprofiles.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztinflate.obj \
ztinflate.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztdeflate.obj \
ztdeflate.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztgzip.obj \
ztgzip.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ztmemory.obj \
ztmemory.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h \
                ../../../Library/Breadbox/zlib/zmemory.h
ztgzextra.obj \
ztgzextra.eobj: ztinternal.h geos.h heap.h file.h thread.h object.h \
                geode.h lmem.h ec.h timer.h Ansi/stdio.h Ansi/string.h \
                zlib.h zconf.h sysstats.h
ZMEMORY.obj \
ZMEMORY.eobj: ../../../Library/Breadbox/zlib/ZMEMORY.c \
                ../../../Library/Breadbox/zlib/zmemory.h geos.h heap.h \
                zlib.h zconf.h file.h ec.h resource.h timer.h \
                Ansi/stdlib.h Ansi/string.h

zlibtestEC.geo zlibtest.geo : geos.ldf ui.ldf ansic.ldf zlib.ldf 