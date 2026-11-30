#!/usr/bin/env python3
"""Check the PDF font selector with Open Watcom. Author: Codex/MeyerK."""

import os
from pathlib import Path
import subprocess
import tempfile


component = Path(__file__).resolve().parent.parent
repo = component.parents[4]
source = (component / "pdfGeos.c").read_text(encoding="ascii")
functions = []
for name in ("Base14Font", "textCharacter"):
    start = source.index("static word _pascal " + name + "(")
    end = source.index("\n}\n", start) + 3
    functions.append(source[start:end])

test = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "pdfWriter.h"
typedef unsigned short word;
typedef unsigned char byte;
typedef byte ByteEnum;
#include "fontID.h"
#include "char.h"
#define FID_NAME_LEN 20

static const char *registeredNameP;

static word _pascal GrGetFontName(FontID id, char *nameP)
{
    (void)id;
    if (!registeredNameP) return 0;
    assert(strlen(registeredNameP) < FID_NAME_LEN);
    strcpy(nameP, registeredNameP);
    return (word)strlen(nameP);
}
'''
test += "\n".join(functions)
test += r'''

typedef struct {
    word id, font;
    const char *familyP;
} FontCase;

static const FontCase cases[] = {
    {0x1200, 0, ""}, {0x2222, 0, ""},
    {0x1000, 4, ""}, {0x2000, 4, ""},
    {0x1a00, 8, ""}, {0x2a00, 8, ""},
    {0x1800, 12, ""}, {0x2800, 12, ""},
    {0x2801, 13, ""}, {0x2802, 13, ""},
    {0x5200, 0, "Nimbus Sans"}, {0x5000, 4, "Nimbus Roman"},
    {0x5a00, 8, "Nimbus Mono"}, {0x5800, 12, "Standard Symbols PS"}
};

int main(void)
{
    unsigned long id;
    word i, j, expected, result;
    byte encoded;
    const char *names[] = {
        "Nimbus Sans", "Nimbus Roman", "Nimbus Mono", "Standard Symbols PS",
        "URW Gothic", "Nimbus Sans Extra", "nimbus sans", "", (void*)0
    };

    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        registeredNameP = names[i];
        for (id = 0; id <= 0xffffUL; ++id) {
            expected = 0xffff;
            for (j = 0; j < sizeof(cases) / sizeof(cases[0]); ++j) {
                if (id == cases[j].id && (!cases[j].familyP[0] ||
                    (names[i] && !strcmp(names[i], cases[j].familyP)))) {
                    expected = cases[j].font;
                    break;
                }
            }
            result = Base14Font((FontID)id);
            if (result != expected) {
                printf("ID %04lx, name %s: got %u, expected %u\n",
                    id, names[i] ? names[i] : "(unavailable)", result, expected);
                return 1;
            }
        }
    }

    /* Latin text keeps its MacRoman bytes in each ordinary PDF face. */
    for (i = 0; i < 12; ++i) {
        assert(textCharacter('A', &encoded, i) == i && encoded == 'A');
        assert(textCharacter(C_UA_DIERESIS, &encoded, i) == i && encoded == 0x80);
        assert(textCharacter(C_GERMANDBLS, &encoded, i) == i && encoded == 0xa7);
        assert(textCharacter(C_NONBRKHYPHEN, &encoded, i) == i && encoded == '-');
        assert(textCharacter(C_INFINITY, &encoded, i) == PDF_FONT_SYMBOL);
        assert(encoded == 0xa5);
        assert(textCharacter(0xdb, &encoded, i) == 0xffff);
    }

    /* Character conversion must not select an unrelated PDF font. */
    for (i = 0; i < 256; ++i) {
        result = textCharacter((byte)i, &encoded, 0);
        if (result != 0xffff) assert(result == 0 || result == PDF_FONT_SYMBOL);
    }
    puts("Base-14: 589824 ID/name checks and character checks passed");
    return 0;
}
'''

watcom = Path(os.environ.get("WATCOM", str(Path.home() / "watcom")))
compiler = watcom / "binl/wcl386"
with tempfile.TemporaryDirectory(prefix="Tmp", dir=component / "Test") as tmp:
    tmp = Path(tmp)
    (tmp / "base14.c").write_text(test, encoding="ascii")
    subprocess.run(
        [str(compiler), "-q", "-bt=linux", "-dPDF_HOST_TEST", "-w4", "-we",
         "-i=" + str(watcom / "lh"),
         "-i=" + str(component), "-i=" + str(repo / "CInclude"),
         "-fe=base14", "base14.c"], cwd=tmp, check=True
    )
    subprocess.run([str(tmp / "base14")], cwd=tmp, check=True)
