name            zlibtest.app
longname        "Zlib Test"

type            appl, process, single
class           ZTProcessClass
appobj          ZTApp

tokenchars      "ZLTS"
tokenid         8

# The deflate state (memLevel 7, windowBits 14) needs about 134 KB.
heapspace       170k

library         geos
library         ui
library         ansic
library         zlib

resource        AppResource ui-object
resource        Interface   ui-object
