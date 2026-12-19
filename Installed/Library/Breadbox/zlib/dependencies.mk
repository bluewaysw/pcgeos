INFLATE.obj \
INFLATE.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h zlibconf.h \
                resource.h Ansi/string.h Ansi/stdlib.h heap.h inftrees.h \
                inflate.h inffast.h
DEFLATE.obj \
DEFLATE.eobj: deflate.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                zlibconf.h resource.h Ansi/string.h Ansi/stdlib.h
DEFINIT.obj \
DEFINIT.eobj: deflate.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                zlibconf.h resource.h Ansi/string.h Ansi/stdlib.h
CRC32.obj \
CRC32.eobj: zlib.h zconf.h geos.h file.h ec.h zlibconf.h
GZIO.obj \
GZIO.eobj: Ansi/stdio.h geos.h heap.h ec.h zutil.h zlib.h zconf.h \
                file.h zlibconf.h resource.h Ansi/string.h Ansi/stdlib.h
TREES.obj \
TREES.eobj: deflate.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                zlibconf.h resource.h Ansi/string.h Ansi/stdlib.h trees.h
INFTREES.obj \
INFTREES.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h zlibconf.h \
                resource.h Ansi/string.h Ansi/stdlib.h inftrees.h \
                inflate.h
ADLER32.obj \
ADLER32.eobj: zlib.h zconf.h geos.h file.h ec.h zlibconf.h
INFFAST.obj \
INFFAST.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h zlibconf.h \
                resource.h Ansi/string.h Ansi/stdlib.h inftrees.h \
                inflate.h inffast.h
COMPRESS.obj \
COMPRESS.eobj: zlib.h zconf.h geos.h file.h ec.h
ZUTIL.obj \
ZUTIL.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h zlibconf.h \
                resource.h Ansi/string.h Ansi/stdlib.h timer.h
UNCOMPR.obj \
UNCOMPR.eobj: zlib.h zconf.h geos.h file.h ec.h

zlibEC.geo zlib.geo : geos.ldf ansic.ldf 