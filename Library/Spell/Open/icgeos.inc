/*
 * SPDX-License-Identifier: Apache-2.0
 * icgeos.inc - OpenSpellGEOS spelling and personal dictionary implementation.
 *
 * The public assembly exports, ICBuff layout and thread model are unchanged.
 * Assembly entrypoints use _export so Watcom loads and restores library DS;
 * callers are allowed to enter with DS pointing at their own text or objects.
 * Every ICBuff owns one movable reader/ignore block. Rebind its reader cookie
 * after locking that block. One library-owned user dictionary is shared
 * across clients and protected by the existing spell semaphore. This shared
 * state is necessary to keep concurrent Preferences and Writer edits coherent.
 *
 * OpenLex dictionaries use exact words and may include OLX2 morphology data.
 * The engine never loads an entire dictionary. Personal entries are SBCS, at most 64
 * bytes, sorted and NUL-terminated within a 4096-byte bounded file. See the
 * accompanying format and integration documentation for the deliberate limits.
 *
 * Verification and correction share one ICBuff. Verification saves the
 * checked source spelling there. Correction reads that spelling and returns
 * an indexed list in the buffer. The portable reader handles word lookup
 * and morphology. This adapter translates their results to the assembly
 * callers' status words, offsets and case conventions.
 */
#include "geosbridge.h"
#ifndef OPEN_SPELL_HOST_TEST
#include <initfile.h>
#include <geode.h>
#include <sem.h>
#endif
#include <sllang.h>
#include <stddef.h>

/* The assembly ABI uses words, whereas compiler enum sizes are configurable. */
typedef word SpellTask;
typedef word SpellResult;
typedef word SpellErrorFlags;
typedef word SpellErrorFlagsHigh;
typedef word LanguageDialect;
#pragma pack(push, 1)
#include <Internal/icbuff.h>
#pragma pack(pop)

#define OPEN_OK 0
#define OPEN_INVALID 3
#define OPEN_PRE_PROC 4
#define OPEN_ERROR 8
#define OPEN_FOUND 10
#define OPEN_NOT_FOUND 11
#define OPEN_NOMEM 15
#define OPEN_NO_OPEN 16
#define OPEN_USER_SAVE_ERROR 11
#define OPEN_USER_LOAD_ERROR 12
#define OPEN_USER_VERSION_ERROR 13
#define OPEN_USER_MEMORY_ERROR 14
#define OPEN_USER_SAVE_RESULT 10 /* UR_SER in Internal/spelllib.def. */
#define OPEN_IGNORED 20
#define OPEN_VERIFY 3
#define OPEN_CORRECT 100
#define OPEN_USER_BYTES 4088
#define OPEN_IGNORE_BYTES 1024
#define OPEN_CASE_MIXED 0
#define OPEN_CASE_LOWER 1
#define OPEN_CASE_TITLE 2
#define OPEN_CASE_UPPER 3

/* Compile-time checks fail rather than silently changing assembly offsets. */
#ifdef __WATCOMC__
typedef char OpenCheckWordOffset[(offsetof(ICBuff, ICB_word) == 101) ? 1 : -1];
typedef char OpenCheckCountOffset[(offsetof(ICBuff, ICB_numAlts) == 362) ? 1 : -1];
typedef char OpenCheckContextOffset[(offsetof(ICBuff, ICB_hctlBuff) ==
                                    610 + 2 * ICS_ANAGRAM) ? 1 : -1];
typedef char OpenCheckBufferSize[(sizeof(ICBuff) == 634 + 2 * ICS_ANAGRAM) ? 1 : -1];
#endif

#ifdef __GEOS__
/* Only the validated QIX directory metadata must survive heap pressure. */
typedef struct {
    MemHandle workH;
    FileHandle fileH;
    unsigned char version;
    unsigned char flags;
    unsigned short mask;
    unsigned long offset;  /* Zero for an owned standalone index file. */
    unsigned long fileSize;
} OpenQuickIndex;
#endif

typedef struct {
    MemHandle leavesH;
#ifdef __GEOS__
    OpenQuickIndex quick;
#endif
    OpenGeoFile dictionary;
    word ignoreUsed;
    unsigned char ignore[OPEN_IGNORE_BYTES];
    unsigned char folded[65];
    OLSuggestWorkspace suggestions;
    OLMorphWorkspace morphology;
    unsigned char suggestionWords[ICCORMAX];
} OpenSpellContext;

/* Keep the reader cache and all per-client scratch below the GEOS budget. */
typedef char OpenCheckSpellContextSize[(sizeof(OpenSpellContext) <= 8192) ? 1 : -1];
#ifdef __WATCOMC__
typedef char OpenCheckPackedSpellSize[
    (sizeof(OpenSpellContext) + sizeof(OLZContext) <= 8192) ? 1 : -1];
#endif

typedef struct {
    unsigned char magic[4];
    word used;
    word count;
    unsigned char words[OPEN_USER_BYTES];
} OpenUserDictionary;

typedef char OpenCheckUserSize[(sizeof(OpenUserDictionary) == 4096) ? 1 : -1];

/* Match the existing assembly symbols without changing their public names. */
extern SemaphoreHandle spellSem;
#pragma aux spellSem "spellSem";
static MemHandle openUsersH;
static word openUserReferences;

/* Reuse the existing localized Strings pairs through the native notifier. */
extern void _pascal OpenUserNotify(word errorCode);

#pragma code_seg("CODE")

/* Compare NUL-terminated GEOS byte strings without signed-char ordering. */
/*
 * Both arguments must include a terminator. The sign of the result gives the
 * OSU1 sort order, including case. Callers that need folded equality fold
 * separately so enumeration can preserve the user's original spelling.
 */
int _pascal OpenWordCompare(const unsigned char *leftP,
                                  const unsigned char *rightP)
{
    while (*leftP && *leftP == *rightP) {
        ++leftP;
        ++rightP;
    }
    return (int)*leftP - (int)*rightP;
}

