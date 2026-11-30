/* Test the actual local font selector. Author: Codex/MeyerK. */
#include "localmock.h"
#include "localcode.inc"

static FontEnumStruct registry[16];
static word styles[16], registryCount, enumCalls, denyAlloc, largeRegistry;
static void *blockP;

static void Add(const char *nameP, FontID id, word available)
{
    assert(registryCount < 16 && strlen(nameP) < FID_NAME_LEN);
    registry[registryCount].FES_ID = id;
    strcpy(registry[registryCount].FES_name, nameP);
    styles[registryCount++] = available;
}

FontID GrCheckFontAvailName(word flags, word family, const char *nameP)
{
    word i, j;
    assert(flags == (FEF_STRING | FEF_OUTLINES | FEF_DOWNCASE) && !family);
    for (i = 0; i < registryCount; ++i) {
        for (j = 0; nameP[j] && registry[i].FES_name[j]; ++j)
            if (tolower(nameP[j]) != tolower(registry[i].FES_name[j])) break;
        if (!nameP[j] && !registry[i].FES_name[j]) return registry[i].FES_ID;
    }
    return FID_INVALID;
}

word GrEnumFonts(FontEnumStruct *bufferP, word count, word flags, word family)
{
    ++enumCalls;
    assert(flags == FEF_OUTLINES && !family);
    if (!bufferP) {
        assert(!count);
        return largeRegistry ? 400 : registryCount;
    }
    assert(count == registryCount);
    memcpy(bufferP, registry, count * sizeof(*bufferP));
    return count;
}
MemHandle MemAlloc(word size, word heap, word flags)
{
    (void)heap;
    (void)flags;
    assert(!blockP && size <= 8192);
    if (denyAlloc) return 0;
    blockP = calloc(1, size);
    assert(blockP);
    return 1;
}
void *MemDeref(MemHandle h) { assert(h == 1 && blockP); return blockP; }
void MemFree(MemHandle h) { free(MemDeref(h)); blockP = (void*)0; }
char *GStrGetCString(GooString *s) { return s->s; }
long GStrGetLength(GooString *s) { return s->length; }
Boolean _pascal GRFINTNEARESTPOINTSIZE(FontID id, dword pointSize,
    word style, word *foundP, dword *sizeP)
{
    word i, index = !!(style & TS_BOLD) + 2 * !!(style & TS_ITALIC);
    assert(*foundP == 0 && pointSize == (12UL << 16));
    *sizeP = pointSize;
    for (i = 0; i < registryCount; ++i) {
        if (registry[i].FES_ID != id) continue;
        if (!(styles[i] & (1 << index)) && !(styles[i] & 1)) return 0;
        /* The native C wrapper writes only the low byte. */
        *(byte *)foundP = (styles[i] & (1 << index)) ? style : 0;
        return 1;
    }
    return 0;
}

static void Check(char *nameP, const char *familyP, word style,
    FontID expected, word expectedStyle)
{
    GfxFont font;
    memset(&font, 0, sizeof(font));
    font.name.s = nameP;
    font.name.length = strlen(nameP);
    font.type = fontTrueType;
    font.localFontID = FID_INVALID;
    font.charMap[1] = 0xc6;
    font.charMap[2] = 0xd7;
    font.charMap[3] = 'A';
    font.charMap[4] = 'D';
    font.symChars[0] = 16;
    GfxMatchLocalFont(&font, familyP, style);
    assert(font.localFontID == expected && !blockP);
    if (expected != FID_INVALID) {
        assert(font.localFontStyle == expectedStyle);
        assert(font.fontWidthFactor == MakeWWFixed(1));
        assert(font.charMap[1] == 0x44 && font.charMap[2] == 0xe0);
        assert((font.symChars[0] & 6) == 6 && font.charMap[3] == 'A');
        assert((font.symChars[0] & 16) && font.charMap[4] == 'D');
    }
}

int main(void)
{
    char copy[64], bad[] = "Font\0Extra", longName[72];
    word i, style;

    Add("URW Gothic", 0x520c, 15);
    Add("Century 59", 0x5001, 15);
    Add("Cooper* Black", 0x5604, 2);
    Add("My Font", 0x5137, 1);
    Add("Times New", 0x5120, 15);
    Add("AB C", 0x5121, 15);
    Add("A BC", 0x5122, 15);
    Add("My F\366nt", 0x5123, 15);
    assert(GfxCopyLocalName("ABCDEF+URWGothic-Book",
        strlen("ABCDEF+URWGothic-Book"), copy, TRUE));
    assert(!strcmp(copy, "URWGothic-Book"));
    assert(!GfxCopyLocalName(bad, sizeof(bad) - 1, copy, FALSE) && !copy[0]);
    memset(longName, 'A', sizeof(longName));
    assert(!GfxCopyLocalName(longName, sizeof(longName), copy, FALSE) && !copy[0]);
    assert(!GfxCopyLocalName("x\200", 2, copy, FALSE) && !copy[0]);
    assert(!GfxCopyLocalName("", 0, copy, FALSE));

    enumCalls = 0;
    Check("URWGothic-Book", "URW Gothic", 0, 0x520c, 0);
    assert(!enumCalls);
    Check("ABCDEF+URWGothic-DemiOblique", "", 0, 0x520c, TS_BOLD | TS_ITALIC);
    Check("Century59-Bold Italic", "", 0, 0x5001, TS_BOLD | TS_ITALIC);
    Check("Century59-Bold", "urw-gothic", 0, 0x520c, TS_BOLD);
    Check("Cooper-Black", "Cooper* Black", 0, 0x5604, TS_BOLD);
    Check("Cooper-Regular", "Cooper* Black", 0, FID_INVALID, 0);
    Check("MyFont-Regular", "", 0, 0x5137, 0);
    Check("MyFont-Bold", "My Font", 0, FID_INVALID, 0);
    Check("abcdef+URWGothic-Book", "", 0, FID_INVALID, 0);
    Check("TimesNewRoman", "", 0, FID_INVALID, 0);
    Check("Times New Roman", "", 0, FID_INVALID, 0);
    Check("URWGothicExtra", "", 0, FID_INVALID, 0);
    Check("ABC", "", 0, FID_INVALID, 0);
    Check("MyF", "", 0, FID_INVALID, 0);
    Check("Missing-Regular", "", 0, FID_INVALID, 0);
    for (i = 0; i < 4; ++i) {
        style = (i & 1 ? TS_BOLD : 0) | (i & 2 ? TS_ITALIC : 0);
        Check("URWGothic", "URW Gothic", style, 0x520c, style);
    }
    registry[3].FES_ID = 0x57ad;
    Check("MyFont-Regular", "", 0, 0x57ad, 0);
    denyAlloc = 1;
    Check("URWGothic", "URW Gothic", 0, 0x520c, 0);
    Check("MyFont-Regular", "", 0, FID_INVALID, 0);
    denyAlloc = 0;
    largeRegistry = 1;
    Check("URWGothic", "URW Gothic", 0, 0x520c, 0);
    Check("MyFont-Regular", "", 0, FID_INVALID, 0);
    puts("Local names, subset tags, styles, IDs, glyph fallback and limits passed");
    return 0;
}
