INFLATE.obj \
INFLATE.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h Ansi/string.h \
                Ansi/stdlib.h zinternalconfig.h zinflate.h zmemory.h \
                heap.h
DEFLATE.obj \
DEFLATE.eobj: deflate.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                Ansi/string.h Ansi/stdlib.h zinternalconfig.h zmemory.h \
                heap.h
CRC32.obj \
CRC32.eobj: zlib.h zconf.h geos.h file.h ec.h
DEFMATCH.obj \
DEFMATCH.eobj: deflate.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                Ansi/string.h Ansi/stdlib.h zinternalconfig.h zmemory.h \
                heap.h zdread.h zdflush.h
TREES.obj \
TREES.eobj: zdtree.h deflate.h zutil.h zlib.h zconf.h geos.h file.h \
                ec.h Ansi/string.h Ansi/stdlib.h zinternalconfig.h \
                zmemory.h heap.h zdbits.h trees.h
INFTREES.obj \
INFTREES.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h Ansi/string.h \
                Ansi/stdlib.h zinternalconfig.h zinflate.h zmemory.h \
                heap.h zinfread.h
ADLER32.obj \
ADLER32.eobj: zlib.h zconf.h geos.h file.h ec.h
GZWRITE.obj \
GZWRITE.eobj: zgzip.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                Ansi/string.h Ansi/stdlib.h zinternalconfig.h zmemory.h \
                heap.h
DEFSTORE.obj \
DEFSTORE.eobj: deflate.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                Ansi/string.h Ansi/stdlib.h zinternalconfig.h zmemory.h \
                heap.h zdread.h zdflush.h
GZCOMMON.obj \
GZCOMMON.eobj: zgzip.h zutil.h zlib.h zconf.h geos.h file.h ec.h \
                Ansi/string.h Ansi/stdlib.h zinternalconfig.h zmemory.h \
                heap.h
ZUTIL.obj \
ZUTIL.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h Ansi/string.h \
                Ansi/stdlib.h zinternalconfig.h
INFCODES.obj \
INFCODES.eobj: zutil.h zlib.h zconf.h geos.h file.h ec.h Ansi/string.h \
                Ansi/stdlib.h zinternalconfig.h zinflate.h zmemory.h \
                heap.h zinfread.h inffixed.h
ZMEMORY.obj \
ZMEMORY.eobj: zmemory.h geos.h heap.h zlib.h zconf.h file.h ec.h \
                deflate.h zutil.h Ansi/string.h Ansi/stdlib.h \
                zinternalconfig.h resource.h timer.h
DEFTREE.obj \
DEFTREE.eobj: zdtree.h deflate.h zutil.h zlib.h zconf.h geos.h file.h \
                ec.h Ansi/string.h Ansi/stdlib.h zinternalconfig.h \
                zmemory.h heap.h zdbits.h

zlibEC.geo zlib.geo : geos.ldf ansic.ldf 