/* Copy a validated short word, including its terminator, without libc. */
/*
 * The caller supplies space for the source bytes plus one. Verification,
 * list validation or the alternate-entry bounds check must establish that
 * size before calling this unbounded byte copy.
 */
void _pascal OpenWordCopy(unsigned char *destP,
                                const unsigned char *sourceP)
{
    do {
        *destP++ = *sourceP;
    } while (*sourceP++);
}

/* Locate an exact entry or its sorted insertion offset in a bounded list. */
/*
 * The caller holds the shared list lock. The returned byte position is the
 * first entry greater than or equal to wordP, or used at the end of the
 * list. foundP distinguishes an exact spelling from an insertion point.
 */
word _pascal OpenUserOffset(OpenUserDictionary *usersP,
                                  const unsigned char *wordP, int *foundP)
{
    word offset;
    int comparison;
    offset = 0;
    *foundP = 0;
    while (offset < usersP->used) {
        comparison = OpenWordCompare(usersP->words + offset, wordP);
        if (comparison >= 0) {
            *foundP = comparison == 0;
            break;
        }
        offset += OpenGeoLength(usersP->words + offset, 65) + 1;
    }
    return offset;
}

/* Personal words retain display case but match all case variants in text. */
/*
 * Search the validated entries while the caller holds the list lock. Their
 * on-disk order uses original case, so folded lookup scans entry by entry
 * and requires both strings to end together.
 */
int _pascal OpenUserContains(OpenUserDictionary *usersP,
                                   const unsigned char *wordP)
{
    word offset;
    word index;
    offset = 0;
    while (offset < usersP->used) {
        index = 0;
        while (wordP[index] && usersP->words[offset + index] &&
               olLower(wordP[index]) == olLower(usersP->words[offset + index])) {
            ++index;
        }
        if (!wordP[index] && !usersP->words[offset + index]) {
            return 1;
        }
        offset += OpenGeoLength(usersP->words + offset, 65) + 1;
    }
    return 0;
}

/* Check every byte and record before accepting an on-disk personal list. */
/*
 * fileBytes is the number of bytes actually supplied by the file reader.
 * The header must account for the entire buffer. Each entry must end inside
 * its remaining payload and contain 1..64 bytes with values of 33 or higher.
 * Entries must increase in bytewise order, and their number must match the
 * stored count before the list can be shared.
 */
int _pascal OpenUserValid(OpenUserDictionary *usersP, word fileBytes)
{
    word offset;
    word length;
    word count;
    word previous;
    word index;
    if (fileBytes < 8 || usersP->magic[0] != 'O' ||
        usersP->magic[1] != 'S' || usersP->magic[2] != 'U' ||
        usersP->magic[3] != '1' || usersP->used > OPEN_USER_BYTES ||
        fileBytes != usersP->used + 8) {
        return 0;
    }
    offset = 0;
    previous = 0;
    count = 0;
    while (offset < usersP->used) {
        length = OpenGeoLength(usersP->words + offset,
                              usersP->used - offset);
        if (!length || length > 64 || length == usersP->used - offset) {
            return 0;
        }
        for (index = 0; index < length; ++index) {
            if (usersP->words[offset + index] < 33) {
                return 0;
            }
        }
        if (count && OpenWordCompare(usersP->words + previous,
                                    usersP->words + offset) >= 0) {
            return 0;
        }
        previous = offset;
        offset += length + 1;
        ++count;
    }
    return count == usersP->count;
}

/* Return zero or SP-12/13/14; recover BAK only if USR is absent. */
/*
 * Called in DICTS with spellSem held for the first client. A missing USR
 * and BAK yields an empty OSU1 header. A short, damaged or incompatible
 * existing file fails initialization. The geode owns the unlocked handle
 * on success. The error path clears openUsersH before the caller resumes.
 */
int _pascal OpenUserLoad(void)
{
    OpenUserDictionary *usersP;
    FileHandle fileH;
    dword size;
    word readSize;
    int result;

    /* The spelling client has already selected DICTS. Allocate only the
     * serialized entries present. The 4096-byte limit still applies. */
    fileH = FileOpen("OPENUSER.USR", FILE_ACCESS_R | FILE_DENY_W);
    if (!fileH && ThreadGetError() == ERROR_FILE_NOT_FOUND) {
        fileH = FileOpen("OPENUSER.BAK", FILE_ACCESS_R | FILE_DENY_W);
    }
    if (!fileH && ThreadGetError() != ERROR_FILE_NOT_FOUND) {
        return OPEN_USER_LOAD_ERROR;
    }
    size = fileH ? FileSize(fileH) : 0;
    readSize = size >= 8 && size <= sizeof(OpenUserDictionary) ? (word)size : 4;
    openUsersH = MemAllocSetOwner(GeodeGetCodeProcessHandle(),
                                 readSize < 8 ? 8 : readSize,
                                 HF_DYNAMIC | HF_SHARABLE, HAF_ZERO_INIT);
    if (!openUsersH) {
        if (fileH) FileClose(fileH, FALSE);
        return OPEN_USER_MEMORY_ERROR;
    }
    usersP = (OpenUserDictionary *)MemLock(openUsersH);
    result = 0;
    if (!fileH) {
        usersP->magic[0] = 'O';
        usersP->magic[1] = 'S';
        usersP->magic[2] = 'U';
        usersP->magic[3] = '1';
    } else {
        result = OPEN_USER_LOAD_ERROR;
        if (size >= 4 && FileRead(fileH, usersP, readSize, FALSE) == readSize) {
            if (usersP->magic[0] == 'O' && usersP->magic[1] == 'S' &&
                usersP->magic[2] == 'U' && usersP->magic[3] != '1') {
                result = OPEN_USER_VERSION_ERROR;
            } else if (readSize == size && OpenUserValid(usersP, readSize)) {
                result = 0;
            }
        }
        if (FileClose(fileH, FALSE)) result = OPEN_USER_LOAD_ERROR;
    }
    MemUnlock(openUsersH);
    if (result) {
        MemFree(openUsersH);
        openUsersH = 0;
    }
    return result;
}

