/*
 * Copyright 2026 JMGeithain
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/* gwutil.c - small helpers for the hosts of the GeoWrite export. Included in the
 * same way as gwexp.c. */
#include "gwexp.h"

/* SystemDrawMask as percentage of coverage. GEOS has 64 steps from SDM_100 = 25
 * to SDM_0 = 89. The patterns below 25 (hatches) are treated as half covered. */
gwByte GwMaskPercent(gwByte mask)
{
    mask &= 0x7f; /* top bit: inverted pattern */
    if (mask >= 89) return 0;
    if (mask >= 25) return (gwByte)((89 - mask) * 100 / 64);
    return 50;
}

/* Blend a colour with white: Word and ODT have no patterns */
void GwBlend(GwColor *color, gwByte percent)
{
    color->red = (gwByte)(255 - (255 - color->red) * (long)percent / 100);
    color->green = (gwByte)(255 - (255 - color->green) * (long)percent / 100);
    color->blue = (gwByte)(255 - (255 - color->blue) * (long)percent / 100);
}

/* PC font for the basic GEOS fonts. The top four bits of the FontID are the
 * manufacturer (0 = bitmap font), the next three the family. 0 = no equivalent,
 * use the GEOS name. */
const char *GwPcFont(gwWord fontID)
{
    gwWord baseID = fontID & 0x0fff;
    if ((fontID & 0xf000) && baseID != 0x000 && baseID != 0x200 && baseID != 0x800 &&
        baseID != 0xa00 && baseID != 0x222)
        return 0;
    switch (baseID >> 9) {
    case 0: return "Times New Roman"; /* URW Roman, Roma */
    case 1: return "Arial";           /* URW Sans, Berkeley, University */
    case 4: return "Symbol";          /* URW SymbolPS */
    case 5: return "Courier New";     /* URW Mono, Bison */
    }
    return 0;
}

/* GEOS characters 0x80..0xff as Unicode, in the order of CInclude/char.h. 0xDB is
 * the currency sign there, but FreeGEOS displays the euro sign; the import treats
 * it the same way. */
/* clang-format off */
#ifdef __GEOS__
const gwWord __based(__segname("_CODE")) GwUni[128] = {
#else
const gwWord GwUni[128] = {
#endif
    0x00C4,0x00C5,0x00C7,0x00C9,0x00D1,0x00D6,0x00DC,0x00E1,
    0x00E0,0x00E2,0x00E4,0x00E3,0x00E5,0x00E7,0x00E9,0x00E8,
    0x00EA,0x00EB,0x00ED,0x00EC,0x00EE,0x00EF,0x00F1,0x00F3,
    0x00F2,0x00F4,0x00F6,0x00F5,0x00FA,0x00F9,0x00FB,0x00FC,
    0x2020,0x00B0,0x00A2,0x00A3,0x00A7,0x2022,0x00B6,0x00DF,
    0x00AE,0x00A9,0x2122,0x00B4,0x00A8,0x2260,0x00C6,0x00D8,
    0x221E,0x00B1,0x2264,0x2265,0x00A5,0x00B5,0x2202,0x2211,
    0x220F,0x03C0,0x222B,0x00AA,0x00BA,0x03A9,0x00E6,0x00F8,
    0x00BF,0x00A1,0x00AC,0x221A,0x0192,0x2248,0x2206,0x00AB,
    0x00BB,0x2026,0x00A0,0x00C0,0x00C3,0x00D5,0x0152,0x0153,
    0x2013,0x2014,0x201C,0x201D,0x2018,0x2019,0x00F7,0x25CA,
    0x00FF,0x0178,0x2044,0x20AC,0x2039,0x203A,0x00FD,0x00DD,
    0x2021,0x00B7,0x201A,0x201E,0x2030,0x00C2,0x00CA,0x00C1,
    0x00CB,0x00C8,0x00CD,0x00CE,0x00CF,0x00CC,0x00D3,0x00D4,
    0x25CF,0x00D2,0x00DA,0x00DB,0x00D9,0x0131,0x02C6,0x02DC,
    0x00AF,0x02D8,0x02D9,0x02DA,0x00B8,0x02DD,0x02DB,0x02C7
};
/* clang-format on */