/* Commit a complete replacement before publishing it to concurrent clients. */
/*
 * usersP is the locked replacement assembled under spellSem. Write its used
 * prefix to TMP and require write, commit and close to succeed. Rotate a
 * present USR to BAK before promoting TMP. If promotion fails, attempt to
 * restore the old name. Return true only when TMP becomes the live file.
 */
int _pascal OpenUserSave(OpenUserDictionary *usersP)
{
    FileHandle fileH;
    word size;
    word error;
    int result;
    int hadOriginal;
    result = 0;
    size = usersP->used + 8;
    FilePushDir();
    if (FileSetCurrentPath(SP_USER_DATA, "DICTS")) {
        fileH = FileCreate("OPENUSER.TMP", FCF_NATIVE |
                           FILE_CREATE_TRUNCATE | FILE_ACCESS_W |
                           FILE_DENY_RW, 0);
        if (fileH) {
            error = FileWrite(fileH, usersP, size, FALSE) != size;
            if (!error) {
                error = FileCommit(fileH, FALSE);
            }
            if (FileClose(fileH, FALSE)) {
                error = 1;
            }
            if (!error) {
                /* BAK is never the only copy when it is removed here. */
                fileH = FileOpen("OPENUSER.USR", FILE_ACCESS_R | FILE_DENY_W);
                hadOriginal = fileH != 0;
                if (fileH) {
                    FileClose(fileH, FALSE);
                    error = FileDelete("OPENUSER.BAK");
                    if (error == ERROR_FILE_NOT_FOUND) {
                        error = 0;
                    }
                    if (!error) {
                        error = FileRename("OPENUSER.USR", "OPENUSER.BAK");
                    }
                } else {
                    error = ThreadGetError();
                    if (error == ERROR_FILE_NOT_FOUND) {
                        error = 0;
                    }
                }
                if (!error) {
                    error = FileRename("OPENUSER.TMP", "OPENUSER.USR");
                    if (error && hadOriginal) {
                        FileRename("OPENUSER.BAK", "OPENUSER.USR");
                    }
                    result = !error;
                }
            }
        }
    }
    FilePopDir();
    return result;
}

/* Validate personal/ignore entries, preserving spelling for the legacy UI. */
/*
 * destP needs room for 65 bytes. A positive result is the number of bytes
 * before the terminator. A zero result leaves the destination unsuitable
 * for use, since a disallowed byte can occur after a valid prefix.
 */
word _pascal OpenPersonalWord(const unsigned char *sourceP,
                                    unsigned char *destP)
{
    word length;
    word index;
    length = OpenGeoLength(sourceP, 65);
    if (!length || length > 64) {
        return 0;
    }
    for (index = 0; index < length; ++index) {
        if (sourceP[index] < 33) {
            return 0;
        }
        destP[index] = sourceP[index];
    }
    destP[length] = 0;
    return length;
}

#ifdef __GEOS__
#pragma code_seg("OpenSuggestCode")
#include "quick.inc"
#endif

#pragma code_seg("INIT")

/* Bind a dictionary and shared users; unwind every allocation on failure. */
/*
 * bufferH belongs to the caller. On success its ICB_hctlBuff takes ownership
 * of the new per-client context and one reference to the shared OSU1 list.
 * An OLX2 dictionary may attach a quick index and a discardable leaf cache.
 * Neither cache is a prerequisite for opening that dictionary. Failures
 * set the ABI initialization flags and return the corresponding status.
 */
word _pascal _export ICGEOSplInitICBuff(MemHandle bufferH)
{
    ICBuff *bufferP;
    OpenSpellContext *contextP;
    MemHandle contextH;
    word language;
    word dialect;
    word result;
    word userError;
    userError = 0;
    bufferP = (ICBuff *)MemLock(bufferH);
    bufferP->ICB_initFlags = 0;
    contextH = MemAllocSetOwner(GeodeGetCodeProcessHandle(),
                               sizeof(OpenSpellContext), HF_DYNAMIC | HF_SHARABLE,
                               HAF_ZERO_INIT);
    result = OPEN_NOMEM;
    if (!contextH) {
        bufferP->ICB_initFlags = SIF_ALLOC_ERR;
    } else {
        contextP = (OpenSpellContext *)MemLock(contextH);
        result = OPEN_NO_OPEN;
        FilePushDir();
        if (OpenGeoName(bufferP->ICB_masterFname, "DCT") == 1 &&
            FileSetCurrentPath(SP_USER_DATA, "DICTS") &&
            OpenGeoOpenHere(&contextP->dictionary, 1,
                        bufferP->ICB_masterFname) == 1) {
            ThreadPSem(spellSem);
            if (!openUsersH) {
                userError = OpenUserLoad();
            }
            if (!userError) {
                ++openUserReferences;
                result = OPEN_OK;
            } else {
                result = OPEN_ERROR;
                bufferP->ICB_initFlags = SIF_USER_DICT_ERR;
            }
            ThreadVSem(spellSem);
        } else {
            bufferP->ICB_initFlags = SIF_OPEN_ERR;
        }
        if (result != OPEN_OK) {
            OpenGeoClose(&contextP->dictionary);
        } else if (contextP->dictionary.lex.version == 2) {
#ifdef __GEOS__
            oqOpen(bufferP->ICB_masterFname, &contextP->dictionary, &contextP->quick);
#endif
            contextP->leavesH = MemAllocSetOwner(GeodeGetCodeProcessHandle(),
                                    sizeof(OLLeafCache),
#ifdef __GEOS__
                                    HF_DISCARDABLE | HF_SHARABLE,
#else
                                    HF_DYNAMIC | HF_SHARABLE,
#endif
                                    HAF_ZERO_INIT);
        }
        FilePopDir();
        MemUnlock(contextH);
        if (result != OPEN_OK) {
            MemFree(contextH);
        } else {
            bufferP->ICB_hctlBuff = contextH;
            bufferP->ICB_initFlags = SIF_INIT_OK;
            language = SL_ENGLISH;
            dialect = LD_DEFAULT;
            InitFileReadInteger("text", "language", &language);
            InitFileReadInteger("text", "dialect", &dialect);
            bufferP->ICB_language = (byte)language;
            bufferP->ICB_dialect = dialect;
            bufferP->ICB_task = OPEN_VERIFY;
        }
    }
    MemUnlock(bufferH);
    if (userError) {
        /* Notify only after releasing the semaphore and movable blocks. */
        OpenUserNotify(userError);
    }
    return result;
}

#pragma code_seg("EXIT")

/* Release this client's movable reader and its reference to shared users. */
/*
 * Clear ICB_hctlBuff before releasing subordinate handles so a second exit
 * on the same buffer has no context to destroy. The last registered client
 * releases the shared OSU1 block under spellSem. bufferH remains with its
 * caller throughout.
 */
void _pascal _export ICGEOSplExitICBuff(MemHandle bufferH)
{
    ICBuff *bufferP;
    OpenSpellContext *contextP;
    MemHandle contextH;
    bufferP = (ICBuff *)MemLock(bufferH);
    contextH = bufferP->ICB_hctlBuff;
    bufferP->ICB_hctlBuff = 0;
    if (contextH) {
        contextP = (OpenSpellContext *)MemLock(contextH);
#ifdef __GEOS__
        oqClose(&contextP->quick);
#endif
        if (contextP->leavesH) {
            MemFree(contextP->leavesH);
        }
        OpenGeoClose(&contextP->dictionary);
        MemUnlock(contextH);
        MemFree(contextH);
        ThreadPSem(spellSem);
        if (openUserReferences && !--openUserReferences) {
            MemFree(openUsersH);
            openUsersH = 0;
        }
        ThreadVSem(spellSem);
    }
    MemUnlock(bufferH);
}

/* Edits are committed synchronously; unloading has no deferred disk writes. */
/*
 * Library shutdown owns the remaining global handle and resets the client
 * count. Per-client context, file and cache release belongs to
 * ICGEOSplExitICBuff during client teardown.
 */
void _pascal _export ICGEOSplExit(void)
{
    if (openUsersH) {
        MemFree(openUsersH);
        openUsersH = 0;
    }
    openUserReferences = 0;
}

#pragma code_seg("CODE")

/* Recognize harmless edge punctuation while retaining true text offsets. */
/*
 * Both verification and alternate filtering use this predicate to find the
 * first and last byte of the checked word. The bytes between those edges
 * stay in the token for lookup.
 */
int _pascal OpenEdgePunctuation(unsigned char letter)
{
    return letter == '.' || letter == ',' || letter == '!' || letter == '?' ||
           letter == ':' || letter == ';' || letter == '(' || letter == ')' ||
           letter == '[' || letter == ']' || letter == '{' || letter == '}' ||
           letter == '"' || letter == '\'' || letter == ' ' ||
           letter == 0xc7 || letter == 0xc8 || letter == 0xc9 ||
           (letter >= 0xd0 && letter <= 0xd5);
}

/* Classify SBCS case without treating punctuation as a lowercase letter.
 * The same GEOS byte mapping drives lookup and suggestion capitalization.
 * A title has its sole uppercase letter at byte zero; mixed case is retained.
 *
 * The caller supplies a byte count. Bytes that map to themselves in both
 * case directions do not disqualify an all-capitals token. With no uppercase
 * letter the result is OPEN_CASE_LOWER, including an all-uncased token.
 */
word _pascal OpenWordCase(const unsigned char *wordP, word length)
{
    word index;
    int title;
    int capitals;
    int uppercase;
    title = 1;
    capitals = 1;
    uppercase = 0;
    for (index = 0; index < length; ++index) {
        if (olLower(wordP[index]) != wordP[index]) {
            uppercase = 1;
            if (index) {
                title = 0;
            }
        }
        if (olUpper(wordP[index]) != wordP[index]) {
            capitals = 0;
        }
    }
    if (!uppercase) {
        return OPEN_CASE_LOWER;
    }
    if (capitals) {
        return OPEN_CASE_UPPER;
    }
    return title ? OPEN_CASE_TITLE : OPEN_CASE_MIXED;
}

#ifdef __WATCOMC__
#pragma code_seg("OpenSuggestCode")
#endif

/* Charge the search budget after the decoder is locked and this movable
 * resource is loaded. A low-memory first invocation can spend longer
 * paging in setup than its entire search interval. */
/*
 * The caller holds the ICBuff and reader locks. The legacy format uses
 * olSuggest directly. For OLX2 on GEOS, try the quick index and refine a
 * positive result. A zero result invokes the morphology search. The result
 * bytes occupy contextP->suggestionWords and outputLengthP counts bytes,
 * including string terminators. A negative result propagates a failure.
 */
int _pascal OpenSpellFindSuggestions(ICBuff *bufferP, OpenSpellContext *contextP,
                                     word length, word *outputLengthP)
{
    OLContext *lexP;
    unsigned char *typedP;
    int result;

    lexP = &contextP->dictionary.lex;
    typedP = (unsigned char *)bufferP->ICB_word;
    if (lexP->version != 2) {
        return olSuggest(lexP, typedP, length, contextP->suggestionWords, ICCORMAX,
                         outputLengthP, &contextP->suggestions);
    }
#ifdef OL_SUGGEST_CLOCK
    lexP->searchStarted = (unsigned short)OL_SUGGEST_CLOCK();
    lexP->clockState = OL_CLOCK_SEARCH;
#endif
    result = 0;
#ifdef __GEOS__
    result = oqSuggest(&contextP->quick, contextP, typedP, length, outputLengthP);
    if (result > 0) {
        result = oqRefine(bufferP, contextP, typedP, length, outputLengthP);
    }
#endif
    if (!result) {
        result = olSuggestMorph(lexP, typedP, length, contextP->suggestionWords, ICCORMAX,
                                outputLengthP, &contextP->suggestions, &contextP->morphology);
    }
    return result;
}

#ifdef __WATCOMC__
#pragma code_seg("CODE")
#endif

/* Populate all bounded alternates in one pass. The legacy UI calls ST_CORRECT
 * with an empty source and loops only while IC_RET_FOUND is returned; return
 * NOT_FOUND to signal completion while retaining the populated alternate list.
 *
 * Accept candidates only within the returned byte count and expose them as
 * offsets in ICB_altList. OLX1 entries supply the flag for projecting case.
 * OLX2 supplies surface forms. A punctuated candidate also has to pass
 * verification of its trimmed part. Malformed output or an underlying read
 * error returns OPEN_ERROR. An expired check can skip a punctuated candidate.
 */
word _pascal OpenSpellSuggest(ICBuff *bufferP, OpenSpellContext *contextP)
{
    word length;
    word outputLength;
    word candidateLength;
    word candidateOffset;
    word offset;
    word index;
    word valueLength;
    word caseMode;
    word left;
    word right;
    unsigned char flag;
    unsigned char *candidateP;
    int result;
    int duplicate;
    length = OpenGeoLength((unsigned char *)bufferP->ICB_word, 65);
    bufferP->ICB_numAlts = 0;
    bufferP->ICB_nextAlt = 0;
    if (!length || length > 64) {
        return OPEN_NOT_FOUND;
    }
    caseMode = OpenWordCase((unsigned char *)bufferP->ICB_word, length);
    /* The core jointly ranks typed and folded candidates before applying the
     * result limit. Project only ordinary lowercase entries; a dictionary's
     * exact-case names and German nouns retain their canonical spelling.
     */
    result = OpenSpellFindSuggestions(bufferP, contextP, length, &outputLength);
    if (result < 0 || outputLength > ICCORMAX) {
        return OPEN_ERROR;
    }
    offset = 0;
    candidateOffset = 0;
    while (candidateOffset < outputLength && bufferP->ICB_numAlts < ICMAXALT) {
        candidateP = contextP->suggestionWords + candidateOffset;
        candidateLength = OpenGeoLength(candidateP, outputLength - candidateOffset);
        if (!candidateLength || candidateLength > 64 ||
            candidateLength == outputLength - candidateOffset) {
            bufferP->ICB_numAlts = 0;
            return OPEN_ERROR;
        }
        /* OLX2 emits checked surface spellings, including ones absent from
         * the index. Changing their case here could invalidate a rule. */
        flag = OL_EXACT_CASE;
        if (contextP->dictionary.lex.version != 2) {
            result = olFind(&contextP->dictionary.lex, candidateP, candidateLength,
                            &flag, 1, &valueLength);
            if (result != 1 || valueLength != 1 ||
                (flag != OL_FOLD_CASE && flag != OL_EXACT_CASE)) {
                bufferP->ICB_numAlts = 0;
                return OPEN_ERROR;
            }
        } else if (OpenEdgePunctuation(candidateP[0]) ||
                   OpenEdgePunctuation(candidateP[candidateLength - 1])) {
            /* The public verifier removes edge punctuation. Return a
             * punctuated alternative only if its checked part is valid. */
            left = 0;
            right = candidateLength;
            while (left < right && OpenEdgePunctuation(candidateP[left])) {
                ++left;
            }
            while (right > left && OpenEdgePunctuation(candidateP[right - 1])) {
                --right;
            }
            valueLength = OL_VERIFY_PROBES;
            result = right > left ?
                     olMorphCheck(&contextP->dictionary.lex, &contextP->morphology,
                                  candidateP + left, right - left, &valueLength, &flag) : 0;
            if (result < 0 && contextP->dictionary.lex.clockState == OL_CLOCK_EXPIRED) {
                result = 0;
            }
            if (result < 0) {
                bufferP->ICB_numAlts = 0;
                return OPEN_ERROR;
            }
            if (!result || (flag & OL_NO_SUGGEST)) {
                candidateOffset += candidateLength + 1;
                continue;
            }
            flag = OL_EXACT_CASE;
        }
        if (flag == OL_FOLD_CASE && caseMode >= OPEN_CASE_TITLE) {
            candidateP[0] = olUpper(candidateP[0]);
            if (caseMode == OPEN_CASE_UPPER) {
                for (index = 1; index < candidateLength; ++index) {
                    candidateP[index] = olUpper(candidateP[index]);
                }
            }
        }
        duplicate = 0;
        for (index = 0; index < bufferP->ICB_numAlts; ++index) {
            if (!OpenWordCompare((unsigned char *)bufferP->ICB_altList +
                                 bufferP->ICB_correctPtr[index], candidateP)) {
                duplicate = 1;
                break;
            }
        }
        if (!duplicate) {
            /* Projection preserves byte lengths; removing duplicates can
             * only shrink the already bounded core result buffer.
             */
            bufferP->ICB_correctPtr[bufferP->ICB_numAlts++] = offset;
            OpenWordCopy((unsigned char *)bufferP->ICB_altList + offset, candidateP);
            offset += candidateLength + 1;
        }
        candidateOffset += candidateLength + 1;
    }
    return OPEN_NOT_FOUND;
}

/* Run one bounded spelling operation using the existing Pascal stack ABI. */
/*
 * For verification, sourceP is a bounded SBCS token. Return the spelling
 * status and store the checked word, text offsets and scanner flags in the
 * caller-owned ICBuff. Ignore and personal entries are consulted before
 * the master. For correction use ICB_word from verification, which permits
 * the legacy caller to pass an empty source.
 *
 * Rebind the reader cookie after locking its movable context. During a
 * packed correction the fixed callback borrows the locked decoder. Restore
 * the ordinary callback before unlocking it. Leaf-cache pointers are valid
 * only for this operation. The caller may relocate its blocks between calls.
 */
word _pascal _export ICGEOSpl(const unsigned char *sourceP, MemHandle bufferH)
{
    ICBuff *bufferP;
    OpenSpellContext *contextP;
    OpenUserDictionary *usersP;
    MemHandle contextH;
    word sourceLength;
    word left;
    word right;
    word length;
    word index;
    word offset;
    word valueLength;
    unsigned short budget;
    word result;
    unsigned char flag;
    int found;
    int numeric;
    int lookup;
#ifdef __GEOS__
    OLZContext *packedP;
#endif
    bufferP = (ICBuff *)MemLock(bufferH);
    contextH = bufferP->ICB_hctlBuff;
    result = OPEN_ERROR;
    if (!contextH) {
        MemUnlock(bufferH);
        return result;
    }
    contextP = (OpenSpellContext *)MemLock(contextH);
    contextP->dictionary.lex.userP = &contextP->dictionary;
    if (contextP->leavesH) {
#ifdef __GEOS__
        /* Rebuild the cache for corrections. Verification can read a leaf
         * without retrying allocation on every word of a document. */
        if (bufferP->ICB_task == OPEN_CORRECT) {
            contextP->dictionary.lex.leavesP = (OLLeafCache *)
                OpenGeoRecallScratch(contextP->leavesH, sizeof(OLLeafCache));
        } else
#endif
        {
            contextP->dictionary.lex.leavesP = (OLLeafCache *)MemLock(contextP->leavesH);
        }
    }
    if (bufferP->ICB_task == OPEN_CORRECT) {
#ifdef __GEOS__
        packedP = contextP->dictionary.packedH ?
                  (OLZContext *)MemLock(contextP->dictionary.packedH) : (void *)0;
        if (packedP) {
            packedP->userP = &contextP->dictionary;
            contextP->dictionary.lex.userP = packedP;
            contextP->dictionary.lex.read = OpenGeoReadLocked;
        }
#endif
        result = OpenSpellSuggest(bufferP, contextP);
#ifdef __GEOS__
        if (packedP) {
            contextP->dictionary.lex.read = OpenGeoRead;
            contextP->dictionary.lex.userP = &contextP->dictionary;
            MemUnlock(contextP->dictionary.packedH);
        }
#endif
        contextP->dictionary.lex.clockState = OL_CLOCK_IDLE;
        contextP->dictionary.lex.searchTicks = OL_SUGGEST_TIME_LIMIT;
        bufferP->ICB_retCode = result;
        if (contextP->dictionary.lex.leavesP) {
            contextP->dictionary.lex.leavesP = (void *)0;
            MemUnlock(contextP->leavesH);
        }
        MemUnlock(contextH);
        MemUnlock(bufferH);
        return result;
    }
    bufferP->ICB_numAlts = 0;
    bufferP->ICB_nextAlt = 0;
    bufferP->ICB_errorFlags = 0;
    bufferP->ICB_errorFlagsHigh = 0;
    bufferP->ICB_processFlags = 0;
    bufferP->ICB_lside = 0;
    bufferP->ICB_rside = 0;
    bufferP->ICB_slashMap.WM_data[0] = 0;
    bufferP->ICB_hyphenMap.WM_data[0] = 0;
    bufferP->ICB_emDashMap.WM_data[0] = 0;
    bufferP->ICB_elDashMap.WM_data[0] = 0;
    sourceLength = OpenGeoLength(sourceP, 65);
    if (sourceLength > 64) {
        result = OPEN_INVALID;
    } else {
        left = 0;
        right = sourceLength;
        while (left < right && OpenEdgePunctuation(sourceP[left])) {
            ++left;
        }
        while (right > left && OpenEdgePunctuation(sourceP[right - 1])) {
            --right;
        }
        length = right - left;
        bufferP->ICB_lside = left;
        /* Existing assembly expects the inclusive index of the last byte. */
        bufferP->ICB_rside = length ? right - 1 : left;
        bufferP->ICB_len = length;
        numeric = length != 0;
        for (index = 0; index < length; ++index) {
            flag = sourceP[left + index];
            /* GEOS smart apostrophes occupy one byte, as does ASCII quote. */
            if (flag == 0xd5) {
                flag = '\'';
            }
            bufferP->ICB_word[index] = flag;
            contextP->folded[index] = olLower(flag);
            if (flag < '0' || flag > '9') {
                numeric = 0;
            }
            if (flag == '/') {
                bufferP->ICB_slashMap.WM_data[0] = 1;
            }
            if (flag == '-') {
                bufferP->ICB_hyphenMap.WM_data[0] = 1;
            }
            if (flag == 0xd1 || flag == 0xd0) {
                bufferP->ICB_emDashMap.WM_data[0] = 1;
            }
            if (flag == 0xc9) {
                bufferP->ICB_elDashMap.WM_data[0] = 1;
            }
        }
        bufferP->ICB_word[length] = 0;
        contextP->folded[length] = 0;
        result = OPEN_NOT_FOUND;
        if (!length || numeric) {
            result = OPEN_PRE_PROC;
        } else if (bufferP->ICB_task != OPEN_VERIFY) {
            /* ATTENTION: wildcard/anagram enumeration is not implemented. */
            result = OPEN_INVALID;
        } else {
            offset = 0;
            while (offset < contextP->ignoreUsed) {
                if (!OpenWordCompare(contextP->ignore + offset, contextP->folded)) {
                    result = OPEN_IGNORED;
                    break;
                }
                offset += OpenGeoLength(contextP->ignore + offset, 65) + 1;
            }
            if (result != OPEN_IGNORED) {
                ThreadPSem(spellSem);
                usersP = (OpenUserDictionary *)MemLock(openUsersH);
                found = OpenUserContains(usersP, contextP->folded);
                MemUnlock(openUsersH);
                ThreadVSem(spellSem);
                if (found) {
                    result = OPEN_FOUND;
                    bufferP->ICB_processFlags = SPF_IN_USER_DICT;
                } else if (contextP->dictionary.lex.version == 2) {
                    budget = OL_VERIFY_PROBES;
                    contextP->morphology.lastPrefix = 0;
                    lookup = olMorphCheck(&contextP->dictionary.lex,
                                          &contextP->morphology,
                                          (unsigned char *)bufferP->ICB_word,
                                          length, &budget, &flag);
                    result = lookup < 0 ? OPEN_ERROR :
                             (lookup ? OPEN_FOUND : OPEN_NOT_FOUND);
                } else {
                    lookup = olFind(&contextP->dictionary.lex,
                                    (unsigned char *)bufferP->ICB_word, length,
                                    &flag, 1, &valueLength);
                    if (lookup == 1 && (valueLength != 1 ||
                        (flag != OL_FOLD_CASE && flag != OL_EXACT_CASE))) {
                        lookup = -1;
                    }
                    if (!lookup && OpenWordCase(
                            (unsigned char *)bufferP->ICB_word, length) !=
                            OPEN_CASE_MIXED) {
                        lookup = olFind(&contextP->dictionary.lex,
                                        contextP->folded, length,
                                        &flag, 1, &valueLength);
                        if (lookup == 1) {
                            if (valueLength != 1 ||
                                (flag != OL_FOLD_CASE && flag != OL_EXACT_CASE)) {
                                lookup = -1;
                            } else if (flag != OL_FOLD_CASE) {
                                lookup = 0;
                            }
                        }
                    }
                    result = lookup < 0 ? OPEN_ERROR :
                             (lookup ? OPEN_FOUND : OPEN_NOT_FOUND);
                }
            }
        }
    }
    if (bufferP->ICB_task == OPEN_VERIFY) {
        if (result == OPEN_FOUND) {
            if (!OpenWordCompare((unsigned char *)bufferP->ICB_prevWord,
                                 contextP->folded)) {
                bufferP->ICB_errorFlags |= 0x8000;
            }
            OpenWordCopy((unsigned char *)bufferP->ICB_prevWord,
                         contextP->folded);
        } else {
            bufferP->ICB_prevWord[0] = 0;
        }
    }
    bufferP->ICB_retCode = result;
    if (contextP->dictionary.lex.leavesP) {
        contextP->dictionary.lex.leavesP = (void *)0;
        MemUnlock(contextP->leavesH);
    }
    MemUnlock(contextH);
    MemUnlock(bufferH);
    return result;
}

/* Copy a terminated indexed alternate; invalid indices/tails yield empty. */
/*
 * index is zero based. The destination needs room for a checked word and
 * its NUL (65 bytes maximum). The indexed result belongs to bufferH from
 * the last correction. sourceP is an unused parameter of the legacy ABI.
 */
void _pascal _export ICGEOGetAlternate(unsigned char *destP,
                               const unsigned char *sourceP,
                               MemHandle bufferH, word index)
{
    ICBuff *bufferP;
    word offset;
    word remaining;
    word length;
    sourceP = sourceP;
    destP[0] = 0;
    bufferP = (ICBuff *)MemLock(bufferH);
    if (index < bufferP->ICB_numAlts && index < ICMAXALT) {
        offset = bufferP->ICB_correctPtr[index];
        if (offset < ICCORMAX) {
            remaining = ICCORMAX - offset;
            length = OpenGeoLength((unsigned char *)bufferP->ICB_altList + offset,
                                   remaining);
            /* A short remaining tail is not proof that a NUL was present. */
            if (length < remaining && length <= 64) {
                OpenWordCopy(destP, (unsigned char *)bufferP->ICB_altList + offset);
            }
        }
    }
    MemUnlock(bufferH);
}

#pragma code_seg("IPCODE")

/* Apply one user edit to a private copy, then publish only after disk commit. */
/*
 * Validate the input before locking spellSem. Exact-case insertion or
 * deletion, copying and disk publication are serialized with readers.
 * Keep openUsersH naming the old block until OpenUserSave succeeds. Report
 * a save failure after unlocking so the notifier can re-enter the library.
 * The low word is the SpellResult and the high word is the UserResult.
 */
dword _pascal OpenUserEdit(const unsigned char *wordP, int remove)
{
    unsigned char personalWord[65];
    OpenUserDictionary *oldP;
    OpenUserDictionary *newP;
    MemHandle replacementH;
    MemHandle oldH;
    word length;
    word offset;
    word index;
    word result;
    word userResult;
    int found;
    length = OpenPersonalWord(wordP, personalWord);
    if (!length) {
        return ((dword)15 << 16) | OPEN_INVALID;
    }
    result = OPEN_ERROR;
    userResult = 7;
    ThreadPSem(spellSem);
    oldP = (OpenUserDictionary *)MemLock(openUsersH);
    offset = OpenUserOffset(oldP, personalWord, &found);
    if ((!remove && found) || (remove && !found)) {
        result = found ? OPEN_ERROR : OPEN_NOT_FOUND;
        userResult = found ? 5 : 2;
    } else if (!remove && oldP->used + length + 1 > OPEN_USER_BYTES) {
        result = OPEN_NOMEM;
        userResult = 12;
    } else {
        replacementH = MemAllocSetOwner(GeodeGetCodeProcessHandle(),
                                        oldP->used + 8 + (remove ? 0 : length + 1),
                                        HF_DYNAMIC | HF_SHARABLE, HAF_ZERO_INIT);
        if (!replacementH) {
            result = OPEN_NOMEM;
            userResult = 12;
        } else {
            newP = (OpenUserDictionary *)MemLock(replacementH);
            for (index = 0; index < oldP->used + 8; ++index) {
                ((unsigned char *)newP)[index] = ((unsigned char *)oldP)[index];
            }
            if (remove) {
                for (index = offset; index + length + 1 < newP->used; ++index) {
                    newP->words[index] = newP->words[index + length + 1];
                }
                newP->used -= length + 1;
                --newP->count;
            } else {
                index = newP->used;
                while (index > offset) {
                    --index;
                    newP->words[index + length + 1] = newP->words[index];
                }
                OpenWordCopy(newP->words + offset, personalWord);
                newP->used += length + 1;
                ++newP->count;
            }
            if (OpenUserSave(newP)) {
                result = OPEN_OK;
                userResult = remove ? 0 : 1;
            } else {
                userResult = OPEN_USER_SAVE_RESULT;
            }
            MemUnlock(replacementH);
            if (result == OPEN_OK) {
                oldH = openUsersH;
                openUsersH = replacementH;
                MemUnlock(oldH);
                MemFree(oldH);
                oldP = (void *)0;
            } else {
                MemFree(replacementH);
            }
        }
    }
    if (oldP != (void *)0) {
        MemUnlock(openUsersH);
    }
    ThreadVSem(spellSem);
    if (userResult == OPEN_USER_SAVE_RESULT) {
        /* The old list is still live and the failed candidate was freed. */
        OpenUserNotify(OPEN_USER_SAVE_ERROR);
    }
    return ((dword)userResult << 16) | result;
}

/* Return SpellResult in AX and UserResult in DX, as the assembly UI expects. */
/*
 * The spelling in wordP is retained for listing and editing. bufferH is
 * part of the assembly ABI. The persistent list is shared across clients.
 */
dword _pascal _export IPGEOAddUser(const unsigned char *wordP, MemHandle bufferH)
{
    bufferH = bufferH;
    return OpenUserEdit(wordP, 0);
}

/* Delete persistently; a failed disk commit leaves the live list unchanged. */
/*
 * Match the original spelling from the personal-word list. A missing entry
 * is reported separately from a failed save through the packed result.
 */
dword _pascal _export IPGEODeleteUser(const unsigned char *wordP, MemHandle bufferH)
{
    bufferH = bufferH;
    return OpenUserEdit(wordP, 1);
}

/* Add an exact folded word to this session only, with a 1024-byte ceiling. */
/*
 * Duplicate or invalid words do not consume space. If the next terminated
 * entry would exceed the client budget, report OPEN_NOMEM in ICB_retCode.
 * The folded string lives in the context and is released with that client.
 */
void _pascal _export ICGEOIgnoreString(const unsigned char *wordP, MemHandle bufferH)
{
    ICBuff *bufferP;
    OpenSpellContext *contextP;
    word length;
    word offset;
    bufferP = (ICBuff *)MemLock(bufferH);
    if (bufferP->ICB_hctlBuff) {
        contextP = (OpenSpellContext *)MemLock(bufferP->ICB_hctlBuff);
        length = OpenPersonalWord(wordP, contextP->folded);
        OpenGeoFold(contextP->folded, length);
        offset = 0;
        while (offset < contextP->ignoreUsed &&
               OpenWordCompare(contextP->ignore + offset, contextP->folded)) {
            offset += OpenGeoLength(contextP->ignore + offset, 65) + 1;
        }
        if (length && offset == contextP->ignoreUsed) {
            if (offset + length + 1 <= OPEN_IGNORE_BYTES) {
                OpenWordCopy(contextP->ignore + offset, contextP->folded);
                contextP->ignoreUsed += length + 1;
            } else {
                /* The legacy void API cannot report ignore-list exhaustion. */
                bufferP->ICB_retCode = OPEN_NOMEM;
            }
        }
        MemUnlock(bufferP->ICB_hctlBuff);
    }
    MemUnlock(bufferH);
}

/* Clear only the client's ignore list; personal dictionary entries persist. */
/*
 * Resetting the used length makes the previous bytes unreachable. The next
 * ignore entry reuses the same allocation from its beginning.
 */
void _pascal _export ICResetIgnoreUserDict(MemHandle bufferH)
{
    ICBuff *bufferP;
    OpenSpellContext *contextP;
    bufferP = (ICBuff *)MemLock(bufferH);
    if (bufferP->ICB_hctlBuff) {
        contextP = (OpenSpellContext *)MemLock(bufferP->ICB_hctlBuff);
        contextP->ignoreUsed = 0;
        MemUnlock(bufferP->ICB_hctlBuff);
    }
    MemUnlock(bufferH);
}

#pragma code_seg("IPPRINT")

/* No deferred updates exist: each successful add/delete already reached disk. */
/*
 * Retained for assembly callers that request an explicit flush after
 * editing the user list. OpenUserEdit has already completed the save.
 */
void _pascal _export UpdateUserDictionary(MemHandle bufferH)
{
    bufferH = bufferH;
}

/* Return UserDictionaryListInfo (four words) followed by sorted NUL strings. */
/*
 * Take a snapshot while holding spellSem. The header gives the entry count,
 * total block size, zero and the byte offset of the first string. On
 * success return an unlocked handle for the caller to lock and free. Zero
 * reports that the snapshot could not be allocated.
 */
MemHandle _pascal _export IPGEOBuildUserList(MemHandle bufferH)
{
    OpenUserDictionary *usersP;
    unsigned char *listP;
    word *headerP;
    MemHandle listH;
    word index;
    bufferH = bufferH;
    ThreadPSem(spellSem);
    usersP = (OpenUserDictionary *)MemLock(openUsersH);
    listH = MemAlloc(usersP->used + 8, HF_DYNAMIC | HF_SHARABLE, HAF_ZERO_INIT);
    if (listH) {
        listP = (unsigned char *)MemLock(listH);
        headerP = (word *)listP;
        headerP[0] = usersP->count;
        headerP[1] = usersP->used + 8;
        headerP[2] = 0;
        headerP[3] = 8;
        for (index = 0; index < usersP->used; ++index) {
            listP[index + 8] = usersP->words[index];
        }
        MemUnlock(listH);
    }
    MemUnlock(openUsersH);
    ThreadVSem(spellSem);
    return listH;
}
